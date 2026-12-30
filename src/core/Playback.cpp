#include "Playback.h"
#include "CrashReport.h"
#include "CoreReservation.h"
#include <set>
#include <algorithm>
#include "AudioFormats.h"

namespace td
{
PlaybackSession::PlaybackSession (std::vector<int> counts, std::vector<PlaySegment> segs, juce::int64 startPosition,
                                  juce::int64 endPosition, double sr, int block)
    : juce::Thread ("Playback reader"), channelCounts (std::move (counts)), segments (std::move (segs)),
      startPos (startPosition), endPos (endPosition), renderPos (startPosition), loopEnd (endPosition), loopLen (endPosition - startPosition),
      continueTo (endPosition), sampleRate (sr), maxBlock (juce::jmax (16, block))
{
    td::registerAudioFormats (formats);
    const int maxCh = kMaxTrackChannels;
    scratch.setSize (maxCh, 16384);
    for (int c : channelCounts)
    {
        const int ch = juce::jlimit (1, kMaxTrackChannels, c);
        ring.emplace_back();
        for (int k = 0; k < ch; ++k) ring.back().emplace_back ((size_t) kRing);
        chunk.emplace_back (ch, 8192);
        trackBuf.emplace_back (ch, maxBlock);
        chunk.back().clear(); trackBuf.back().clear();
    }
    position = 0;
}

PlaybackSession::~PlaybackSession()
{
    // The reader may be inside a read from a drive that has gone to sleep (an external disk spinning up takes several seconds; a network share
    // longer). This runs on the Retirer thread, so nothing visible waits for it: better a long wait than a thread killed mid-read (3.1.2: was 3 s).
    stopThreadOrLog (*this, 30000);
}

namespace
{
/** 3.68.0: the camera's sound of a video clip (PlaySegment::cameraRate), as the session reads it: two channels at the session's rate, whatever
    the file is. Mono goes to both sides; of more channels the first two are taken, a channel that carries timecode left out. The rate is
    converted here, on the disk thread, with a four-point curve through the file's samples: no state, so any place can be read at any time (a
    loop, a jump). That is not the mastering converter (Resampler.h) and does not need to be: this sound is only ever heard beside the edit, to
    check the picture's sync by ear. */
class CameraSoundReader : public juce::AudioFormatReader
{
public:
    CameraSoundReader (std::unique_ptr<juce::AudioFormatReader> source, double toRate, int skipChannel)
        : juce::AudioFormatReader (nullptr, "camera sound"), src (std::move (source))
    {
        ratio = src->sampleRate > 0.0 && toRate > 0.0 ? src->sampleRate / toRate : 1.0;
        same = std::abs (ratio - 1.0) < 1.0e-9;
        sampleRate = toRate > 0.0 ? toRate : src->sampleRate;
        bitsPerSample = 32; usesFloatingPointData = true; numChannels = 2;
        lengthInSamples = same ? src->lengthInSamples : (juce::int64) std::floor ((double) src->lengthInSamples / ratio);
        const int n = juce::jmin ((int) src->numChannels, 64);
        for (int c = 0; c < n && right < 0; ++c)
        {
            if (c == skipChannel) continue;
            if (left < 0) left = c; else right = c;
        }
        if (right < 0) right = left;                                       // (mono, or one channel beside the timecode: both sides)
        work.setSize (juce::jmax (1, juce::jmax (left, right) + 1), 4096);
    }
    bool readSamples (int* const* dest, int numDest, int startOffsetInDestBuffer, juce::int64 start, int num) override
    {
        if (num <= 0) return true;
        float* out[2] = { numDest > 0 && dest[0] != nullptr ? reinterpret_cast<float*> (dest[0]) + startOffsetInDestBuffer : nullptr,
                          numDest > 1 && dest[1] != nullptr ? reinterpret_cast<float*> (dest[1]) + startOffsetInDestBuffer : nullptr };
        for (int c = 2; c < numDest; ++c) if (dest[c] != nullptr) juce::FloatVectorOperations::clear (reinterpret_cast<float*> (dest[c]) + startOffsetInDestBuffer, num);
        for (auto* o : out) if (o != nullptr) juce::FloatVectorOperations::clear (o, num);
        if (left < 0) return true;                                         // (nothing but timecode in the file)
        const juce::int64 srcLen = src->lengthInSamples;
        // the file's samples needed: for each of ours at x = (start + i) * ratio, the two before and the two after it
        const double x0 = (double) start * ratio, x1 = (double) (start + num - 1) * ratio;
        const juce::int64 first = same ? start : (juce::int64) std::floor (x0) - 1;
        const juce::int64 last  = same ? start + num - 1 : (juce::int64) std::floor (x1) + 2;
        const int need = (int) (last - first + 1);
        if (need <= 0 || need > (1 << 24)) return true;
        if (work.getNumSamples() < need) work.setSize (work.getNumChannels(), need + 1024, false, false, true);
        work.clear (0, need);
        const juce::int64 rs = juce::jmax ((juce::int64) 0, first), re = juce::jmin (srcLen, last + 1);
        if (re > rs)
        {
            float* ptrs[64];
            const int nch = work.getNumChannels();
            for (int c = 0; c < nch; ++c) ptrs[c] = work.getWritePointer (c) + (int) (rs - first);
            if (! src->read (ptrs, nch, rs, (int) (re - rs))) return false;
        }
        const float* in[2] = { work.getReadPointer (left), work.getReadPointer (right) };
        for (int side = 0; side < 2; ++side)
        {
            float* o = out[side];
            if (o == nullptr) continue;
            const float* s = in[side];
            if (same) { juce::FloatVectorOperations::copy (o, s, num); continue; }
            for (int i = 0; i < num; ++i)
            {
                const double x = (double) (start + i) * ratio;
                const double fl = std::floor (x);
                const float t = (float) (x - fl);
                const float* p = s + ((juce::int64) fl - first);              // p[-1] p[0] | p[1] p[2]
                const float a = p[-1], b = p[0], c = p[1], d = p[2];
                o[i] = b + 0.5f * t * (c - a + t * (2.0f * a - 5.0f * b + 4.0f * c - d + t * (3.0f * (b - c) + d - a)));
            }
        }
        return true;
    }
private:
    std::unique_ptr<juce::AudioFormatReader> src;
    juce::AudioBuffer<float> work;
    double ratio = 1.0; bool same = true;
    int left = -1, right = -1;
};
} // namespace

PlaybackSession::Opener PlaybackSession::makeOpener (juce::AudioFormatManager& fm, int bufBytes, double rate, juce::String* problem)
{
    // Each file is read through a buffer, so the disk is asked for big pieces instead of a small read for every few thousand samples (kinder to a
    // hard drive, and far fewer calls into Windows).
    return [&fm, bufBytes, rate, problem] (const PlaySegment& s) -> std::unique_ptr<juce::AudioFormatReader>
    {
        std::unique_ptr<juce::AudioFormatReader> r;
        if (auto fis = std::make_unique<juce::FileInputStream> (s.file); fis->openedOk())
            r.reset (fm.createReaderFor (std::make_unique<juce::BufferedInputStream> (fis.release(), bufBytes, true)));
        if (r == nullptr) { if (problem != nullptr && problem->isEmpty() && ! (s.cameraRate > 0.0)) *problem = "Cannot read " + s.file.getFullPathName(); return nullptr; }
        if (s.cameraRate > 0.0)                                              // (3.68.0: the camera's sound of a video clip - any rate, any channels)
            return r->sampleRate > 0.0 && r->numChannels > 0 ? std::make_unique<CameraSoundReader> (std::move (r), rate, s.cameraSkip) : nullptr;
        if (rate > 0.0 && std::abs (r->sampleRate - rate) > 0.5)
        {
            if (problem != nullptr && problem->isEmpty()) *problem = s.file.getFileName() + " is " + juce::String (r->sampleRate, 0) + " Hz, not " + juce::String (rate, 0) + " Hz";
            juce::Logger::writeToLog ("Playback: " + s.file.getFullPathName() + " is " + juce::String (r->sampleRate, 0) + " Hz, not " + juce::String (rate, 0) + " Hz: left silent");
            return nullptr;
        }
        return r;
    };
}

juce::String PlaybackSession::open()
{
    // Nothing is opened yet: the files are opened by the disk thread as the play reaches them, and closed again once it has passed them (an edit of
    // thousands of pieces used to open every file here, each with a read buffer, before the first sound). What is checked now: the sample rate of
    // every file as the project recorded it (no disk), and that the files of the first few seconds are there. An edit with thousands of pieces used
    // to ask the disk about every one of its files - a quarter of a second at every press of Play. A file further on that has gone is found by
    // the reader when it gets there: that part is silent, and the log says which file.
    readers.clear(); readers.resize (segments.size());
    const juce::int64 checkTo = startPos + (juce::int64) std::llround (3.0 * sampleRate);
    std::set<juce::String> seen;
    for (auto& s : segments)
    {
        if (s.cameraRate > 0.0) continue;                                    // (3.68.0: the camera's sound: any rate, and silence when it has gone)
        if (s.rate > 0.0 && std::abs (s.rate - sampleRate) > 0.5)
            return s.file.getFileName() + " is " + juce::String (s.rate, 0) + " Hz but the audio device is running at " + juce::String (sampleRate, 0) + " Hz";
        if (s.begin < checkTo && s.end > startPos && seen.insert (s.file.getFullPathName()).second && ! s.file.existsAsFile())
            return "Cannot read " + s.file.getFullPathName();
    }
    const int bufBytes = bufferBytesFor (channelCounts.size() * 3);      // (about three files per track are open at a time: a piece, the next one, a crossfade)
    auto inner = makeOpener (formats, bufBytes, sampleRate, nullptr);
    opener = [this, inner] (const PlaySegment& s) -> std::unique_ptr<juce::AudioFormatReader>
    {
        auto r = inner (s);
        if (r == nullptr && unreadable.insert (s.file.getFullPathName()).second)
            juce::Logger::writeToLog ("Playback: cannot read " + s.file.getFullPathName() + " (that part plays silent)");
        return r;
    };
    return {};
}

// ---------------------------------------------------------------------------------------------------- 4.2.24: the shuttle (see ShuttleAudio)
void PlaybackSession::setShuttle (std::shared_ptr<ShuttleAudio> audio, juce::int64 at)
{
    if (audio == nullptr || audio->start != startPos || audio->length != loopLen || audio->length <= 0) return;      // (not this session's stretch: it plays as any session)
    shuttle = std::move (audio);
    shuttleFrom = juce::jlimit ((juce::int64) 0, shuttle->length - 1, at - startPos);
    shuttleP = (double) shuttleFrom; shuttleNow = 0.0f;
    shuttlePos.assign ((size_t) maxBlock, 0.0); shuttleStep.assign ((size_t) maxBlock, 0.0f); shuttleGain.assign ((size_t) maxBlock, 0.0f);
    position.store (shuttleFrom);
    looping = false;
}

/** The thread of a shuttle: the stretch goes into the memory, eight thousand samples at a time, turn and turn about after and before the
    place the dial was taken hold of - so what is nearest is there first, whichever way the dial is turned. Each end of the stretch fades to
    nothing over 2 ms: standing at an end, or running off it, is silent and without a click. */
void PlaybackSession::runShuttle()
{
    auto& a = *shuttle;
    const int mine = a.loader.fetch_add (1) + 1;                         // (a session before this one that is still reading stops: see the loop)
    std::lock_guard<std::mutex> turn (a.loading);
    const juce::int64 len = a.length;
    juce::int64 lo = a.lo.load(), hi = a.hi.load();
    const juce::int64 centre = juce::jlimit ((juce::int64) 0, len, shuttleFrom);
    if (hi <= lo) { lo = hi = centre; a.hi.store (0, std::memory_order_release); a.lo.store (lo, std::memory_order_release); a.hi.store (hi, std::memory_order_release); }
    const juce::int64 fade = juce::jlimit ((juce::int64) 1, juce::jmax ((juce::int64) 1, len / 2), (juce::int64) std::llround (0.002 * sampleRate));
    while (! threadShouldExit() && a.loader.load() == mine && (lo > 0 || hi < len))
    {
        const bool forward = hi < len && (lo <= 0 || hi - centre <= centre - lo);
        const int n = (int) juce::jmin ((juce::int64) 8192, forward ? len - hi : lo);
        const juce::int64 from = forward ? hi : lo - n;
        renderSegments (readers, segments, startPos + from, n, chunk, scratch, &opener);
        for (size_t t = 0; t < a.tracks.size() && t < chunk.size(); ++t)
            for (size_t c = 0; c < a.tracks[t].size() && (int) c < chunk[t].getNumChannels(); ++c)
            {
                float* dst = a.tracks[t][c].get() + from;
                juce::FloatVectorOperations::copy (dst, chunk[t].getReadPointer ((int) c), n);
                for (juce::int64 i = from; i < juce::jmin (from + n, fade); ++i) dst[i - from] *= (float) i / (float) fade;
                for (juce::int64 i = juce::jmax (from, len - fade); i < from + n; ++i) dst[i - from] *= (float) (len - 1 - i) / (float) fade;
            }
        if (forward) { hi += n; a.hi.store (hi, std::memory_order_release); }
        else         { lo -= n; a.lo.store (lo, std::memory_order_release); }
    }
    renderDone = true;
}

namespace
{
/** The stretch at place x (a sample and a fraction): a straight line between the two samples either side; nothing outside what has been read. */
inline float shuttleTap (const float* s, double x, juce::int64 lo, juce::int64 hi) noexcept
{
    if (x < (double) lo) return 0.0f;
    const auto i = (juce::int64) x;
    if (i + 1 >= hi) return i < hi ? s[i] : 0.0f;
    const float f = (float) (x - (double) i);
    return s[i] + (s[i + 1] - s[i]) * f;
}
}

/** The audio thread of a shuttle. The speed glides from where the last block left it to what is asked now; each sample is read where the
    place has got to - between two samples of the stretch at normal speed and slower, and the mean of the samples passed over when faster (so
    four times the speed does not fold the top of the sound down into the rest of it). Under a sixteenth of normal speed the sound fades: at a
    standstill it is silent. At either end of the stretch the place stays there. The position the engine and the playhead read is the place,
    so the playhead follows the dial, backwards too. */
void PlaybackSession::pullShuttle (int n) noexcept
{
    auto& a = *shuttle;
    const float v0 = shuttleNow, v1 = shuttleSpeed.load (std::memory_order_relaxed);
    const juce::int64 hi = a.hi.load (std::memory_order_acquire), lo = a.lo.load (std::memory_order_acquire);
    const double last = (double) juce::jmax ((juce::int64) 0, a.length - 1);
    double p = shuttleP;
    bool any = false;
    for (int i = 0; i < n; ++i)
    {
        const float v = v0 + (v1 - v0) * (float) (i + 1) / (float) n;
        const double np = juce::jlimit (0.0, last, p + (double) v);
        const float step = (float) (np - p);                              // (how far it really goes: nothing at an end of the stretch, whatever is asked)
        shuttlePos[(size_t) i] = p; shuttleStep[(size_t) i] = step;
        const float g = juce::jmin (1.0f, std::abs (step) / kShuttleQuietUnder);
        shuttleGain[(size_t) i] = g; any = any || g > 0.0f;
        p = np;
    }
    for (size_t t = 0; t < trackBuf.size(); ++t)
    {
        auto& dst = trackBuf[t];
        const bool has = any && hi > lo && t < a.tracks.size() && ! a.tracks[t].empty();
        for (int c = 0; c < dst.getNumChannels(); ++c)
        {
            float* out = dst.getWritePointer (c);
            if (! has || c >= (int) a.tracks[t].size()) { juce::FloatVectorOperations::clear (out, n); continue; }
            const float* src = a.tracks[t][(size_t) c].get();
            for (int i = 0; i < n; ++i)
            {
                const float g = shuttleGain[(size_t) i];
                if (g <= 0.0f) { out[i] = 0.0f; continue; }
                const float v = shuttleStep[(size_t) i]; const double x = shuttlePos[(size_t) i];
                const float av = std::abs (v);
                float sm;
                if (av <= 1.0f) sm = shuttleTap (src, x, lo, hi);
                else
                {
                    const int k = juce::jmin (8, (int) std::ceil (av));
                    float sum = 0.0f;
                    for (int j = 0; j < k; ++j) sum += shuttleTap (src, x + (double) v * (((double) j + 0.5) / (double) k - 0.5), lo, hi);
                    sm = sum / (float) k;
                }
                out[i] = sm * g;
            }
        }
    }
    shuttleP = p; shuttleNow = v1;
    const auto now = (juce::int64) std::llround (p);
    position.store (now);
    clockSeq.fetch_add (1, std::memory_order_acq_rel);
    clockPos.store (now, std::memory_order_relaxed);
    clockMs.store (juce::Time::getMillisecondCounterHiRes(), std::memory_order_relaxed);
    clockBlock.store (0, std::memory_order_relaxed);                      // (the playhead is where the dial has it: it does not glide on between blocks)
    clockSeq.fetch_add (1, std::memory_order_release);
}

// ---------------------------------------------------------------------------------------------------- 4.8.0: gapless A/B (see AbPlan)
void PlaybackSession::setAb (std::shared_ptr<AbPlan> plan)
{
    if (plan == nullptr || plan->pieces.empty() || trackBuf.empty() || trackBuf[0].getNumChannels() < 2) return;      // (not a stereo session: it plays as any session)
    ab = std::move (plan);
    for (auto& l : abLane) { for (auto& c : l.ch) c.malloc ((size_t) kRing); l.fifo.reset(); l.done.store (false); l.read = 0; l.live = false; }
    // the start is a jump from silence: lane 1 is "heard" (empty, never filled), lane 0 is made ready from the start position
    abLane[0].start.store (startPos); abLane[0].renderPos = startPos;
    abLane[1].start.store (startPos); abLane[1].renderPos = endPos;
    abWord.store (1 | (1 << 2), std::memory_order_release);
    abFadeLen = juce::jmax (16, (int) std::llround (kAbFadeSeconds * sampleRate));
    abFadePos = 0;
    // what must be in a lane before it is taken up: four blocks of the driver's (and never less than the crossing itself) - the reader
    // carries on filling it at once, so this is only what covers the moments until it does
    abPrime = juce::jlimit (juce::jmax (4096, 2 * abFadeLen), kRing / 4, 4 * maxBlock);
    abSmooth = (float) (1.0 - std::exp (-1.0 / (0.004 * juce::jmax (1000.0, sampleRate))));
    abOld.setSize (2, maxBlock); abOld.clear();
    ab->nowAt.store (startPos, std::memory_order_relaxed);
    looping = false;
}

/** The reader of an A/B session. It keeps the heard lane full; when a jump is asked for it empties the other lane, fills it from the
    place asked for and says so (state 2) once the first moments are there; from then on that lane is the one it keeps full. */
void PlaybackSession::runAb()
{
    auto& plan = *ab;
    juce::uint32 seqSeen = plan.jumpSeq.load (std::memory_order_acquire);          // (a jump asked for before the start is the start's own place: see AppContext::playAb)
    while (! threadShouldExit())
    {
        const int w = abWord.load (std::memory_order_acquire);
        int st = w & 3; const int heardLane = w >> 2;
        if (const auto seq = plan.jumpSeq.load (std::memory_order_acquire); seq != seqSeen)
        {
            bool mine = st == 1;                                                    // (still making one ready: nothing has been handed over, so it is simply made again)
            if (st == 0) { abWord.store (1 | (heardLane << 2), std::memory_order_release); mine = true; }      // (only this thread leaves 0)
            else if (st == 2) { int expect = w; mine = abWord.compare_exchange_strong (expect, 1 | (heardLane << 2)); }   // (ready but not taken up yet: take it back)
            if (! mine) { wait (1); continue; }                                     // (the audio thread is crossing to the last one: a few ms)
            seqSeen = seq;
            auto& l = abLane[1 - heardLane];
            const auto t = juce::jlimit ((juce::int64) 0, juce::jmax ((juce::int64) 0, endPos - 1), plan.jumpTarget.load (std::memory_order_relaxed));
            l.fifo.reset(); l.done.store (false); l.renderPos = t; l.start.store (t, std::memory_order_release);
            st = 1;
        }
        // while a jump is being made ready the lane being heard is not forgotten: when it runs low it gets the next piece first - so a slow
        // read at the new place (a drive waking up), or jumps asked for faster than they can be made ready, never leave it dry
        const bool topUp = st == 1 && abLane[heardLane].renderPos < endPos && abLane[heardLane].fifo.getNumReady() < kRing / 4 && abLane[heardLane].fifo.getFreeSpace() >= 8192;
        auto& l = abLane[st == 0 || topUp ? heardLane : 1 - heardLane];
        if (topUp) st = 0;                                                         // (this turn is the heard lane's, as in state 0)
        if (l.renderPos >= endPos)
        {
            l.done.store (true, std::memory_order_release);
            if (st == 1) abWord.store (2 | (heardLane << 2), std::memory_order_release);      // (the very end was asked for: what there is, is ready)
            else wait (4);
            continue;
        }
        const int space = l.fifo.getFreeSpace();
        if (space < 2048) { wait (3); continue; }
        const int n = (int) juce::jmin ((juce::int64) juce::jmin (st == 1 ? 2048 : 8192, space), endPos - l.renderPos);      // (small pieces while a jump waits on it)
        renderSegments (readers, segments, l.renderPos, n, chunk, scratch, &opener);
        int s1, z1, s2, z2;
        l.fifo.prepareToWrite (n, s1, z1, s2, z2);
        for (int c = 0; c < 2 && c < chunk[0].getNumChannels(); ++c)
        {
            if (z1 > 0) juce::FloatVectorOperations::copy (l.ch[c].get() + s1, chunk[0].getReadPointer (c), z1);
            if (z2 > 0) juce::FloatVectorOperations::copy (l.ch[c].get() + s2, chunk[0].getReadPointer (c) + z1, z2);
        }
        l.fifo.finishedWrite (z1 + z2);
        l.renderPos += z1 + z2;
        // the files neither lane is at, or about to reach, are closed (a jump back opens them again)
        for (size_t i = 0; i < segments.size() && i < readers.size(); ++i)
        {
            if (readers[i] == nullptr) continue;
            bool wanted = false;
            for (auto& ln : abLane) wanted = wanted || (segments[i].end > ln.renderPos - kRing && segments[i].begin < ln.renderPos + kRing);
            if (! wanted) readers[i].reset();
        }
        if (st == 1 && (l.fifo.getNumReady() >= abPrime || l.renderPos >= endPos))
        {
            if (l.renderPos >= endPos) l.done.store (true, std::memory_order_release);
            abWord.store (2 | (heardLane << 2), std::memory_order_release);       // (in 1 only this thread writes the word)
        }
    }
}

/** Audio thread: up to m samples out of a lane into dst at offset, each at its piece's level as it stands now (gliding to it); what the
    lane does not have is silence. Returns how many it had. */
int PlaybackSession::abRead (AbLane& l, juce::AudioBuffer<float>& dst, int offset, int m) noexcept
{
    int s1, z1, s2, z2;
    l.fifo.prepareToRead (m, s1, z1, s2, z2);
    const int got = z1 + z2;
    for (int c = 0; c < 2; ++c)
    {
        if (z1 > 0) dst.copyFrom (c, offset, l.ch[c].get() + s1, z1);
        if (z2 > 0) dst.copyFrom (c, offset + z1, l.ch[c].get() + s2, z2);
        if (got < m) dst.clear (c, offset + got, m - got);
    }
    l.fifo.finishedRead (got);
    const auto& pc = ab->pieces;
    juce::int64 t = l.start.load (std::memory_order_relaxed) + l.read;
    float g = l.gain;
    float* a = dst.getWritePointer (0) + offset; float* b = dst.getWritePointer (1) + offset;
    int i = 0;
    while (i < got)
    {
        while (l.piece + 1 < (int) pc.size() && t >= pc[(size_t) l.piece].begin + pc[(size_t) l.piece].frames) ++l.piece;
        const juce::int64 left = pc[(size_t) l.piece].begin + pc[(size_t) l.piece].frames - t;       // (to the end of this piece)
        const int run = (int) juce::jmin ((juce::int64) (got - i), juce::jmax ((juce::int64) 1, left));
        const float target = ab->gains[(size_t) l.piece].load (std::memory_order_relaxed);
        if (g == target)
        {
            if (g != 1.0f) { juce::FloatVectorOperations::multiply (a + i, g, run); juce::FloatVectorOperations::multiply (b + i, g, run); }
        }
        else
        {
            for (int k = 0; k < run; ++k) { g += (target - g) * abSmooth; a[i + k] *= g; b[i + k] *= g; }
            if (std::abs (target - g) < 1.0e-5f) g = target;
        }
        i += run; t += run;
    }
    l.gain = g; l.read += got;
    return got;
}

/** The audio thread of an A/B session (see AbLane for the states). */
void PlaybackSession::pullAb (int n) noexcept
{
    auto& plan = *ab;
    auto& out = trackBuf[0];
    int w = abWord.load (std::memory_order_acquire);
    int st = w & 3, heardLane = w >> 2;
    if (st == 2)
    {
        int expect = w;
        if (abWord.compare_exchange_strong (expect, 3 | (heardLane << 2)))
        {
            st = 3;
            auto& nl = abLane[1 - heardLane];
            nl.read = 0; nl.live = true;
            nl.piece = juce::jmax (0, plan.pieceAt (nl.start.load (std::memory_order_acquire)));
            nl.gain = plan.gains[(size_t) nl.piece].load (std::memory_order_relaxed);
            abFadePos = 0;
            plan.heard.fetch_add (1, std::memory_order_relaxed);
            if (firstSoundMs.load() <= 0.0) firstSoundMs.store (juce::jmax (0.001, juce::Time::getMillisecondCounterHiRes() - startedMs));
        }
        else { st = expect & 3; heardLane = expect >> 2; }                  // (the reader took it back for a newer place: as before)
    }
    int made = 0, counted = 0;                                              // samples of this block made, and how many of them the heard lane really had
    if (st == 3)
    {
        auto& ol = abLane[heardLane]; auto& nl = abLane[1 - heardLane];
        const int m = juce::jmin (n, abFadeLen - abFadePos);
        abRead (ol, abOld, 0, m);
        const int gotNew = abRead (nl, out, 0, m);
        if (gotNew < m && ! nl.done.load (std::memory_order_acquire)) underruns.fetch_add (1);
        const double step = juce::MathConstants<double>::halfPi / (double) abFadeLen;
        for (int c = 0; c < 2; ++c)
        {
            float* o = out.getWritePointer (c); const float* old = abOld.getReadPointer (c);
            for (int i = 0; i < m; ++i)
            {
                const double x = ((double) (abFadePos + i) + 0.5) * step;
                o[i] = old[i] * (float) std::cos (x) + o[i] * (float) std::sin (x);
            }
        }
        abFadePos += m; made = m; counted = gotNew;
        position.fetch_add (gotNew);
        if (abFadePos >= abFadeLen)
        {
            // the lane crossed to is the heard one from here; the timeline runs straight on from where it has got to
            linearTimeline.store (nl.start.load (std::memory_order_relaxed) + nl.read, std::memory_order_relaxed);
            linearFrom.store (position.load(), std::memory_order_release);
            heardLane = 1 - heardLane; st = 0;
            abWord.store (0 | (heardLane << 2), std::memory_order_release);
        }
    }
    if (made < n)
    {
        auto& l = abLane[heardLane];                                        // (st is 0, 1 or 2 here: a crossing that has not ended fills the block)
        const int want = n - made;
        const int got = abRead (l, out, made, want);
        position.fetch_add (got); counted += got;
        const bool drained = l.done.load (std::memory_order_acquire) && l.fifo.getNumReady() == 0;
        if (got < want && l.live && ! drained) underruns.fetch_add (1);
        if (drained && l.live && abWord.load (std::memory_order_acquire) == (0 | (heardLane << 2))) finished = true;       // (not while a jump is on its way)
    }
    {
        const auto& hl = abLane[st == 3 ? 1 - heardLane : heardLane];
        plan.nowAt.store (hl.live ? hl.start.load (std::memory_order_relaxed) + hl.read : startPos, std::memory_order_relaxed);
    }
    const auto now = position.load();
    clockSeq.fetch_add (1, std::memory_order_acq_rel);
    clockPos.store (now, std::memory_order_relaxed);
    clockMs.store (juce::Time::getMillisecondCounterHiRes(), std::memory_order_relaxed);
    clockBlock.store (counted, std::memory_order_relaxed);
    clockSeq.fetch_add (1, std::memory_order_release);
}

void PlaybackSession::start (bool waitForPreload)
{
    if (ab != nullptr)                                   // 4.8.0: silent until its first lane is ready (pullAb), then a 20 ms fade-in
    {
        startedMs = juce::Time::getMillisecondCounterHiRes();
        primed.store (true, std::memory_order_release);
        startThread (juce::Thread::Priority::high);
        if (waitForPreload)                              // (the tests)
        {
            const auto deadline = juce::Time::getMillisecondCounter() + 3000;
            while ((abWord.load() & 3) == 1 && juce::Time::getMillisecondCounter() < deadline) juce::Thread::sleep (2);
        }
        return;
    }
    if (shuttle != nullptr)                              // 4.2.24: nothing to wait for - it stands still and silent until the dial gives it a speed
    {
        startedMs = juce::Time::getMillisecondCounterHiRes();
        primed.store (true, std::memory_order_release);
        firstSoundMs.store (0.001);
        startThread (juce::Thread::Priority::high);
        return;
    }
    // a loop keeps less in hand (see run()), so it needs less to start; otherwise about a third of a second (the reader carries on filling the
    // ring - several seconds - while it plays)
    primeTarget = looping.load() ? 16384 : (int) juce::jlimit ((juce::int64) 16384, (juce::int64) (kRing / 2), (juce::int64) std::llround (0.35 * sampleRate));
    startedMs = juce::Time::getMillisecondCounterHiRes();
    primed.store (waitForPreload, std::memory_order_release);
    startThread (juce::Thread::Priority::high);          // (on the ordinary cores, like the disk writer: it reads seconds ahead, so the reserved cores are left to the callback and the mixer helpers)
    if (! waitForPreload) return;
    const auto deadline = juce::Time::getMillisecondCounter() + 3000;
    const int preload = looping.load() ? 16384 : kRing / 2;
    while (! renderDone.load() && fifo.getNumReady() < preload && juce::Time::getMillisecondCounter() < deadline)
        juce::Thread::sleep (5);
    firstSoundMs.store (juce::jmax (0.001, juce::Time::getMillisecondCounterHiRes() - startedMs));
}

void PlaybackSession::run()
{
    td::crashreport::nameThisThread (getThreadName());                // (3.17.0: named for the log)
    if (shuttle != nullptr) { runShuttle(); return; }                 // (4.2.24)
    if (ab != nullptr) { runAb(); return; }                           // (4.8.0)
    // The last moment (1 ms) before the loop's end is faded out here, so going round to the start never clicks (the start has its fade-in in the
    // segments). That faded moment is rendered as a piece of its own and its place in the ring is remembered (tails), so a loop let go of
    // after it was read can have it skipped and read again unfaded.
    const juce::int64 tailLen = juce::jlimit ((juce::int64) 1, juce::jmax ((juce::int64) 1, loopLen / 2), (juce::int64) std::llround (0.001 * sampleRate));
    while (! threadShouldExit())
    {
        if (releaseRequest.exchange (false) && looping.load() && endPos == loopEnd)
        {
            looping = false;
            const auto played = position.load();
            juce::int64 firstTail = -1;                                                       // the end of the pass being heard, if it has been read
            for (auto t : tails) if (t + tailLen > played) { firstTail = t; break; }
            if (firstTail >= 0 && firstTail - played > (juce::int64) maxBlock)
            {
                // the end of this pass has been read already (faded, perhaps followed by more passes): skip it and read on unfaded from there
                dropLen.store (written - firstTail); dropTimeline.store (loopEnd - tailLen);
                dropAt.store (firstTail, std::memory_order_release);
                renderPos = loopEnd - tailLen;
            }
            else if (firstTail >= 0)
            {
                // its faded end is being heard already (or is about to be, within a block): let that finish and go on from mark 2 itself - a 1 ms dip
                // rather than a moment heard twice
                dropLen.store (written - (firstTail + tailLen)); dropTimeline.store (loopEnd);
                dropAt.store (firstTail + tailLen, std::memory_order_release);
                renderPos = loopEnd;
            }
            else
            {
                // the reader is still before the end of the pass the audio is in: it simply reads on past the end
                linearTimeline.store (startPos); linearFrom.store (wrapStream, std::memory_order_release);
            }
            endPos = continueTo;
            tails.clear();
        }
        if (renderPos >= endPos)
        {
            if (looping.load() && endPos > startPos) { renderPos = startPos; wrapStream = written; }      // loop: carry on from the start, without a gap
            else { renderDone = true; return; }
        }
        const int space = fifo.getFreeSpace();
        if (space < 4096) { wait (5); continue; }
        if (looping.load() && fifo.getNumReady() >= 32768) { wait (5); continue; }      // a loop is only read ~0.7 s ahead, so switching it off takes effect quickly
        int n = (int) juce::jmin ((juce::int64) juce::jmin (8192, space), endPos - renderPos);
        const bool loopsHere = endPos == loopEnd && loopLen > 2 * tailLen;            // (the loop's own end: faded; once let go of, endPos is further on)
        if (loopsHere && renderPos < loopEnd - tailLen) n = (int) juce::jmin ((juce::int64) n, loopEnd - tailLen - renderPos);
        const bool tail = loopsHere && renderPos >= loopEnd - tailLen;

        renderSegments (readers, segments, renderPos, n, chunk, scratch, &opener);
        if (tail)
        {
            for (auto& tb : chunk)
                for (int i = 0; i < n; ++i)
                {
                    const float g = 1.0f - (float) (renderPos + i - (loopEnd - tailLen) + 1) / (float) tailLen;
                    for (int ch = 0; ch < tb.getNumChannels(); ++ch) tb.getWritePointer (ch)[i] *= juce::jmax (0.0f, g);
                }
            if (renderPos == loopEnd - tailLen)
            {
                const auto played = position.load();                                         // (forget the ends that have been heard)
                tails.erase (std::remove_if (tails.begin(), tails.end(), [&] (juce::int64 t) { return t + tailLen <= played; }), tails.end());
                tails.push_back (written);
            }
        }
        if (! looping.load()) releaseReadersBefore (readers, segments, renderPos + n);     // (a loop comes round again: its files stay open)

        int s1, z1, s2, z2;
        fifo.prepareToWrite (n, s1, z1, s2, z2);
        for (size_t t = 0; t < ring.size(); ++t)
            for (size_t c = 0; c < ring[t].size(); ++c)
            {
                if (z1 > 0) juce::FloatVectorOperations::copy (ring[t][c].get() + s1, chunk[t].getReadPointer ((int) c), z1);
                if (z2 > 0) juce::FloatVectorOperations::copy (ring[t][c].get() + s2, chunk[t].getReadPointer ((int) c) + z1, z2);
            }
        fifo.finishedWrite (z1 + z2);
        renderPos += z1 + z2;
        written += z1 + z2;
    }
}

int PlaybackSession::readRing (int offset, int n) noexcept
{
    int s1, z1, s2, z2;
    fifo.prepareToRead (n, s1, z1, s2, z2);
    const int got = z1 + z2;
    for (size_t t = 0; t < ring.size(); ++t)
    {
        auto& dst = trackBuf[t];
        for (int c = 0; c < dst.getNumChannels(); ++c)
        {
            const float* src = ring[t][(size_t) c].get();
            if (z1 > 0) dst.copyFrom (c, offset, src + s1, z1);
            if (z2 > 0) dst.copyFrom (c, offset + z1, src + s2, z2);
        }
    }
    fifo.finishedRead (got);
    position.fetch_add (got);
    return got;
}

void PlaybackSession::pull (int n) noexcept
{
    n = juce::jmin (n, maxBlock);
    if (shuttle != nullptr) { pullShuttle (n); return; }              // (4.2.24)
    if (ab != nullptr) { pullAb (n); return; }                        // (4.8.0)
    if (! primed.load (std::memory_order_acquire))
    {
        // a start that did not wait: silence, at the start, until the reader has the first moments ready (or it gives up waiting after 3 s and
        // plays what there is)
        if (renderDone.load() || fifo.getNumReady() >= primeTarget || primingWaited >= (juce::int64) (3.0 * sampleRate))
        {
            firstSoundMs.store (juce::jmax (0.001, juce::Time::getMillisecondCounterHiRes() - startedMs));
            primed.store (true, std::memory_order_release);
        }
        else
        {
            primingWaited += n;
            for (auto& dst : trackBuf) dst.clear (0, n);
            clockSeq.fetch_add (1, std::memory_order_acq_rel);
            clockPos.store (position.load(), std::memory_order_relaxed);
            clockMs.store (juce::Time::getMillisecondCounterHiRes(), std::memory_order_relaxed);
            clockBlock.store (0, std::memory_order_relaxed);                   // (the playhead does not glide on meanwhile)
            clockSeq.fetch_add (1, std::memory_order_release);
            return;
        }
    }
    const juce::int64 played0 = position.load();                          // (4.2.29: where this block's sound is, for applyAreaFix)
    int got = 0;
    while (got < n)
    {
        int want = n - got;
        if (const auto da = dropAt.load (std::memory_order_acquire); da >= 0)       // the loop was let go of after its end had been read: skip that audio
        {
            const auto pos = position.load();
            if (pos >= da)
            {
                const auto len = dropLen.load();
                auto skip = len - (pos - da);                                         // (normally all of it; less if this block had already begun on it)
                const auto over = juce::jmax ((juce::int64) 0, -skip);                // (it even went on into what was read after: the timeline counts that in)
                while (skip > 0)
                {
                    int s1, z1, s2, z2;
                    fifo.prepareToRead ((int) juce::jmin ((juce::int64) (1 << 30), skip), s1, z1, s2, z2);
                    if (z1 + z2 <= 0) break;
                    fifo.finishedRead (z1 + z2); skip -= z1 + z2;
                }
                linearTimeline.store (dropTimeline.load() + over); linearFrom.store (pos, std::memory_order_release);
                dropAt.store (-1);
                continue;
            }
            want = (int) juce::jmin ((juce::int64) want, da - pos);
        }
        const int k = readRing (got, want);
        got += k;
        if (k < want) break;
    }
    if (got < n) for (auto& dst : trackBuf) for (int c = 0; c < dst.getNumChannels(); ++c) dst.clear (c, got, n - got);
    applyAreaFix (played0, got);
    const auto now = position.load();
    clockSeq.fetch_add (1, std::memory_order_acq_rel);                    // (odd: being written)
    clockPos.store (now, std::memory_order_relaxed);
    clockMs.store (juce::Time::getMillisecondCounterHiRes(), std::memory_order_relaxed);
    clockBlock.store (got, std::memory_order_relaxed);
    clockSeq.fetch_add (1, std::memory_order_release);
    if (got < n)
    {
        if (renderDone.load()) { if (fifo.getNumReady() == 0) finished = true; }
        else underruns.fetch_add (1);
    }
    else if (renderDone.load() && fifo.getNumReady() == 0)
        finished = true;
}

void PlaybackSession::applyAreaFix (juce::int64 played0, int n) noexcept
{
    if (n <= 0) return;
    if (const AreaFix* fix = fixNow.load (std::memory_order_acquire); fix != fixHeard)      // a new one: glide to it from the last (15 ms, over blocks)
    {
        fixFrom = fixHeard; fixHeard = fix;
        glideLen = juce::jmax (1, (int) std::lround (0.015 * sampleRate)); glideLeft = glideLen;
    }
    const AreaFix* from = glideLeft > 0 ? fixFrom : nullptr;
    if (fixHeard != nullptr || from != nullptr)
    {
        const juce::int64 t0 = timelineAt (played0);
        const bool straight = timelineAt (played0 + n - 1) == t0 + n - 1;      // (the block runs straight on: no loop going round in it)
        for (size_t t = 0; t < trackBuf.size(); ++t)
        {
            const int ti = (int) t;
            const bool a = from != nullptr && from->touches (ti), b = fixHeard != nullptr && fixHeard->touches (ti);
            if (! a && ! b) continue;
            auto& buf = trackBuf[t];
            for (int k = 0; k < n; ++k)
            {
                const juce::int64 tl = straight ? t0 + k : timelineAt (played0 + k);
                float g = b ? fixHeard->factor (ti, tl) : 1.0f;
                if (const int done = glideLen - glideLeft + k + 1; glideLeft > 0 && done < glideLen)
                {
                    const float g0 = a ? from->factor (ti, tl) : 1.0f;
                    g = g0 + (g - g0) * (float) done / (float) glideLen;
                }
                if (g == 1.0f) continue;
                for (int c = 0; c < buf.getNumChannels(); ++c) buf.getWritePointer (c)[k] *= g;
            }
        }
    }
    glideLeft = juce::jmax (0, glideLeft - n);
    // the oldest one still in use (the one it glides from, then the one it is on): the message thread may let go of anything before it
    const AreaFix* oldest = glideLeft > 0 && fixFrom != nullptr ? fixFrom : fixHeard;
    fixHeardGen.store (oldest != nullptr ? oldest->gen : 0, std::memory_order_release);
}

void PlaybackSession::setAreaFix (std::shared_ptr<AreaFix> fix)
{
    if (fix == nullptr) fix = std::make_shared<AreaFix>();                // (none: an empty one, so the step back to the sound as read glides too)
    fix->gen = ++fixGen;
    // the audio thread may still glide from the one it finished its last block with, and may have taken the newest: everything older has gone
    const auto heard = fixHeardGen.load (std::memory_order_acquire);
    fixKeep.erase (std::remove_if (fixKeep.begin(), fixKeep.end(), [heard] (const std::shared_ptr<const AreaFix>& f) { return f->gen < heard; }), fixKeep.end());
    fixKeep.push_back (fix);
    fixNow.store (fix.get(), std::memory_order_release);
}

std::shared_ptr<AreaFix> areaFixFor (const Project& p, const VolumeArea* was, const VolumeArea* now, double rate, bool& playAgain)
{
    playAgain = false;
    auto same = [] (const AreaGain& x, const AreaGain& y)
    {
        return x.from == y.from && x.to == y.to && x.in == y.in && x.out == y.out && x.gain == y.gain && x.fade == y.fade && x.pts == y.pts;
    };
    auto silences = [] (const AreaGain& g)
    {
        if (! g.pts.empty()) { for (auto& q : g.pts) if (q.second <= 1.0e-9f) return true; return false; }
        return g.gain <= 1.0e-9f;
    };
    auto fix = std::make_shared<AreaFix>();
    fix->slot.assign (p.tracks.size(), -1);
    for (size_t i = 0; i < p.tracks.size(); ++i)
    {
        if (p.tracks[i].isLtc) continue;                                  // (the change is never on the LTC: segmentsForEdit)
        AreaFix::Track k;
        k.hadWas = was != nullptr && was->gainFor (p.tracks[i].id, rate, k.was);
        k.hasNow = now != nullptr && now->gainFor (p.tracks[i].id, rate, k.now);
        if (! k.hadWas && ! k.hasNow) continue;
        if (k.hadWas && k.hasNow && same (k.was, k.now)) continue;
        if (k.hadWas && silences (k.was)) playAgain = true;
        fix->slot[i] = (int) fix->tracks.size();
        fix->tracks.push_back (std::move (k));
    }
    if (fix->tracks.empty()) return nullptr;
    return fix;
}

double PlaybackSession::getSmoothPositionSeconds() const noexcept
{
    if (sampleRate <= 0.0) return 0.0;
    for (int tries = 0; tries < 16; ++tries)
    {
        const auto s0 = clockSeq.load (std::memory_order_acquire);
        if ((s0 & 1u) != 0) continue;
        const auto pos = clockPos.load (std::memory_order_relaxed);
        const double ms = clockMs.load (std::memory_order_relaxed);
        const int block = clockBlock.load (std::memory_order_relaxed);
        std::atomic_thread_fence (std::memory_order_acquire);
        if (clockSeq.load (std::memory_order_relaxed) != s0) continue;
        if (ms <= 0.0 || finished.load()) return (double) pos / sampleRate;
        const double ahead = juce::jlimit (0.0, (double) block, (juce::Time::getMillisecondCounterHiRes() - ms) * 0.001 * sampleRate);
        return ((double) pos + ahead) / sampleRate;
    }
    return getPositionSeconds();
}

void PlaybackSession::releaseReadersBefore (std::vector<std::unique_ptr<juce::AudioFormatReader>>& readers, const std::vector<PlaySegment>& segs, juce::int64 pos)
{
    for (size_t i = 0; i < segs.size() && i < readers.size(); ++i)
        if (readers[i] != nullptr && segs[i].end <= pos) readers[i].reset();
}

void PlaybackSession::renderSegments (std::vector<std::unique_ptr<juce::AudioFormatReader>>& readers, const std::vector<PlaySegment>& segs,
                                      juce::int64 from, int n, std::vector<juce::AudioBuffer<float>>& out, juce::AudioBuffer<float>& scratch, const Opener* opener)
{
    for (auto& b : out) { if (n > b.getNumSamples()) return; b.clear (0, n); }
    const juce::int64 to = from + n;
    for (size_t i = 0; i < segs.size(); ++i)
    {
        const auto& s = segs[i];
        if (s.trackIndex < 0 || s.trackIndex >= (int) out.size() || i >= readers.size()) continue;
        const juce::int64 a = juce::jmax (from, s.begin), b = juce::jmin (to, s.end);
        if (b <= a) continue;
        if (readers[i] == nullptr && opener != nullptr && *opener) readers[i] = (*opener) (s);
        auto* reader = readers[i].get();
        if (reader == nullptr) continue;                                                   // (missing, unreadable, or the wrong rate: silence)
        auto& dst = out[(size_t) s.trackIndex];
        const int m = (int) (b - a);
        const int ch = juce::jmin ((int) reader->numChannels, dst.getNumChannels(), scratch.getNumChannels());
        if (ch <= 0 || m > scratch.getNumSamples()) continue;

        // read the file region, zero-filling anything outside the file
        const juce::int64 srcStart = a + s.srcOffset;
        scratch.clear (0, m);
        const juce::int64 fileLen = reader->lengthInSamples;
        const juce::int64 rs = juce::jmax ((juce::int64) 0, srcStart), re = juce::jmin (fileLen, srcStart + m);
        if (re > rs)
        {
            const int dstOff = (int) (rs - srcStart), cnt = (int) (re - rs);
            float* ptrs[kMaxTrackChannels];
            for (int c = 0; c < ch; ++c) ptrs[c] = scratch.getWritePointer (c) + dstOff;
            reader->read (ptrs, ch, rs, cnt);
        }

        // fades and volume changes
        const bool hasIn = s.fadeInLen > 0, hasOut = s.fadeOutLen > 0, hasSteps = s.hasGain();
        if (hasIn || hasOut || hasSteps)
            for (int k = 0; k < m; ++k)
            {
                const juce::int64 t = a + k;
                float g = 1.0f;
                if (hasIn)  g *= t < s.fadeInStart ? 0.0f : t >= s.fadeInStart + s.fadeInLen ? 1.0f
                                 : fadeGain (s.inCurve, (float) (t - s.fadeInStart) / (float) s.fadeInLen, true);
                if (hasOut) g *= t < s.fadeOutStart ? 1.0f : t >= s.fadeOutStart + s.fadeOutLen ? 0.0f
                                 : fadeGain (s.outCurve, (float) (t - s.fadeOutStart) / (float) s.fadeOutLen, false);
                if (hasSteps) g *= s.gainAt (t);
                for (int c = 0; c < ch; ++c) scratch.getWritePointer (c)[k] *= g;
            }

        for (int c = 0; c < ch; ++c)
            juce::FloatVectorOperations::add (dst.getWritePointer (c) + (a - from), scratch.getReadPointer (c), m);
    }
}

// ----------------------------------------------------------------------------- builders
static int trackIndexOf (const Project& p, const juce::Uuid& id)
{
    for (size_t i = 0; i < p.tracks.size(); ++i) if (p.tracks[i].id == id) return (int) i;
    return -1;
}

std::vector<PlaySegment> segmentsForTake (const Project& p, const TakeGroup& g, juce::int64 shift)
{
    std::vector<PlaySegment> v;
    for (auto& f : g.files)
    {
        const int ti = trackIndexOf (p, f.trackId);
        if (ti < 0) continue;
        PlaySegment s;
        s.trackIndex = ti; s.file = f.file; s.srcOffset = -shift; s.rate = g.sampleRate;
        s.begin = shift; s.end = shift + g.lengthSamples;
        const auto inLen  = (juce::int64) std::llround (g.fadeInSeconds * g.sampleRate);
        const auto outLen = (juce::int64) std::llround (g.fadeOutSeconds * g.sampleRate);
        if (inLen > 0)  { s.fadeInStart = s.begin; s.fadeInLen = juce::jmin (inLen, g.lengthSamples / 2); }
        if (outLen > 0) { s.fadeOutLen = juce::jmin (outLen, g.lengthSamples / 2); s.fadeOutStart = s.end - s.fadeOutLen; }
        v.push_back (s);
    }
    return v;
}

int guideTrackIndex (const Project& p, const EditGuide& gd)
{
    if (const int ti = trackIndexOf (p, gd.trackId); ti >= 0 && p.tracks[(size_t) ti].channelCount() == gd.numChannels) return ti;
    for (size_t i = 0; i < p.tracks.size(); ++i)                        // its own track has gone: one of the same name, then any with as many channels
        if (p.tracks[i].name.equalsIgnoreCase (gd.trackName) && p.tracks[i].channelCount() == gd.numChannels) return (int) i;
    for (size_t i = 0; i < p.tracks.size(); ++i)
        if (p.tracks[i].channelCount() == gd.numChannels && ! p.tracks[i].isLtc) return (int) i;
    return -1;
}

std::vector<PlaySegment> segmentsForGuide (const Project& p, const EditDef& e)
{
    std::vector<PlaySegment> v;
    const auto& gd = e.guide;
    if (! gd.active()) return v;
    const int ti = guideTrackIndex (p, gd);
    if (ti < 0) return v;
    PlaySegment s;
    s.trackIndex = ti; s.file = gd.file; s.rate = gd.sampleRate;
    s.srcOffset = gd.srcIn - gd.start;                                  // file sample = timeline sample + srcOffset
    s.begin = juce::jmax ((juce::int64) 0, gd.start); s.end = gd.end();
    if (s.end <= s.begin) return v;
    const auto fade = juce::jmin ((s.end - s.begin) / 2, (juce::int64) std::llround (0.005 * gd.sampleRate));     // (5 ms in and out: the guide's ends never click)
    if (fade > 0) { s.fadeInStart = s.begin; s.fadeInLen = fade; s.fadeOutStart = s.end - fade; s.fadeOutLen = fade; }
    v.push_back (s);
    return v;
}

std::vector<PlaySegment> cameraSoundSegments (const EditDef& e, double rate, int trackIndex, juce::int64 late)
{
    std::vector<PlaySegment> v;
    if (! (rate > 0.0) || trackIndex < 0) return v;
    // the moments where the picture changes from one clip to another (or to none): every clip's start and end
    std::vector<double> cuts;
    bool anySound = false;
    for (auto& c : e.videos) if (c.active()) { cuts.push_back (c.start); cuts.push_back (c.end()); anySound = anySound || c.hasSound(); }
    if (! anySound) return v;
    std::sort (cuts.begin(), cuts.end());
    cuts.erase (std::unique (cuts.begin(), cuts.end()), cuts.end());
    const EditVideo* cur = nullptr; double from = 0.0;
    auto close = [&] (double to)
    {
        if (cur == nullptr || ! cur->hasSound() || to <= 0.0) return;
        PlaySegment s;
        s.trackIndex = trackIndex; s.file = cur->sound; s.cameraRate = cur->soundRate; s.cameraSkip = cur->soundLtc;
        s.begin = late + juce::jmax ((juce::int64) 0, (juce::int64) std::llround (from * rate));
        s.end   = late + (juce::int64) std::llround (to * rate);
        s.srcOffset = -late - (juce::int64) std::llround (cur->start * rate);      // (the sound's sample 0 is the clip's first frame)
        if (s.end <= s.begin) return;
        const auto fade = juce::jmin ((s.end - s.begin) / 2, (juce::int64) std::llround (0.005 * rate));
        if (fade > 0) { s.fadeInStart = s.begin; s.fadeInLen = fade; s.fadeOutStart = s.end - fade; s.fadeOutLen = fade; }
        const float g = juce::Decibels::decibelsToGain (juce::jlimit (-60.0f, 12.0f, cur->soundDb));
        if (std::abs (g - 1.0f) > 1.0e-4f) s.gainSteps.push_back ({ s.begin, 0, g, g });
        v.push_back (std::move (s));
    };
    for (size_t i = 0; i + 1 < cuts.size(); ++i)
    {
        const auto* at = e.videoAt (0.5 * (cuts[i] + cuts[i + 1]));
        if (at == cur) continue;
        close (cuts[i]);
        cur = at; from = cuts[i];
    }
    if (! cuts.empty()) close (cuts.back());
    return v;
}

/** LTC (timecode) is never faded or crossfaded: a piece's LTC starts hard at the first sample of the piece's fade-in and stops hard at the end of its fade-out - or, when the next
    piece begins first (a crossfade), one sample before that piece's fade-in begins, so the pieces of LTC never overlap and the next one starts the moment its piece appears. */
juce::int64 ltcEndOf (const EditRegion& r, const EditRegion* next) noexcept
{
    juce::int64 e = r.fadeOutFinish();
    if (next != nullptr && next->fadeInBegin() > r.fadeInBegin()) e = juce::jmin (e, next->fadeInBegin());
    return e;                                                         // (exclusive: the last LTC sample is e - 1)
}

static void addRegionSegments (const Project& p, const EditRegion& r, std::vector<PlaySegment>& v, const EditRegion* next = nullptr, bool overdub = false)
{
    for (size_t fi = 0; fi < r.files.size(); ++fi)
    {
        auto& f = r.files[fi];
        const int ti = trackIndexOf (p, f.trackId);
        if (ti < 0) continue;
        if (p.tracks[(size_t) ti].isLtc)
        {
            if (overdub) continue;                                    // overdubs carry no timecode
            PlaySegment l;
            l.trackIndex = ti; l.file = f.file; l.rate = r.sampleRate;
            l.srcOffset = r.srcIn - r.startSample - f.fileStart;
            l.begin = r.fadeInBegin(); l.end = ltcEndOf (r, next);
            if (l.end > l.begin) v.push_back (l);
            continue;
        }
        PlaySegment s;
        s.trackIndex = ti; s.file = f.file; s.rate = r.sampleRate;
        s.srcOffset = r.srcIn - r.startSample - f.fileStart;
        s.begin = r.fadeInBegin();
        s.end   = r.fadeOutFinish();
        if (r.fadeInFinish() > r.fadeInBegin())
            { s.fadeInStart = r.fadeInBegin(); s.fadeInLen = r.fadeInFinish() - r.fadeInBegin(); s.inCurve = r.curve; }
        if (r.fadeOutFinish() > r.fadeOutBegin())
            { s.fadeOutStart = r.fadeOutBegin(); s.fadeOutLen = r.fadeOutFinish() - r.fadeOutBegin(); s.outCurve = r.outCurveValue(); }
        for (size_t k = 0; k < r.gains.size(); ++k)                                  // this file's volume changes, with the level each one starts from
        {
            const auto& g = r.gains[k];
            GainStep st;
            st.at = r.startSample + g.at;
            st.ramp = (juce::int64) std::llround (g.ramp * r.sampleRate);
            st.from = r.levelAfter (fi, k, g.at);
            st.to = fi < g.db.size() ? dbToLinear (g.db[fi]) : 1.0f;
            if (k == 0 && ! g.autoNorm && g.at <= (juce::int64) (0.001 * r.sampleRate))
            {
                // the level given to the piece as a whole (the trim window's Level faders): it holds from the very first sound of the piece, the fade-in included,
                // so the fade only reaches that level, instead of rising to 0 dB and then dropping to it
                st.at = juce::jmin (st.at, s.begin); st.ramp = 0; st.from = st.to;
            }
            s.gainSteps.push_back (st);
        }
        if (s.end > s.begin) v.push_back (s);
    }
}

void AutomationPlan::apply (juce::int64 t, const PlaybackSession* ps) const noexcept
{
    for (auto& it : items)
    {
        if (it.lane.pts.empty()) continue;
        const juce::int64 d = it.lat != nullptr ? (juce::int64) juce::jmax (0, it.lat->load (std::memory_order_relaxed)) : 0;
        const juce::int64 at = d == 0 ? t : ps != nullptr ? ps->getTimelinePositionAgo (d) : t - d;
        if (it.vcaBit != 0)
            for (auto& mb : it.members)                                         // each channel under the VCA: its own lateness
            {
                const juce::int64 dm = mb.lat != nullptr ? (juce::int64) juce::jmax (0, mb.lat->load (std::memory_order_relaxed)) : 0;
                mb.db->set (it.lane.valueAt (dm == 0 ? t : ps != nullptr ? ps->getTimelinePositionAgo (dm) : t - dm, 0.0f));
                mb.mask->fetch_or (it.vcaBit, std::memory_order_relaxed);
            }
        if (it.target != nullptr) it.target->set (it.lane.valueAt (at, it.target->get()));
        else if (it.slot != nullptr)
        {
            const float v = it.lane.valueAt (at, 0.5f, it.steps);                  // (a switch such as a bypass: only its own positions, never the ones between)
            const bool changed = std::abs (v - it.lastSent) > 1.0e-5f;
            if ((changed || it.refresh > 0) && it.slot->setParamNorm (it.paramIndex, v))        // (counted as sent only once the plug-in really got it: a busy slot is tried again)
            {
                it.lastSent = v;
                if (! changed) --it.refresh;
            }
        }
    }
}

bool AutomationPlan::begin() const noexcept
{
    bool any = false;
    for (auto& it : items) if (it.send != nullptr && it.lane.pts.size() > 0) { it.send->autoHeld.store (true); any = true; }
    return any;
}

bool AutomationPlan::end() const noexcept
{
    bool any = false;
    for (auto& it : items)
    {
        for (auto& mb : it.members) mb.mask->fetch_and (~it.vcaBit, std::memory_order_relaxed);
        if (it.send != nullptr && it.send->autoHeld.exchange (false)) any = true;
    }
    return any;
}

std::shared_ptr<AutomationPlan> automationPlanFor (Project& p, const EditDef& e, bool onProcessingMixer, const juce::Uuid& unassignedMixer)
{
    if (! e.hasAutomation()) return nullptr;                   // (the lane view being shown or not does not matter: what is written plays)
    auto plan = std::make_shared<AutomationPlan>();
    // 4.2.28: the send a lane with points drives - made, at Off, if it is not there yet (a bus never sent to, or one that was at Off when a project
    // of an older fermata was saved): automation drawn on a send that sits at Off plays. Only to a bus or track that exists, never to itself; while
    // it plays the engine holds it open only where that closes no loop (SendState::autoHeld). (Message thread, or a render's own copy.)
    // 4.3.0: a position lane drives the 3D panner of the channel's output. One that moves it left and right takes that over from the channel's
    // own pan (SendState::panFollow), which would otherwise decide it.
    auto positionParam = [] (SendState& out, const juce::String& param) -> Param*
    {
        if (param == autoparam::posX) { out.panFollow.set (false); return &out.panX; }
        return param == autoparam::posY ? &out.panY : param == autoparam::posZ ? &out.panZ : &out.panSpread;
    };
    auto sendFor = [&p] (SendList& l, const juce::Uuid& owner, const juce::Uuid& dest) -> SendState*
    {
        if (auto* sd = l.find (dest)) return sd;
        if (dest == owner || dest.isNull() || p.kindOf (dest) == NodeKind::None) return nullptr;
        return l.get (dest);
    };
    for (auto& lane : e.lanes)
    {
        if (lane.pts.empty()) continue;
        MixerState* m = nullptr;
        if (lane.mixerId.isNull())                      // the default is the Edit's own mixer (or, in a render, the mixer that is being rendered)
        {
            if (! unassignedMixer.isNull()) for (auto& mm : p.mixers) if (mm->id == unassignedMixer) m = mm.get();
            if (m == nullptr) m = onProcessingMixer ? nullptr : p.mixerOfEdit (e.id);
            if (m == nullptr && ! p.mixers.empty()) m = p.mixers.front().get();
        }
        else for (auto& mm : p.mixers) if (mm->id == lane.mixerId) m = mm.get();
        if (const auto* vd = p.findVca (lane.trackId); vd != nullptr && m != nullptr)      // a VCA's fader lane (the only automatable thing of a VCA): trackId holds the VCA's id
        {
            if (lane.param != autoparam::fader) continue;
            const int vn = juce::jlimit (0, kMaxVcas - 1, vd->number - 1);
            auto& vs = m->vcas[vn];
            AutomationPlan::Item vi; vi.lane = lane; vi.target = &vs.gainDb; vi.lat = &vs.autoLat;      // (its own fader shows the value for the latest channel)
            vi.vcaBit = 1u << vn;
            for (auto& st : m->stripPool) if (st->vcaMask.load() & vi.vcaBit) vi.members.push_back ({ &st->vcaAutoDb[vn], &st->vcaAutoMask, &st->autoLatOut });
            for (auto& b : m->busPool)    if (b->vcaMask.load() & vi.vcaBit)  vi.members.push_back ({ &b->vcaAutoDb[vn], &b->vcaAutoMask, &b->autoLatOut });
            plan->items.push_back (std::move (vi));
            continue;
        }
        if (const auto* bd = p.findBus (lane.trackId); bd != nullptr && m != nullptr)        // a bus: an Int Bus has the same lanes as a track (gain, fader, pan, sends, plug-ins); an Ext Bus has its fader and its plug-ins
        {
            auto* bs = m->busFor (lane.trackId);
            if (bs == nullptr) continue;
            AutomationPlan::Item bi; bi.lane = lane;
            if (lane.param == autoparam::fader) { bi.target = &bs->gainDb; bi.lat = &bs->autoLatOut; }
            else if (! bd->external && lane.param == autoparam::gain) { bi.target = &bs->inGainDb; bi.lat = &bs->autoLatIn; }       // (an Ext Bus has no gain, pan or sends: its fader and its plug-ins only)
            else if (! bd->external && lane.param == autoparam::pan) { bi.target = &bs->pan; bi.lat = &bs->autoLatOut; }
            else if (! bd->external && lane.isPosition()) { bi.target = positionParam (bs->outSend, lane.param); bi.lat = &bs->autoLatOut; }      // 4.3.0: its output's 3D panner
            else if (! bd->external && autoparam::isSend (lane.param)) { if (auto* sd = sendFor (bs->sends, lane.trackId, autoparam::sendDest (lane.param))) { bi.target = &sd->gainDb; bi.lat = &sd->autoLat; bi.send = sd; } }
            else if (int slot = 0, idx = 0; autoparam::parsePlugin (lane.param, slot, idx) && slot >= 0 && slot < kChanSlots)
            {
                auto& sl = bs->slots[slot];
                if (auto* proc = sl.getProcessorUnsafe(); proc != nullptr && idx < proc->numParams() && proc->paramAutomatable (idx)) { bi.slot = &sl; bi.paramIndex = idx; bi.steps = proc->paramSteps (idx); bi.lat = &sl.autoLat; }
            }
            if (bi.target != nullptr || bi.slot != nullptr) plan->items.push_back (std::move (bi));
            continue;
        }
        const auto* t = p.findTrack (lane.trackId);
        if (m == nullptr || t == nullptr) continue;
        auto* strip = m->stripFor (lane.trackId);
        AutomationPlan::Item it; it.lane = lane;
        if (lane.param == autoparam::fader) { it.target = &strip->gainDb; it.lat = &strip->autoLatOut; }
        else if (lane.param == autoparam::gain) { it.target = &strip->inGainDb; it.lat = &strip->autoLatIn; }
        else if (lane.param == autoparam::pan && t->channelCount() == 1) { it.target = &strip->pan; it.lat = &strip->autoLatOut; }
        else if (lane.isPosition()) { it.target = positionParam (strip->outSend, lane.param); it.lat = &strip->autoLatOut; }                       // 4.3.0: its output's 3D panner
        else if (autoparam::isSend (lane.param))
        {
            if (auto* sd = sendFor (strip->sends, lane.trackId, autoparam::sendDest (lane.param))) { it.target = &sd->gainDb; it.lat = &sd->autoLat; it.send = sd; }    // (4.2.28: made at Off if need be)
        }
        else if (int slot = 0, idx = 0; autoparam::parsePlugin (lane.param, slot, idx) && slot >= 0 && slot < kChanSlots)
        {
            auto& sl = strip->slots[slot];
            if (auto* proc = sl.getProcessorUnsafe(); proc != nullptr && idx < proc->numParams() && proc->paramAutomatable (idx))
            { it.slot = &sl; it.paramIndex = idx; it.steps = proc->paramSteps (idx); it.lat = &sl.autoLat; }
        }
        if (it.target != nullptr || it.slot != nullptr) plan->items.push_back (std::move (it));
    }
    return plan->items.empty() ? nullptr : plan;
}

namespace
{
/** The control lane 'l' of edit 'e' drives, found as automationPlanFor finds it (the same mixer, track, bus, VCA or plug-in): a plan of one item, or null. */
std::shared_ptr<AutomationPlan> planForOneLane (Project& p, const EditDef& e, const AutoLane& l)
{
    EditDef one; one.id = e.id;                                          // (the same id: a lane that names no mixer drives this edit's own mixer)
    AutoLane copy = l; copy.pts.assign (1, AutoPoint());
    one.lanes.push_back (std::move (copy));
    return automationPlanFor (p, one);
}
bool readControl (const AutomationPlan::Item& it, float& v)
{
    if (it.target != nullptr) { v = it.target->get(); return true; }
    if (it.slot != nullptr)
        if (auto* pr = it.slot->getProcessorUnsafe(); pr != nullptr && it.paramIndex < pr->numParams()) { v = pr->getParamNorm (it.paramIndex); return true; }
    return false;
}
bool writeControl (const AutomationPlan::Item& it, float v)
{
    if (it.target != nullptr) { it.target->set (v); return true; }
    if (it.slot != nullptr) return it.slot->setParamNorm (it.paramIndex, v);         // (false while the slot is busy: tried again next time)
    return false;
}
} // namespace

AutoHoldResult holdAutomatedControls (Project& p, EditDef& e, bool canRestore, const std::function<bool (const AutomationPlan::Item&)>& stillDriven)
{
    AutoHoldResult r;
    std::set<juce::String> live;
    for (auto& l : e.lanes)
    {
        if (l.pts.empty()) continue;
        const auto key = EditDef::laneKey (l);
        if (! live.insert (key).second || e.autoBefore.count (key) != 0) continue;
        if (auto plan = planForOneLane (p, e, l); plan != nullptr && ! plan->items.empty())      // a lane that has just got its points: where its control is now
        {
            float v = 0.0f;
            if (readControl (plan->items.front(), v)) { e.autoBefore[key] = v; r.changed = true; }
        }
    }
    for (auto it = e.autoBefore.begin(); it != e.autoBefore.end();)
    {
        if (live.count (it->first) != 0) { ++it; continue; }
        if (! canRestore) { r.pending = true; ++it; continue; }
        juce::StringArray parts; parts.addTokens (it->first, "|", "");
        if (parts.size() == 3)                                             // no points any more: the control goes back (one whose control is gone is simply forgotten)
        {
            AutoLane l; l.trackId = juce::Uuid (parts[0]); l.param = parts[1]; l.mixerId = parts[2].isEmpty() ? juce::Uuid::null() : juce::Uuid (parts[2]);
            if (auto plan = planForOneLane (p, e, l); plan != nullptr && ! plan->items.empty())
            {
                if (stillDriven && stillDriven (plan->items.front())) { r.pending = true; ++it; continue; }     // (another play's automation holds it: back once that stops)
                if (! writeControl (plan->items.front(), it->second)) { r.pending = true; ++it; continue; }
            }
        }
        it = e.autoBefore.erase (it); r.changed = true;
    }
    return r;
}

std::vector<PlaySegment> segmentsForEdit (const Project& p, const EditDef& e)
{
    std::vector<PlaySegment> v;
    // 3.50.0: the volume areas, on top of each piece's own level (never the LTC: it is cut hard and plays as it is). 4.2.17: and the edit's long
    // fades (VolumeArea::fade), which depend on the piece - a long fade-out is not over a take put in after it (EditDef::gainsOver).
    auto add = [&] (const EditRegion& r, const EditRegion* next, bool overdub)
    {
        const size_t first = v.size();
        addRegionSegments (p, r, v, next, overdub);
        if (! e.areas.empty())
            for (size_t i = first; i < v.size(); ++i)
                if (auto& s = v[i]; juce::isPositiveAndBelow (s.trackIndex, (int) p.tracks.size()) && ! p.tracks[(size_t) s.trackIndex].isLtc)
                    s.areaGains = e.gainsOver (p.tracks[(size_t) s.trackIndex].id, s.begin, s.end, r);
    };
    for (size_t i = 0; i < e.regions.size(); ++i) add (e.regions[i], i + 1 < e.regions.size() ? &e.regions[i + 1] : nullptr, false);
    for (auto& r : e.overdubs) add (r, nullptr, true);                         // overdubs are simply added: everything plays at the same time
    return v;
}

std::vector<PlaySegment> segmentsForMatching (const Project& p, const EditDef& e, const std::vector<juce::Uuid>& tracks, std::vector<int>& channels)
{
    channels.clear();
    std::vector<int> slot (p.tracks.size(), -1);                              // project track index -> its place in 'tracks'
    for (size_t k = 0; k < tracks.size(); ++k)
    {
        const int ti = trackIndexOf (p, tracks[k]);
        if (ti < 0) continue;
        slot[(size_t) ti] = (int) channels.size();
        channels.push_back (juce::jlimit (1, kMaxTrackChannels, p.tracks[(size_t) ti].channelCount()));
    }
    std::vector<PlaySegment> all, v;
    for (size_t i = 0; i < e.regions.size(); ++i) addRegionSegments (p, e.regions[i], all, i + 1 < e.regions.size() ? &e.regions[i + 1] : nullptr, false);
    for (auto& s : all)
    {
        if (! juce::isPositiveAndBelow (s.trackIndex, (int) slot.size()) || slot[(size_t) s.trackIndex] < 0) continue;
        s.trackIndex = slot[(size_t) s.trackIndex];
        s.gainSteps.clear(); s.areaGains.clear();                             // (the takes have no volume changes)
        v.push_back (std::move (s));
    }
    return v;
}

std::vector<float> mixForMatching (const std::vector<PlaySegment>& segs, const std::vector<int>& channels, juce::int64 from, juce::int64 to, double rate,
                                   const std::atomic<bool>* cancel)
{
    std::vector<float> mono ((size_t) juce::jmax ((juce::int64) 0, to - from), 0.0f);
    if (mono.empty() || channels.empty()) return mono;
    int total = 0; for (int c : channels) total += c;
    const float gain = 1.0f / (float) juce::jmax (1, total);
    constexpr int kBlock = 16384;
    std::vector<juce::AudioBuffer<float>> out;
    for (int c : channels) out.emplace_back (c, kBlock);
    juce::AudioBuffer<float> scratch (kMaxTrackChannels, kBlock);
    std::vector<std::unique_ptr<juce::AudioFormatReader>> readers (segs.size());
    juce::AudioFormatManager fm; td::registerAudioFormats (fm);
    const auto opener = PlaybackSession::makeOpener (fm, PlaybackSession::bufferBytesFor (channels.size() * 3), rate, nullptr);
    for (juce::int64 pos = from; pos < to; pos += kBlock)
    {
        if (cancel != nullptr && cancel->load()) break;
        const int n = (int) juce::jmin ((juce::int64) kBlock, to - pos);
        PlaybackSession::renderSegments (readers, segs, pos, n, out, scratch, &opener);
        float* dst = mono.data() + (pos - from);
        for (auto& b : out)
            for (int c = 0; c < b.getNumChannels(); ++c)
                juce::FloatVectorOperations::addWithMultiply (dst, b.getReadPointer (c), gain, n);
        PlaybackSession::releaseReadersBefore (readers, segs, pos + n);
    }
    return mono;
}

std::vector<PlaySegment> segmentsForRegionOriginal (const Project& p, const EditRegion& r)
{
    std::vector<PlaySegment> v;
    for (auto& f : r.files)
    {
        const int ti = trackIndexOf (p, f.trackId);
        if (ti < 0) continue;
        PlaySegment s;
        s.trackIndex = ti; s.file = f.file; s.srcOffset = -f.fileStart; s.rate = r.sampleRate;
        s.begin = f.fileStart; s.end = r.sourceLength > 0 ? r.sourceLength : r.srcOut + (juce::int64) (60.0 * r.sampleRate);
        v.push_back (s);
    }
    return v;
}
} // namespace td
