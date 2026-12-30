#include "Bounce.h"
#include "CrashReport.h"
#include "Playback.h"
#include "Dither.h"
#include "AudioOps.h"
#include <set>
#include "AudioFormats.h"

namespace td
{
Bouncer::Bouncer (const Project& live, const BounceSettings& s) : settings (s)
{
    bool haveMixer = false;
    for (auto& m : live.mixers) haveMixer = haveMixer || m->id == s.mixerId;
    if (! haveMixer) { prepareError = "The mixer to bounce through no longer exists."; return; }
    if (s.sources.empty() && s.sourcesPre.empty() && ! s.encoderFeeds) { prepareError = "Choose at least one output to bounce (an Ext bus, an Int bus or an audio track)."; return; }
    if (s.items.empty()) { prepareError = "Nothing to bounce."; return; }
    // The mixers the render goes through: each piece's own, or the one in the settings for a piece without one (or whose mixer has gone) - as render()
    // picks them. 3.45.1: only their plug-ins are started in the copy (each can take seconds, on the main thread: a big reverb on every Edit's mixer
    // made a preview render of one piece wait for all of them), and only they are checked below.
    std::vector<juce::Uuid> mixersUsed;
    auto use = [&mixersUsed] (const juce::Uuid& id) { if (std::find (mixersUsed.begin(), mixersUsed.end(), id) == mixersUsed.end()) mixersUsed.push_back (id); };
    for (auto& it : s.items)
    {
        bool own = false;
        if (! it.mixerId.isNull()) for (auto& m : live.mixers) own = own || m->id == it.mixerId;
        use (own ? it.mixerId : s.mixerId);
    }
    shadow = live.cloneForRender (s.sampleRate, kBlock, mixersUsed, s.mix);
    // 3.52.0: frozen versions - each put into the copy in place of its edit, its mixer given the settings (and plug-ins) the version was frozen
    // with. The plug-ins it needs are checked against its own snapshot, not against the mixer as it is now.
    juce::StringArray missing;
    std::vector<juce::Uuid> overridden;
    for (auto& o : s.overrides)
    {
        if (o.edit == nullptr) continue;
        auto* se = shadow->findEdit (o.edit->id);
        if (se == nullptr) { prepareError = "The edit of a frozen version no longer exists."; return; }
        { EditDef asFrozen (*o.edit); asFrozen.versions.clear(); *se = std::move (asFrozen); }
        if (o.mixer.isVoid() || o.mixerId.isNull()) continue;
        for (auto& m : shadow->mixers)
            if (m->id == o.mixerId && std::find (mixersUsed.begin(), mixersUsed.end(), m->id) != mixersUsed.end())
            {
                MixParts all; all.clearEmptySlots = true;
                shadow->applyMix (*m, o.mixer, s.sampleRate, kBlock, all);
                missing.addArray (shadow->pluginsMissingFromSnapshot (*m, o.mixer));
                overridden.push_back (m->id);
            }
    }
    // A plug-in that would not start in the render copy used to be left out of the bounce without a word, so the file did not sound like the mix.
    // Now the bounce is refused and says which (the log says why it would not start). Every mixer the render goes through is checked (3.27.1: with
    // "each piece through its own mixer" only the processing mixer was looked at, which the master render does not even use, so a plug-in on an
    // edit's mixer that failed to start was left out without a word).
    for (auto& mid : mixersUsed)
        if (std::find (overridden.begin(), overridden.end(), mid) == overridden.end()) missing.addArray (live.pluginsMissingFrom (*shadow, mid));
    missing.removeDuplicates (false);
    if (! missing.isEmpty())
    {
        prepareError = (missing.size() == 1 ? "A plug-in could not be started for the render" : juce::String (missing.size()) + " plug-ins could not be started for the render")
                       + ", so nothing was written (a bounce without " + (missing.size() == 1 ? "it" : "them") + " would not sound like the mix):\n\n   "
                       + missing.joinIntoString ("\n   ") + "\n\nBypass or remove " + (missing.size() == 1 ? "it" : "them") + " to bounce without; the log says why "
                       + (missing.size() == 1 ? "it" : "they") + " would not start.";
        return;
    }
    if (! s.items.empty()) shadow->alignActive = s.items.front().alignOwner.isNotEmpty() ? s.items.front().alignOwner : s.alignOwner;
    // 3.39.0: the copy's plug-ins are told this is an offline render (most do more when they may take their time); the engine's prepare below
    // prepares them again, so the word reaches them before they run
    for (auto& m : shadow->mixers)
    {
        // (3.81.1: and each of their slots counts what its plug-in does in the render - see render() and RenderSums)
        auto all = [rate = s.sampleRate] (InsertSlot* sl, int count) { for (int i = 0; i < count; ++i) if (auto* p = sl[i].getProcessorUnsafe()) { p->setNonRealtime (true); sl[i].countRender (kBlock, rate); } };
        for (auto& st : m->stripPool) { all (st->slots, kChanSlots); for (auto& sd : st->sends.pool) all (sd->slots, kSendSlots); all (st->outSend.slots, kSendSlots); }     // (3.40.0: the post-fader slot too)
        for (auto& bs : m->busPool)   { all (bs->slots, kChanSlots); for (auto& sd : bs->sends.pool) all (sd->slots, kSendSlots); all (bs->outSend.slots, kSendSlots); }
    }
    prepareMs = live.mastering.prepareOn ? 1000 * juce::jlimit (0, 60, live.mastering.prepareSeconds) : 0;
    startedMs = juce::Time::getMillisecondCounter();
    // 3.81.1: is each plug-in of the copy set as the one in the mix? Its settings (the ones automation can move) are read from both and the log
    // says what it found: a copy that did not take the saved state shows here before a note is rendered.
    for (auto& mid : mixersUsed)
    {
        const MixerState* lm = nullptr; const MixerState* sm = nullptr;
        for (auto& m : live.mixers) if (m->id == mid) lm = m.get();
        for (auto& m : shadow->mixers) if (m->id == mid) sm = m.get();
        if (lm == nullptr || sm == nullptr) continue;
        auto compare = [&] (const InsertSlot* a, const InsertSlot* b, const juce::String& where)
        {
            for (int i = 0; i < kChanSlots; ++i)
            {
                auto* pa = a[i].getProcessorUnsafe(); auto* pb = b[i].getProcessorUnsafe();
                if (pa == nullptr || pb == nullptr) continue;
                const int na = pa->numParams(), nb = pb->numParams(), n = juce::jmin (na, nb);
                int looked = 0, off = 0; juce::StringArray which;
                for (int k = 0; k < n; ++k)
                {
                    if (! pa->paramAutomatable (k)) continue;
                    ++looked;
                    const float va = pa->getParamNorm (k), vb = pb->getParamNorm (k);
                    if (std::abs (va - vb) <= 0.001f) continue;
                    if (++off <= 6) which.add (pa->paramName (k) + " (mix " + pa->paramText (k, va) + ", copy " + pb->paramText (k, vb) + ")");
                }
                juce::String t = "Render copy: " + a[i].getName() + " on " + where + (a[i].bypass.get() ? " (bypassed)" : "") + ": ";
                if (na != nb) t << "it has " << nb << " settings where the one in the mix has " << na << "; ";
                if (off == 0) t << "its " << looked << " settings are as in the mix";
                else t << off << " of its " << looked << " settings are NOT as in the mix: " << which.joinIntoString (", ") << (off > 6 ? ", ..." : "");
                juce::Logger::writeToLog (t);
            }
        };
        for (auto& l : shadow->mixerSheet (*sm)) juce::Logger::writeToLog ("Render mixer: " + l);       // (3.82.0: the mixer the render goes through, as the copy has it)
        for (auto& st : lm->stripPool) for (auto& o : sm->stripPool) if (o->trackId == st->trackId) compare (st->slots, o->slots, shadow->nodeName (st->trackId));
        for (auto& bs : lm->busPool)   for (auto& o : sm->busPool)   if (o->busId == bs->busId)     compare (bs->slots, o->slots, shadow->nodeName (bs->busId));
    }
    engine = std::make_unique<AudioEngine> (*shadow);
    engine->setOfflineTarget (s.mixerId, s.sources, s.sourcesPre);
    engine->setOfflineFeeds (s.encoderFeeds);                    // 4.5.0: the encoder bus's feeds, for the Dolby Atmos file
    engine->prepare (s.sampleRate, kBlock);
}

Bouncer::~Bouncer() = default;

juce::File Bouncer::uniqueFile (const juce::String& name) const
{
    return settings.folder.getNonexistentChildFile (sanitiseForFile (name), ".wav", true);
}

juce::String Bouncer::fileName (const BounceItem& it, const juce::String& outputName, bool several) const
{
    return (several || settings.addOutputName || outputName.endsWith ("(before fader)")) ?it.name + " - " + outputName : it.name;
}

BounceResult Bouncer::render (std::atomic<float>* progress, const std::atomic<bool>* cancel)
{
    juce::ScopedNoDenormals noDenormals;                               // (as on the audio thread: filters dying away into silence must not slow the render)
    BounceResult res;
    if (prepareError.isNotEmpty()) { res.error = prepareError; return res; }
    if (! settings.folder.createDirectory()) { res.error = "Cannot create the folder " + settings.folder.getFullPathName(); return res; }

    juce::AudioFormatManager formats;
    td::registerAudioFormats (formats);
    // the files are opened as the render reaches them and closed once it has passed them (see PlaybackSession::renderSegments); a file that cannot be
    // read, or is at another sample rate, stops the render with its name
    std::vector<std::unique_ptr<juce::AudioFormatReader>> readers;
    juce::String readProblem;
    const auto opener = PlaybackSession::makeOpener (formats, PlaybackSession::bufferBytesFor (shadow->tracks.size() * 3), settings.sampleRate, &readProblem);
    auto openReaders = [&] (const std::vector<PlaySegment>& segs) -> bool
    {
        readers.clear(); readers.resize (segs.size()); readProblem.clear();
        std::set<juce::String> seen;
        for (auto& s : segs)
            if (seen.insert (s.file.getFullPathName()).second && ! s.file.existsAsFile()) { res.error = "Cannot read " + s.file.getFullPathName(); return false; }
        return true;
    };
    std::shared_ptr<AutomationPlan> autoPlan;                 // the automation of the edit being bounced, aimed at the render copy's mixers
    auto planForEdit = [&] (const juce::Uuid& editId, const juce::Uuid& renderedMixer) -> std::shared_ptr<AutomationPlan>
    {
        if (editId.isNull()) return nullptr;
        if (auto* ed = shadow->findEdit (editId)) return automationPlanFor (*shadow, *ed, false, renderedMixer);      // the automation must move the mixer that is actually being rendered
        return nullptr;
    };
    std::vector<juce::AudioBuffer<float>> trackBufs;
    for (auto& t : shadow->tracks) trackBufs.emplace_back (juce::jlimit (1, kMaxTrackChannels, t.channelCount()), kBlock);
    juce::AudioBuffer<float> scratch (kMaxTrackChannels, 16384);

    // the outputs: the chosen channels, in the order given (matches the engine's capture order). 3.39.0: a surround bus is captured and written with all
    // its channels, in fermata's (the Dolby) order, and its format goes into the file name ("... - Verb (9.1.6).wav")
    std::vector<juce::String> outNames;
    std::vector<BusFormat> outFormats;
    // 4.3.0: a bus's format is the one it has in the mixer rendered through - in an immersive mix the mixer's own (its encoder bus, an Int Bus
    // converted to surround), which the project's format would cut down to its first two channels
    const MixerState* formatMixer = shadow->mixerById (settings.mixerId);
    if (formatMixer == nullptr) for (auto& it : settings.items) if (formatMixer == nullptr && ! it.mixerId.isNull()) formatMixer = shadow->mixerById (it.mixerId);
    auto formatOf = [&] (const juce::Uuid& id) { return formatMixer != nullptr ? shadow->busFormat (*formatMixer, id) : shadow->busFormat (id); };
    auto nameOf = [&] (const juce::Uuid& id) { const auto f = formatOf (id); return shadow->nodeName (id) + (surround::isSurround (f) ? " (" + surround::name (f) + ")" : juce::String()); };
    for (auto& id : settings.sources)    { outNames.push_back (nameOf (id)); outFormats.push_back (formatOf (id)); }
    for (auto& id : settings.sourcesPre) { outNames.push_back (nameOf (id) + " (before fader)"); outFormats.push_back (formatOf (id)); }       // (captured after the post-fader ones, as the engine orders them)
    // 4.5.0: the encoder bus's feeds are one more output, the last (the engine captures them after the taps); its width is each piece's own
    if (settings.encoderFeeds) { outNames.push_back ("feeds"); outFormats.push_back (BusFormat::Stereo); }
    const int numOut = (int) outNames.size();
    const int feedOut = settings.encoderFeeds ? numOut - 1 : -1;
    int feedChannels = 0;
    const bool several = numOut > 1;
    std::vector<juce::AudioBuffer<float>> captures;
    for (int i = 0; i < numOut; ++i) captures.emplace_back (surround::channels (outFormats[(size_t) i]), kBlock);

    const auto lead = (juce::int64) std::llround (settings.leadSeconds * settings.sampleRate);
    const auto tail = (juce::int64) std::llround (settings.tailSeconds * settings.sampleRate);
    double totalAll = 0.0, doneAll = 0.0;
    for (auto& it : settings.items) totalAll += (double) juce::jmax ((juce::int64) 0, it.end - it.start) + (double) lead + (double) tail;
    if (totalAll <= 0.0) { res.error = "The range to bounce is empty."; return res; }

    juce::WavAudioFormat wav;
    auto makeWriter = [&] (const juce::File& f, int bits, BusFormat fmt, int plainChannels = 0) -> std::unique_ptr<juce::AudioFormatWriter>
    {
        std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
        if (os == nullptr) return nullptr;
        if (plainChannels > 0)                                    // (4.5.0: the encoder's feeds - so many plain channels, 32-bit float)
            return wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (settings.sampleRate).withNumChannels (plainChannels).withBitsPerSample (32)
                                                .withChannelLayout (juce::AudioChannelSet::discreteChannels (plainChannels))
                                                .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        // a surround file: its channels in fermata's order, which is the Dolby Atmos Renderer's. 5.1 gets the standard WAV channel mask (the same order).
        // The others are written as plain ("discrete") channels: the WAV mask has no bits for the wides or the top middles, and JUCE would otherwise
        // guess 8 channels to be 7.1 SDDS - so the reader is told nothing it could get wrong, and the file's name says the format.
        const int ch = surround::channels (fmt);
        auto opts = juce::AudioFormatWriterOptions().withSampleRate (settings.sampleRate).withNumChannels (ch).withBitsPerSample (bits)
                        .withChannelLayout (fmt == BusFormat::S51 ? juce::AudioChannelSet::create5point1() : ch == 2 ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::discreteChannels (ch));
        if (bits == 32) opts = opts.withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint);
        return wav.createWriterFor (os, opts);
    };
    float overallPeak = 0.0f;
    juce::Array<juce::File> toClean;                  // anything half-made, removed if we stop early
    auto cleanUp = [&] { for (auto& f : toClean) f.deleteFile(); };       // files of earlier, finished pieces are kept
    std::vector<juce::Uuid> mixersRendered;           // (3.46.0) the mixers a piece has gone through already in this render: see below

    for (auto& it : settings.items)
    {
        const auto first = it.start - lead;
        const auto total = (it.end - it.start) + lead + tail;
        if (total <= 0) continue;
        const auto& segs = it.segments.empty() ? settings.segments : it.segments;
        if (! openReaders (segs)) return res;
        juce::Uuid renderedMixer = settings.mixerId;
        {
            bool have = false;                                   // a piece may have a mixer of its own (an Edit's mixer); if it is gone, the chosen mixer is used
            for (auto& m : shadow->mixers) have = have || m->id == it.mixerId;
            if (have && ! it.mixerId.isNull()) renderedMixer = it.mixerId;
            engine->setOfflineTarget (renderedMixer, settings.sources, settings.sourcesPre);
        }
        // 3.46.0: a mixer that an earlier piece of this render went through still rings with that piece - its reverbs and delays are the same
        // plug-ins, and nothing empties them - so the end of one piece sounded under the start of the next (every piece through one mixer: the
        // Mastering window's "All pieces through ...", a bounce of several ranges; with each piece through its own mixer it cannot happen). The mixer
        // is now run on silence, its output thrown away, until what it gives is below -100 dB for half a second (a minute at most: a plug-in that
        // makes a noise of its own never falls silent). On this thread, with no word to the plug-ins: nothing they could mind.
        auto ringOut = [&] () -> bool                      // false: cancelled
        {
            for (auto& tb : trackBufs) tb.clear();
            const juce::int64 atMost = (juce::int64) (60.0 * settings.sampleRate), quietFor = (juce::int64) (0.5 * settings.sampleRate);
            juce::int64 quiet = 0;
            for (juce::int64 run = 0; run < atMost && quiet < quietFor; run += kBlock)
            {
                if (cancel != nullptr && cancel->load()) return false;
                engine->renderOffline (trackBufs, kBlock, captures);
                float pk = 0.0f;
                for (auto& cap : captures) pk = juce::jmax (pk, cap.getMagnitude (0, juce::jmin (kBlock, cap.getNumSamples())));
                quiet = pk < 1.0e-5f ? quiet + kBlock : 0;
            }
            return true;
        };
        const bool firstUse = std::find (mixersRendered.begin(), mixersRendered.end(), renderedMixer) == mixersRendered.end();
        if (firstUse) mixersRendered.push_back (renderedMixer);
        else if (! ringOut()) { res.cancelled = true; return res; }
        bool replan = autoPlan != nullptr && autoPlan->end();               // (the previous piece's automation lets go)
        autoPlan = planForEdit (it.automationEdit.isNull() ? settings.automationEdit : it.automationEdit, renderedMixer);
        if (autoPlan != nullptr && autoPlan->begin()) replan = true;         // sends this automation moves go into the plan (see SendState::autoHeld)
        if (const auto owner = it.alignOwner.isNotEmpty() ? it.alignOwner : settings.alignOwner; owner != shadow->alignActive)
        { shadow->alignActive = owner; replan = true; }                         // each piece with its own spot-mic alignment
        if (replan) engine->rebuildPlan();

        // 4.5.0: the encoder bus's feeds of THIS piece's mixer - how wide the capture is, what its channels are, and where its objects
        // are as the render goes (looked at after each block's automation: a move is kept when the object has moved, 20 ms apart at most)
        Project::AtmosLayout feedLayout;
        MixerState* feedMixer = nullptr;
        std::vector<BounceFeedObject> feedObjects;
        const juce::int64 moveGap = juce::jmax ((juce::int64) kBlock, (juce::int64) (settings.sampleRate / 50.0));
        if (feedOut >= 0)
        {
            feedChannels = engine->offlineFeedChannels();
            feedMixer = shadow->mixerById (renderedMixer);
            if (feedChannels <= 0 || feedMixer == nullptr)
            { res.error = "\"" + it.name + "\" has no immersive mix to make a Dolby Atmos file of (its mixer: Generate Immersive Mixer)."; return res; }
            feedLayout = shadow->atmosLayout (*feedMixer);
            if (feedLayout.channels() != feedChannels) { res.error = "The immersive mix of \"" + it.name + "\" changed while it was being rendered."; return res; }
            captures[(size_t) feedOut].setSize (feedChannels, kBlock);
        }
        auto startMoves = [&]
        {
            feedObjects.clear();
            for (auto& o : feedLayout.objects)
            {
                BounceFeedObject b; b.name = o.name; b.binaural = o.binaural; b.fixed = o.fixed;
                if (o.fixed) b.moves.push_back ({ 0, o.x, o.y, o.z, 0.0f });
                feedObjects.push_back (std::move (b));
            }
        };
        auto noteMoves = [&] (juce::int64 at)
        {
            for (size_t k = 0; k < feedObjects.size(); ++k)
            {
                const auto& o = feedLayout.objects[k];
                if (o.fixed || o.send == nullptr || feedMixer == nullptr) continue;
                const auto pos = o.send->panPos();
                float xs[2] = { 0.0f, 0.0f };
                if (o.kind == NodeKind::Track) { const auto* st = feedMixer->stripFor (o.source); surround::sourceXs (pos, o.sourceChannels, st->pan.get(), st->panL.get(), st->panR.get(), xs); }
                else surround::sourceXs (pos, o.sourceChannels, 0.0f, -1.0f, 1.0f, xs);
                const BounceFeedMove now { at, juce::jlimit (-1.0f, 1.0f, xs[juce::jlimit (0, 1, o.sourceChannel)]), juce::jlimit (-1.0f, 1.0f, pos.y), juce::jlimit (0.0f, 1.0f, pos.z), juce::jlimit (0.0f, 1.0f, pos.spread) };
                auto& mv = feedObjects[k].moves;
                if (mv.empty()) { mv.push_back ({ 0, now.x, now.y, now.z, now.size }); continue; }
                const auto& last = mv.back();
                const bool moved = std::abs (now.x - last.x) > 0.001f || std::abs (now.y - last.y) > 0.001f || std::abs (now.z - last.z) > 0.001f || std::abs (now.size - last.size) > 0.001f;
                if (moved && at > 0 && at - last.at >= moveGap) mv.push_back (now);
            }
        };

        // ---- 3.81.1: a render that checks itself against plug-ins that are not ready.
        // The render's copy of the project has plug-ins of its own, started a moment before the render begins, and the render runs many times
        // faster than the music: a plug-in that goes on loading after it has started (a reverb reading its rooms from the disk, say) is still
        // not itself while the first seconds - at this speed, the first phrases - go through it. Reported on 29 November 2026: exports much
        // drier than the mix, most of all after the opening phrase. No host is told when a plug-in is ready, so the render finds out:
        //   - each plug-in's slot counts what went in and what came out (RenderSums), and the log gets a line for each when the piece is done;
        //   - a plug-in that was given sound and gave none over the start of the piece is waited for (the start run again, a quarter of a
        //     second apart, until it gives sound; 15 s at most) and the piece begun again;
        //   - when the piece is rendered, the mixer is let ring out and the START is run through it once more. Every plug-in must do what it
        //     did the first time (the level of what came out, and of what it changed: see 'differs'). If one does not, it was not ready when
        //     the render began: the files are thrown away and the piece rendered again (once), and checked again.
        // Nothing of this runs when the mixer has no plug-ins.
        struct Counted { InsertSlot* slot; juce::String name; };
        std::vector<Counted> counted;
        for (auto& m : shadow->mixers)
            if (m->id == renderedMixer)
            {
                auto add = [&] (InsertSlot* sl, int count, const juce::String& where)
                { for (int i = 0; i < count; ++i) if (sl[i].isLoaded() && sl[i].isCounting() && ! sl[i].bypass.get()) counted.push_back ({ &sl[i], sl[i].getName() + " on " + where }); };
                for (auto& st : m->stripPool) { const auto nm = shadow->nodeName (st->trackId); add (st->slots, kChanSlots, nm); for (auto& sd : st->sends.pool) add (sd->slots, kSendSlots, "a send from " + nm); add (st->outSend.slots, kSendSlots, "the output of " + nm); }
                for (auto& bs : m->busPool)   { const auto nm = shadow->nodeName (bs->busId);   add (bs->slots, kChanSlots, nm); for (auto& sd : bs->sends.pool) add (sd->slots, kSendSlots, "a send from " + nm); add (bs->outSend.slots, kSendSlots, "the output of " + nm); }
            }
        const double sr = settings.sampleRate;
        auto level = [] (double sq, juce::int64 n) { return n > 0 ? 10.0 * std::log10 (sq / (2.0 * (double) n) + 1.0e-12) : -120.0; };       // (dB, -120 for nothing)
        auto asleep = [&] (const RenderSums& c) { return c.samples > 0 && level (c.inSq, c.samples) > -70.0 && c.peakOut < 1.0e-5f; };
        // Did the plug-in do something else the second time? Over the whole start (1 dB), and second by second (2 dB: a plug-in that woke
        // a second into the piece moves the whole start's level very little). What came out is compared, and what it changed - that only
        // when the change is itself a hundredth of what came out (-20 dB): the difference between in and out can be a small quantity
        // that a few samples left in a delay move by more than a dB, and nothing is heard of it (seen in the tests: a send's plug-in that
        // delays by 20 ms, -27.7 dB the first time and -29.0 dB the second, under an output of -9 dB).
        auto differs = [&] (const RenderSums& a, const RenderSums& b) -> int
        {
            auto one = [] (double oa, double ob, double da, double db, double n, double tolDb)
            {
                const double floorSq = 1.0e-9 * 2.0 * juce::jmax (1.0, n), tol = std::pow (10.0, tolDb / 10.0);
                const double oHi = juce::jmax (oa, ob), oLo = juce::jmin (oa, ob), dHi = juce::jmax (da, db), dLo = juce::jmin (da, db);
                if (oHi > floorSq && oHi > tol * oLo) return true;
                return dHi > floorSq && dHi > tol * dLo && dHi - dLo > 0.01 * oHi;
            };
            const juce::int64 sliceLen = counted.empty() ? 1 : counted.front().slot->countSliceLength();
            const int used = (int) juce::jmin ((juce::int64) RenderSums::kSlices, a.samples / sliceLen + 1);
            for (int i = 0; i < used; ++i)
                if (one (a.outSl[i], b.outSl[i], a.diffSl[i], b.diffSl[i], (double) sliceLen, 2.0)) return i + 1;      // (the second it first shows in, from 1)
            return one (a.outSq, b.outSq, a.diffSq, b.diffSq, (double) a.samples, 1.0) ? 0 : -1;                       // (0: only over the whole start; -1: the same)
        };
        auto describe = [&] (const RenderSums& c)
        {
            auto dB = [] (double v) { return v <= -119.0 ? juce::String ("silence") : juce::String (v, 1) + " dB"; };
            auto pk = [] (float g) { return g <= 1.0e-6f ? juce::String ("silence") : juce::String (juce::Decibels::gainToDecibels (g), 1) + " dB"; };
            auto at = [sr] (juce::int64 n) { return n < 0 ? juce::String ("never") : juce::String ((double) n / sr, 2) + " s"; };
            juce::String t;
            t << "sound in from " << at (c.firstIn) << " (level " << dB (level (c.inSq, c.samples)) << ", peak " << pk (c.peakIn) << "); out from " << at (c.firstOut)
              << " (level " << dB (level (c.outSq, c.samples)) << ", peak " << pk (c.peakOut) << "); what it changed: " << dB (level (c.diffSq, c.samples));
            if (c.peakIn > 1.0e-4f && c.peakOut < 1.0e-5f) t << "  - SOUND WENT IN AND NONE CAME OUT";
            else if (c.peakIn > 1.0e-4f && level (c.diffSq, c.samples) < level (c.inSq, c.samples) - 80.0) t << "  - it let the sound through unchanged";
            else if (c.peakIn <= 1.0e-4f) t << "  - no sound reached it";
            return t;
        };
        // one block of the piece into the mixer: what is read from the files (the padding before and after the piece is silence going in, so
        // plug-ins settle and tails ring out), the automation, the mixer. False: a file could not be read (readProblem says which).
        auto feed = [&] (juce::int64 done, int n) -> bool
        {
            PlaybackSession::renderSegments (readers, segs, first + done, n, trackBufs, scratch, &opener);
            if (readProblem.isNotEmpty()) return false;
            PlaybackSession::releaseReadersBefore (readers, segs, first + done + n);
            const auto pos0 = first + done;
            if (pos0 < it.start || pos0 + n > it.end)
                for (auto& tb : trackBufs)
                    for (int i = 0; i < n; ++i)
                        if (pos0 + i < it.start || pos0 + i >= it.end)
                            for (int c = 0; c < tb.getNumChannels(); ++c) tb.setSample (c, i, 0.0f);
            if (autoPlan != nullptr) autoPlan->apply (first + done);
            engine->renderOffline (trackBufs, n, captures);
            return true;
        };
        std::vector<juce::File> finals, tmps;
        std::vector<std::unique_ptr<juce::AudioFormatWriter>> writers;
        std::vector<std::unique_ptr<DitherOut>> douts;            // 24-bit files get TPDF dither; 32-bit ones are written as they are
        std::vector<float> peaks ((size_t) numOut, 0.0f);
        auto dropFiles = [&] { douts.clear(); writers.clear(); cleanUp(); toClean.clear(); };
        // the start of the piece through the mixer again, nothing written. 0: done, 1: cancelled, 2: a file could not be read
        auto startAgain = [&] (juce::int64 len) -> int
        {
            if (! openReaders (segs)) return 2;
            for (auto& c : counted) c.slot->countRestart();
            for (juce::int64 d = 0; d < len;)
            {
                if (cancel != nullptr && cancel->load()) return 1;
                const int n = (int) juce::jmin ((juce::int64) kBlock, len - d);
                if (! feed (d, n)) { res.error = readProblem; return 2; }
                d += n;
            }
            return 0;
        };
        // delay compensation: plug-ins that hold the sound back make everything come out late by the same amount; render that much extra and throw the start away
        const juce::int64 skip = engine->offlineLatency();
        const juce::int64 renderTotal = total + skip;
        const juce::int64 checkLen = (juce::int64) (10.0 * sr);          // how much of the piece is "its start": ten seconds from the first sound into a plug-in
        // 3.83.0, "Give plug-ins time to prepare" (the Mastering window's tick box): nothing is rendered through a mixer's plug-ins until they
        // have been running for the time chosen, counted from when the copy's plug-ins were started (so of several pieces only the first
        // waits). Meanwhile the opening of the piece goes through them again and again and is thrown away: a plug-in that loads as time
        // passes gets the time, and one that only gets going once it is given sound gets the sound. The mixer is rung out after each go, so
        // the render starts from silence. The check below stays: if the time was too short, the piece is still rendered again.
        if (firstUse && ! counted.empty() && prepareMs > 0)
        {
            const juce::int64 len = juce::jmin (renderTotal, checkLen);
            int goes = 0;
            while ((int) (juce::Time::getMillisecondCounter() - startedMs) < prepareMs)
            {
                const auto t0 = juce::Time::getMillisecondCounter();
                if (const int r = startAgain (len); r != 0) { res.cancelled = r == 1; return res; }
                if (! ringOut()) { res.cancelled = true; return res; }
                ++goes;
                const int left = prepareMs - (int) (juce::Time::getMillisecondCounter() - startedMs);
                if (left > 0 && juce::Time::getMillisecondCounter() - t0 < 100u) juce::Thread::sleep (juce::jmin (100, left));      // (a very short piece: do not spin)
            }
            if (goes > 0)
            {
                juce::Logger::writeToLog ("Render: gave the plug-ins " + juce::String (prepareMs / 1000) + " s to prepare before \"" + it.name + "\" (its opening went through them "
                                          + juce::String (goes) + (goes == 1 ? " time" : " times") + ", not kept)");
                if (! openReaders (segs)) return res;
            }
        }
        bool waitedOnce = false, renderedAgain = false;
        for (bool firstGo = true;; firstGo = false)
        {
            if (! firstGo && ! openReaders (segs)) return res;
            finals.clear(); tmps.clear(); std::fill (peaks.begin(), peaks.end(), 0.0f);
            for (int o = 0; o < numOut; ++o)
            {
                const auto finalFile = uniqueFile (fileName (it, outNames[(size_t) o], several));
                const auto tmpFile = settings.folder.getNonexistentChildFile ("bounce-working", ".wav", false);
                finals.push_back (finalFile); tmps.push_back (tmpFile);
                auto w = makeWriter (settings.normalise ? tmpFile : finalFile, (settings.normalise || settings.floatFiles) ? 32 : 24, outFormats[(size_t) o], o == feedOut ? feedChannels : 0);
                if (w == nullptr) { dropFiles(); res.error = "Cannot write " + finalFile.getFullPathName(); return res; }
                toClean.add (settings.normalise ? tmpFile : finalFile);
                writers.push_back (std::move (w));
                douts.push_back (std::make_unique<DitherOut> (*writers.back(), true, 0x2545F491u + (juce::uint32) o * 7919u));
            }
            for (auto& c : counted) c.slot->countRestart();
            startMoves();
            juce::int64 done = 0, firstSound = -1, markedAt = -1;
            juce::StringArray sleepers;
            while (done < renderTotal)
            {
                if (cancel != nullptr && cancel->load()) { dropFiles(); res.cancelled = true; return res; }
                const int n = (int) juce::jmin ((juce::int64) kBlock, renderTotal - done);
                if (! feed (done, n)) { dropFiles(); res.error = readProblem; return res; }
                if (feedOut >= 0 && done < total) noteMoves (done);          // (the sound of this block is sample 'done' of the file: the lead-in of the delay is thrown away below)
                const int from = (int) juce::jlimit ((juce::int64) 0, (juce::int64) n, skip - done);          // the first 'skip' samples of the render are the lead-in of the delay
                if (from < n)
                    for (int o = 0; o < numOut; ++o)
                    {
                        auto& cap = captures[(size_t) o];
                        for (int c = 0; c < cap.getNumChannels(); ++c) { const auto mm = cap.findMinMax (c, from, n - from); peaks[(size_t) o] = juce::jmax (peaks[(size_t) o], std::abs (mm.getStart()), std::abs (mm.getEnd())); }
                        if (! douts[(size_t) o]->write (cap, from, n - from))          // (3.1.3: a refused write - the drive is full, or gone - stops the bounce and says so)
                        { const auto nm = (settings.normalise ? tmps : finals)[(size_t) o].getFileName(); dropFiles(); res.error = "Could not write " + nm + ": the drive did not take it (is it full?)"; return res; }
                    }
                done += n; doneAll += n;
                if (progress != nullptr) progress->store ((float) juce::jmin (1.0, doneAll / totalAll));
                if (markedAt < 0 && ! counted.empty())
                {
                    if (firstSound < 0) for (auto& c : counted) if (c.slot->renderSums().firstIn >= 0) { firstSound = done; break; }
                    if ((firstSound >= 0 && done >= firstSound + checkLen) || done >= 6 * checkLen || done >= renderTotal)
                    {
                        markedAt = done;                                   // "the start" ends here: what each plug-in did up to now is kept
                        for (auto& c : counted) c.slot->countMarkStart();
                        if (! waitedOnce) for (auto& c : counted) if (asleep (c.slot->renderSums())) sleepers.add (c.name);
                        if (! sleepers.isEmpty()) break;
                    }
                }
            }
            if (counted.empty()) break;
            if (! sleepers.isEmpty())
            {   // a plug-in was given sound and gave none: wait for it, then begin the piece again
                waitedOnce = true;
                dropFiles(); doneAll -= (double) done;
                juce::Logger::writeToLog ("Render: " + sleepers.joinIntoString (", ") + (sleepers.size() == 1 ? " was" : " were") + " given sound and gave none over the start of \"" + it.name + "\": waiting for " + (sleepers.size() == 1 ? "it" : "them") + " to be ready");
                const auto t0 = juce::Time::getMillisecondCounter();
                bool still = true;
                while (still && juce::Time::getMillisecondCounter() - t0 < 15000u)
                {
                    juce::Thread::sleep (250);
                    if (! ringOut()) { res.cancelled = true; return res; }
                    if (const int r = startAgain (markedAt); r != 0) { res.cancelled = r == 1; return res; }
                    still = false;
                    for (auto& c : counted) if (asleep (c.slot->renderSums())) still = true;
                }
                if (! ringOut()) { res.cancelled = true; return res; }
                const auto waited = juce::String ((double) (juce::Time::getMillisecondCounter() - t0) / 1000.0, 1) + " s";
                res.notes.add (still ? sleepers.joinIntoString (", ") + " still gave no sound after " + waited + ": \"" + it.name + "\" was rendered as it is"
                                     : "Waited " + waited + " for " + sleepers.joinIntoString (", ") + " to be ready before rendering \"" + it.name + "\"");
                juce::Logger::writeToLog ("Render: " + res.notes[res.notes.size() - 1]);
                continue;
            }
            for (auto& c : counted) juce::Logger::writeToLog ("Render: \"" + it.name + "\", " + c.name + ": " + describe (c.slot->renderSums()));
            // the check: the mixer rings out, and the start goes through it once more
            const auto atFirst = [&] { std::vector<RenderSums> v; for (auto& c : counted) v.push_back (c.slot->renderStart()); return v; }();
            if (! ringOut()) { dropFiles(); res.cancelled = true; return res; }
            if (const int r = startAgain (markedAt); r != 0) { dropFiles(); res.cancelled = r == 1; return res; }
            juce::StringArray changed;
            // 3.83.0 (asked on 29 November 2026 whether the first three seconds were still a little dry): the opening second by second in the
            // log - what went into each plug-in, what came out of it in the render, and what came out when the opening was run again
            {
                auto row = [&] (const double* sl, juce::int64 samples)
                {
                    const juce::int64 sliceLen = counted.front().slot->countSliceLength();
                    const int n = (int) juce::jmin ((juce::int64) 10, (samples + sliceLen - 1) / sliceLen);
                    juce::StringArray a;
                    for (int k = 0; k < n; ++k) { const double v = level (sl[k], sliceLen); a.add (v <= -119.0 ? juce::String ("--") : juce::String (v, 1)); }
                    return a.joinIntoString ("  ");
                };
                for (size_t i = 0; i < counted.size(); ++i)
                {
                    const auto again = counted[i].slot->renderSums();
                    juce::Logger::writeToLog ("Render: \"" + it.name + "\", " + counted[i].name + ", the opening second by second (dB): in " + row (atFirst[i].inSl, atFirst[i].samples)
                                              + " | out in the render " + row (atFirst[i].outSl, atFirst[i].samples) + " | out when run again " + row (again.outSl, again.samples));
                }
            }
            for (size_t i = 0; i < counted.size(); ++i)
            {
                const auto again = counted[i].slot->renderSums();
                if (const int where = differs (atFirst[i], again); where >= 0)
                    changed.add (counted[i].name + " (it gave " + juce::String (level (atFirst[i].outSq, atFirst[i].samples), 1) + " dB and changed " + juce::String (level (atFirst[i].diffSq, atFirst[i].samples), 1)
                                 + " dB at first; " + juce::String (level (again.outSq, again.samples), 1) + " dB and " + juce::String (level (again.diffSq, again.samples), 1) + " dB when the start was run again"
                                 + (where > 0 ? "; different from second " + juce::String (where) + " of the piece" : juce::String()) + ")");
            }
            if (changed.isEmpty())
            {
                juce::Logger::writeToLog ("Render: \"" + it.name + "\": the start run again came out the same from " + juce::String ((int) counted.size()) + (counted.size() == 1 ? " plug-in" : " plug-ins") + " (" + juce::String ((double) markedAt / sr, 1) + " s): they were ready");
                break;
            }
            if (renderedAgain)
            {
                res.notes.add ("\"" + it.name + "\": the start still did not come out the same twice from " + changed.joinIntoString ("; ") + " - kept as rendered the second time");
                juce::Logger::writeToLog ("Render: " + res.notes[res.notes.size() - 1]);
                break;
            }
            renderedAgain = true;
            res.notes.add ("\"" + it.name + "\" was rendered again: not ready when the render began - " + changed.joinIntoString ("; "));
            juce::Logger::writeToLog ("Render: " + res.notes[res.notes.size() - 1]);
            dropFiles(); doneAll -= (double) done;
            if (! ringOut()) { res.cancelled = true; return res; }
        }
        writers.clear();
        for (int o = 0; o < numOut; ++o)                              // each file read back: it holds every sample that was written (3.1.3)
            if (const auto e = audioops::checkWrittenLength (&formats, settings.normalise ? tmps[(size_t) o] : finals[(size_t) o], total); e.isNotEmpty()) { cleanUp(); res.error = e; return res; }

        if (feedOut >= 0)                                             // 4.5.0: what this piece's feed file holds
        {
            BounceFeeds bf;
            bf.file = settings.normalise ? tmps[(size_t) feedOut] : finals[(size_t) feedOut];
            bf.channels = feedChannels; bf.bedSources = feedLayout.bedSources; bf.objects = feedObjects;
            for (auto& o : bf.objects) if (o.moves.empty()) o.moves.push_back ({});
            if (feedMixer != nullptr)
            {
                bf.dolby = feedMixer->dolby;
                if (auto* enc = shadow->encoderBus (*feedMixer))
                {
                    bool plugs = false;
                    for (int i = 0; i < kChanSlots; ++i) plugs = plugs || (enc->slots[i].isLoaded() && ! enc->slots[i].bypass.get());
                    if (plugs) bf.notes.add ("\"" + it.name + "\": the plug-ins on " + shadow->nodeName (enc->busId) + " (the encoder bus) are not in the file - it is made from what feeds that bus.");
                }
                for (auto& f : feedLayout.feeds)
                    if (f.send != nullptr)
                    {
                        bool plugs = false;
                        for (int i = 0; i < kSendSlots; ++i) plugs = plugs || (f.send->slots[i].isLoaded() && ! f.send->slots[i].bypass.get());
                        if (f.kind == Project::AtmosFeed::Kind::Object && f.send->panCentre.get() < 0.995f)
                            bf.notes.add ("\"" + it.name + "\": an object's Centre setting (in its 3D panner) is not in the file - Dolby's objects have none, so a player uses its centre speaker for it.");
                        if (plugs && f.kind != Project::AtmosFeed::Kind::Bus) bf.notes.add ("\"" + it.name + "\": a plug-in on an output or send into the encoder bus is not in the file (it works on the speaker channels).");
                    }
                bf.notes.removeDuplicates (false);
            }
            res.feeds.push_back (std::move (bf));
        }

        float loudest = 0.0f;
        for (auto pk : peaks) loudest = juce::jmax (loudest, pk);
        for (int o = 0; o < numOut; ++o)
        {
            float finalPeak = peaks[(size_t) o];
            if (settings.normalise)
            {
                const auto& tmpFile = tmps[(size_t) o];
                const auto finalFile = uniqueFile (fileName (it, outNames[(size_t) o], several));
                std::unique_ptr<juce::AudioFormatReader> in (formats.createReaderFor (tmpFile));
                auto out = makeWriter (finalFile, 24, outFormats[(size_t) o]);
                std::unique_ptr<DitherOut> dout; if (out != nullptr) dout = std::make_unique<DitherOut> (*out, true, 0x6A09E667u + (juce::uint32) o * 7919u);
                if (in == nullptr || out == nullptr) { dout.reset(); in.reset(); out.reset(); finalFile.deleteFile(); cleanUp(); res.error = "Cannot write " + finalFile.getFullPathName(); return res; }      // (4.2.37: nor the file just begun)
                const float ref = settings.normaliseTogether ? loudest : peaks[(size_t) o];
                const float gain = ref > 1.0e-9f ? juce::Decibels::decibelsToGain (settings.peakDb) / ref : 1.0f;
                juce::AudioBuffer<float> buf (juce::jmax (2, (int) in->numChannels), 16384);
                const auto frames = in->lengthInSamples;
                for (juce::int64 pos = 0; pos < frames; pos += 16384)
                {
                    const int n = (int) juce::jmin ((juce::int64) 16384, frames - pos);
                    if (cancel != nullptr && cancel->load()) { out.reset(); in.reset(); finalFile.deleteFile(); cleanUp(); res.cancelled = true; return res; }   // (Cancel need not wait for the whole second pass)
                    in->read (&buf, 0, n, pos, true, true);
                    buf.applyGain (0, n, gain);
                    if (! dout->write (buf, 0, n)) { out.reset(); in.reset(); finalFile.deleteFile(); cleanUp(); res.error = "Could not write " + finalFile.getFileName() + ": the drive did not take it (is it full?)"; return res; }
                }
                out.reset(); in.reset();
                if (const auto e = audioops::checkWrittenLength (&formats, finalFile, frames); e.isNotEmpty()) { finalFile.deleteFile(); cleanUp(); res.error = e; return res; }
                tmpFile.deleteFile();
                finalPeak = peaks[(size_t) o] * gain;
                res.files.add (finalFile.getFullPathName());
            }
            else
                res.files.add (finals[(size_t) o].getFullPathName());
            overallPeak = juce::jmax (overallPeak, finalPeak);
        }
        toClean.clear();
    }
    if (autoPlan != nullptr && autoPlan->end()) engine->rebuildPlan();     // (the copy is left as it was found, should it be rendered again)
    res.peakDb = juce::Decibels::gainToDecibels (overallPeak, -100.0f);
    res.clipped = overallPeak > 1.0f;
    return res;
}

// ----------------------------------------------------------------------------- background thread
BounceJob::BounceJob (const Project& live, const BounceSettings& s, std::function<void (BounceResult)> done)
    : juce::Thread ("Bounce out"), onDone (std::move (done))
{
    bouncer = std::make_unique<Bouncer> (live, s);
    if (bouncer->getPrepareError().isNotEmpty()) earlyError = bouncer->getPrepareError();
    startThread (juce::Thread::Priority::normal);
}

BounceJob::~BounceJob()
{
    cancelFlag = true;
    stopThread (10000);
}

void BounceJob::run()
{
    td::crashreport::nameThisThread (getThreadName());                // (3.17.0: named for the log)
    auto result = bouncer->render (&progress, &cancelFlag);
    auto fn = onDone;
    juce::MessageManager::callAsync ([fn, result] { if (fn) fn (result); });
}
} // namespace td
