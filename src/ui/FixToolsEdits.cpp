// The fix tools opened from the take and edit windows: pitch, repair, Noise mode and the pitch curve (3.18.6: from FixTools.cpp, unchanged).
#include "FixToolsDialogs.h"
#include "KeyMap.h"

namespace td { namespace fixtools
{
// ======================================================================================================== take window: pitch / repair
/** Indices of the files of the take that are marked (all of them, or the tracks chosen with Ctrl + Alt + drag). */
// 4.2.21: the channels in the pictures of the ReTouch and Noise mode windows - which tracks were left out is kept with the project (one line of
// text, the ids of the tracks left out: core/PictureChannels.h), so the next window on those tracks opens with the same picture.
static const char* const kPictureOffKey = "picturechannels:off";
static std::vector<juce::Uuid> pictureOffOf (AppContext& app)
{
    const auto it = app.project.windowBounds.find (kPictureOffKey);
    return it != app.project.windowBounds.end() ? picchan::ids (it->second) : std::vector<juce::Uuid>();
}
static void keepPictureOff (AppContext& app, const std::vector<juce::Uuid>& tracksOfWindow, const std::vector<juce::Uuid>& off)
{
    const auto it = app.project.windowBounds.find (kPictureOffKey);
    const auto text = picchan::merged (it != app.project.windowBounds.end() ? it->second : juce::String(), picchan::keys (tracksOfWindow), picchan::keys (off));
    if (text.isEmpty()) app.project.windowBounds.erase (kPictureOffKey); else app.project.windowBounds[kPictureOffKey] = text;     // (as a window's place is kept: saved with the project's next save - not a change, not an undo step)
}

static std::vector<size_t> takeSel (const TakeWindowDef& w, const TakeGroup& g)
{
    std::vector<size_t> v;
    for (size_t i = 0; i < g.files.size(); ++i) if (w.editUses (g.files[i].trackId)) v.push_back (i);
    return v;
}

void pitchTake (AppContext& app, const juce::Uuid& wid, juce::Component* parent)
{
    if (! gMakeProcessPage && heldByRec (app, "Pitch correction", parent, [ap = &app, wid] (juce::Component* p) { pitchTake (*ap, wid, p); })) return;
    auto* w = takeWin (app, wid); if (w == nullptr) return;
    double in = 0, out = 0; auto* g = markedTake (*w, in, out, "Pitch correction"); if (g == nullptr) return;
    if (app.engine.isRecording()) { say ("Pitch correction", "Stop recording first."); return; }
    const auto gid = g->id; const double rate = g->sampleRate;
    PitchContext c; c.allowPad = false;
    c.what = "Shifts the pitch of the marked part (" + juce::String (out - in, 2) + " s of " + w->displayName (*g) + ") on every track of the take. "
             "New audio files are made and put in the same place; the originals are not touched (Undo fix brings them back).";
    auto jobFiles = std::make_shared<audioops::TakeFixResult>();
    auto spec = std::make_shared<FixSpec>();
    const auto sel = takeSel (*w, *g);
    if (sel.empty()) { say ("Pitch correction", "None of the tracks you marked with Ctrl + Alt + drag are in this take."); return; }
    std::vector<juce::File> srcAll; for (auto i : sel) srcAll.push_back (g->files[i].file);
    c.work = [srcAll, in, out, rate, jobFiles, spec] (double cents, double, AudioJob& j) -> juce::String
    {
        spec->kind = FixSpec::Kind::Pitch; spec->cents = cents;
        std::vector<juce::File> src = srcAll, dst;
        for (auto& f : src) dst.push_back (takeFixDest (f, *spec));
        *jobFiles = audioops::fixTakeFiles (formats(), src, dst, (juce::int64) std::llround (in * rate), (juce::int64) std::llround (out * rate), *spec, &j);
        return jobFiles->error;
    };
    c.finish = [&app, wid, gid, jobFiles, spec, sel]
    {
        auto* w2 = takeWin (app, wid); auto* g2 = w2 ? w2->findGroup (gid) : nullptr;
        if (g2 == nullptr || jobFiles->newFiles.size() != sel.size()) return;
        auto old = g2->files;
        for (size_t k = 0; k < sel.size() && sel[k] < g2->files.size(); ++k) g2->files[sel[k]].file = jobFiles->newFiles[k];
        setUndoForTake (app, wid, gid, old, "pitch correction");
        app.project.changed();
    };
    if (gMakeProcessPage) { gProcessPage = std::make_unique<PitchDialog> (std::move (c)); return; }
    launchDialog (std::make_unique<PitchDialog> (std::move (c)), "Pitch correction", parent);
}

void repairTake (AppContext& app, const juce::Uuid& wid, juce::Component* parent)
{
    if (heldByRec (app, "ReTouch, DeClick & Denoise", parent, [ap = &app, wid] (juce::Component* p) { repairTake (*ap, wid, p); })) return;
    const juce::String nm = "Spectral Repair";
    auto* w = takeWin (app, wid); if (w == nullptr) return;
    double in = 0, out = 0; auto* g = markedTake (*w, in, out, nm); if (g == nullptr) return;
    if (app.engine.isRecording()) { say (nm, "Stop recording first."); return; }
    const auto gid = g->id; const double rate = g->sampleRate;
    const juce::int64 from = (juce::int64) std::llround (in * rate), to = (juce::int64) std::llround (out * rate);
    const auto sel = takeSel (*w, *g);
    if (sel.empty()) { say (nm, "None of the tracks you marked with Ctrl + Alt + drag are in this take."); return; }
    std::vector<juce::File> src; std::vector<juce::Uuid> srcTracks; for (auto i : sel) { src.push_back (g->files[i].file); srcTracks.push_back (g->files[i].trackId); }
    auto projectRT = std::make_shared<const Project::RoomTone> (app.project.roomTone);
    RepairContext c; c.rate = rate; c.length = to - from; c.refA = app.project.pitchPipe.refA;
    c.roomSource = projectRT->source;
    for (auto& id : srcTracks) { const auto* t = projectRT->forTrack (id); c.roomMono.push_back (t != nullptr ? t->mono : denoise::Profile()); }
    c.what = "All " + juce::String ((int) src.size()) + " tracks of " + w->displayName (*g) + " are shown as one picture. Draw a box round the noise (time and pitch), then press ReTouch "
             "(or De-click if it is clicks, or Denoise for background noise with the room tone): the box is rebuilt from the clean sound next to it, on every track. New files are made; the originals stay.";
    for (auto i : sel) c.trackNames.push_back (g->files[i].trackName);
    c.trackIds = srcTracks;
    c.pictureOff = pictureOffOf (app);                                           // 4.2.21: the channels in the picture
    c.keepPictureOff = [&app, srcTracks] (const std::vector<juce::Uuid>& off) { keepPictureOff (app, srcTracks, off); };
    c.where = w->displayName (*g); c.areaStart = in;
    c.readChannels = [src, from] (juce::int64 a, juce::int64 b, AudioJob& j)
    {
        std::vector<std::vector<std::vector<float>>> out;
        for (auto& f : src)
        {
            if (j.cancelled()) break;
            std::vector<std::vector<float>> ch;
            auto r = audioops::openReader (formats(), f);
            if (r != nullptr) audioops::readRange (*r, from + a, b - a, ch);
            if (ch.empty()) ch.push_back (std::vector<float> ((size_t) juce::jmax ((juce::int64) 0, b - a), 0.0f));
            out.push_back (std::move (ch));
        }
        return out;
    };
    wireConsonants (c, app);
    c.load = [src, from, to] (AudioJob& j)
    {
        std::vector<std::vector<float>> tracks;
        for (size_t i = 0; i < src.size(); ++i)
        {
            if (j.cancelled()) break;
            j.setProgress ((float) i / (float) juce::jmax ((size_t) 1, src.size()));
            auto r = audioops::openReader (formats(), src[i]); if (r == nullptr) continue;
            std::vector<std::vector<float>> ch; audioops::readRange (*r, from, to - from, ch);
            std::vector<float> mono (ch.empty() ? 0 : ch[0].size(), 0.0f);
            for (auto& x : ch) for (size_t n = 0; n < mono.size(); ++n) mono[n] += x[n] / (float) ch.size();
            tracks.push_back (std::move (mono));
        }
        return tracks;
    };
    struct State { audioops::TakeFixResult res; std::vector<TakeFile> old; PreviewApplied applied; };
    auto st = std::make_shared<State>(); st->applied.app = &app;
    c.prepare = [src, srcTracks, from, st, projectRT, rate] (const std::vector<RepairOp>& ops, AudioJob& j) -> juce::String
    {
        if (ops.empty()) return "Nothing to do.";
        std::vector<audioops::FixOp> fo;
        for (auto& o : ops) fo.push_back (audioops::FixOp { o.spec, from + o.t0, from + o.t1 });
        std::vector<juce::File> srcF = src, dst;
        for (auto& f : srcF) dst.push_back (takeFixDest (f, ops.back().spec));
        // a denoise: each file's room-tone profiles - learned from the box of this take (on the file itself, every channel), or the project's for its track
        auto boxes = std::make_shared<std::map<juce::String, std::vector<audioops::DenoiseProfiles>>>();
        for (auto& o : ops)
        {
            if (o.spec.kind != FixSpec::Kind::Denoise || ! (o.spec.dnBoxT1 > o.spec.dnBoxT0)) continue;
            const auto key = o.spec.roomKey();
            if (boxes->count (key)) continue;
            std::vector<std::pair<juce::int64, juce::int64>> spans;                 // (3.29.0: every stretch of the selection the room tone was learned from)
            for (auto& sp : o.spec.roomSpans()) spans.push_back ({ from + (juce::int64) std::llround (sp.first * rate), from + (juce::int64) std::llround (sp.second * rate) });
            std::vector<audioops::DenoiseProfiles> per;
            for (auto& f : srcF)
            {
                juce::String err;
                per.push_back (audioops::learnDenoise (formats(), f, spans, o.spec.dn, err));
                if (err.isNotEmpty()) return err;
            }
            (*boxes)[key] = std::move (per);
        }
        auto profilesFor = [boxes, srcTracks, projectRT] (size_t k, const FixSpec& spec) -> std::shared_ptr<const std::vector<denoise::Profile>>
        {
            if (spec.dnBoxT1 > spec.dnBoxT0)
            {
                auto it = boxes->find (spec.roomKey());
                if (it == boxes->end() || k >= it->second.size()) return nullptr;
                return std::make_shared<const std::vector<denoise::Profile>> (it->second[k].perChannel);
            }
            if (k < srcTracks.size()) if (auto* t = projectRT->forTrack (srcTracks[k])) if (! t->perChannel.empty()) return std::make_shared<const std::vector<denoise::Profile>> (t->perChannel);
            return nullptr;
        };
        st->res = audioops::fixTakeFiles (formats(), srcF, dst, fo, &j, profilesFor, srcTracks);     // one new file per track with every change in it (a pasted consonant: each its own track's part)
        return st->res.error;
    };
    auto deleteFiles = [st] { for (auto& f : st->res.newFiles) f.deleteFile(); st->res.newFiles.clear(); };
    c.apply = [&app, wid, gid, st, deleteFiles, sel]
    {
        auto* w2 = takeWin (app, wid); auto* g2 = w2 ? w2->findGroup (gid) : nullptr;
        if (g2 == nullptr || st->res.newFiles.size() != sel.size())
        {
            gApplyWhy = g2 == nullptr ? juce::String ("the take is no longer in its window")       // (4.2.27: said in the window - whyNotApplied)
                                      : "not every track's corrected file was made (" + juce::String ((int) st->res.newFiles.size()) + " of " + juce::String ((int) sel.size()) + ")";
            deleteFiles(); return false;
        }
        st->old = g2->files;
        for (size_t k = 0; k < sel.size() && sel[k] < g2->files.size(); ++k) g2->files[sel[k]].file = st->res.newFiles[k];
        st->applied = true; app.project.changed();
        return true;
    };
    c.whyNotApplied = [] { return gApplyWhy; };
    c.unapply = [&app, wid, gid, st]
    {
        if (! st->applied) return;
        auto* w2 = takeWin (app, wid); auto* g2 = w2 ? w2->findGroup (gid) : nullptr;
        if (g2 != nullptr) { g2->files = st->old; app.project.changed(); }
        st->applied = false;
    };
    c.discard = deleteFiles;
    c.accept = [&app, wid, gid, st] { st->res.newFiles.clear(); st->applied = false; setUndoForTake (app, wid, gid, st->old, "spectral repair"); app.project.changed(); };
    c.play = [&app, wid, gid, in, nm] (double a, double b, bool loop)
    {
        const auto err = app.playTake (wid, gid, in + a, in + b, loop);
        if (err.isNotEmpty()) say (nm, err);
    };
    c.band = [&app] (double lo, double hi, bool running) { if (running) app.engine.changePlayBand (lo, hi); else app.engine.setNextPlayBand (lo, hi); };      // 4.2.25: Play band
    c.setLooping = [&app] (bool on) { app.engine.setPlaybackLooping (on); };
    c.position = [&app, wid, gid, in]
    {
        if (! app.isPlaying() || app.playInfo.kind != AppContext::PlayInfo::Kind::Take || app.playInfo.windowId != wid || app.playInfo.id != gid) return -1.0;
        return juce::jmax (0.0, app.playheadSeconds() - in);
    };
    c.stop = [&app] { app.stopPlayback(); };
    c.hold = [&app] (bool on) { app.undoHold += on ? 1 : -1; };
    gSpecPrefs = app.props.getUserSettings();
    auto dlg = std::make_unique<RepairDialog> (std::move (c));
    juce::Component::SafePointer<RepairDialog> sp (dlg.get());
    launchDialog (std::move (dlg), nm, parent, true, [sp] { return sp == nullptr || sp->mayClose(); });
}

void pitchCurveTake (AppContext& app, const juce::Uuid& wid, juce::Component* parent)
{
    if (heldByRec (app, "The pitch curve", parent, [ap = &app, wid] (juce::Component* p) { pitchCurveTake (*ap, wid, p); })) return;
    auto* w = takeWin (app, wid); if (w == nullptr) return;
    double in = 0, out = 0; auto* g = markedTake (*w, in, out, "Pitch curve"); if (g == nullptr) return;
    if (app.engine.isRecording()) { say ("Pitch curve", "Stop recording first."); return; }
    const auto gid = g->id; const double rate = g->sampleRate;
    const juce::int64 from = (juce::int64) std::llround (in * rate), to = (juce::int64) std::llround (out * rate);
    const auto sel = takeSel (*w, *g);
    if (sel.empty()) { say ("Pitch curve", "None of the tracks you marked with Ctrl + Alt + drag are in this take."); return; }
    std::vector<juce::File> src; for (auto i : sel) src.push_back (g->files[i].file);
    CurveContext c; c.rate = rate; c.length = to - from;
    c.what = "Draw how the pitch should change along the marked part (" + juce::String (out - in, 2) + " s of " + w->displayName (*g) + "), on every track. "
             "The middle line is no change; up raises the pitch (+100 cents at the top), down lowers it. Press Preview (key R) to hear it, then Accept or Revert. "
             "The original files are never touched.";
    struct State { audioops::TakeFixResult res; std::vector<TakeFile> old; PreviewApplied applied; };
    auto st = std::make_shared<State>(); st->applied.app = &app;
    c.load = [src, from, to] (AudioJob& j)
    {
        std::vector<float> mix ((size_t) (to - from), 0.0f);
        for (auto& f : src)
        {
            if (j.cancelled()) break;
            auto rd = audioops::openReader (formats(), f); if (rd == nullptr) continue;
            std::vector<std::vector<float>> ch; audioops::readRange (*rd, from, to - from, ch);
            for (auto& x : ch) for (size_t n = 0; n < x.size() && n < mix.size(); ++n) mix[n] += x[n];
        }
        std::vector<std::vector<float>> o; o.push_back (std::move (mix)); return o;
    };
    c.prepare = [src, from, to, st] (const FixSpec& spec, double, AudioJob& j) -> juce::String
    {
        std::vector<juce::File> srcF = src, dst;
        for (auto& f : srcF) dst.push_back (takeFixDest (f, spec));
        st->res = audioops::fixTakeFiles (formats(), srcF, dst, from, to, spec, &j);
        return st->res.error;
    };
    auto deleteFiles = [st] { for (auto& f : st->res.newFiles) f.deleteFile(); st->res.newFiles.clear(); };
    c.apply = [&app, wid, gid, st, deleteFiles, sel]
    {
        auto* w2 = takeWin (app, wid); auto* g2 = w2 ? w2->findGroup (gid) : nullptr;
        if (g2 == nullptr || st->res.newFiles.size() != sel.size())
        {
            gApplyWhy = g2 == nullptr ? juce::String ("the take is no longer in its window")       // (4.2.27: said in the window - whyNotApplied)
                                      : "not every track's corrected file was made (" + juce::String ((int) st->res.newFiles.size()) + " of " + juce::String ((int) sel.size()) + ")";
            deleteFiles(); return false;
        }
        st->old = g2->files;
        for (size_t k = 0; k < sel.size() && sel[k] < g2->files.size(); ++k) g2->files[sel[k]].file = st->res.newFiles[k];
        st->applied = true; app.project.changed();
        return true;
    };
    c.whyNotApplied = [] { return gApplyWhy; };
    c.revert = [&app, wid, gid, st, deleteFiles]
    {
        if (st->applied)
        {
            auto* w2 = takeWin (app, wid); auto* g2 = w2 ? w2->findGroup (gid) : nullptr;
            if (g2 != nullptr) { g2->files = st->old; app.project.changed(); }
            st->applied = false;
        }
        deleteFiles();
    };
    c.unapply = [&app, wid, gid, st]
    {
        if (! st->applied) return;
        auto* w2 = takeWin (app, wid); auto* g2 = w2 ? w2->findGroup (gid) : nullptr;
        if (g2 != nullptr) { g2->files = st->old; app.project.changed(); }
        st->applied = false;                                  // (the corrected files are kept, ready to be put back)
    };
    c.accept = [&app, wid, gid, st] { st->res.newFiles.clear(); st->applied = false; setUndoForTake (app, wid, gid, st->old, "pitch curve"); app.project.changed(); };
    c.play = [&app, wid, gid, in, out] (double fromSec, double toSec, bool loop)
    {
        const auto err = app.playTake (wid, gid, in + fromSec, juce::jmin (out, in + toSec), loop);          // the part in view (inside the marked part), nothing either side
        if (err.isNotEmpty()) say ("Pitch curve", err);
    };
    c.setLooping = [&app] (bool on) { app.engine.setPlaybackLooping (on); };
    c.position = [&app, wid, gid, in]
    {
        if (! app.isPlaying() || app.playInfo.kind != AppContext::PlayInfo::Kind::Take || app.playInfo.windowId != wid || app.playInfo.id != gid) return -1.0;
        return juce::jmax (0.0, app.playheadSeconds() - in);
    };
    c.stop = [&app] { app.stopPlayback(); };
    c.hold = [&app] (bool on) { app.undoHold += on ? 1 : -1; };
    launchDialog (withPitchTabs (std::make_unique<CurveDialog> (std::move (c)), false), "Pitch", parent, true);
}

/** The Pitch button of the take window: Pitch curve first, Pitch process on the second tab. */
void pitchTabsTake (AppContext& app, const juce::Uuid& wid, juce::Component* parent)
{
    if (heldByRec (app, "Pitch correction", parent, [ap = &app, wid] (juce::Component* p) { pitchTabsTake (*ap, wid, p); })) return;
    gProcessPage.reset(); gMakeProcessPage = true; pitchTake (app, wid, parent); gMakeProcessPage = false;
    if (gProcessPage == nullptr) return;                                   // (a message was shown: nothing is marked)
    pitchCurveTake (app, wid, parent);
    gProcessPage.reset();
}

// ======================================================================================================== edit window: pitch / repair

static void pitchOn (AppContext& app, const juce::Uuid& eid, juce::Component* parent, const PieceLayer& layer);
void pitchEdit (AppContext& app, const juce::Uuid& eid, juce::Component* parent) { pitchOn (app, eid, parent, PieceLayer()); }

/** Pitch process on a layer of the edit (4.2.26): the pieces between marks 1 and 2, or one overdub, whole (PieceLayer). */
static void pitchOn (AppContext& app, const juce::Uuid& eid, juce::Component* parent, const PieceLayer& layer)
{
    if (! gMakeProcessPage && heldByRec (app, "Pitch correction", parent, [ap = &app, eid, layer] (juce::Component* p) { pitchOn (*ap, eid, p, layer); })) return;
    auto* e = editOf (app, eid); if (e == nullptr) return;
    if (const auto why = layer.whyNot (*e); why.isNotEmpty()) { say ("Pitch correction", why); return; }
    juce::int64 tIn = 0, tOut = 0;
    if (! layer.range (*e, tIn, tOut))
    {
        say ("Pitch correction", layer.isOverdub() ? juce::String ("That overdub is no longer in the edit.")
                                                   : juce::String ("First mark the part with keys 1 (IN) and 2 (OUT) in this window: put the white playhead where you want it and press the key."));
        return;
    }
    const double rate = e->sampleRate > 0 ? e->sampleRate : 48000.0;
    const auto layerPieces = layer.pieces (*e);
    juce::int64 pieces = 0;
    for (auto& r : layerPieces) if (r.endSample() > tIn && r.startSample < tOut) ++pieces;
    if (pieces == 0) { say ("Pitch correction", "There is no audio between the marks."); return; }
    PitchContext c; c.allowPad = true;
    const auto only = layer.tracks (*e);
    c.what = (layer.isOverdub() ? "Shifts the pitch of the overdub you clicked, from its first sound to its last (" + juce::String ((double) (tOut - tIn) / rate, 2) + " s), on every track it has. "
                                : "Shifts the pitch of the audio between marks 1 and 2 (" + juce::String (e->fixOut - e->fixIn, 2) + " s, " + juce::String (pieces) + " piece(s)) on " + (only.empty() ? juce::String ("every track") : juce::String ((int) only.size()) + " chosen track(s)") + ". ")
             + "The audio is replaced in the same place by new files; the originals are not touched (Undo fix brings them back). "
               "'Process extra' also corrects that much more audio each side, so you can move the edit points outward later.";
    auto jobs = std::make_shared<std::vector<RegionJob>>(); auto spec = std::make_shared<FixSpec>();
    const auto fixFolder = app.project.audioFolder().getChildFile ("Fixes");
    const auto regionsCopy = std::make_shared<std::vector<EditRegion>> (layerPieces);
    c.work = [fixFolder, regionsCopy, tIn, tOut, rate, jobs, spec, only] (double cents, double padSec, AudioJob& j) -> juce::String
    {
        spec->kind = FixSpec::Kind::Pitch; spec->cents = cents; jobs->clear();
        const auto pad = (juce::int64) std::llround (padSec * rate);
        for (auto& r : *regionsCopy)
        {
            if (r.endSample() <= tIn || r.startSample >= tOut) continue;
            const auto from = juce::jmax (tIn, r.startSample), to = juce::jmin (tOut, r.endSample());
            RegionJob rj; const auto a = r.srcIn + (from - r.startSample), b = r.srcIn + (to - r.startSample);
            prepRegionJob (fixFolder, r, rj, a, b, a - pad, b + pad, a - pad, b + pad, *spec, only);
            jobs->push_back (std::move (rj));
        }
        for (size_t i = 0; i < jobs->size(); ++i)
        {
            const auto err = runRegionJob ((*jobs)[i], j, (float) i / (float) jobs->size(), (float) (i + 1) / (float) jobs->size());
            if (err.isNotEmpty()) { for (auto& done : *jobs) for (auto& r : done.results) r.file.deleteFile(); jobs->clear(); return err; }
        }
        return {};
    };
    c.finish = [&app, eid, jobs, spec, layer]
    {
        auto* e2 = app.project.findEdit (eid); if (e2 == nullptr || jobs->empty()) return;
        const auto old = layer.pieces (*e2);
        const bool allOk = ! old.empty() && layer.applyJobs (*e2, old, *jobs, spec->shortName());
        if (! allOk) { if (! old.empty()) layer.put (*e2, old); say ("Pitch correction", "The corrected audio could not be put into the edit, so nothing was changed: "
                                                                     + (old.empty() ? juce::String ("the overdub is no longer in the edit") : gApplyWhy) + ". Please try again."); return; }
        layer.setUndo (app, eid, old, "pitch correction");
        app.project.changed();
    };
    if (gMakeProcessPage) { gProcessPage = std::make_unique<PitchDialog> (std::move (c)); return; }
    launchDialog (std::make_unique<PitchDialog> (std::move (c)), "Pitch correction", parent);
}

static void openRepair (AppContext& app, const juce::Uuid& eid, juce::Component* parent, juce::int64 from, juce::int64 to, const StreamSel& ss, std::shared_ptr<StreamPair> pair, int slot,
                        const PieceLayer& layer = {});

void repairEdit (AppContext& app, const juce::Uuid& eid, juce::Component* parent)
{
    if (heldByRec (app, "ReTouch, DeClick & Denoise", parent, [ap = &app, eid] (juce::Component* p) { repairEdit (*ap, eid, p); })) return;
    const juce::String nm = "Spectral Repair";
    auto* e = editOf (app, eid); if (e == nullptr) return;
    if (e->fixIn < 0.0 || e->fixOut <= e->fixIn) { say (nm, "First mark the area with keys 1 (IN) and 2 (OUT) in this window: put the white playhead where you want it and press the key."); return; }
    const double rate = e->sampleRate > 0 ? e->sampleRate : 48000.0;
    const auto tIn = (juce::int64) std::llround (e->fixIn * rate), tOut = (juce::int64) std::llround (e->fixOut * rate);
    juce::int64 lastEnd = 0; int pieces = 0;
    for (auto& r : e->regions) if (r.endSample() > tIn && r.startSample < tOut) { ++pieces; lastEnd = juce::jmax (lastEnd, r.endSample()); }
    if (pieces == 0) { say (nm, "There is no audio between the marks."); return; }
    const auto from = tIn, to = juce::jmin (tOut, lastEnd);
    if (to - from < (juce::int64) (0.05 * rate)) { say (nm, "The marked area is too short (at least about 0.05 s)."); return; }
    StreamSel outS, inS;
    const int sm = detectStreams (*e, from, to, outS, inS, nm);
    if (sm < 0) return;
    if (sm == 0) { openRepair (app, eid, parent, from, to, StreamSel(), nullptr, -1); return; }
    auto pair = makePair (app, eid, nm, "spectral repair");
    openRepair (app, eid, parent, from, to, outS, pair, 0);
    openRepair (app, eid, parent, from, to, inS, pair, 1);
    pair->focus (0);                                           // the keyboard (Space ...) starts with the OUT stream
}

/** 4.2.26: the same window on ONE overdub, from its first sample to its last (PieceLayer): the clip's own audio as the picture, every fix made on
    the clip and written back as the clip. Play plays the edit there - the overdub with what lies under it, as it is heard. */
void repairOverdub (AppContext& app, const juce::Uuid& eid, const juce::Uuid& overdubId, juce::Component* parent)
{
    if (heldByRec (app, "ReTouch, DeClick & Denoise", parent, [ap = &app, eid, overdubId] (juce::Component* p) { repairOverdub (*ap, eid, overdubId, p); })) return;
    const juce::String nm = "Spectral Repair";
    auto* e = editOf (app, eid); if (e == nullptr) return;
    const PieceLayer layer { overdubId };
    if (const auto why = layer.whyNot (*e); why.isNotEmpty()) { say (nm, why); return; }
    const double rate = e->sampleRate > 0 ? e->sampleRate : 48000.0;
    juce::int64 from = 0, to = 0;
    if (! layer.range (*e, from, to) || to - from < (juce::int64) (0.05 * rate)) { say (nm, "The overdub is too short (at least about 0.05 s)."); return; }
    openRepair (app, eid, parent, from, to, StreamSel(), nullptr, -1, layer);
}

static void openRepair (AppContext& app, const juce::Uuid& eid, juce::Component* parent, juce::int64 from, juce::int64 to, const StreamSel& ss, std::shared_ptr<StreamPair> pair, int slot,
                        const PieceLayer& layer)
{
    const juce::String nm = "Spectral Repair";
    auto* e = editOf (app, eid); if (e == nullptr) return;
    const double rate = e->sampleRate > 0 ? e->sampleRate : 48000.0;
    // 4.2.26: the pieces this window works on - the main line's (as always), or the one overdub it was opened on (PieceLayer). A copy, as they are now.
    const auto layerPieces = layer.pieces (*e);
    // the pieces that are heard in the marked area (in a stream window: only that stream's pieces)
    int pieces = 0;
    for (auto& r : layerPieces) if (r.endSample() > from && r.startSample < to && (! ss.on || ss.has (r.id))) ++pieces;
    const auto only = layer.tracks (*e);                           // (an overdub: every track it has - the tracks marked with Ctrl + Alt + drag belong to marks 1 and 2)
    // the tracks (one picture row each) and, for each, the pieces heard along the marked area (3.33.0: as they play - with their fades, so a cross-fade has both
    // takes in it, as it is heard; it used to switch hard from one piece to the next, which the picture drew as a full-height line at every edit point)
    std::vector<juce::Uuid> trackIds; std::vector<std::vector<TrackPart>> parts;
    {
        for (auto& r : layerPieces) if (r.endSample() > from && r.startSample < to && (! ss.on || ss.has (r.id)))
            for (auto& f : r.files)
            {
                if (! only.empty() && std::find (only.begin(), only.end(), f.trackId) == only.end()) continue;
                if (std::find (trackIds.begin(), trackIds.end(), f.trackId) == trackIds.end()) { trackIds.push_back (f.trackId); parts.emplace_back(); }
            }
        if (ss.on)
        {
            // a stream: ONLY its own take's audio, as it is in the files - the out stream carries on past the edit into its handle, the in stream starts before it
            juce::int64 prevHi = from;
            for (auto& id : ss.ids)
            {
                const auto* rp = [&] () -> const EditRegion* { for (auto& r : layerPieces) if (r.id == id) return &r; return nullptr; }();
                if (rp == nullptr) continue;
                const auto& r = *rp; juce::int64 lo = 0, hi = 0; ss.span (r, from, to, lo, hi);
                lo = juce::jmax (lo, prevHi);
                if (hi <= lo) continue;
                prevHi = hi;
                for (auto& f : r.files)
                {
                    const auto ti = std::find (trackIds.begin(), trackIds.end(), f.trackId);
                    if (ti == trackIds.end()) continue;
                    TrackPart p; p.file = f.file; p.fileStart = f.fileStart; p.srcA = r.srcIn + (lo - r.startSample); p.n = hi - lo; p.dst = lo - from;     // (plain: shaped false)
                    parts[(size_t) (ti - trackIds.begin())].push_back (std::move (p));
                }
            }
        }
        else
            for (auto& r : layerPieces)
                for (size_t fi = 0; fi < r.files.size(); ++fi)
                {
                    const auto ti = std::find (trackIds.begin(), trackIds.end(), r.files[fi].trackId);
                    if (ti == trackIds.end()) continue;
                    TrackPart p;
                    if (heardPart (r, fi, from, to, p, e)) parts[(size_t) (ti - trackIds.begin())].push_back (std::move (p));
                }
    }
    if (trackIds.empty()) { say (nm, layer.isOverdub() ? juce::String ("This overdub has no audio to show.") : juce::String ("None of the tracks you marked with Ctrl + Alt + drag are in the marked area.")); if (pair != nullptr) pair->closeAll(); return; }
    // the same parts as a TrackParts (for a denoise: the room tone learned from a box of this area on the real files), and the project's room tone for the picture tracks
    auto tpArea = std::make_shared<TrackParts>();
    tpArea->ids = trackIds;
    tpArea->parts = parts;
    for (size_t i = 0; i < parts.size(); ++i) tpArea->names.push_back (juce::String());
    for (auto& r : layerPieces) for (auto& f : r.files) for (size_t i = 0; i < trackIds.size(); ++i) if (f.trackId == trackIds[i] && tpArea->names[i].isEmpty()) tpArea->names[i] = f.trackName;
    auto projectRT = std::make_shared<const Project::RoomTone> (app.project.roomTone);
    RepairContext c; c.rate = rate; c.length = to - from; c.refA = app.project.pitchPipe.refA;
    c.roomSource = projectRT->source;
    for (auto& id : trackIds) { const auto* t = projectRT->forTrack (id); c.roomMono.push_back (t != nullptr ? t->mono : denoise::Profile()); }
    const juce::String lead = ss.on ? ss.label + ": the sound of the " + (slot == 0 ? "take that plays up to the edit point, carried on past it (its crossfade uses that part)" : "take that plays from the edit point, started before it (its crossfade uses that part)")
                                      + ", on its own. Correct it here; correct the other stream in the other window; then press Write back in BOTH. The edit point and its fades stay exactly where they are. " : juce::String();
    // (4.2.26: an overdub - its own sound, whole; the rest of the text is the same for both)
    c.what = lead + (layer.isOverdub() ? "The overdub you clicked, from its first sound to its last: its own sound on " + juce::String ((int) trackIds.size()) + (trackIds.size() == 1 ? " track" : " tracks")
                                           + ", shown as one picture without what lies under it (Play plays the edit there, so both are heard). "
                                       : juce::String (only.empty() ? "All " : "The ") + juce::String ((int) trackIds.size()) + " tracks between marks 1 and 2 are shown as one picture, "
                                           + (pieces > 1 && ! ss.on ? "across the edit points (" + juce::String (pieces) + " pieces). " : juce::String ("")))
                  + "Draw a box round the noise (time and pitch), then press ReTouch (or De-click if it is clicks, or Denoise for background noise with the room tone): "
                    "the box is rebuilt from the clean sound next to it, on every track. Press Play to listen, Undo if it did not work, and Write back to file when you are happy. "
                  + (layer.isOverdub() ? juce::String ("The overdub stays one clip in its place, with its fades as they are, and the original files are not touched (Undo fix brings them back).")
                                       : juce::String ("Each piece is repaired in its own place: the edit points and their fades stay exactly as they are, and the original files are not touched (Undo fix brings them back)."));
    const auto total = to - from;
    c.trackIds = trackIds; c.trackNames = tpArea->names;
    c.pictureOff = pictureOffOf (app);                                           // 4.2.21: the channels in the picture
    c.keepPictureOff = [&app, trackIds] (const std::vector<juce::Uuid>& off) { keepPictureOff (app, trackIds, off); };
    c.where = e->name; c.areaStart = (double) from / rate;
    c.readChannels = [parts] (juce::int64 a, juce::int64 b, AudioJob& j)
    {
        // each track's channels over [a, b) of the area, as heard (silence where no piece is heard)
        std::vector<std::vector<std::vector<float>>> out;
        for (auto& tparts : parts)
        {
            if (j.cancelled()) break;
            std::vector<std::vector<float>> ch;
            readTrackChannels (tparts, a, juce::jmax ((juce::int64) 0, b - a), ch);
            out.push_back (std::move (ch));
        }
        return out;
    };
    wireConsonants (c, app);
    c.load = [parts, total] (AudioJob& j)
    {
        std::vector<std::vector<float>> tracks;
        for (size_t i = 0; i < parts.size(); ++i)
        {
            if (j.cancelled()) break;
            j.setProgress ((float) i / (float) juce::jmax ((size_t) 1, parts.size()));
            std::vector<float> mono ((size_t) total, 0.0f);
            readTrackMix (parts[i], 0, total, mono.data());                     // (as heard: the cross-fades with both takes in them)
            tracks.push_back (std::move (mono));
        }
        return tracks;
    };
    struct State { std::vector<RegionJob> jobs; std::vector<EditRegion> old; juce::String suffix; PreviewApplied applied; };
    auto st = std::make_shared<State>(); st->applied.app = &app;
    const auto fixFolder = app.project.audioFolder().getChildFile ("Fixes");
    const auto regionsCopy = std::make_shared<std::vector<EditRegion>> (layerPieces);
    auto deleteFiles = [st] { for (auto& rj : st->jobs) for (auto& r : rj.results) r.file.deleteFile(); st->jobs.clear(); };
    auto* appForNotice = &app;                                         // (4.2.24: a denoise that leaves tracks out says so in the notice line)
    c.prepare = [fixFolder, regionsCopy, from, to, rate, st, only, deleteFiles, ss, tpArea, projectRT, appForNotice] (const std::vector<RepairOp>& ops, AudioJob& j) -> juce::String
    {
        if (ops.empty()) return "Nothing to do.";
        deleteFiles();
        st->suffix = ops.back().spec.shortName();
        const auto h = (juce::int64) (1.0 * rate);        // each piece is made again from its own sound with 1 s of untouched sound either side (the audio next to the marks, for the fades)
        const auto shortest = (juce::int64) (0.03 * rate);
        // each piece gets the changes that fall inside it, in ITS OWN samples: the same box or click search, applied to its own audio
        juce::int64 prevHi = from;
        for (auto& r : *regionsCopy)
        {
            if (r.endSample() <= from || r.startSample >= to) continue;
            if (ss.on && ! ss.has (r.id)) continue;
            const auto r0 = juce::jmax (from, r.startSample), r1 = juce::jmin (to, r.endSample());
            // the stretch this piece corrects: its own part of the marked area, and (a stream) the part of its take past the edit point, which its crossfade uses
            juce::int64 lo = r0, hi = r1;
            if (ss.on) { ss.span (r, from, to, lo, hi); lo = juce::jmax (lo, prevHi); if (hi > lo) prevHi = hi; }
            if (hi - lo < 2) continue;
            const auto a = r.srcIn + (r0 - r.startSample), b = r.srcIn + (r1 - r.startSample);
            std::vector<audioops::FixOp> mine;
            for (auto& o : ops)
            {
                const auto i0 = juce::jmax (lo, from + o.t0), i1 = juce::jmin (hi, from + o.t1);
                if (i1 - i0 < 2) continue;
                if (o.spec.kind == FixSpec::Kind::Paste)                                 // a pasted consonant keeps its own start, even where it reaches across this piece's start:
                {                                                                        // each piece adds its own part of it, in the right place
                    mine.push_back (audioops::FixOp { o.spec, r.srcIn + (from + o.t0 - r.startSample), r.srcIn + (from + o.t1 - r.startSample) });
                    continue;
                }
                if (o.t1 - o.t0 > shortest && i1 - i0 <= shortest) continue;           // a sliver of a bigger search is not taken for 'the click itself'
                const auto s0 = r.srcIn + (i0 - r.startSample);
                auto sp = o.spec;
                if (sp.lostKnown)
                {
                    // the lost samples found on all the tracks: those in this piece, counted from its own start; the time squeeze that puts them back stays inside the piece
                    // that is put in (35 ms clear of its ends: the joins there cross-fade with the untouched take, which must have the same timing)
                    std::vector<FixSpec::Lost> keep;
                    for (auto l : sp.lost) { const auto atEdit = from + o.t0 + l.at; if (atEdit >= i0 && atEdit < i1) { l.at = atEdit - i0; keep.push_back (l); } }
                    sp.lost = keep;
                    const auto xf = (juce::int64) (0.035 * rate);
                    sp.lostLo = (a + xf) - s0; sp.lostHi = (b - xf) - s0;
                }
                mine.push_back (audioops::FixOp { sp, s0, r.srcIn + (i1 - r.startSample) });
            }
            if (mine.empty()) continue;
            if (r1 <= r0) continue;
            RegionJob rj;
            const auto fa = juce::jmin (a, r.srcIn + (lo - r.startSample)), fb = juce::jmax (b, r.srcIn + (hi - r.startSample));
            prepRegionJob (fixFolder, r, rj, a, b, fa - h, fb + h, fa, fb, ops.back().spec, only);
            rj.ops = mine;
            st->jobs.push_back (std::move (rj));
        }
        if (st->jobs.empty()) return "Nothing to do in this area.";
        {   // a denoise among the changes: every file's room-tone profiles (the project's, or learned from the box of this area)
            juce::StringArray left;                                              // (4.2.24: tracks with no audio under the room-tone box are left as they are - and the user is told)
            const auto err = attachRoomTone (st->jobs, ops, *regionsCopy, *tpArea, projectRT, rate, j, &left);
            if (err.isNotEmpty()) { deleteFiles(); return err; }
            if (const auto warn = denoiseLeftOutText (left); warn.isNotEmpty())
                juce::MessageManager::callAsync ([appForNotice, warn] { appForNotice->setNotice (warn); });
        }
        for (size_t i = 0; i < st->jobs.size(); ++i)
        {
            const auto err = runRegionJob (st->jobs[i], j, (float) i / (float) st->jobs.size(), (float) (i + 1) / (float) st->jobs.size());
            if (err.isNotEmpty()) { deleteFiles(); return err; }
        }
        return {};
    };
    if (pair != nullptr)
    {
        // a stream window: the pair puts the corrected pieces of both streams into the edit (always from the original edit), and keeps one undo step for both
        pair->jobsOf[slot] = [st] { return &st->jobs; };
        pair->suffix[slot] = "repair";
        // (3.27.1: 'applied' raises the save hold, as the pitch-curve pair does - an automatic save must never write a preview that is only being listened to)
        c.apply = [pair, slot, st] { if (st->jobs.empty()) return false; st->applied = true; if (pair->put (slot, true)) return true; st->applied = false; return false; };
        c.unapply = [pair, slot, st] { if (! st->applied) return; st->applied = false; pair->put (slot, false); };
        c.accept = [] {};
        c.pairWritten = [pair, slot] (std::function<bool()> commit) { pair->wrote (slot, std::move (commit)); };
    }
    else
    {
        // (4.2.26: through the layer - the main line's pieces as ever, or the one overdub: PieceLayer)
        c.apply = [&app, eid, st, deleteFiles, layer]
        {
            gApplyWhy = {};
            auto* e2 = app.project.findEdit (eid);
            if (e2 == nullptr) { gApplyWhy = "the edit is no longer in the project"; return false; }
            if (st->jobs.empty()) { gApplyWhy = "no repaired audio was made for any piece"; return false; }
            st->old = layer.pieces (*e2);
            if (st->old.empty()) { gApplyWhy = "the overdub is no longer in the edit"; deleteFiles(); return false; }               // (the overdub was taken out of the edit meanwhile)
            const bool ok = layer.applyJobs (*e2, st->old, st->jobs, st->suffix);
            if (! ok) { layer.put (*e2, st->old); deleteFiles(); return false; }
            st->applied = true; app.project.changed();
            return true;
        };
        c.unapply = [&app, eid, st, layer]
        {
            if (! st->applied) return;
            if (auto* e2 = app.project.findEdit (eid)) { layer.put (*e2, st->old); app.project.changed(); }
            st->applied = false;
        };
        c.accept = [&app, eid, st, layer] { for (auto& rj : st->jobs) rj.results.clear(); st->applied = false; layer.setUndo (app, eid, st->old, "spectral repair"); app.project.changed(); };
        c.whyNotApplied = [] { return gApplyWhy; };            // (4.2.27: the window says why, where it used to say only "the audio changed")
    }
    c.discard = deleteFiles;
    const double areaStart = (double) from / rate;
    c.play = [&app, eid, areaStart, nm] (double x, double y, bool loop)
    {
        const auto err = app.playEdit (eid, areaStart + x, areaStart + y, loop);
        if (err.isNotEmpty()) say (nm, err);
    };
    c.band = [&app] (double lo, double hi, bool running) { if (running) app.engine.changePlayBand (lo, hi); else app.engine.setNextPlayBand (lo, hi); };      // 4.2.25: Play band
    c.setLooping = [&app] (bool on) { app.engine.setPlaybackLooping (on); };
    c.position = [&app, eid, areaStart]
    {
        if (! app.isPlaying() || app.playInfo.kind != AppContext::PlayInfo::Kind::Edit || app.playInfo.id != eid) return -1.0;
        return juce::jmax (0.0, app.playheadSeconds() - areaStart);
    };
    c.stop = [&app] { app.stopPlayback(); };
    c.hold = [&app] (bool on) { app.undoHold += on ? 1 : -1; };
    gSpecPrefs = app.props.getUserSettings();
    auto dlg = std::make_unique<RepairDialog> (std::move (c));
    juce::Component::SafePointer<RepairDialog> sp (dlg.get());
    if (pair != nullptr) launchStream (pair, slot, std::move (dlg), nm + " - " + ss.label, parent);
    else launchDialog (std::move (dlg), nm, parent, true, [sp] { return sp == nullptr || sp->mayClose(); });
}


// ======================================================================================================== Noise mode (edit window)
/** The whole edit in one spectral window, built once at several resolutions (SpectralPyramid), with Gain, ReTouch, De-click and the background denoiser
    all to hand: each is applied the moment it is made, on the result of the last, as new piece files put into the edit (the edit plays through them at once);
    Undo takes the last one off; Write back to clip keeps what has been done (the window stays open); Finished closes and throws away what was not written. */
class NoiseModeDialog : public JobDialogBase
{
public:
    NoiseModeDialog (AppContext& a, const juce::Uuid& editId, double sampleRate, juce::int64 editLength, std::vector<juce::Uuid> onlyTracks, const juce::String& what)
        : app (a), eid (editId), rate (sampleRate), length (editLength), only (std::move (onlyTracks))
    {
        keymap::KeyMap::setSection (*this, "Noise mode");      // 3.69.0: its keys are the "Noise mode" list's (HotKeysLines.h, KeyMap.h)
        setSize (1100, 800);
        fixFolder = app.project.audioFolder().getChildFile ("Fixes");
        if (auto* e = app.project.findEdit (eid)) { base = e->regions; cur = std::make_shared<TrackParts> (buildTrackParts (*e, 0, length, only)); }
        projectRT = std::make_shared<const Project::RoomTone> (app.project.roomTone);
        intro.setText (what, juce::dontSendNotification); intro.setColour (juce::Label::textColourId, theme::text); intro.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (intro); addAndMakeVisible (view); addAndMakeVisible (info); addAndMakeVisible (harmBar); addAndMakeVisible (toolsBar);
        addAndMakeVisible (humPanel); addAndMakeVisible (dehumBtn);                           // 3.44.0: the De-hum tab, as in the ReTouch window
        humPanel.onFind = [this] { findHums(); };
        humPanel.onAdd = [this] (double hz) { measureHum (-1, hz); };
        humPanel.onRetune = [this] (int k, double hz) { measureHum (k, hz); };
        humPanel.onChange = [this] { refreshControls(); };
        dehumBtn.onClick = [this] { dehum (false); };
        dehumBtn.setColour (juce::TextButton::buttonColourId, theme::accent);
        dehumBtn.setTooltip ("Takes the ticked hums out of the box's stretch of time on every track - each tone through its own narrow notch that follows the hum's level, fading in and out at the box's edges - "
                             "and puts it into the edit at once. With no box, the whole edit (it asks first). Undo takes it off; press Find hums again to see what is left.");
        info.setColour (juce::Label::textColourId, theme::text);
        auto cap = [this] (juce::Label& l, const juce::String& t) { l.setText (t, juce::dontSendNotification); l.setColour (juce::Label::textColourId, theme::text); addAndMakeVisible (l); };
        cap (sensCap, "Click sensitivity"); cap (strengthCap, "Strength"); cap (surroundCap, "Surrounding"); cap (weightCap, "Before <-> After");
        cap (amountCap, "Amount"); cap (residualCap, "Residual"); cap (roomCap, "");
        auto slider = [this] (juce::Slider& sl, double lo, double hi, double step, double v, const juce::String& suffix, int boxW)
        {
            sl.setSliderStyle (juce::Slider::LinearHorizontal); sl.setRange (lo, hi, step); sl.setValue (v, juce::dontSendNotification); sl.setScrollWheelEnabled (false);
            sl.setTextBoxStyle (juce::Slider::TextBoxRight, false, boxW, 22); sl.setTextValueSuffix (suffix);
            sl.onValueChange = [this] { updateSurround(); };
            addAndMakeVisible (sl);
        };
        slider (sens, 1, 10, 1, 6, "", 50); slider (strength, 0, 100, 1, 80, " %", 56); slider (surround, 10, 400, 5, 100, " %", 56); slider (weight, 0, 100, 1, 50, " %", 56);
        slider (amount, -6.0, 12.0, 0.5, 0.0, " dB", 62); slider (residual, -30.0, -3.0, 1.0, -12.0, " dB", 62);
        amount.setDoubleClickReturnValue (true, 0.0); residual.setDoubleClickReturnValue (true, -12.0);
        methodBox.addItem ("Method: Attenuate", 1); methodBox.addItem ("Method: Replace", 2);
        methodBox.addItem ("Method: Stray consonant", 3);
        methodBox.setSelectedId (1, juce::dontSendNotification);
        dirBox.addItem ("Direction: Horizontal", 1); dirBox.addItem ("Direction: Vertical", 2); dirBox.addItem ("Direction: 2D (both)", 3);
        dirBox.setSelectedId (1, juce::dontSendNotification);
        for (int b : { 128, 256, 512, 1024, 2048, 4096 }) bandsBox.addItem ("Bands: " + juce::String (b), b);
        bandsBox.setSelectedId (1024, juce::dontSendNotification);
        multiBtn.setToggleState (true, juce::dontSendNotification); linkBtn.setToggleState (true, juce::dontSendNotification);
        methodBox.setTooltip ("ReTouch. Attenuate: keeps the music under the noise and only turns down what sticks out (a stray consonant is the same, matched to the side away from the main one). Replace: rebuilds the box from the surroundings.");
        dirBox.setTooltip ("Where the material comes from: the sound before and after the box (Horizontal), the sound above and below it (Vertical), or both (2D).");
        strength.setTooltip ("How much of the repair replaces the original sound inside the box."); surround.setTooltip ("How much of the sound around the box is used, as a percentage of the box.");
        setupSides();                                                            // 3.33.0: L, C and R beside the slider
        weight.setTooltip ("0 uses only the sound before the box, 100 only the sound after it, 50 both."); sens.setTooltip ("De-click: how readily clicks are found (1 few .. 10 many).");
        amount.setTooltip ("Denoise: how much louder than measured the room tone is taken to be. Double-click for 0."); residual.setTooltip ("Denoise: how much of the room tone is left in the box (the gain never goes below this). Double-click for -12.");
        specBtn.setTooltip ("How the picture is drawn: sharpness, colours, and the levels shown.");
        specBtn.onClick = [this] { openSpectroSettings(); };
        picOff = pictureOffOf (app);                                             // 4.2.21: the channels in the picture - those left out last time are out again
        chanBtn.setTooltip ("Which tracks make the picture. With many tracks, leave some out: the picture of the whole edit is built from fewer files, and every page is drawn sooner. Only the picture changes: every track is still heard, and a fix still goes to every track.");
        chanBtn.onClick = [this] { openChannels(); };
        addChildComponent (chanBtn); chanBtn.setWantsKeyboardFocus (false);
        for (auto* x : std::initializer_list<juce::Component*> { &methodBox, &dirBox, &bandsBox, &multiBtn, &linkBtn, &specBtn, &scaleBox, &gainBtn, &retouchBtn, &declickBtn, &learnBtn, &denoiseBtn,
                                                                 &revertBtn, &finishBtn, &doneBtn, &startBtn, &rewBtn, &playBtn, &fwdBtn, &endBtn, &loopBtn, &clock }) addAndMakeVisible (x);
        scaleBox.addItem ("Pitch scale: Mel (as iZotope RX)", 6); scaleBox.addItem ("Pitch scale: linear (even Hz)", 1); scaleBox.addItem ("Pitch scale: mostly linear", 2); scaleBox.addItem ("Pitch scale: halfway", 3);
        scaleBox.addItem ("Pitch scale: mostly musical", 4); scaleBox.addItem ("Pitch scale: musical (every octave the same height)", 5);
        scaleBox.setSelectedId (6, juce::dontSendNotification); view.setMel();
        scaleBox.onChange = [this] { static const double w[] = { 0.0, 0.25, 0.5, 0.75, 1.0 }; const int id = scaleBox.getSelectedId(); if (id == 6) view.setMel(); else view.setScale (w[juce::jlimit (0, 4, id - 1)]); };
        view.onNote = [this] (const juce::String& t) { status.setText (t, juce::dontSendNotification); };
        view.onNeedDetail = [this] (const PictureRequest& rq) { startDetail (rq); };
        view.onView = [this] { sliceForView(); };
        view.setReferenceA (app.project.pitchPipe.refA);                     // (3.28.0: the read-out names notes at the project's A)
        view.onSelection = [this] { refreshControls(); if (bandOn() && isPlayingNow()) app.engine.changePlayBand (view.selF0(), view.selF1()); };      // (4.2.25: the band that is playing follows the box)
        dirBox.onChange = [this] { refreshControls(); }; methodBox.onChange = [this] { refreshControls(); };
        // the transport, as in the edit window: start, back 5 s, play / stop, forward 5 s, end - and a clock that can be typed into
        startBtn.setIcon (Icon::Start, "Back to the start of the edit [Home]"); rewBtn.setIcon (Icon::Rewind, "Back 5 seconds");
        playBtn.setIcon (Icon::Play, "Play / Stop [Space]"); fwdBtn.setIcon (Icon::Forward, "Forward 5 seconds"); endBtn.setIcon (Icon::End, "To the end of the edit [End]");
        playBtn.setColour (juce::TextButton::buttonColourId, theme::accent);
        playBtn.setTooltip ("Plays from the red playhead (click the time ruler to place it; without one, from the left of the page) through the mixers, all the way to the END of the edit: the page turns by itself as the playhead reaches its edge. "
                            "Every fix is heard the moment it is made. Press again to stop. Key: Space");
        startBtn.setTooltip ("The playhead goes back to the beginning of the edit (and keeps playing from there if it was playing).");
        rewBtn.setTooltip ("Back 5 seconds"); fwdBtn.setTooltip ("Forward 5 seconds");
        endBtn.setTooltip ("The playhead goes to the end of the edit.");
        loopBtn.setTooltip ("Repeat the PAGE you can see until you press Stop. Without Loop, playing carries on to the end of the whole edit and the page turns by itself.");
        playBtn.onClick = [this] { if (! built || running) return; if (isPlayingNow()) app.stopPlayback(); else playPressed(); };
        startBtn.onClick = [this] { goTo (0.0); };
        rewBtn.onClick = [this] { jumpBy (-5.0); };
        fwdBtn.onClick = [this] { jumpBy (5.0); };
        endBtn.onClick = [this] { goTo (seconds()); };
        loopBtn.onClick = [this]
        {
            if (! built || running || ! isPlayingNow()) return;
            const double pos = juce::jmax (0.0, app.playheadSeconds());
            app.stopPlayback(); playRange (pos);                         // (carries on from where it is: now looping the page, or on to the end)
        };
        // 4.2.25: Play band
        bandBtn.setClickingTogglesState (true); bandBtn.setColour (juce::TextButton::buttonOnColourId, theme::accent); bandBtn.setWantsKeyboardFocus (false);
        bandBtn.setTooltip ("Play band: plays the edit, but only the pitch range of the box - everything above and below it is filtered out (a box from 500 Hz to 1 kHz: only that band is heard). "
                            "It stays on, lit, for every play from this window until you press it again; drag the box while it plays and the band follows. It only changes what you hear: "
                            "the audio and the fixes are not touched. Key: F");
        bandBtn.onClick = [this] { bandPressed(); };
        addAndMakeVisible (bandBtn);
        clock.setSampleRate (rate);
        clock.setCaption ("Edit");
        clock.setTooltip ("Where the playhead is. Double-click to type a time and jump there; click the small label to change how the time is written.");
        clock.onJump = [this] (double t) { goTo (t); };
        clock.follow ([this] { return transportPos(); }, [this] { return isPlayingNow() ? TimeReadout::State::playing : TimeReadout::State::stopped; }, 30);
        for (auto* l : { &info, &roomCap }) { l->setFont (juce::FontOptions (12.5f)); l->setMinimumHorizontalScale (0.7f); }
        status.setFont (juce::FontOptions (12.5f)); status.setMinimumHorizontalScale (0.75f);
        gainBtn.onClick = [this] { applyGain(); }; retouchBtn.onClick = [this] { retouch (false); }; declickBtn.onClick = [this] { retouch (true); };
        // 3.29.0: the amount is set in the panel (remembered), and G or the button applies it at once - no pop-up to click through each time
        gainCap.setText ("Gain", juce::dontSendNotification); gainCap.setColour (juce::Label::textColourId, theme::text); addAndMakeVisible (gainCap);
        gainSlider.setSliderStyle (juce::Slider::LinearHorizontal); gainSlider.setRange (-60.0, 18.0, 0.1);
        gainSlider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 74, 22); gainSlider.setDoubleClickReturnValue (true, 0.0);
        gainSlider.textFromValueFunction = [] (double v) { return v <= -59.95 ? juce::String ("-inf dB") : (v > 0.0 ? "+" : "") + juce::String (v, 1) + " dB"; };
        gainSlider.valueFromTextFunction = [] (const juce::String& t) { return t.containsIgnoreCase ("inf") ? -60.0 : t.retainCharacters ("-+0123456789.").getDoubleValue(); };
        gainSlider.setSkewFactorFromMidPoint (-6.0);
        gainSlider.setValue (uiPrefs().getDoubleValue (prefKey ("gainDb"), -6.0), juce::dontSendNotification);
        gainSlider.onValueChange = [this] { uiPrefs().setValue (prefKey ("gainDb"), gainSlider.getValue()); };
        gainSlider.setTooltip ("How much louder or quieter the box is made: set it once, then G (or the button) applies it to each box you draw. Double-click: 0 dB.");
        addAndMakeVisible (gainSlider);
        learnBtn.onClick = [this] { roomFromBox(); }; denoiseBtn.onClick = [this] { denoise(); };
        revertBtn.onClick = [this] { revert(); }; finishBtn.onClick = [this] { writeBack(); }; doneBtn.onClick = [this] { if (running) job.requestCancel(); else if (mayClose()) closeDialogOf (this); };
        for (auto* b : { &gainBtn, &retouchBtn, &declickBtn, &learnBtn, &denoiseBtn }) b->setColour (juce::TextButton::buttonColourId, theme::accent);
        finishBtn.setColour (juce::TextButton::buttonColourId, juce::Colour (0xff1f7a46));
        gainBtn.setTooltip ("Gain: makes the sound inside the box louder or quieter (fading in and out at its edges), and nothing else. Key: G");
        retouchBtn.setTooltip ("ReTouch: rebuilds or turns down the box you drew from its surroundings, on every track, and puts it into the edit at once. Key: R");
        declickBtn.setTooltip ("De-click: finds and mends the clicks in the time span of the box (or of the whole edit if there is no box - it asks first). Key: D");
        learnBtn.setTooltip ("Draw a box over a part of the picture that holds nothing but the room (its pitch range does not matter: the whole spectrum is learned) and press this: that box is the room tone for Denoise here, instead of the project's (the edit window's Room tone button). Several boxes (Shift): every stretch they cover. Key: L");
        // 3.29.0: a noise only ever heard under the music (a car outside during the quiet passages): no clean stretch to learn from, so the quietest moments of a box WITH music are taken
        quietBox.setButtonText ("The box has music in it: learn the room tone from its quietest moments");
        quietBox.setTooltip ("For a noise that is only there under the music, with no clean stretch of it to learn from. At every pitch the box's quietest moments (between and under the notes) "
                             "are taken as the noise, so the notes drop out of the room tone. Draw the box over a few seconds of the noisy passage (longer is better; Shift adds more), tick this, press L, "
                             "then draw the box to denoise and press N. Keep the Amount modest.");
        quietBox.setColour (juce::ToggleButton::textColourId, theme::text);
        addAndMakeVisible (quietBox);
        denoiseBtn.setTooltip ("Denoise: takes the background noise out of the box you drew - its time span and its pitch range, on every track - with the room tone, and puts it into the edit at once. Above and below the box's pitch range nothing is touched; the denoising fades in and out at the box's edges. Key: N");
        revertBtn.setTooltip ("Takes the last fix off again (as many times as there are fixes since the last Write back).");
        finishBtn.setTooltip ("Keeps everything done so far in the edit (the Undo fix command of the edit window brings the audio back to how it was when this window opened, or when you last wrote back) and carries on: the window stays open.");
        doneBtn.setTooltip ("Closes the window. Fixes made since the last Write back are thrown away.");
        ticker.owner = this; ticker.startTimerHz (30);
        // 3.52.0: the playhead moves with the screen (as in the Edit window), between the audio blocks too, and only the strip under it is redrawn
        view.livePlayhead = [this] { return isPlayingNow() ? juce::jmax (0.0, app.playheadSecondsSmooth()) : -1.0; };
        app.undoHold += 1;
        setupTabs();
        setupConsonants();                                                       // 3.36.0
        loadControls();
        setWantsKeyboardFocus (true);
        for (auto* ch : getChildren()) if (dynamic_cast<juce::Button*> (ch) != nullptr || dynamic_cast<juce::ComboBox*> (ch) != nullptr) ch->setWantsKeyboardFocus (false);
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<NoiseModeDialog> (this)] { if (safe != nullptr) safe->grabKeyboardFocus(); });
        refreshControls();
        buildPicture();
    }
    ~NoiseModeDialog() override
    {
        saveControls();
        ticker.stopTimer(); ticker.owner = nullptr;
        if (detailCancel != nullptr) detailCancel->store (true);
        if (aheadCancel != nullptr) aheadCancel->store (true);
        app.stopPlayback();
        discardUncommitted();
        app.undoHold -= 1;
    }
    // ---- the tools at the bottom: one tab for each tool (only one set of controls shows at a time, so the picture keeps the room), then the transport and the fixes ----
    enum { kTabTouch, kTabGain, kTabClick, kTabDenoise, kTabConsonant, kTabHum, kTabCount };       // (3.36.0: Consonants, 3.44.0: De-hum, as in the ReTouch window)
    static constexpr int kRowH = 24, kRowGap = 4, kPanelPad = 6, kTabW = 104, kTabGap = 12, kCapGap = 12, kTransportH = 26, kActionW = 116;      // (kActionW: the button that does the work, the same size and in the same place on every tab)
    static constexpr int sliderW = 140;                                           // a slider with its number: short on purpose
    static constexpr int kChoicesW = 184 + 8 + 180 + 8 + 108 + 8 + 142 + 8 + 112;                       // the five choices of ReTouch in a row
    static constexpr int kAmountsW = (58 + sliderW) + kCapGap + (116 + sliderW) + kCapGap + (100 + sliderW) + 3 * 26 + kCapGap + 16 + kActionW;   // its three sliders (L C R after the last) and the button in a row
    static constexpr int kBarMinW = 90, kFixesW = 90 + 8 + 150 + 8 + 150;
    int tab = kTabTouch;
    juce::TextButton tabBtn[kTabCount];
    juce::Label gainHint;
    juce::Rectangle<int> panelR, contentR;                                       // the tool panel and the part of it that holds the controls (set by layoutBottom)
    /** ReTouch has three rows (the choices; the sliders and the button; the harmonics) and, where the window is narrow, one more for each that does not fit in a row. */
    static int reTouchRows (int w) { return (w >= kChoicesW ? 1 : 2) + (w >= kAmountsW ? 1 : 2) + (w - kActionW - 16 >= HarmonicsBar::kOneRowW ? 1 : 2); }
    int listenW() const { return 5 * 34 + 4 * 2 + 6 + 64 + 6 + 92 + 8 + clock.getIdealWidth (28) + 4; }       // the transport: five buttons, Loop, Play band (4.2.25) and the clock
    int transportRows (int w) const { return w >= listenW() + 8 + kBarMinW + 16 + kFixesW ? 1 : 2; }
    static juce::Rectangle<int> rowOf (juce::Rectangle<int> inner, int row) { return { inner.getX(), inner.getY() + row * (kRowH + kRowGap), inner.getWidth(), kRowH }; }
    /** Puts a control at the left of the row (nothing if it is hidden: the ones after it move up to fill the space). */
    static void putLeft (juce::Rectangle<int>& row, juce::Component& c, int w, int gap = 8)
    {
        if (! c.isVisible()) return;
        c.setBounds (row.removeFromLeft (w)); row.removeFromLeft (gap);
    }
    /** A caption and the slider after it. */
    static void putSlider (juce::Rectangle<int>& row, juce::Label& cap, juce::Slider& sl, int capW)
    {
        if (! sl.isVisible()) { cap.setBounds ({}); return; }
        cap.setBounds (row.removeFromLeft (capW)); sl.setBounds (row.removeFromLeft (sliderW)); row.removeFromLeft (kCapGap);
    }
    std::vector<juce::Component*> tabControls (int t)
    {
        switch (t)
        {
            case kTabTouch:   return { &methodBox, &dirBox, &bandsBox, &multiBtn, &linkBtn, &strengthCap, &strength, &surroundCap, &surround, &weightCap, &weight, &sideL, &sideC, &sideR, &retouchBtn, &harmBar };
            case kTabGain:    return { &gainBtn, &gainHint, &gainCap, &gainSlider };
            case kTabClick:   return { &sensCap, &sens, &declickBtn };
            case kTabConsonant: return { &copyBtn, &copyMoveBtn, &consHint, &consCap, &consBox, &renameBtn, &forgetBtn, &levelCap, &level,
                                         &nudgeCap, &nudgeL5, &nudgeL1, &nudgeRead, &nudgeR1, &nudgeR5, &pasteBtn, &boxLevelCap, &boxLevel, &boxLevelBtn };
            case kTabHum:     return { &humPanel, &dehumBtn };
            default:          return { &amountCap, &amount, &residualCap, &residual, &learnBtn, &roomCap, &denoiseBtn, &quietBox };
        }
    }
    /** Lights the tab that is showing and no other. (By hand, not with a radio group: JUCE's radio group runs the click action of the key it turns off, and that put ReTouch back on.) */
    void lightTab() { for (int i = 0; i < kTabCount; ++i) tabBtn[i].setToggleState (i == tab, juce::dontSendNotification); }
    void selectTab (int t)
    {
        tab = juce::jlimit (0, (int) kTabCount - 1, t);
        lightTab();
        refreshControls();                                                       // (which also lays the controls out again)
    }
    void setupTabs()
    {
        const char* names[] = { "ReTouch [R]", "Gain [G]", "De-click [D]", "Denoise [N]", "Consonants [C]", "De-hum [H]" };
        const char* tips[] = { "ReTouch: rebuilds or turns down the box you drew from its surroundings (key R).", "Gain: makes the sound in the box louder or quieter (key G).",
                               "De-click: finds and mends clicks (key D).", "Denoise: takes the room noise out of the box (keys L and N).",
                               "Consonants: copy a consonant (every track, every channel, as each heard it), move an early or late one, or paste a kept one where one is missing (key C; P pastes; comma and full stop nudge the one just pasted).",
                               "De-hum: finds the hums in the box - electrical hum, a buzz and its harmonics, a whistle - lists them for you to tick and tune, and takes them out of the edit (key H finds them)." };
        for (int i = 0; i < kTabCount; ++i)
        {
            auto& t = tabBtn[i]; t.setButtonText (names[i]); t.setTooltip (tips[i]); t.setClickingTogglesState (false);
            t.setColour (juce::TextButton::buttonOnColourId, theme::accent);
            t.onClick = [this, i] { selectTab (i); };
            addAndMakeVisible (t);
        }
        lightTab();
        gainHint.setText ("Louder or quieter inside the box, from silence up to +18 dB, and nothing else. Set the amount, draw a box, press G - and G again for the next box.", juce::dontSendNotification);
        gainHint.setColour (juce::Label::textColourId, theme::dimText); gainHint.setMinimumHorizontalScale (0.8f);
        addAndMakeVisible (gainHint);
    }
    /** The controls of the tab that is showing, in the panel's content area. */
    void placeTab (juce::Rectangle<int> in, int rows)
    {
        auto lastRow = rowOf (in, rows - 1);                                     // the button that does the work is in the same place whichever tab shows: the bottom right corner of the panel
        const auto action = lastRow.removeFromRight (kActionW);
        switch (tab)
        {
            case kTabTouch:
            {   // first row what to do and how, then how much, and the button that does it
                int row = 0;
                auto r = rowOf (in, row++);
                putLeft (r, methodBox, 184); putLeft (r, dirBox, 180); putLeft (r, bandsBox, 108);     // (3.71.0: 108 and 142, as in SpectralWindow.h)
                if (in.getWidth() < kChoicesW) r = rowOf (in, row++);                                        // narrow: the two ticks on a row of their own
                putLeft (r, multiBtn, 142); putLeft (r, linkBtn, 112);
                r = rowOf (in, row++);
                if (in.getWidth() >= kAmountsW)
                {
                    retouchBtn.setBounds (action); r.removeFromRight (kActionW + 16);
                    putSlider (r, strengthCap, strength, 58); putSlider (r, surroundCap, surround, 116); putSlider (r, weightCap, weight, 100); putSides (r);
                }
                else                                                                                           // narrow: Before <-> After and the button go on a second row
                {
                    putSlider (r, strengthCap, strength, 58); putSlider (r, surroundCap, surround, 116);
                    r = rowOf (in, row++);
                    putSlider (r, weightCap, weight, 100); putSides (r);
                    retouchBtn.setBounds (action);
                }
                r = rowOf (in, row++);                                                                         // 3.33.0: the harmonics (beside the button, on the last row)
                if (in.getWidth() - kActionW - 16 < HarmonicsBar::kOneRowW) r = r.getUnion (rowOf (in, row++));      // (narrow: two rows)
                if (r.getBottom() >= action.getY()) r.removeFromRight (kActionW + 16);
                harmBar.setBounds (r);
                break;
            }
            case kTabGain:
            {   // 3.29.0: the amount in the panel itself; the button (or G) applies it straight away
                auto r0 = rowOf (in, 0); r0.removeFromRight (kActionW + 8);
                gainCap.setBounds (r0.removeFromLeft (44)); gainSlider.setBounds (r0.removeFromLeft (juce::jmin (r0.getWidth(), sliderW + 90)));
                gainBtn.setBounds (action); gainHint.setBounds (rowOf (in, 1));
                break;
            }
            case kTabClick:
            {
                auto r = rowOf (in, 0);
                sensCap.setBounds (r.removeFromLeft (112)); r.removeFromLeft (8); sens.setBounds (r.removeFromLeft (sliderW));
                declickBtn.setBounds (action);
                break;
            }
            case kTabHum:
            {   // 3.44.0: the panel has the rows to itself (Find and the summary, the list, Add and Soft <-> Hard); De-hum in the action corner
                auto r = in.withBottom (lastRow.getBottom());
                humPanel.setBounds (r.withTrimmedRight (kActionW + 8));
                dehumBtn.setBounds (action);
                break;
            }
            case kTabConsonant:
            {   // 3.36.0, as in the ReTouch window: copy; the kept ones; then the level, the nudge and Paste (in the action corner)
                auto r0 = rowOf (in, 0);
                putLeft (r0, copyBtn, 150); putLeft (r0, copyMoveBtn, 150, 12);
                boxLevelCap.setBounds (r0.removeFromLeft (66)); boxLevel.setBounds (r0.removeFromLeft (sliderW)); r0.removeFromLeft (6);      // 4.2.25: the consonant in the box quieter / louder
                putLeft (r0, boxLevelBtn, 124, 12);
                consHint.setBounds (r0);
                auto r1 = rowOf (in, 1);
                consCap.setBounds (r1.removeFromLeft (44)); r1.removeFromLeft (4);
                forgetBtn.setBounds (r1.removeFromRight (70)); r1.removeFromRight (6); renameBtn.setBounds (r1.removeFromRight (84)); r1.removeFromRight (8);
                consBox.setBounds (r1.withWidth (juce::jmin (r1.getWidth(), 520)));
                pasteBtn.setBounds (action);
                levelCap.setBounds (lastRow.removeFromLeft (44)); level.setBounds (lastRow.removeFromLeft (sliderW)); lastRow.removeFromLeft (kCapGap + 4);
                nudgeCap.setBounds (lastRow.removeFromLeft (48));
                nudgeL5.setBounds (lastRow.removeFromLeft (34)); lastRow.removeFromLeft (3); nudgeL1.setBounds (lastRow.removeFromLeft (28)); lastRow.removeFromLeft (3);
                nudgeRead.setBounds (lastRow.removeFromLeft (70)); lastRow.removeFromLeft (3);
                nudgeR1.setBounds (lastRow.removeFromLeft (28)); lastRow.removeFromLeft (3); nudgeR5.setBounds (lastRow.removeFromLeft (34));
                break;
            }
            default:
            {
                auto r1 = rowOf (in, 0), r2 = rowOf (in, 1);
                amountCap.setBounds (r1.removeFromLeft (62)); amount.setBounds (r1.removeFromLeft (sliderW)); r1.removeFromLeft (kCapGap);
                residualCap.setBounds (r1.removeFromLeft (66)); residual.setBounds (r1.removeFromLeft (sliderW));
                denoiseBtn.setBounds (action); r2.removeFromRight (kActionW + 8);
                learnBtn.setBounds (r2.removeFromLeft (190)); r2.removeFromLeft (8); roomCap.setBounds (r2);
                auto r3 = rowOf (in, 2); r3.removeFromRight (kActionW + 8); quietBox.setBounds (r3);
                break;
            }
        }
    }
    /** The tool panel (the tabs in two columns on the left, the controls of the chosen one beside them) and under it the transport and the fixes.
        Returns the height they need at this width (place = false only measures). */
    int layoutBottom (juce::Rectangle<int> area, bool place)
    {
        const int tabsW = 2 * kTabW + kRowGap;
        const int contentW = juce::jmax (100, area.getWidth() - 2 * kPanelPad - tabsW - kTabGap);
        const int rows = juce::jmax (3, reTouchRows (contentW), tab == kTabHum ? HumPanel::kRows : 0);     // (the same height whichever tab shows, so the picture does not jump; 3.29.0: Denoise has three. 3.44.0: De-hum's list needs two more)
        const int panelH = 2 * kPanelPad + rows * kRowH + (rows - 1) * kRowGap;
        const int trRows = transportRows (area.getWidth());
        const int total = panelH + trRows * (kRowGap + kTransportH);
        if (! place) return total;
        panelR = { area.getX(), area.getY(), area.getWidth(), panelH };
        auto inner = panelR.reduced (kPanelPad);
        auto tabsArea = inner.removeFromLeft (tabsW); inner.removeFromLeft (kTabGap);
        for (int i = 0; i < kTabCount; ++i) tabBtn[i].setBounds (tabsArea.getX() + (i % 2) * (kTabW + kRowGap), tabsArea.getY() + (i / 2) * (kRowH + kRowGap), kTabW, kRowH);
        contentR = inner;
        placeTab (contentR, rows);
        auto placeFixes = [this] (juce::Rectangle<int> r)
        {
            doneBtn.setBounds (r.removeFromRight (150)); r.removeFromRight (8);
            finishBtn.setBounds (r.removeFromRight (150)); r.removeFromRight (8);
            revertBtn.setBounds (r.removeFromRight (90));
        };
        auto row = juce::Rectangle<int> (area.getX(), panelR.getBottom() + kRowGap, area.getWidth(), kTransportH);
        if (trRows == 1) placeFixes (row.removeFromRight (kFixesW));
        for (auto* b : { &startBtn, &rewBtn, &playBtn, &fwdBtn, &endBtn }) { b->setBounds (row.removeFromLeft (34).withSizeKeepingCentre (34, 26)); row.removeFromLeft (2); }
        row.removeFromLeft (6); loopBtn.setBounds (row.removeFromLeft (64)); row.removeFromLeft (6);
        bandBtn.setBounds (row.removeFromLeft (92)); row.removeFromLeft (8);                             // (4.2.25)
        const int clockW = clock.getIdealWidth (28) + 4;
        clock.setBounds (row.removeFromLeft (clockW)); row.removeFromLeft (8);
        bar.setBounds (row.withTrimmedRight (trRows == 1 ? 16 : 0).reduced (0, 3));                      // (the progress bar, while something is being made)
        if (trRows == 2) placeFixes ({ area.getX(), row.getBottom() + kRowGap, area.getWidth(), kTransportH });
        return total;
    }
    void paint (juce::Graphics& g) override
    {
        if (panelR.isEmpty()) return;
        const auto b = panelR.toFloat().reduced (0.5f);
        g.setColour (juce::Colours::black.withAlpha (0.16f)); g.fillRoundedRectangle (b, 5.0f);
        const auto line = theme::manuscript() ? theme::giltDim() : theme::border.brighter (0.25f);
        g.setColour (line); g.drawRoundedRectangle (b, 5.0f, 1.0f);
        const float dx = (float) contentR.getX() - (float) kTabGap * 0.5f;
        g.setColour (line.withAlpha (0.7f)); g.drawLine (dx, b.getY() + 5.0f, dx, b.getBottom() - 5.0f, 1.0f);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        intro.placeTopRight (*this, 6);                                          // the explanation is behind the blue i
        const int bottomH = layoutBottom (r, false);                             // how high the tools need to be at this width
        auto bottom = r.removeFromBottom (bottomH);
        layoutBottom (bottom, true);
        r.removeFromBottom (4);
        { auto sr = r.removeFromBottom (22); toolsBar.setBounds (sr.removeFromRight (juce::jmin (SelectToolsBar::kWidth, sr.getWidth() / 2))); status.setBounds (sr.reduced (2, 0)); }     // (3.33.0: the tools under Spectrogram settings)
        {
            auto ir = r.removeFromBottom (22);
            specBtn.setBounds (ir.removeFromRight (150)); ir.removeFromRight (6); scaleBox.setBounds (ir.removeFromRight (270)); ir.removeFromRight (6);
            info.setBounds (ir.reduced (2, 0));
        }
        view.setBounds (r);
        if (chanBtn.isVisible()) { chanBtn.setBounds (r.getX() + kPictureChannelsX, r.getBottom() - 26, 136, 22); chanBtn.toFront (false); }     // (4.2.21: the channels in the picture - under it, beside the colour roll, as in the ReTouch window)
        repaint (bottom.expanded (2));
    }
protected:
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::spaceKey)
        {
            if (spaceIsForRecording()) return true;
            if (built && ! running) { if (isPlayingNow()) app.stopPlayback(); else playPressed(); }
            return true;
        }
        const auto ch = k.getTextCharacter();
        if ((ch == 'h' || ch == 'H') && k.getModifiers().withoutMouseButtons() == juce::ModifierKeys::shiftModifier) { selectTab (kTabTouch); harmBar.toggle(); return true; }     // 3.33.0: Shift+H (3.44.0: was H): the harmonics of the box, on or off
        if (! k.getModifiers().isAnyModifierKeyDown())
        {
            // 3.49.0 (asked for on 10 November 2026): R, G, D, N and H do their tab's work only when that tab is already open. Pressed from another
            // tab they open theirs and do nothing more - the settings can be looked at first; a second press does the work. (They used to open
            // the tab and do the work in one press: a key meant to look at a tab changed the audio.) The same in the ReTouch window (SpectralWindow.h).
            auto opened = [this] (int t) { if (tab == t) return false; selectTab (t); return true; };
            if (ch == 'r' || ch == 'R') { if (! opened (kTabTouch) && retouchBtn.isEnabled()) retouch (false); return true; }
            if (ch == 'h' || ch == 'H') { if (! opened (kTabHum)) findHums(); return true; }                 // 3.44.0: H: the De-hum tab; there, look for the hums in the box
            if (sideKey (k)) return true;                                                                   // 3.33.0: Z, \ and X: L, C and R
            if (toolsBar.key (k)) return true;                                                              // 3.33.0: S, T, B, [ and ]
            if (ch == 'g' || ch == 'G') { if (! opened (kTabGain) && gainBtn.isEnabled()) applyGain(); return true; }
            if (ch == 'd' || ch == 'D') { if (! opened (kTabClick) && declickBtn.isEnabled()) retouch (true); return true; }
            if (ch == 'l' || ch == 'L') { selectTab (kTabDenoise); if (learnBtn.isEnabled()) roomFromBox(); return true; }
            if (ch == 'n' || ch == 'N') { if (! opened (kTabDenoise) && denoiseBtn.isEnabled()) denoise(); return true; }
            if (ch == 'c' || ch == 'C') { selectTab (kTabConsonant); return true; }                         // 3.36.0: the Consonants tab
            if (ch == 'f' || ch == 'F') { bandBtn.setToggleState (! bandBtn.getToggleState(), juce::dontSendNotification); bandPressed(); return true; }      // 4.2.25: Play band (the box's frequencies only; B is the brush)
            if (ch == 'p' || ch == 'P') { selectTab (kTabConsonant); if (pasteBtn.isEnabled()) pasteConsonant(); return true; }    // P: the chosen consonant at the playhead
        }
        {   // 3.36.0: , and . nudge the consonant just pasted 1 ms earlier / later; < and > (Shift with them) 5 ms
            const int ms = ch == ',' ? -1 : ch == '.' ? 1 : ch == '<' ? -5 : ch == '>' ? 5 : 0;
            if (ms != 0 && ! k.getModifiers().isCommandDown() && ! k.getModifiers().isAltDown())
            {
                if (built && (lastIsPaste() || (running && pasteRunning))) { selectTab (kTabConsonant); nudge (ms); }
                return true;
            }
        }
        if (k == juce::KeyPress::homeKey) { if (built && ! running) goTo (0.0); return true; }
        if (k == juce::KeyPress::endKey)  { if (built && ! running) goTo (seconds()); return true; }
        if (built && view.zoomKey (k)) return true;
        return false;
    }
private:
    struct Step { std::vector<EditRegion> before; std::vector<RegionJob> jobs; juce::String label; double t0 = 0.0, t1 = 0.0;
                  bool paste = false; RepairOp pasteOp; };                     // (3.36.0: a pasted consonant - nudged, or its level changed, it is taken off and put in again)
    juce::String prefKey (const char* k) const { return juce::String ("noisemode.") + k; }
    void loadControls()
    {
        auto& p = uiPrefs();
        auto num = [&] (const char* k, juce::Slider& s) { const auto key = prefKey (k); if (p.containsKey (key)) s.setValue (juce::jlimit (s.getMinimum(), s.getMaximum(), p.getDoubleValue (key)), juce::dontSendNotification); };
        auto id = [&] (const char* k, juce::ComboBox& b) { const auto key = prefKey (k); if (p.containsKey (key) && b.indexOfItemId (p.getIntValue (key)) >= 0) b.setSelectedId (p.getIntValue (key), juce::dontSendNotification); };
        num ("sens", sens); num ("strength", strength); num ("surround", surround); num ("weight", weight); num ("amount", amount); num ("residual", residual);
        id ("method", methodBox); id ("bands", bandsBox); id ("dir", dirBox); id ("scale", scaleBox);
        tab = juce::jlimit (0, (int) kTabCount - 1, p.getIntValue (prefKey ("tab"), kTabTouch)); lightTab();
        if (p.containsKey (prefKey ("multi"))) multiBtn.setToggleState (p.getBoolValue (prefKey ("multi")), juce::dontSendNotification);
        if (p.containsKey (prefKey ("link"))) linkBtn.setToggleState (p.getBoolValue (prefKey ("link")), juce::dontSendNotification);
        if (p.containsKey (prefKey ("roll"))) view.setRoll (p.getDoubleValue (prefKey ("roll")));
        if (p.containsKey (prefKey ("humHard"))) humPanel.setHardness (p.getDoubleValue (prefKey ("humHard")));
        const int sc = scaleBox.getSelectedId();
        if (sc == 6) view.setMel(); else { static const double w[] = { 0.0, 0.25, 0.5, 0.75, 1.0 }; view.setScale (w[juce::jlimit (0, 4, sc - 1)]); }
    }
    void saveControls()
    {
        auto& p = uiPrefs();
        p.setValue (prefKey ("sens"), sens.getValue()); p.setValue (prefKey ("strength"), strength.getValue()); p.setValue (prefKey ("surround"), surround.getValue()); p.setValue (prefKey ("weight"), weight.getValue());
        p.setValue (prefKey ("amount"), amount.getValue()); p.setValue (prefKey ("residual"), residual.getValue());
        p.setValue (prefKey ("method"), methodBox.getSelectedId()); p.setValue (prefKey ("bands"), bandsBox.getSelectedId()); p.setValue (prefKey ("dir"), dirBox.getSelectedId());
        p.setValue (prefKey ("scale"), scaleBox.getSelectedId()); p.setValue (prefKey ("tab"), tab);
        p.setValue (prefKey ("multi"), multiBtn.getToggleState()); p.setValue (prefKey ("link"), linkBtn.getToggleState()); p.setValue (prefKey ("roll"), view.rollValue());
        p.setValue (prefKey ("humHard"), humPanel.hardness());
    }
    double seconds() const { return (double) length / rate; }
    EditDef* edit() const { return app.project.findEdit (eid); }
    bool isPlayingNow() const { return app.isPlaying() && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == eid; }
    void tick()
    {
        const bool playing = isPlayingNow();
        const double pos = playing ? juce::jmax (0.0, app.playheadSeconds()) : -1.0;
        // (3.52.0: the picture moves its own playhead now, at every refresh of the screen - view.livePlayhead, set in the constructor)
        playBtn.setButtonText (playing ? "Stop" : "Play");                     // (the picture on the button turns into a stop square)
        // the page turns with the playhead: when it reaches the right edge of the page it was on, the next page comes (until the end of the edit)
        if (playing && ! loopBtn.getToggleState() && lastTickPos >= view.visT0() && lastTickPos < view.visT1()
            && pos >= view.visT1() - 0.01 * view.pageSpan() && view.visT1() < seconds() - 1.0e-6)
        {
            view.showFrom (view.visT1());
            useNextPage();                                                       // 3.36.0: straight to the sharp picture, when it was made ahead
        }
        lastTickPos = pos;
        if (playing) prepareNextPage();                                          // 3.36.0: (returns at once when there is nothing to do)
    }
    struct Ticker : juce::Timer { NoiseModeDialog* owner = nullptr; void timerCallback() override { if (owner != nullptr) owner->tick(); } } ticker;
    bool consonantMethod() const { return methodBox.getSelectedId() == 3; }
    bool lookingAcross() const { return dirBox.getSelectedId() != 2 || consonantMethod(); }
    void updateSurround() { view.setSurround (built && view.hasSelection() && ! consonantMethod(), surround.getValue(), dirBox.getSelectedId() - 1, dirBox.getSelectedId() != 2 ? weight.getValue() / 100.0 : 0.5); }
    void refreshControls()
    {
        for (auto* c : tabControls (tab)) c->setVisible (true);                    // (the rules below hide what the chosen method does not use)
        updateSurround();
        const bool ready = built && ! running;
        if (cur != nullptr)                                                       // 4.2.21: the channels in the picture
        {
            const auto m = picMask (*cur); const int on = pictureChannelCount (m), n = (int) m.size();
            chanBtn.setVisible (n > 1);                                            // (resized() below places it)
            chanBtn.setEnabled (ready && ! pyramidBusy);
            chanBtn.setButtonText (on >= n ? "Channels: all " + juce::String (n) : "Channels: " + juce::String (on) + " of " + juce::String (n));
            if (on >= n) chanBtn.removeColour (juce::TextButton::buttonColourId); else chanBtn.setColour (juce::TextButton::buttonColourId, theme::accent);
        }
        const bool cons = consonantMethod();
        const bool att = methodBox.getSelectedId() == 1 || cons;
        for (auto* c : std::initializer_list<juce::Component*> { &dirBox, &surround, &surroundCap }) c->setVisible (! cons);      // a stray consonant: always the sound before / after, its own search length
        weightCap.setText (cons ? "Side (50 = auto)" : "Before <-> After", juce::dontSendNotification);
        bandsBox.setVisible (att); multiBtn.setVisible (att); linkBtn.setVisible (att);
        weight.setVisible (lookingAcross()); weightCap.setVisible (lookingAcross());
        for (auto* b : { &sideL, &sideC, &sideR }) b->setVisible (lookingAcross());               // 3.33.0: L C R go with the slider
        for (int t = 0; t < kTabCount; ++t) if (t != tab) for (auto* c : tabControls (t)) c->setVisible (false);      // only the tab that is showing
        for (auto* b : std::initializer_list<juce::Button*> { &startBtn, &rewBtn, &playBtn, &fwdBtn, &endBtn, &loopBtn, &bandBtn }) b->setEnabled (ready);
        clock.setEnabled (ready);
        gainBtn.setEnabled (ready && view.hasSelection()); retouchBtn.setEnabled (ready && view.hasSelection()); declickBtn.setEnabled (ready);
        learnBtn.setEnabled (ready && view.hasSelection()); denoiseBtn.setEnabled (ready && view.hasSelection() && haveRoomTone());
        dehumBtn.setEnabled (ready && humPanel.anyOn()); humPanel.setReady (ready, view.hasSelection());                     // 3.44.0
        revertBtn.setEnabled (ready && ! steps.empty()); finishBtn.setEnabled (ready && ! steps.empty());
        roomCap.setText (roomShortText(), juce::dontSendNotification); roomCap.setTooltip (roomText());
        refreshConsonantList();                                                  // 3.36.0: the Consonants tab
        const bool canCopy = ready && view.hasSelection();
        copyBtn.setEnabled (canCopy); copyMoveBtn.setEnabled (canCopy); boxLevelBtn.setEnabled (canCopy);      // (4.2.25: the consonant in the box quieter / louder)
        const bool haveCons = selectedConsonant() != nullptr;
        consBox.setEnabled (! consList.empty()); renameBtn.setEnabled (haveCons); forgetBtn.setEnabled (haveCons);
        pasteBtn.setEnabled (ready && haveCons);
        const bool adj = built && (lastIsPaste() || (running && pasteRunning));
        for (auto* b : { &nudgeL5, &nudgeL1, &nudgeR1, &nudgeR5 }) b->setEnabled (adj);
        nudgeRead.setText (nudgeText(), juce::dontSendNotification);
        juce::String t;
        if (view.hasSelection()) t << (view.boxCount() > 1 ? "Selected: " + juce::String (view.boxCount()) + " boxes, " : juce::String ("Box: ")) << specTime (view.selT0(), 2) << " - " << specTime (view.selT1(), 2) << ", " << (int) view.selF0() << " - " << (int) view.selF1() << " Hz.  ";
        t << juce::String ((int) steps.size()) << " fix(es) not yet written back";
        info.setText (t, juce::dontSendNotification);
        resized();                                                               // (what is shown decides how the controls are packed)
    }
    // ---- the picture: the pyramid (built once), slices of it for what is in view, and the sharp picture of a zoomed-in view read from the files
    /** 'again' (4.2.21): the picture there was is made anew - other channels were chosen: the view, the selection and the fixes stay. */
    void buildPicture (bool again = false)
    {
        auto py = std::make_shared<SpectralPyramid>(); auto parts = cur; const double sr = rate; const double secs = seconds();
        if (! again) pyramid = py;                                               // (again: the one there is shows until the new one is made - it is not touched meanwhile)
        pyramidAside = again;
        const auto mask = picMask (*parts); const int inCount = pictureChannelCount (mask);     // 4.2.21: only the tracks in the picture are read
        const juce::String names = inCount < (int) mask.size() ? pictureChannelsText (mask, juce::StringArray (parts->names.data(), (int) parts->names.size())) : juce::String();
        status.setText ("Building the picture of the whole edit (" + juce::String (secs / 60.0, 1) + " min, " + (names.isNotEmpty() ? names : juce::String ((int) parts->ids.size()) + " tracks") + ")... you can wait, or close and come back.", juce::dontSendNotification);
        juce::Component::SafePointer<NoiseModeDialog> self (this);
        pyramidBusy = true;
        runJob ([py, parts, sr, secs, mask, inCount] (AudioJob& j) -> juce::String
                {
                    if (parts->ids.empty()) return "There is no audio in this edit.";
                    const auto t = juce::Time::getHighResolutionTicks();
                    py->setUp (sr, secs);
                    // 4.10.0: on as many threads as the role allows (it was one: 220 s for 42 tracks of 12 minutes) - the edit cut into stretches
                    // of time, each stretch's every track read and analysed by one thread with files of its own (SpectralPyramid::addTracks)
                    std::vector<int> in;
                    for (size_t i = 0; i < parts->parts.size(); ++i) if (mask[i] != 0) in.push_back ((int) i);
                    int threads = 1;
                    {
                        const workers::Busy named ("Noise mode's picture of the whole edit", 0);
                        const auto err = py->addTracks ((int) in.size(), [&parts, &in]
                        {
                            auto cache = std::make_shared<ReaderCache>();
                            return [&parts, &in, cache] (int t, juce::int64 start, int n, float* dst) { readTrackMix (parts->parts[(size_t) in[(size_t) t]], start, n, dst, cache.get()); };
                        }, [&j] (float p) { j.setProgress (p); }, [&j] { return j.cancelled(); }, &threads);
                        if (err.isNotEmpty()) return err;
                    }
                    py->settle();
                    workers::logTiming ("Noise mode's picture of the whole edit (" + juce::String (inCount) + " of " + juce::String ((int) parts->parts.size()) + " tracks x " + juce::String (secs / 60.0, 1) + " min)",
                                        threads, "built in " + workers::secondsSince (t));
                    return {};
                },
                [self, py, again, names] (const juce::String& err)
                {
                    if (self == nullptr) return;
                    self->pyramidBusy = false; self->pyramidAside = false;
                    if (err.isNotEmpty()) { self->status.setText (err, juce::dontSendNotification); self->refreshControls(); return; }
                    self->pyramid = py;
                    self->built = true;
                    self->sliceForView();
                    if (again)                                                   // (4.2.21: the sharp picture too is of the channels chosen now)
                    {
                        self->view.invalidateDetail();
                        self->status.setText ("The picture is now made from " + (names.isNotEmpty() ? names : juce::String ("every track")) + ". Every track is still heard, and a fix still goes to every track.", juce::dontSendNotification);
                        self->refreshControls();
                        return;
                    }
                    self->status.setText (juce::String (names.isNotEmpty() ? "The picture is made from " + names + " - the Channels button; every track is heard, and a fix goes to every track. " : juce::String()) + "Ready. Space plays from the red playhead (or the left of the page) to the end of the edit, and the page turns by itself (arrows zoom: right / left in time, down / up in pitch; click the ruler to place the playhead, drag it to move, double-click it for the whole edit). "
                                          "Draw a box and press G (gain), R (ReTouch), D (de-click) or N (denoise, with the project's room tone - or draw a box over room only and press L first). Each fix goes into the edit at once; Undo takes it off; Write back keeps them.", juce::dontSendNotification);
                    self->refreshControls();
                });
    }
    /** The quick picture for what is in view: a slice of the best level of the pyramid (the whole picture is far too big to hand over at once). */
    void sliceForView()
    {
        if ((pyramidBusy && ! pyramidAside) || pyramid == nullptr || ! pyramid->valid()) return;         // (busy first: while the job builds the pyramid its levels are being filled - 4.2.21: unless it builds a new one beside it)
        const double t0 = juce::jmax (0.0, view.visT0()), t1 = juce::jmin (seconds(), view.visT1());
        if (t1 <= t0) return;
        double a = 0.0, b = 0.0;
        auto s = pyramid->slice (t0, t1, 2400, a, b);
        view.setDataRange (std::move (s), a, b, seconds());
    }
    /** Makes the quick picture again over [t0, t1] seconds (after a fix): the frames of that stretch, every track, read from the pieces as they are now. */
    void refreshPicture (double t0, double t1)
    {
        if (pyramid == nullptr || ! pyramid->valid()) return;
        auto py = pyramid; auto parts = cur;
        const int f0 = juce::jmax (0, py->frameAt (t0 - 1.0)), f1 = juce::jmin (py->levels[0].frames, py->frameAt (t1 + 1.0) + 1);
        pyramidBusy = true;
        juce::Component::SafePointer<NoiseModeDialog> self (this);
        const auto mask = picMask (*parts);                                         // (4.2.21: of the channels in the picture)
        runJob ([py, parts, f0, f1, mask] (AudioJob& j) -> juce::String            // (the quick picture: the frames of the stretch, and a second either side)
                {
                    ReaderCache cache;
                    bool first = true;
                    for (size_t i = 0; i < parts->parts.size(); ++i)
                    {
                        if (mask[i] == 0) continue;
                        const auto& pp = parts->parts[i];
                        if (! py->addTrack (f0, f1, [&pp, &cache] (juce::int64 start, int n, float* dst) { readTrackMix (pp, start, n, dst, &cache); }, first, [&j] { return j.cancelled(); })) return "Cancelled.";
                        first = false;
                    }
                    py->settle (f0, f1);
                    return {};
                },
                [self, t0, t1] (const juce::String&)
                {
                    if (self == nullptr) return;
                    self->pyramidBusy = false;
                    self->sliceForView();
                    self->view.invalidateDetailRange (t0 - 0.05, t1 + 0.05);             // 3.38.0: the sharp picture only where the sound changed (and its cross-fades)
                    self->refreshControls();
                    self->followPending();                                   // (3.36.0: nudges / a level change pressed while the paste was being made)
                });
        refreshControls();                                                   // (the fixes and Undo wait until the picture is made again)
    }
    /** Whether the sharp picture of 'rq' may be made: not zoomed far out (the quick picture is all there is then - the sharp one would read the whole edit), and not
        too much to read into memory (36 tracks of 3 minutes at 96 kHz were 2.5 GB: a long view of many tracks is left to the quick picture). */
    bool sharpAllowed (const PictureRequest& rq) const
    {
        if (cur == nullptr || rq.w <= 0 || rq.t1 - rq.t0 > kDetailMaxSeconds) return false;
        const double samples = (rq.t1 - rq.t0 + 1.0) * rate * (double) pictureChannelCount (picMask (*cur));     // (4.2.21: only the tracks in the picture are read)
        return samples * sizeof (float) <= 512.0 * 1024.0 * 1024.0;
    }
    /** The sharp picture of one request, every track read from the pieces as they are (on a thread of its own); nothing if it was called off. */
    static std::shared_ptr<DetailPicture> renderSharp (const std::shared_ptr<TrackParts>& parts, const PictureRequest& rq, double sr, const std::shared_ptr<std::atomic<bool>>& cancel,
                                                       const std::vector<char>& mask)
    {
        // 3.38.0: only the stretch the columns asked for need (all of them, or the part out of date): a whole analysis window and a little more either side
        const int W = juce::jmax (1, rq.w); const double pxSec = (rq.t1 - rq.t0) / (double) W;
        const int c0 = juce::jlimit (0, W, rq.c0), c1 = rq.c1 < 0 ? W : juce::jlimit (c0, W, rq.c1);
        const juce::int64 A0 = picture::firstColumn (rq.t0, rq.t1, W);
        const double margin = picture::reach (sr, rq.t0, rq.t1, W, rq.opt) + 4.0 * pxSec + 0.05;
        const juce::int64 s0 = juce::jmax<juce::int64> (0, (juce::int64) std::floor (((double) (A0 + c0) * pxSec - margin) * sr));
        const juce::int64 s1 = juce::jmax (s0, (juce::int64) std::ceil (((double) (A0 + c1) * pxSec + margin) * sr));
        std::vector<std::vector<float>> tracks;                                  // (4.2.21: the tracks in the picture - the others are not read)
        ReaderCache cache;
        for (size_t i = 0; i < parts->parts.size(); ++i)
        {
            if (i < mask.size() && mask[i] == 0) continue;
            if (cancel->load()) return nullptr;                                  // (a newer view, or the window closed: let go before reading more)
            tracks.emplace_back ((size_t) juce::jmax<juce::int64> (0, s1 - s0), 0.0f);
            readTrackMix (parts->parts[i], s0, s1 - s0, tracks.back().data(), &cache);
        }
        picture::RenderPart part; part.firstSample = s0; part.c0 = rq.c0; part.c1 = rq.c1;
        auto pic = picture::render (tracks, sr, rq.t0, rq.t1, rq.w, rq.h, rq.axis, rq.opt, [cancel] { return cancel->load(); }, {}, part);
        pic.id = rq.id;
        if (cancel->load()) return nullptr;
        return std::make_shared<DetailPicture> (std::move (pic));
    }
    void startDetail (const PictureRequest& rq)
    {
        if (! built || cur == nullptr || ! sharpAllowed (rq)) return;
        if (detailCancel != nullptr) detailCancel->store (true);
        if (aheadBusy != nullptr && aheadBusy->load() && aheadMaking == audioGen && sameRequest (aheadRq, rq))
        {
            adoptAhead = true; return;                                           // (3.36.0: the page turned before its picture made ahead was ready: that one is shown when it is)
        }
        adoptAhead = false;
        auto cancel = std::make_shared<std::atomic<bool>> (false); detailCancel = cancel;
        auto parts = cur; const double sr = rate; juce::Component::SafePointer<NoiseModeDialog> self (this);
        const auto mask = picMask (*parts);
        std::thread ([parts, rq, sr, cancel, self, mask]
        {
            try                                                                  // (nothing may escape a thread: out of memory leaves the quick picture, nothing worse)
            {
                if (auto p = renderSharp (parts, rq, sr, cancel, mask))
                    juce::MessageManager::callAsync ([self, p] { if (self != nullptr) self->view.setDetail (std::move (*p)); });
            }
            catch (...) {}
        }).detach();
    }
    // ---- 3.36.0: while it plays through the pages, the NEXT page's sharp picture is made as soon as the page in view has its own, so the page turns straight
    //      to it (it used to show the quick picture for a second or so first). Made again if the view changes; thrown away when a fix changes the audio.
    void prepareNextPage()
    {
        if (! built || cur == nullptr || ! isPlayingNow() || loopBtn.getToggleState()) return;
        if (view.visT1() >= seconds() - 1.0e-6) return;                           // (the last page)
        const auto rq = view.requestForPage (view.visT1());
        if (aheadBusy != nullptr && aheadBusy->load())                            // (one at a time: one for a page no longer next - zoomed meanwhile - is called off)
        {
            if (! adoptAhead && aheadCancel != nullptr && (aheadMaking != audioGen || ! sameRequest (aheadRq, rq))) aheadCancel->store (true);
            return;
        }
        if (running || pyramidBusy || ! view.detailShowing()) return;            // (the page in view first: its own sharp picture, and any fix and its picture)
        if (! sharpAllowed (rq)) return;
        if (ahead != nullptr && aheadGen == audioGen && sameRequest (aheadRq, rq)) return;     // (made already)
        auto cancel = std::make_shared<std::atomic<bool>> (false); aheadCancel = cancel;
        auto busy = std::make_shared<std::atomic<bool>> (true); aheadBusy = busy;
        ahead.reset(); aheadRq = rq; aheadMaking = audioGen;
        auto parts = cur; const double sr = rate; juce::Component::SafePointer<NoiseModeDialog> self (this);
        const auto mask = picMask (*parts);
        std::thread ([parts, rq, sr, cancel, busy, self, mask]
        {
            std::shared_ptr<DetailPicture> p;
            try { p = renderSharp (parts, rq, sr, cancel, mask); } catch (...) {}
            juce::MessageManager::callAsync ([self, p, rq, busy]
            {
                busy->store (false);                                             // (here, so the next is not begun before this one is in place)
                if (self != nullptr) self->aheadDone (p, rq);
            });
        }).detach();
    }
    void aheadDone (const std::shared_ptr<DetailPicture>& p, const PictureRequest& rq)
    {
        const bool adopt = adoptAhead; adoptAhead = false;
        const bool good = p != nullptr && aheadMaking == audioGen && sameRequest (aheadRq, rq);   // (not called off, and no fix it hears has changed the audio meanwhile)
        if (good) { ahead = p; aheadGen = audioGen; aheadOpt = rq.opt; }
        if (adopt)                                                               // (the page in view is waiting for it)
        {
            if (good && view.takeReadyDetail (*p, rq.opt)) ahead.reset();
            else view.invalidateDetail();                                        // (its own, then)
        }
    }
    static bool sameRequest (const PictureRequest& a, const PictureRequest& b)
    {
        return a.w == b.w && a.h == b.h && std::abs (a.t0 - b.t0) < 1.0e-9 && std::abs (a.t1 - b.t1) < 1.0e-9 && a.axis.same (b.axis)
            && a.opt.reassign == b.opt.reassign && std::abs (a.opt.detail - b.opt.detail) < 1.0e-9 && std::abs (a.opt.reduceAboveSec - b.opt.reduceAboveSec) < 1.0e-9;
    }
    /** The page has just turned: its sharp picture, if it was made ahead (and is still right for it). */
    void useNextPage()
    {
        if (ahead != nullptr && aheadGen == audioGen && view.takeReadyDetail (*ahead, aheadOpt)) ahead.reset();
        else if (aheadBusy != nullptr && aheadBusy->load() && aheadMaking == audioGen && sameRequest (aheadRq, view.requestForPage (view.visT0())))
            adoptAhead = true;                                                   // (not ready yet: it carries on, and is shown when it is)
    }
    /** The audio changed between t0 and t1 seconds (a fix went in or came out): a page made ahead that the change reaches shows what it was, so it goes.
        3.38.0: one it does not reach (a fix on the page in view, away from its end) stays, and one being made carries on. */
    void audioChanged (double t0, double t1)
    {
        const int was = audioGen++;
        const double r = aheadRq.w > 0 ? picture::reach (rate, aheadRq.t0, aheadRq.t1, aheadRq.w, aheadRq.opt) + 0.05 : 0.0;
        if (aheadRq.w > 0 && (t1 + r < aheadRq.t0 || t0 - r > aheadRq.t1))
        {
            if (ahead != nullptr && aheadGen == was) aheadGen = audioGen;
            if (aheadMaking == was) aheadMaking = audioGen;
            return;
        }
        ahead.reset(); adoptAhead = false;
        if (aheadCancel != nullptr) aheadCancel->store (true);
    }
    void openSpectroSettings()
    {
        juce::Component::SafePointer<NoiseModeDialog> self (this);
        launchDialog (std::make_unique<SpectroSettingsDialog> (view.settings(), [self] (const SpectroSettings& n)
        {
            if (self == nullptr) return;
            self->view.setSettings (n); n.save (gSpecPrefs);
            if (gSpecPrefs != nullptr) gSpecPrefs->saveIfNeeded();
        }), "Spectrogram settings", this);
    }
    // ---- playing: from the playhead to the end of the whole edit (the page turns with it); Loop repeats the page in view
    /** Where the playhead is: the running one, else where Play would start. */
    double transportPos() const { return isPlayingNow() ? juce::jmax (0.0, app.playheadSeconds()) : view.startPoint(); }
    void playRange (double from)
    {
        const bool loop = loopBtn.getToggleState();
        from = juce::jlimit (0.0, seconds(), from);
        if (loop) { if (from < view.visT0() || from >= view.visT1()) from = view.visT0(); }
        else if (from >= seconds() - 0.01) { from = 0.0; view.placeCue (0.0); view.showTime (0.0); }        // (nothing left to play from the very end: start again)
        lastPlayTo = loop ? juce::jmin (seconds(), view.visT1()) : seconds();
        lastTickPos = from;
        const auto err = playEditHere (from, lastPlayTo, loop);
        if (err.isNotEmpty()) status.setText (err, juce::dontSendNotification);
    }
    void playPressed() { if (! built || running) return; app.stopPlayback(); playRange (view.startPoint()); }
    // ---- 4.2.25: Play band (asked for on 18 December 2026: "a button that plays just the audio at the frequencies selected ... Anything above or below
    //      will not be played") - while the button is lit, every play from this window is heard through the box's pitch range only
    //      (AudioEngine::setNextPlayBand); the band follows the box while it plays. Only what is heard: the edit and the fixes are not touched.
    bool bandOn() const { return bandBtn.getToggleState() && view.hasSelection() && view.selF1() > view.selF0(); }
    juce::String playEditHere (double from, double to, bool loop)
    {
        if (bandOn()) app.engine.setNextPlayBand (view.selF0(), view.selF1());
        const auto err = app.playEdit (eid, from, to, loop);
        app.engine.setNextPlayBand (0.0, 0.0);                             // (a band that no play took - nothing started - is not left for whatever plays next)
        return err;
    }
    void bandPressed()
    {
        if (! built || running) { bandBtn.setToggleState (false, juce::dontSendNotification); return; }
        if (bandBtn.getToggleState() && ! view.hasSelection())
        {
            bandBtn.setToggleState (false, juce::dontSendNotification);
            status.setText ("Draw a box first: Play band plays only the pitch range of the box (from its bottom edge to its top edge).", juce::dontSendNotification);
            return;
        }
        if (bandBtn.getToggleState())
        {
            const double pos = isPlayingNow() ? juce::jmax (0.0, app.playheadSeconds()) : view.startPoint();
            app.stopPlayback(); playRange (pos);
            status.setText ("PLAY BAND: only " + juce::String ((int) std::lround (view.selF0())) + " - " + juce::String ((int) std::lround (view.selF1()))
                            + " Hz is heard. Drag the box and the band follows; press Play band again (or F) for the whole sound.", juce::dontSendNotification);
        }
        else
        {
            if (isPlayingNow()) { const double pos = juce::jmax (0.0, app.playheadSeconds()); app.stopPlayback(); playRange (pos); }
            status.setText ("Play band is off: the whole sound is played.", juce::dontSendNotification);
        }
    }
    /** The playhead goes to t (the page turns to show it); if it was playing it carries on from there. */
    void goTo (double t)
    {
        if (! built || running) return;
        t = juce::jlimit (0.0, seconds(), t);
        const bool wasPlaying = isPlayingNow();
        view.placeCue (t); view.showTime (t);
        if (wasPlaying)
        {
            app.stopPlayback();
            if (t < seconds() - 0.01) playRange (t);
        }
        clock.setPosition (t);
    }
    void jumpBy (double seconds_) { goTo (transportPos() + seconds_); }
    /** The edit changed under a running playback (a fix went in or came out): it starts again from where it was. */
    void restartIfPlaying()
    {
        if (! isPlayingNow()) return;
        const double pos = app.playheadSeconds();
        app.stopPlayback();
        if (loopBtn.getToggleState()) { const auto err = playEditHere (view.startPoint(), lastPlayTo, true); if (err.isNotEmpty()) status.setText (err, juce::dontSendNotification); }
        else if (pos < lastPlayTo) { const auto err = playEditHere (pos, lastPlayTo, false); if (err.isNotEmpty()) status.setText (err, juce::dontSendNotification); }
    }
    // ---- the fixes: each is made on the job thread from the pieces as they are now, then put into the edit (the next one works on the result)
    using Prepare = std::function<juce::String (const std::vector<EditRegion>& regions, std::vector<RegionJob>& jobs, AudioJob& j)>;
    void runFix (const juce::String& label, const juce::String& suffix, double t0, double t1, Prepare prepare, std::shared_ptr<const RepairOp> paste = nullptr)
    {
        auto* e = edit(); if (e == nullptr || running || ! built) return;
        pasteRunning = paste != nullptr;
        auto regions = std::make_shared<std::vector<EditRegion>> (e->regions);
        auto jobs = std::make_shared<std::vector<RegionJob>>();
        status.setText (label + "...", juce::dontSendNotification);
        juce::Component::SafePointer<NoiseModeDialog> self (this);
        refreshControls();
        for (auto* b : { &gainBtn, &retouchBtn, &declickBtn, &learnBtn, &denoiseBtn, &dehumBtn, &revertBtn, &finishBtn, &copyBtn, &copyMoveBtn, &pasteBtn, &boxLevelBtn }) b->setEnabled (false);
        runJob ([regions, jobs, prepare] (AudioJob& j) { return prepare (*regions, *jobs, j); },
                [self, regions, jobs, label, suffix, t0, t1, paste] (const juce::String& err)
                {
                    if (self == nullptr) return;
                    self->pasteRunning = false;
                    auto note = self->nextNote; self->nextNote.clear();
                    if (self->denoiseLeft != nullptr)                            // 4.2.24: a denoise that left tracks out says which, first (the job is over: nothing writes to the list now)
                    {
                        if (err.isEmpty()) if (const auto warn = denoiseLeftOutText (*self->denoiseLeft); warn.isNotEmpty()) note = warn + "  ";
                        self->denoiseLeft.reset();
                    }
                    auto deleteFiles = [jobs] { for (auto& rj : *jobs) for (auto& r : rj.results) r.file.deleteFile(); jobs->clear(); };
                    if (err.isNotEmpty()) { deleteFiles(); self->status.setText (err, juce::dontSendNotification); self->refreshControls(); return; }
                    auto* ed = self->edit();
                    if (ed == nullptr) { deleteFiles(); return; }
                    Step st; st.before = ed->regions; st.jobs = std::move (*jobs); st.label = label; st.t0 = t0; st.t1 = t1;
                    if (paste != nullptr) { st.paste = true; st.pasteOp = *paste; }
                    if (! applyRegionJobs (*ed, st.before, st.jobs, suffix))
                    {
                        ed->regions = st.before; for (auto& rj : st.jobs) for (auto& r : rj.results) r.file.deleteFile();
                        self->status.setText ("The fix could not be put into the edit (" + gApplyWhy + ").", juce::dontSendNotification); self->refreshControls(); return;
                    }
                    self->steps.push_back (std::move (st));
                    self->audioChanged (t0, t1);                                 // 3.36.0
                    self->app.project.changed();
                    self->cur = std::make_shared<TrackParts> (buildTrackParts (*ed, 0, self->length, self->only));
                    self->restartIfPlaying();
                    self->status.setText (note + label + " done and in the edit (" + juce::String ((int) self->steps.size()) + " fix(es) not yet written back). Play to listen; Undo takes it off; Write back to clip keeps it."
                                          + (paste != nullptr ? juce::String (" Comma and full stop nudge it (1 ms; with Shift 5 ms); Level changes how loud it goes in.") : juce::String()), juce::dontSendNotification);
                    self->refreshControls();
                    self->refreshPicture (t0, t1);
                },
                [jobs] (const juce::String&) { for (auto& rj : *jobs) for (auto& r : rj.results) r.file.deleteFile(); jobs->clear(); });   // (the window was closed meanwhile: its new files go)
    }
    /** 3.29.0: one change per rectangle of the selection (a selection made of several boxes, or a box with parts taken out), each with the same settings and its
        own time span and pitch range. No selection: one change over the whole stretch (De-click). */
    std::vector<RepairOp> opsForSelection (FixSpec spec) const
    {
        std::vector<RepairOp> ops;
        if (! view.hasSelection()) { ops.push_back ({ spec, 0, length }); return ops; }
        if (spec.kind == FixSpec::Kind::Declick || (spec.kind == FixSpec::Kind::Dehum && ! view.brushed()))     // (3.44.0: De-hum takes its own tones, whatever the box's pitch range; a brush shape keeps its mask)
        {   // 3.30.1: De-click pays no heed to pitch: one change per stretch of time (rectangles stacked in pitch over one stretch used to de-click it once each,
            // and the lost samples found for both were put back twice)
            for (auto& sp : view.selectionSpans()) ops.push_back ({ spec, (juce::int64) std::llround (sp.first * rate), (juce::int64) std::llround (sp.second * rate) });
            return ops;
        }
        // 3.30.1: "a box round a click" is decided from the whole shape drawn, not from each rectangle (a sliver left by a cut-out is no click box)
        const bool clickBox = ! view.brushed() && audioops::findsLost (spec, rate, (juce::int64) std::llround (view.selT0() * rate), (juce::int64) std::llround (view.selT1() * rate));
        for (auto& r : clickBox ? view.hardParts() : view.selectionParts())     // (3.33.0: a rectangle, or a piece of a brush shape with its mask; 3.34.0: or feathered - a box round a click is mended exactly)
        {
            auto sp = spec; sp.f0 = r.f0; sp.f1 = r.f1; sp.mask = r.mask; sp.maskLead = (juce::int64) std::llround (r.lead * rate);
            if (! clickBox) { sp.lostKnown = true; sp.lost.clear(); }
            ops.push_back ({ sp, (juce::int64) std::llround (r.t0 * rate), (juce::int64) std::llround (r.t1 * rate) });
        }
        return ops;
    }
    static juce::int64 opsStart (const std::vector<RepairOp>& ops) { juce::int64 v = ops.empty() ? 0 : ops.front().t0; for (auto& o : ops) v = juce::jmin (v, o.t0); return v; }
    static juce::int64 opsEnd (const std::vector<RepairOp>& ops) { juce::int64 v = ops.empty() ? 0 : ops.front().t1; for (auto& o : ops) v = juce::jmax (v, o.t1); return v; }
    FixSpec repairSpec (bool declick) const
    {
        FixSpec spec;
        if (declick) { spec.kind = FixSpec::Kind::Declick; spec.sensitivity = sens.getValue(); return spec; }
        spec.kind = FixSpec::Kind::Patch; spec.f0 = view.selF0(); spec.f1 = view.selF1(); spec.sensitivity = sens.getValue();
        spec.repair.mode = methodBox.getSelectedId() == 2 ? RepairMode::Replace : RepairMode::Attenuate;
        spec.repair.consonant = consonantMethod();
        spec.repair.bands = bandsBox.getSelectedId(); spec.repair.multiRes = multiBtn.getToggleState(); spec.repair.linkChannels = linkBtn.getToggleState();
        spec.repair.strength = strength.getValue() / 100.0;
        spec.repair.direction = spec.repair.consonant ? RepairDirection::LeftRight : (RepairDirection) (dirBox.getSelectedId() - 1);
        spec.repair.contextPct = surround.getValue(); spec.repair.weighting = weight.getValue() / 100.0;
        return spec;
    }
    void retouch (bool declick, bool wholeAsked = false)
    {
        if (! declick && ! view.hasSelection()) return;
        if (declick && ! view.hasSelection() && ! wholeAsked) { askDeclickWhole(); return; }     // 3.38.1
        const auto ops = opsForSelection (repairSpec (declick));
        const juce::int64 t0 = opsStart (ops), t1 = opsEnd (ops);
        const auto folder = fixFolder; const double sr = rate; const auto len = length; const auto onlyT = only;
        runFix (declick ? "De-click" : "ReTouch", declick ? "declick" : "repair", (double) t0 / rate, (double) t1 / rate,
                [folder, sr, len, onlyT, ops] (const std::vector<EditRegion>& regions, std::vector<RegionJob>& jobs, AudioJob& j) { return prepareRepairJobs (folder, regions, 0, len, sr, ops, onlyT, jobs, j); });
    }
    /** 3.38.1: De-click with nothing selected goes through the whole piece on every track - a long job that cannot be stopped once it has started, and
        one D pressed by accident set it going - so it asks first. Enter and Escape are both Cancel, and no button takes the keyboard, so a key pressed by
        habit (Space to play, say) never starts it: only a click on "De-click the whole piece" does. */
    void askDeclickWhole()
    {
        if (! built || running || cur == nullptr) return;
        const int n = (int) cur->parts.size();
        const int secs = (int) std::lround (seconds());
        const juce::String len = secs >= 3600 ? juce::String (secs / 3600) + ":" + juce::String ((secs / 60) % 60).paddedLeft ('0', 2) + ":" + juce::String (secs % 60).paddedLeft ('0', 2)
                                              : juce::String (secs / 60) + ":" + juce::String (secs % 60).paddedLeft ('0', 2);
        auto* w = new juce::AlertWindow ("De-click the whole piece?",
                                         "Nothing is selected, so De-click would go through the whole piece (" + len + ") on "
                                             + (n == 1 ? juce::String ("its audio track") : "all " + juce::String (n) + " audio tracks")
                                             + ". That takes a long time, and it cannot be stopped once it has started.\n\n"
                                             "To de-click part of it, draw a box (or a Time selection) round that part first.",
                                         juce::MessageBoxIconType::WarningIcon, place::anchor (this));
        w->addButton ("De-click the whole piece", 1);                                   // (the action on the left, Cancel on the right - asked for on 5 November 2026)
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey), juce::KeyPress (juce::KeyPress::returnKey));
        for (auto* c : w->getChildren()) c->setWantsKeyboardFocus (false);
        juce::Component::SafePointer<NoiseModeDialog> self (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([self] (int r) { if (self != nullptr && r == 1) self->retouch (true, true); }), true);
    }
    /** G: the gain set in the panel applied to the selection (3.29.0: no pop-up - the slider sits in the panel), straight into the edit. */
    void applyGain()
    {
        if (! built || running || ! view.hasSelection()) return;
        const double db = gainSlider.getValue();
        if (std::abs (db) < 0.05) { status.setText ("Gain 0 dB: nothing to change. Set the amount beside Gain first.", juce::dontSendNotification); return; }
        auto spec = repairSpec (false);
        spec.repair.mode = RepairMode::Gain; spec.repair.gainDb = db <= -59.95 ? -200.0 : db; spec.repair.strength = 1.0; spec.repair.consonant = false;
        const auto ops = opsForSelection (spec);
        const juce::int64 t0 = opsStart (ops), t1 = opsEnd (ops);
        const auto folder = fixFolder; const double sr = rate; const auto len = length; const auto onlyT = only;
        runFix ("Gain", "gain", (double) t0 / sr, (double) t1 / sr,
                [folder, sr, len, onlyT, ops] (const std::vector<EditRegion>& regions, std::vector<RegionJob>& jobs, AudioJob& j) { return prepareRepairJobs (folder, regions, 0, len, sr, ops, onlyT, jobs, j); });
    }
    /** 3.44.0: the box as the hum finder reads it - every track's mono mix over the selection's time span (the whole edit with no box), read from the pieces as they are now. */
    dehum::Source humSource (double& f0, double& f1) const
    {
        juce::int64 t0 = 0, t1 = length;
        if (view.hasSelection()) { t0 = (juce::int64) std::llround (view.selT0() * rate); t1 = (juce::int64) std::llround (view.selT1() * rate); }
        f0 = view.hasSelection() ? view.selF0() : 20.0; f1 = view.hasSelection() ? view.selF1() : rate * 0.5;
        auto parts = cur; auto cache = std::make_shared<ReaderCache>();
        dehum::Source src; src.channels = parts != nullptr ? (int) parts->parts.size() : 0; src.length = juce::jmax ((juce::int64) 0, t1 - t0);
        src.read = [parts, cache, t0] (int ch, juce::int64 at, int n, float* dst)
        {
            if (parts == nullptr || ch < 0 || ch >= (int) parts->parts.size()) return false;
            readTrackMix (parts->parts[(size_t) ch], t0 + at, n, dst, cache.get());
            return true;
        };
        return src;
    }
    /** H: looks for the hums in the box (on a job thread: it reads the files) and lists them in the De-hum tab. */
    void findHums()
    {
        if (! built || running || cur == nullptr) return;
        double f0 = 0.0, f1 = 0.0; auto src = humSource (f0, f1); const double sr = rate;
        const double secs = (double) src.length / sr;
        auto found = std::make_shared<dehum::Found>();
        status.setText ("Looking for hums in " + juce::String (secs, 1) + " s, " + juce::String ((int) f0) + " - " + juce::String ((int) f1) + " Hz...", juce::dontSendNotification);
        juce::Component::SafePointer<NoiseModeDialog> self (this);
        refreshControls();
        runJob ([src, sr, f0, f1, found] (AudioJob& j) -> juce::String { *found = dehum::find (src, sr, f0, f1, [&j] { return j.cancelled(); }); return {}; },
                [self, found, secs, f0, f1] (const juce::String& err)
                {
                    if (self == nullptr) return;
                    if (err.isNotEmpty()) { self->status.setText (err, juce::dontSendNotification); self->refreshControls(); return; }
                    self->humPanel.setHums (found->hums, found->note, secs, f0, f1);
                    self->status.setText (found->hums.empty() ? found->note : juce::String ((int) found->hums.size()) + (found->hums.size() == 1 ? " hum found" : " hums found") + " (loudest first). Untick what is music, then press De-hum: it goes straight into the edit; Undo takes it off.", juce::dontSendNotification);
                    self->refreshControls();
                });
    }
    /** A pitch typed in the De-hum tab (k < 0: Add; else the k-th hum's): measured in the box near what was typed, then listed. */
    void measureHum (int k, double hz)
    {
        if (! built || running || cur == nullptr || hz <= 0.0) return;
        double f0 = 0.0, f1 = 0.0; auto src = humSource (f0, f1); const double sr = rate;
        auto out = std::make_shared<dehum::Hum>();
        juce::Component::SafePointer<NoiseModeDialog> self (this);
        refreshControls();
        runJob ([src, sr, hz, out] (AudioJob& j) -> juce::String { *out = dehum::measureAt (src, sr, hz, juce::jmax (5.0, 0.02 * hz), [&j] { return j.cancelled(); }); return {}; },
                [self, out, k, hz] (const juce::String& err)
                {
                    if (self == nullptr) return;
                    if (err.isNotEmpty()) { self->status.setText (err, juce::dontSendNotification); self->refreshControls(); return; }
                    if (k < 0) self->humPanel.add (*out); else self->humPanel.set (k, *out);
                    self->status.setText (out->aboveDb > 0.0 ? juce::String (hz, 1) + " Hz typed: a steady tone at " + juce::String (out->hz, 1) + " Hz, " + out->loudness() + ". Ticked; press De-hum to take it out."
                                                             : juce::String (hz, 1) + " Hz typed: nothing steady stands out within 2 % of it, so exactly that pitch is taken out.", juce::dontSendNotification);
                    self->refreshControls();
                });
    }
    /** The De-hum button: the ticked hums taken out of the selection's stretches of time (the whole edit with no box - it asks first, as De-click does), straight into the edit. */
    void dehum (bool wholeAsked)
    {
        if (! built || running || cur == nullptr) return;
        if (! humPanel.anyOn()) { status.setText (humPanel.hasScanned() ? "No hum is ticked: tick one in the list, or add one by hand." : "Press Find hums (H) first: it lists the hums in the box for De-hum to take out.", juce::dontSendNotification); return; }
        if (! view.hasSelection() && ! wholeAsked) { askDehumWhole(); return; }
        FixSpec spec; spec.kind = FixSpec::Kind::Dehum; spec.hum = humPanel.params();
        spec.f0 = view.hasSelection() ? view.selF0() : 0.0; spec.f1 = view.hasSelection() ? view.selF1() : rate * 0.5;
        const auto ops = opsForSelection (spec);
        const juce::int64 t0 = opsStart (ops), t1 = opsEnd (ops);
        const auto folder = fixFolder; const double sr = rate; const auto len = length; const auto onlyT = only;
        nextNote = "De-hum: " + spec.hum.summary() + ". ";
        humPanel.setStatus ("Taken out: " + spec.hum.summary() + ". Undo takes it off; Find hums again shows what is left.");
        runFix ("De-hum", "dehum", (double) t0 / rate, (double) t1 / rate,
                [folder, sr, len, onlyT, ops] (const std::vector<EditRegion>& regions, std::vector<RegionJob>& jobs, AudioJob& j) { return prepareRepairJobs (folder, regions, 0, len, sr, ops, onlyT, jobs, j); });
    }
    /** De-hum with nothing selected goes through the whole piece on every track: it asks first, as De-click does (Enter and Escape are both Cancel). */
    void askDehumWhole()
    {
        if (! built || running || cur == nullptr) return;
        const int n = (int) cur->parts.size();
        const int secs = (int) std::lround (seconds());
        const juce::String len = secs >= 3600 ? juce::String (secs / 3600) + ":" + juce::String ((secs / 60) % 60).paddedLeft ('0', 2) + ":" + juce::String (secs % 60).paddedLeft ('0', 2)
                                              : juce::String (secs / 60) + ":" + juce::String (secs % 60).paddedLeft ('0', 2);
        auto* w = new juce::AlertWindow ("De-hum the whole piece?",
                                         "Nothing is selected, so De-hum would take " + humPanel.params().summary() + " out of the whole piece (" + len + ") on "
                                             + (n == 1 ? juce::String ("its audio track") : "all " + juce::String (n) + " audio tracks")
                                             + ". That takes a while, and it cannot be stopped once it has started.\n\n"
                                             "To de-hum part of it, draw a box (or a Time selection) round that part first.",
                                         juce::MessageBoxIconType::WarningIcon, place::anchor (this));
        w->addButton ("De-hum the whole piece", 1);                                     // (the action on the left, Cancel on the right)
        w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey), juce::KeyPress (juce::KeyPress::returnKey));
        for (auto* c : w->getChildren()) c->setWantsKeyboardFocus (false);
        juce::Component::SafePointer<NoiseModeDialog> self (this);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([self] (int r) { if (self != nullptr && r == 1) self->dehum (true); }), true);
    }
    bool haveRoomTone() const { return rtBoxT1 > rtBoxT0 || projectRT->valid(); }
    /** The same in a few words, for the little caption in the Denoise box (the full sentence is its tooltip). */
    juce::String roomSpanText() const
    {
        if (rtSpans.size() > 1) return juce::String ((int) rtSpans.size()) + " stretches, " + specTime (rtBoxT0, 2) + " - " + specTime (rtBoxT1, 2);
        return "box at " + specTime (rtBoxT0, 2) + " - " + specTime (rtBoxT1, 2);
    }
    juce::String roomShortText() const
    {
        if (rtBoxT1 > rtBoxT0) return "Room tone: " + roomSpanText() + (rtQuietest ? " (quietest moments)" : "");
        if (projectRT->valid()) return "Room tone: the project's";
        return "Room tone: none yet";
    }
    juce::String roomText() const
    {
        if (rtBoxT1 > rtBoxT0) return "Room tone: the " + roomSpanText() + (rtQuietest ? ", learned from its quietest moments (the notes left out)" : "");
        if (projectRT->valid()) return "Room tone: the project's (" + projectRT->source + ")";
        return "Room tone: none yet - draw a box over room only and press L, or use the edit window's Room tone button";
    }
    /** L: the box is the room tone (learned from the files under it when a denoise is made). 3.29.0: a selection of several boxes - every stretch of time it
        covers; with "quietest moments" ticked, from the quietest moments of them (a box with music in it). */
    void roomFromBox()
    {
        if (! built || running || ! view.hasSelection()) return;
        rtBoxT0 = view.selT0(); rtBoxT1 = view.selT1(); rtSpans = view.selectionSpans(); rtQuietest = quietBox.getToggleState();
        double total = 0.0; for (auto& sp : rtSpans) total += sp.second - sp.first;
        if (total < 0.5) { status.setText ("The room-tone box is too short: make it at least half a second long (a second or more is better).", juce::dontSendNotification); rtBoxT0 = rtBoxT1 = -1.0; rtSpans.clear(); refreshControls(); return; }     // (what learnDenoise needs: a shorter box was taken here, then refused at Write back)
        rtParts = cur;
        status.setText (roomText() + ". Now draw a box round the noise to take out and press Denoise (N).", juce::dontSendNotification);
        refreshControls();
    }
    /** N: the selection denoised - each rectangle's time span and pitch range, every track - with the room tone, straight into the edit. */
    void denoise()
    {
        if (! built || running || ! view.hasSelection() || ! haveRoomTone() || cur == nullptr) return;
        FixSpec spec; spec.kind = FixSpec::Kind::Denoise;
        spec.dn.amountDb = amount.getValue(); spec.dn.residualDb = residual.getValue(); spec.dn.quietest = rtBoxT1 > rtBoxT0 && rtQuietest;
        spec.dnBoxT0 = rtBoxT1 > rtBoxT0 ? rtBoxT0 : -1.0; spec.dnBoxT1 = rtBoxT1 > rtBoxT0 ? rtBoxT1 : -1.0;
        if (rtBoxT1 > rtBoxT0 && rtSpans.size() > 1) spec.dnSpans = rtSpans;
        const auto ops = opsForSelection (spec);
        const juce::int64 t0 = opsStart (ops), t1 = opsEnd (ops);
        const auto folder = fixFolder; const double sr = rate; const auto len = length; const auto onlyT = only; auto prt = projectRT;
        auto parts = rtBoxT1 > rtBoxT0 && rtParts != nullptr ? rtParts : cur;      // (the room-tone box is learned from the sound as it was when it was marked)
        auto left = std::make_shared<juce::StringArray>();                         // 4.2.24: the tracks left out - no audio under the room-tone box (filled by the job, read when it is done)
        denoiseLeft = left;
        runFix ("Denoise", "denoise", (double) t0 / rate, (double) t1 / rate,
                [folder, sr, len, onlyT, ops, parts, prt, left] (const std::vector<EditRegion>& regions, std::vector<RegionJob>& jobs, AudioJob& j)
                {
                    // the jobs are made (the files not yet): their room-tone profiles first, then the files
                    auto err = prepareRepairJobs (folder, regions, 0, len, sr, ops, onlyT, jobs, j, false);
                    if (err.isNotEmpty()) return err;
                    err = attachRoomTone (jobs, ops, regions, *parts, prt, sr, j, left.get());
                    if (err.isNotEmpty()) { for (auto& rj : jobs) for (auto& r : rj.results) r.file.deleteFile(); jobs.clear(); return err; }
                    return runRepairJobs (jobs, j);
                });
    }
    void revert()
    {
        if (edit() == nullptr || steps.empty() || running) return;
        if (humPanel.hasScanned()) humPanel.setStatus ("Undo: the sound is as it was before the last fix. Press Find hums again to see the hums as they are now.");     // (3.44.0: the list may be stale)
        const auto label = steps.back().label; const double t0 = steps.back().t0, t1 = steps.back().t1;
        takeOffLast();
        restartIfPlaying();
        status.setText (label + " taken off again (" + juce::String ((int) steps.size()) + " fix(es) left).", juce::dontSendNotification);
        refreshPicture (t0, t1);
    }
    /** The last fix taken off the edit (its files deleted), with nothing else: Undo, and a nudge of a pasted consonant (taken off, then put in again). */
    void takeOffLast()
    {
        auto* e = edit(); if (e == nullptr || steps.empty()) return;
        auto st = std::move (steps.back()); steps.pop_back();
        e->regions = st.before;
        binFiles (st.jobs);
        audioChanged (st.t0, st.t1);                                             // 3.36.0
        app.project.changed();
        cur = std::make_shared<TrackParts> (buildTrackParts (*e, 0, length, only));
        if (rtParts != nullptr)                                                 // the room-tone box marked on the sound of this fix: its files are gone, so the sound as it is now
        {
            bool gone = false;
            for (auto& tps : rtParts->parts) for (auto& pt : tps) for (auto& rj : st.jobs) for (auto& r : rj.results) gone = gone || pt.file == r.file;
            if (gone) rtParts = cur;
        }
    }

    // ---- 3.36.0: Consonants, as in the ReTouch window (the same kept list: wireConsonants). Copy / Copy and remove keep what the stray-consonant ReTouch takes
    //      out of the box - every track, every channel, read as the edit plays it (this window's fixes are already in the edit); Paste adds a kept one at the
    //      playhead, through every piece it reaches; the last paste is nudged, or its level changed, by taking it off and putting it in again ----
    void setupConsonants()
    {
        wireConsonants (cons, app);
        auto label = [this] (juce::Label& l, const juce::String& t, bool dim = false)
        {
            l.setText (t, juce::dontSendNotification); l.setColour (juce::Label::textColourId, dim ? theme::dimText : theme::text); l.setMinimumHorizontalScale (0.8f); addChildComponent (l);
        };
        label (consHint, "Draw the box round the consonant from about 2 kHz up, then Copy.", true);
        label (consCap, "Kept:"); label (levelCap, "Level"); label (nudgeCap, "Nudge");
        nudgeRead.setText ({}, juce::dontSendNotification); nudgeRead.setJustificationType (juce::Justification::centred); nudgeRead.setColour (juce::Label::textColourId, theme::text); addChildComponent (nudgeRead);
        nudgeRead.setTooltip ("How far the consonant just pasted has been nudged from where it was first put.");
        copyBtn.setTooltip ("Keeps the consonant in the box with the project: what the stray-consonant ReTouch would take out of it (the consonant itself, above the vowel and the room), "
                            "on EVERY track and every channel, each as that microphone heard it - nothing is mixed down. The audio here is not changed. "
                            "It can be pasted here, or in any ReTouch window of this project, today or weeks later (until you delete it).");
        copyMoveBtn.setTooltip ("For an early or late consonant: keeps it (as Copy consonant does) and takes it out here, as the stray-consonant ReTouch does at full strength. "
                                "Then click the time ruler where it should sound and press Paste here [P]: each track's own part of it goes back on that track.");
        renameBtn.setTooltip ("Gives the chosen consonant another name (t, s, sh, soft d ...).");
        forgetBtn.setTooltip ("Takes the chosen consonant off this project's list and deletes its audio. Fixes already made with it stay as they are.");
        pasteBtn.setTooltip ("Adds the chosen consonant on top of the sound, the start of the box it was copied from at the red playhead (click the time ruler to place it - a click on the picture "
                             "takes the box away). Each track gets its own part of it (a track it was not copied from gets nothing), across an edit point too. Like the other fixes: it is in the "
                             "edit at once, Undo takes it off, Write back to clip keeps it. Key: P");
        consBox.setTooltip ("The consonants kept with this project - the same list as the ReTouch windows' (Copy consonant adds one; Copy and remove adds one too). Paste uses the one chosen here.");
        consBox.onChange = [this]
        {
            const int i = consBox.getSelectedItemIndex();
            if (juce::isPositiveAndBelow (i, (int) consList.size())) consSel = consList[(size_t) i].id;
            refreshControls();
        };
        level.setSliderStyle (juce::Slider::LinearHorizontal); level.setRange (-24.0, 12.0, 0.5); level.setValue (0.0, juce::dontSendNotification); level.setScrollWheelEnabled (false);
        level.setTextBoxStyle (juce::Slider::TextBoxRight, false, 60, 22); level.setTextValueSuffix (" dB"); level.setDoubleClickReturnValue (true, 0.0);
        level.setTooltip ("How loud the consonant goes in, against how it was copied (0 dB = as it was). Changing it changes the consonant just pasted, too. Double-click for 0 dB.");
        level.onValueChange = [this] { if (! level.isMouseButtonDown()) levelChanged(); };
        level.onDragEnd = [this] { levelChanged(); };
        addChildComponent (level);
        auto nb = [this] (juce::TextButton& b, int ms, const juce::String& tip) { b.setTooltip (tip); b.onClick = [this, ms] { nudge (ms); }; b.setWantsKeyboardFocus (false); addChildComponent (b); };
        nb (nudgeL5, -5, "The consonant just pasted 5 ms earlier (Shift + comma)."); nb (nudgeL1, -1, "The consonant just pasted 1 ms earlier (comma).");
        nb (nudgeR1, 1, "The consonant just pasted 1 ms later (full stop)."); nb (nudgeR5, 5, "The consonant just pasted 5 ms later (Shift + full stop).");
        // 4.2.25: the consonant in the box quieter or louder (consonants::levelSpec)
        label (boxLevelCap, "In the box");
        boxLevel.setSliderStyle (juce::Slider::LinearHorizontal); boxLevel.setRange (consonants::kLevelMinDb, consonants::kLevelMaxDb, 0.5); boxLevel.setValue (-6.0, juce::dontSendNotification); boxLevel.setScrollWheelEnabled (false);
        boxLevel.setTextBoxStyle (juce::Slider::TextBoxRight, false, 60, 22); boxLevel.setTextValueSuffix (" dB"); boxLevel.setDoubleClickReturnValue (true, -6.0);
        boxLevel.setTooltip ("How much quieter (-) or louder (+) the consonant in the box becomes when you press Change its level. Only the consonant moves: the vowel and the room under it, and "
                            "everything else in the box, stay as they are. Double-click: -6 dB.");
        boxLevelBtn.setTooltip ("Makes the consonant in the box quieter or louder by the amount set, on EVERY track and channel, each by the same amount (an 's' that sticks out at the end of a phrase, say). "
                               "It is the consonant the stray-consonant ReTouch finds in the box - what Copy consonant would keep - put back at that level; the rest of the box is not touched "
                               "(Gain would turn the whole box down). Draw the box round the consonant from about 2 kHz up. Like the other fixes: Play to listen, Undo takes it off.");
        boxLevelBtn.onClick = [this] { changeConsonantLevel(); };
        addChildComponent (boxLevel); addChildComponent (boxLevelBtn); boxLevelBtn.setWantsKeyboardFocus (false);
        copyBtn.onClick = [this] { copyConsonant (false); };
        copyMoveBtn.onClick = [this] { copyConsonant (true); };
        renameBtn.onClick = [this] { renamePressed(); };
        forgetBtn.onClick = [this] { forgetPressed(); };
        pasteBtn.onClick = [this] { pasteConsonant(); };
        pasteBtn.setColour (juce::TextButton::buttonColourId, theme::accent);
        for (auto* c : std::initializer_list<juce::Component*> { &copyBtn, &copyMoveBtn, &renameBtn, &forgetBtn, &pasteBtn, &consBox }) { addChildComponent (c); c->setWantsKeyboardFocus (false); }
    }
    /** 4.2.25, as in the ReTouch window (RepairDialog::changeConsonantLevel): the consonant the stray-consonant ReTouch finds in the box, put back so many
        dB quieter or louder on every track (consonants::levelSpec) - one change over the whole box, in the edit at once like this window's other fixes. */
    void changeConsonantLevel()
    {
        if (! built || running || ! view.hasSelection() || cur == nullptr) return;
        const double db = boxLevel.getValue();
        if (std::abs (db) < 0.05) { status.setText ("0 dB changes nothing: set how much quieter (-) or louder (+) the consonant in the box should be.", juce::dontSendNotification); return; }
        const auto t0 = (juce::int64) std::llround (view.selT0() * rate), t1 = (juce::int64) std::llround (view.selT1() * rate);
        if (t1 - t0 < (juce::int64) (0.005 * rate)) { status.setText ("The box is too short to hold a consonant.", juce::dontSendNotification); return; }
        const auto spec = consonants::levelSpec (repairSpec (false), db);
        nextNote = "The consonant in the box is " + consonants::levelText (db) + " on every track; the rest of the box is as it was. ";
        const std::vector<RepairOp> ops { RepairOp { spec, t0, t1 } };
        const auto folder = fixFolder; const double sr = rate; const auto len = length; const auto onlyT = only;
        runFix ("Consonant " + consonants::levelText (db), "consonant", (double) t0 / sr, (double) t1 / sr,
                [folder, sr, len, onlyT, ops] (const std::vector<EditRegion>& regions, std::vector<RegionJob>& jobs, AudioJob& j) { return prepareRepairJobs (folder, regions, 0, len, sr, ops, onlyT, jobs, j); });
    }
    const ConsonantDef* selectedConsonant() const { for (auto& c : consList) if (c.id == consSel) return &c; return nullptr; }
    bool lastIsPaste() const { return ! steps.empty() && steps.back().paste; }
    juce::String nudgeText() const
    {
        if (! lastIsPaste() || steps.back().pasteOp.placed < 0) return {};
        const double ms = 1000.0 * (double) (steps.back().pasteOp.t0 - steps.back().pasteOp.placed) / rate;
        return (ms > 0.04 ? "+" : "") + juce::String (ms, std::abs (ms - std::round (ms)) < 0.05 ? 0 : 1) + " ms";
    }
    /** The list, from the project (made again only when the project's list has changed). */
    void refreshConsonantList()
    {
        if (! cons.consonantList) return;
        auto list = cons.consonantList();
        juce::String key; for (auto& c : list) key << c.id.toString() << c.name << c.from << ";";
        if (key == consListKey) return;
        consListKey = key; consList = std::move (list);
        consBox.clear (juce::dontSendNotification);
        for (int i = 0; i < (int) consList.size(); ++i) consBox.addItem (consList[(size_t) i].listText(), i + 1);
        int at = -1; for (int i = 0; i < (int) consList.size(); ++i) if (consList[(size_t) i].id == consSel) at = i;
        if (at < 0 && ! consList.empty()) { at = (int) consList.size() - 1; consSel = consList.back().id; }      // (none chosen yet: the newest)
        if (at >= 0) consBox.setSelectedItemIndex (at, juce::dontSendNotification);
        consBox.setTextWhenNothingSelected (consList.empty() ? "None kept yet: draw a box round a consonant and press Copy" : "Choose one");
    }
    static void askName (const juce::String& title, const juce::String& message, const juce::String& suggestion, std::function<void (const juce::String&)> done)
    {
        auto* aw = new juce::AlertWindow (title, message, juce::MessageBoxIconType::NoIcon, place::anchor());
        aw->addTextEditor ("n", suggestion);
        aw->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        aw->enterModalState (true, juce::ModalCallbackFunction::create ([aw, done] (int res)
        {
            const auto n = aw->getTextEditorContents ("n").trim();
            delete aw;
            if (res == 1 && n.isNotEmpty() && done) done (n);
        }));
    }
    /** Copy (and remove): on a job thread, every track's channels round the box are read as the edit plays them, and the stray-consonant ReTouch's difference
        kept (consonants::extract). Then it is named (Copy), or named "moved" and taken out here like the ReTouch (Copy and remove). */
    void copyConsonant (bool remove)
    {
        if (! built || running || ! view.hasSelection() || cur == nullptr || ! cons.keepConsonant) return;
        const auto t0 = (juce::int64) std::llround (view.selT0() * rate), t1 = (juce::int64) std::llround (view.selT1() * rate);
        if (t1 - t0 < (juce::int64) (0.005 * rate)) { status.setText ("The box is too short to hold a consonant.", juce::dontSendNotification); return; }
        const auto spec = consonants::copySpec (repairSpec (false));               // (the box's pitch range, the window's bands, multi-resolution, linked stereo and side)
        const auto pad = (juce::int64) std::llround ((1.0 + 2.0 * (double) (t1 - t0) / rate) * rate);       // (the ReTouch measures the sound round the box)
        const auto a = juce::jmax ((juce::int64) 0, t0 - pad), b = juce::jmin (length, t1 + pad);
        auto parts = cur; const double sr = rate;
        auto out = std::make_shared<ConsonantAudio>();
        status.setText (remove ? "Copying the consonant (every track) and taking it out here..." : "Copying the consonant (every track)...", juce::dontSendNotification);
        for (auto* x : { &copyBtn, &copyMoveBtn, &pasteBtn }) x->setEnabled (false);
        juce::Component::SafePointer<NoiseModeDialog> self (this);
        runJob ([parts, sr, out, spec, t0, t1, a, b] (AudioJob& j) -> juce::String
                {
                    std::vector<std::vector<std::vector<float>>> tracks (parts->parts.size());
                    std::vector<std::vector<float>> mono (parts->parts.size());
                    ReaderCache cache;
                    for (size_t i = 0; i < parts->parts.size(); ++i)
                    {
                        if (j.cancelled()) return "Cancelled.";
                        if (! readTrackChannels (parts->parts[i], a, b - a, tracks[i], &cache)) tracks[i].clear();     // (a track with no audio there: nothing of it)
                        mono[i].assign ((size_t) (b - a), 0.0f);
                        for (auto& ch : tracks[i]) for (size_t n = 0; n < mono[i].size() && n < ch.size(); ++n) mono[i][n] += ch[n] / (float) tracks[i].size();
                    }
                    // which side of the box is the background: one answer for all the tracks, as the ReTouch finds it
                    auto sp = spec;
                    if (std::abs (sp.repair.weighting - 0.5) < 0.04)
                    {
                        std::vector<const std::vector<float>*> tp; for (auto& m : mono) tp.push_back (&m);
                        const auto d = SpectralRepair::consonantSides (tp, sr, (long) (t0 - a), (long) (t1 - a), sp.f0, sp.f1);
                        sp.repair.consonantBefore = d.first; sp.repair.consonantEdge = d.second;
                    }
                    *out = consonants::extract (parts->ids, parts->names, tracks, sr, (long) (t0 - a), (long) (t1 - a), sp);
                    if (out->tracks.empty()) return "Nothing to copy: the ReTouch found nothing in the box that stands out from the sound beside it. Draw the box round the consonant only, from about 2 kHz up.";
                    return {};
                },
                [self, out, remove, spec, t0, t1] (const juce::String& err)
                {
                    if (self == nullptr) return;
                    if (err.isNotEmpty()) { self->status.setText (err, juce::dontSendNotification); self->refreshControls(); return; }
                    auto* e = self->edit();
                    const auto from = (e != nullptr ? e->name : juce::String ("the edit")) + ", " + timefmt::minSecText ((double) t0 / self->rate, 2);
                    if (remove)
                    {
                        juce::Uuid id; const auto er = self->cons.keepConsonant (*out, "moved", from, id);
                        if (er.isNotEmpty()) { self->status.setText (er, juce::dontSendNotification); self->refreshControls(); return; }
                        self->consSel = id; self->consCache[id.toString()] = out;
                        self->refreshControls();
                        self->nextNote = "Copied (kept as \"moved\") and taken out here. Now click the time ruler where it should start and press Paste here [P]. ";
                        self->takeOutConsonant (spec, t0, t1);                    // (taken out here as the stray-consonant ReTouch does, at full strength)
                        return;
                    }
                    auto keep = [self, out, from] (const juce::String& name)
                    {
                        if (self == nullptr) return;
                        juce::Uuid id; const auto er = self->cons.keepConsonant (*out, name, from, id);
                        if (er.isNotEmpty()) { self->status.setText (er, juce::dontSendNotification); self->refreshControls(); return; }
                        self->lastConsName = name; self->consSel = id; self->consCache[id.toString()] = out;
                        self->status.setText ("Kept \"" + name + "\" (" + juce::String ((int) out->tracks.size()) + (out->tracks.size() == 1 ? " track, " : " tracks, ")
                                              + juce::String (juce::roundToInt (1000.0 * (double) out->length() / out->sampleRate)) + " ms) with the project: paste it here, or in any ReTouch window of this project, whenever you need it.",
                                              juce::dontSendNotification);
                        self->refreshControls();
                    };
                    askName ("Keep this consonant", "A name for it (t, s, sh, soft d ...). It is kept with the project, every track and channel as recorded.", self->lastConsName, keep);
                    self->refreshControls();
                });
    }
    /** Copy and remove's second half: the box turned down as the stray-consonant ReTouch does (one change over the whole box). */
    void takeOutConsonant (const FixSpec& spec, juce::int64 t0, juce::int64 t1)
    {
        const std::vector<RepairOp> ops { RepairOp { spec, t0, t1 } };
        const auto folder = fixFolder; const double sr = rate; const auto len = length; const auto onlyT = only;
        runFix ("Consonant taken out", "consonant", (double) t0 / sr, (double) t1 / sr,
                [folder, sr, len, onlyT, ops] (const std::vector<EditRegion>& regions, std::vector<RegionJob>& jobs, AudioJob& j) { return prepareRepairJobs (folder, regions, 0, len, sr, ops, onlyT, jobs, j); });
    }
    void renamePressed()
    {
        const auto* c = selectedConsonant(); if (c == nullptr || ! cons.renameConsonant) return;
        const auto id = c->id;
        juce::Component::SafePointer<NoiseModeDialog> self (this);
        askName ("Rename consonant", "A new name for \"" + c->name + "\" (" + c->from + ").", c->name, [self, id] (const juce::String& n)
        {
            if (self == nullptr) return;
            self->cons.renameConsonant (id, n); self->refreshControls();
        });
    }
    void forgetPressed()
    {
        const auto* c = selectedConsonant(); if (c == nullptr || ! cons.forgetConsonant) return;
        const auto id = c->id;
        juce::Component::SafePointer<NoiseModeDialog> self (this);
        confirmAsync ("Delete consonant", "Take \"" + c->name + "\" (" + c->from + ") off this project's list and delete its audio? Fixes already made with it stay as they are.", "Delete",
                      [self, id] { if (self == nullptr) return; self->cons.forgetConsonant (id); self->consCache.erase (id.toString()); self->consSel = juce::Uuid::null(); self->refreshControls(); });
    }
    std::shared_ptr<const ConsonantAudio> consonantAudio (const ConsonantDef& c)
    {
        auto it = consCache.find (c.id.toString());
        if (it != consCache.end()) return it->second;
        if (! cons.loadConsonant) return nullptr;
        juce::String err;
        auto a = cons.loadConsonant (c.id, err);
        if (a == nullptr) { status.setText (err.isNotEmpty() ? err : "The consonant's audio could not be read.", juce::dontSendNotification); return nullptr; }
        consCache[c.id.toString()] = a;
        return a;
    }
    /** Paste: the chosen consonant, the start of the box it was copied from at the red playhead, at the level set; a fix like the others, through every piece it reaches. */
    void pasteConsonant()
    {
        if (! built || running || cur == nullptr) return;
        const auto* c = selectedConsonant();
        if (c == nullptr) { status.setText ("Choose a kept consonant in the list first (or copy one: draw a box round it and press Copy consonant).", juce::dontSendNotification); return; }
        const double cue = view.cueTime();
        if (cue < 0.0) { status.setText ("Click the time ruler where the consonant should start (a red playhead appears), then press Paste here [P].", juce::dontSendNotification); return; }
        auto audio = consonantAudio (*c);
        if (audio == nullptr) return;
        if (std::abs (audio->sampleRate - rate) > 0.5) { status.setText ("\"" + c->name + "\" was copied at " + juce::String (audio->sampleRate / 1000.0, 1) + " kHz and this edit is at " + juce::String (rate / 1000.0, 1) + " kHz: it cannot be pasted here.", juce::dontSendNotification); return; }
        int here = 0; for (auto& id : cur->ids) if (audio->forTrack (id) != nullptr) ++here;
        if (here == 0)
        {
            status.setText ("None of the tracks \"" + c->name + "\" was copied from (" + juce::StringArray (audio->trackNames.data(), (int) audio->trackNames.size()).joinIntoString (", ")
                            + ") are in this window, so there is nothing to paste on.", juce::dontSendNotification);
            return;
        }
        const auto t0 = (juce::int64) std::llround (cue * rate) - audio->lead, t1 = t0 + audio->length();
        if (t0 < 0 || t1 > length) { status.setText ("The consonant would run past the start or the end of the edit. Place the playhead further in.", juce::dontSendNotification); return; }
        FixSpec spec; spec.kind = FixSpec::Kind::Paste; spec.paste = audio; spec.pasteGainDb = level.getValue();
        startPaste (RepairOp { spec, t0, t1, t0 }, "Consonant \"" + c->name + "\" pasted", (double) t0 / rate, (double) t1 / rate);
    }
    void startPaste (const RepairOp& op, const juce::String& label, double pictureT0, double pictureT1)
    {
        const std::vector<RepairOp> ops { op };
        const auto folder = fixFolder; const double sr = rate; const auto len = length; const auto onlyT = only;
        runFix (label, "consonant", pictureT0, pictureT1,
                [folder, sr, len, onlyT, ops] (const std::vector<EditRegion>& regions, std::vector<RegionJob>& jobs, AudioJob& j) { return prepareRepairJobs (folder, regions, 0, len, sr, ops, onlyT, jobs, j); },
                std::make_shared<const RepairOp> (op));
    }
    /** The consonant just pasted, again: moved by 'ms' (and at the level set now). It is taken off and put in again, so Undo still takes it off in one go. */
    void nudge (int ms)
    {
        const auto d = (juce::int64) std::llround ((double) ms * 0.001 * rate);
        if (running) { if (pasteRunning || lastIsPaste()) pendingNudge += d; return; }     // (pressed while the paste, or its picture, is being made: it follows then)
        adjustPaste (d);
    }
    void levelChanged()
    {
        if (running) { if (pasteRunning || lastIsPaste()) pendingLevel = true; return; }
        if (lastIsPaste() && std::abs (steps.back().pasteOp.spec.pasteGainDb - level.getValue()) >= 0.01) adjustPaste (0);
    }
    /** A paste (or a nudge of one) and its picture have been made: the nudges and level change that came in meanwhile follow now, in one go. */
    void followPending()
    {
        const auto d = pendingNudge; const bool lv = pendingLevel;
        pendingNudge = 0; pendingLevel = false;
        if (running) return;
        if (d != 0 || (lv && lastIsPaste() && std::abs (steps.back().pasteOp.spec.pasteGainDb - level.getValue()) >= 0.01)) adjustPaste (d);
    }
    void adjustPaste (juce::int64 delta)
    {
        if (! built || running || ! lastIsPaste()) return;
        auto op = steps.back().pasteOp;
        op.t0 += delta; op.t1 += delta; op.spec.pasteGainDb = level.getValue();
        if (op.t0 < 0 || op.t1 > length) { status.setText ("It cannot go further: it would run past the start or the end of the edit.", juce::dontSendNotification); return; }
        const auto label = steps.back().label;
        const double p0 = juce::jmin (steps.back().t0, (double) op.t0 / rate), p1 = juce::jmax (steps.back().t1, (double) op.t1 / rate);   // (the picture: where it was and where it goes)
        takeOffLast();
        startPaste (op, label, p0, p1);
    }
    /** Write back to clip: what has been done stays in the edit (one Undo fix step back to 'base'); the window carries on. */
    void writeBack()
    {
        if (running || ! keepSteps()) return;
        status.setText ("Written back: the fixes are in the edit (Undo fix in the edit window brings back the audio as it was). Carry on, or press Finished.", juce::dontSendNotification);
        refreshControls();
    }
    bool keepSteps()
    {
        auto* e = edit(); if (e == nullptr || steps.empty()) return false;
        for (auto& st : steps) for (auto& rj : st.jobs) rj.results.clear();
        setUndoForEdit (app, eid, base, "noise mode (" + juce::String ((int) steps.size()) + " fixes)");
        base = e->regions; steps.clear();
        app.project.changed();
        return true;
    }
public:
    /** Closing (the X, Escape or Finished) with fixes not yet written back asks first: keep them (as Write back to clip does), throw them away, or stay
        (they used to go without a word - Escape is easily pressed). False when it has asked: the answer closes the window. */
    bool mayClose()
    {
        if (steps.empty()) return true;
        const int n = (int) steps.size();
        juce::Component::SafePointer<NoiseModeDialog> self (this);
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle ("Noise mode")
                                          .withMessage (juce::String (n) + (n == 1 ? " fix has" : " fixes have") + " not been written back to the clip yet. Keep "
                                                        + (n == 1 ? "it" : "them") + " in the edit, or throw " + (n == 1 ? "it" : "them") + " away?")
                                          .withButton (n == 1 ? "Keep it" : "Keep them").withButton (n == 1 ? "Throw it away" : "Throw them away").withButton ("Cancel"),
                                      [self] (int r)
                                      {
                                          if (self == nullptr || r == 0) return;
                                          if (r == 1) self->keepSteps();                  // (a fix still being made when the window closes is not kept)
                                          closeDialogOf (self.getComponent());            // (the ones not kept are thrown away as it closes)
                                      });
        return false;
    }
private:
    void discardUncommitted()
    {
        if (steps.empty()) return;
        if (auto* e = edit()) { e->regions = base; app.project.changed(); }
        for (auto& st : steps) binFiles (st.jobs);
        steps.clear();
    }
    /** 3.46.1: the files of a fix that was in the edit and is taken off again. Every fix here is in the edit the moment it is made, so an automatic save may
        have written the project file with these files in it: they are deleted once the project has been saved without them (AppContext::deleteOnceSaved).
        They were deleted here and then - and a crash, or "Quit without saving", before the next save left the project file naming audio that was gone. */
    void binFiles (const std::vector<RegionJob>& jobs)
    {
        std::vector<juce::File> files;
        for (auto& rj : jobs) for (auto& r : rj.results) files.push_back (r.file);
        app.deleteOnceSaved (files);
    }
    static constexpr double kDetailMaxSeconds = 180.0;
    AppContext& app; juce::Uuid eid; double rate = 48000.0; juce::int64 length = 0; std::vector<juce::Uuid> only; juce::File fixFolder;
    InfoNote intro; juce::Label info, sensCap, strengthCap, surroundCap, weightCap, amountCap, residualCap, roomCap;
    SpectrogramView view; juce::ComboBox methodBox, dirBox, bandsBox, scaleBox; juce::ToggleButton multiBtn { "Multi-resolution" }, linkBtn { "Link stereo" };
    HarmonicsBar harmBar { view };                                 // 3.33.0: the harmonics of the box (after the picture: it works on it)
    SelectToolsBar toolsBar { view };                              // 3.33.0: Rectangle, Time, Brush
    juce::TextButton specBtn { "Spectrogram settings..." };
    juce::Slider sens, strength, surround, weight, amount, residual;
    // 3.33.0: L, C and R beside Before <-> After (Side, for a stray consonant): the sound before the box only (0 %), both / found for each track (50 %), after it only (100 %)
    juce::TextButton sideL { "L" }, sideC { "C" }, sideR { "R" };
    static constexpr int kSideW = 26;
    void setupSides()
    {
        const double at[] = { 0.0, 50.0, 100.0 };
        const char* tips[] = { "L (key Z): only the sound before the box (0 %).",
                               "C (key \\): both sides (50 %) - for a stray consonant, the side is found for each track.",
                               "R (key X): only the sound after the box (100 %)." };
        juce::TextButton* bs[] = { &sideL, &sideC, &sideR };
        for (int i = 0; i < 3; ++i)
        {
            auto* b = bs[i];
            b->setConnectedEdges (i == 0 ? juce::Button::ConnectedOnRight : i == 2 ? juce::Button::ConnectedOnLeft : juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
            b->setTooltip (tips[i]);
            b->onClick = [this, v = at[i]] { weight.setValue (v, juce::sendNotificationSync); };
            addAndMakeVisible (*b);
        }
    }
    /** Z, \\ and X: L, C and R (the ReTouch tab comes to the front, so the change can be seen). */
    bool sideKey (const juce::KeyPress& k)
    {
        if (k.getModifiers().isAnyModifierKeyDown()) return false;
        const auto ch = k.getTextCharacter();
        const double v = (ch == 'z' || ch == 'Z') ? 0.0 : ch == '\\' ? 50.0 : (ch == 'x' || ch == 'X') ? 100.0 : -1.0;
        if (v < 0.0) return false;
        selectTab (kTabTouch);
        weight.setValue (v, juce::sendNotificationSync);
        return true;
    }
    /** L, C and R after the slider, when it shows. */
    void putSides (juce::Rectangle<int>& r)
    {
        if (! weight.isVisible()) return;
        for (auto* b : { &sideL, &sideC, &sideR }) b->setBounds (r.removeFromLeft (juce::jmin (kSideW, r.getWidth())));
        r.removeFromLeft (juce::jmin (kCapGap, r.getWidth()));
    }
    IconButton startBtn { "Start" }, rewBtn { "Rewind" }, playBtn { "Play" }, fwdBtn { "Forward" }, endBtn { "End" };
    juce::ToggleButton loopBtn { "Loop" };
    juce::TextButton bandBtn { "Play band" };                           // 4.2.25: lit - every play from this window through the box's pitch range only
    TimeReadout clock;
    double lastTickPos = -1.0;                                          // where the playhead was at the last tick (for the page turn)
    juce::TextButton gainBtn { "Gain [G]" }, retouchBtn { "ReTouch [R]" }, declickBtn { "De-click [D]" }, learnBtn { "Room tone [L]" }, denoiseBtn { "Denoise [N]" };
    HumPanel humPanel; juce::TextButton dehumBtn { "De-hum" };                                               // 3.44.0: the De-hum tab
    juce::TextButton revertBtn { "Undo" }, finishBtn { "Write back to clip" }, doneBtn { "Finished de-noising" };
    std::shared_ptr<std::atomic<bool>> detailCancel;
    std::shared_ptr<DetailPicture> ahead; PictureOptions aheadOpt; int aheadGen = -1, audioGen = 0;     // 3.36.0: the next page's, made ahead (and for which audio)
    PictureRequest aheadRq; int aheadMaking = -1;                      //         (what it is, or is being, made for)
    bool adoptAhead = false;                                           //         (the page turned onto it before it was ready: it is shown when it is)
    std::shared_ptr<std::atomic<bool>> aheadCancel, aheadBusy;
    std::shared_ptr<SpectralPyramid> pyramid; bool pyramidBusy = false, built = false;
    std::shared_ptr<TrackParts> cur;                                    // the tracks and their pieces as the edit is now (replaced after every fix)
    // ---- 4.2.21: the channels in the picture (see core/PictureChannels.h, and the ReTouch window's). The tracks left out are not read from the
    //      disk at all - not for the picture of the whole edit, not for a page's sharp picture. Everything else is of every track.
    std::vector<juce::Uuid> picOff;                                     // the tracks left out (kept with the project)
    std::shared_ptr<std::vector<char>> pendingPic;                      // chosen while a job ran: taken up when it ends
    bool pyramidAside = false;                                          // the job is building a new pyramid beside the one shown (other channels were chosen)
    juce::TextButton chanBtn { "Channels: all" };
    std::vector<char> picMask (const TrackParts& tp) const { return pictureChannels (tp.ids.size(), tp.ids, picOff); }
    void openChannels()
    {
        if (! built || cur == nullptr || cur->ids.size() < 2) return;
        const auto now = picMask (*cur);
        auto panel = std::make_unique<PictureChannelsPanel> (juce::StringArray (cur->names.data(), (int) cur->names.size()), pendingPic != nullptr && pendingPic->size() == now.size() ? *pendingPic : now);
        juce::Component::SafePointer<NoiseModeDialog> self (this);
        panel->onChange = [self] (const std::vector<char>& m) { if (self != nullptr) self->setPictureChannels (m); };
        juce::CallOutBox::launchAsynchronously (std::move (panel), chanBtn.getScreenBounds(), nullptr);
    }
    void jobEnded (const juce::String&) override
    {
        if (pendingPic == nullptr) return;
        juce::MessageManager::callAsync ([self = juce::Component::SafePointer<NoiseModeDialog> (this)]
        {
            if (self == nullptr || self->running || self->pyramidBusy || self->pendingPic == nullptr) return;
            auto m = std::move (*self->pendingPic); self->pendingPic = nullptr;
            self->setPictureChannels (std::move (m));
        });
    }
public:
    /** The channels ticked in the list: the picture of the whole edit is built again from them. Nothing else changes. */
    void setPictureChannels (std::vector<char> m)
    {
        if (cur == nullptr || m.size() != cur->ids.size() || pictureChannelCount (m) == 0) return;
        if (! built || running || pyramidBusy) { pendingPic = std::make_shared<std::vector<char>> (std::move (m)); return; }
        pendingPic = nullptr;
        if (m == picMask (*cur)) return;
        std::vector<juce::Uuid> off;
        for (size_t i = 0; i < m.size(); ++i) if (m[i] == 0) off.push_back (cur->ids[i]);
        keepPictureOff (app, cur->ids, off);
        picOff = pictureOffOf (app);
        ++audioGen; ahead.reset(); if (aheadCancel != nullptr) aheadCancel->store (true);      // (a page's picture made ahead is of the other channels)
        buildPicture (true);
        refreshControls();
    }
    /** For tools/fit-check only: "channels" - the picture of the whole edit built from one track, from every track, and from the one again; what it
        was each time goes to the log. */
    void checkStep (const juce::String& what) override { if (what == "channels") checkWhenIdle ([this] { checkChannels (0); }); }
private:
    std::vector<std::uint8_t> checkKept[2];
    void checkWhenIdle (std::function<void()> next)
    {
        juce::Timer::callAfterDelay (40, [self = juce::Component::SafePointer<NoiseModeDialog> (this), next]
        {
            if (self == nullptr) return;
            if (! self->built || self->running || self->pyramidBusy || self->pendingPic != nullptr) self->checkWhenIdle (next); else next();
        });
    }
    void checkChannels (int step)
    {
        auto log = [] (const juce::String& t, bool ok) { juce::Logger::writeToLog ("check: noise mode channels - " + t + (ok ? ": as it should be" : ": WRONG")); };
        if (cur == nullptr || cur->ids.size() < 2 || pyramid == nullptr || ! pyramid->valid()) { juce::Logger::writeToLog ("check: noise mode channels - WRONG: fewer than two tracks here"); return; }
        const size_t n = cur->ids.size();
        auto only = [n] (size_t k) { std::vector<char> m (n, (char) 0); m[k] = 1; return m; };
        auto next = [this, step] { checkWhenIdle ([this, step] { checkChannels (step + 1); }); };
        const auto& now = pyramid->levels[0].db;
        switch (step)
        {
            case 0:
                log ("opened with " + pictureChannelsText (picMask (*cur), juce::StringArray (cur->names.data(), (int) cur->names.size())) + ", the button \"" + chanBtn.getButtonText() + "\"", chanBtn.isVisible());
                setPictureChannels (only (0)); next(); break;
            case 1:
                checkKept[0] = now;
                log ("only the first ticked: the button \"" + chanBtn.getButtonText() + "\"", picMask (*cur) == only (0) && chanBtn.getButtonText() == "Channels: 1 of " + juce::String ((int) n));
                setPictureChannels (std::vector<char> (n, (char) 1)); next(); break;
            case 2:
                checkKept[1] = now;
                log ("every track ticked: another picture than the first track's alone", checkKept[1].size() == checkKept[0].size() && checkKept[1] != checkKept[0] && picOff.empty());
                setPictureChannels (only (0)); next(); break;
            case 3:
                log ("only the first again: the picture it was before", now == checkKept[0]);
                setPictureChannels (only (1)); next(); break;
            case 4:
                log ("only the second: another picture again, the button \"" + chanBtn.getButtonText() + "\"", now != checkKept[0] && now != checkKept[1] && now.size() == checkKept[0].size());
                checkKept[0].clear(); checkKept[1].clear();
                break;
            default: break;
        }
    }
private:
    std::shared_ptr<TrackParts> rtParts;                                // ... as they were when the room-tone box was marked (L): it is learned from that sound - once the
                                                                        // room tone itself had been denoised, a profile learned from it again was some 12 dB too low
    std::vector<EditRegion> base;                                       // the edit as it was when the window opened, or at the last Write back
    std::vector<Step> steps;                                            // the fixes since, each with the state before it (for Undo)
    std::shared_ptr<const Project::RoomTone> projectRT;                 // the project's room tone as it was when the window opened
    double rtBoxT0 = -1.0, rtBoxT1 = -1.0;                              // a box of the picture marked as the room tone (seconds), else the project's
    std::vector<std::pair<double, double>> rtSpans;                     // 3.29.0: every stretch of time the room-tone selection covered (several boxes)
    bool rtQuietest = false;                                            // 3.29.0: it is learned from the quietest moments (the box had music in it)
    juce::ToggleButton quietBox;
    juce::Slider gainSlider; juce::Label gainCap;                       // 3.29.0: the Gain tab's amount, in the panel (G applies it at once)
    double lastPlayTo = 0.0;
    // ---- 3.36.0: the Consonants tab
    RepairContext cons;                                                 // (only its consonant list functions are used: wireConsonants - the project's list, the ReTouch windows' too)
    juce::TextButton copyBtn { "Copy consonant" }, copyMoveBtn { "Copy and remove" }, renameBtn { "Rename..." }, forgetBtn { "Delete" }, pasteBtn { "Paste here [P]" };
    juce::TextButton nudgeL5 { "<<" }, nudgeL1 { "<" }, nudgeR1 { ">" }, nudgeR5 { ">>" };
    juce::Label consHint, consCap, levelCap, nudgeCap, nudgeRead;
    juce::Label boxLevelCap; juce::Slider boxLevel; juce::TextButton boxLevelBtn { "Change its level" };      // 4.2.25: the consonant in the box quieter or louder
    juce::ComboBox consBox;
    juce::Slider level;
    std::vector<ConsonantDef> consList;                                 // the project's kept consonants, as the list shows them
    juce::String consListKey;                                           // (what the list was made from: it is made again only when that changes)
    juce::Uuid consSel;                                                 // the one chosen in the list
    std::map<juce::String, std::shared_ptr<const ConsonantAudio>> consCache;    // the audio of the ones pasted while this window is open
    juce::String lastConsName { "t" };
    juce::String nextNote;                                              // said first when the fix under way is done (Copy and remove: what to do next)
    std::shared_ptr<juce::StringArray> denoiseLeft;                     // 4.2.24: the denoise under way: the tracks it leaves out (see denoise())
    bool pasteRunning = false;                                          // the fix under way is a paste (or a nudge of one)
    juce::int64 pendingNudge = 0; bool pendingLevel = false;            // nudges / a level change pressed while it is being made
};

void noiseModeEdit (AppContext& app, const juce::Uuid& eid, juce::Component* parent)
{
    if (heldByRec (app, "Noise mode", parent, [ap = &app, eid] (juce::Component* p) { noiseModeEdit (*ap, eid, p); })) return;
    const juce::String nm = "Noise mode";
    auto* e = editOf (app, eid); if (e == nullptr) return;
    const double rate = e->sampleRate > 0 ? e->sampleRate : 48000.0;
    juce::int64 end = 0; for (auto& r : e->regions) end = juce::jmax (end, r.endSample());
    if (end < (juce::int64) (1.0 * rate)) { say (nm, "There is no audio in this edit yet."); return; }
    const auto only = e->fixTracks;
    const auto tp = buildTrackParts (*e, 0, end, only);
    if (tp.ids.empty()) { say (nm, "None of the tracks you marked with Ctrl + Alt + drag are in the edit."); return; }
    const juce::String what = juce::String (only.empty() ? "All " : "The ") + juce::String ((int) tp.ids.size()) + " tracks of the whole edit (" + juce::String ((double) end / rate / 60.0, 1) + " min, " + juce::String (tp.pieces) + " pieces) in one picture, built once at several zoom levels. "
        "Gain, ReTouch, De-click and Denoise work on the box you draw (as in the ReTouch window); Denoise uses the project's room tone (the edit window's Room tone button), or a box of this picture marked with L. "
        "Every fix goes into the edit the moment it is made, as new piece files (the originals are never touched), and the next fix works on the result; Play hears them at once. "
        "Play carries on from the red playhead to the end of the edit and the page turns by itself (Loop repeats the page you can see); the transport buttons, the clock (double-click to type a time) and the Home / End keys work as in the edit window. "
        "Undo takes the last one off. Write back to clip keeps what has been done (one Undo fix step in the edit window) and the window stays open; Finished closes it (if some fixes are not written back yet, it asks whether to keep them).";
    gSpecPrefs = app.props.getUserSettings();
    auto dlg = std::make_unique<NoiseModeDialog> (app, eid, rate, end, only, what);
    juce::Component::SafePointer<NoiseModeDialog> sp (dlg.get());
    launchDialog (std::move (dlg), nm, parent, true, [sp] { return sp == nullptr || sp->mayClose(); });
}

// ---- the pitch curve (draw the pitch against time, audition it, accept or revert)
struct EditCurveState { std::vector<RegionJob> jobs; std::vector<EditRegion> old; PreviewApplied applied; };

static void openPitchCurve (AppContext& app, const juce::Uuid& eid, juce::Component* parent, juce::int64 tIn, juce::int64 tOut, const StreamSel& ss, std::shared_ptr<StreamPair> pair, int slot,
                            const PieceLayer& layer = {});
static void pitchCurveOn (AppContext& app, const juce::Uuid& eid, juce::Component* parent, const PieceLayer& layer);

void pitchCurveEdit (AppContext& app, const juce::Uuid& eid, juce::Component* parent) { pitchCurveOn (app, eid, parent, PieceLayer()); }

/** The pitch curve on a layer of the edit (4.2.26): the pieces between marks 1 and 2, or one overdub, whole (PieceLayer). */
static void pitchCurveOn (AppContext& app, const juce::Uuid& eid, juce::Component* parent, const PieceLayer& layer)
{
    if (heldByRec (app, "The pitch curve", parent, [ap = &app, eid, layer] (juce::Component* p) { pitchCurveOn (*ap, eid, p, layer); })) return;
    auto* e = editOf (app, eid); if (e == nullptr) return;
    if (app.engine.isRecording()) { say ("Pitch curve", "Stop recording first."); return; }
    if (const auto why = layer.whyNot (*e); why.isNotEmpty()) { say ("Pitch curve", why); return; }
    juce::int64 tIn = 0, tOut = 0;
    if (! layer.range (*e, tIn, tOut))
    {
        say ("Pitch curve", layer.isOverdub() ? juce::String ("That overdub is no longer in the edit.")
                                              : juce::String ("First mark the part with keys 1 (IN) and 2 (OUT) in this window: put the white playhead where you want it and press the key. The pitch line is drawn between the two marks."));
        return;
    }
    if (layer.isOverdub()) { openPitchCurve (app, eid, parent, tIn, tOut, StreamSel(), nullptr, -1, layer); return; }      // (one clip: no edit point in it, so no streams)
    juce::int64 pieces = 0;
    for (auto& r : e->regions) if (r.endSample() > tIn && r.startSample < tOut) ++pieces;
    if (pieces == 0) { say ("Pitch curve", "There is no audio between the marks."); return; }
    StreamSel outS, inS;
    const int sm = detectStreams (*e, tIn, tOut, outS, inS, "Pitch curve");
    if (sm < 0) return;
    if (sm == 0) { openPitchCurve (app, eid, parent, tIn, tOut, StreamSel(), nullptr, -1); return; }
    auto pair = makePair (app, eid, "Pitch curve", "pitch curve");
    openPitchCurve (app, eid, parent, tIn, tOut, outS, pair, 0);
    openPitchCurve (app, eid, parent, tIn, tOut, inS, pair, 1);
    pair->focus (0);
}

static void openPitchCurve (AppContext& app, const juce::Uuid& eid, juce::Component* parent, juce::int64 tIn, juce::int64 tOut, const StreamSel& ss, std::shared_ptr<StreamPair> pair, int slot,
                            const PieceLayer& layer)
{
    auto* e = editOf (app, eid); if (e == nullptr) return;
    const double rate = e->sampleRate > 0 ? e->sampleRate : 48000.0;
    const auto layerPieces = layer.pieces (*e);                    // (4.2.26: the main line's pieces, or the one overdub)
    juce::int64 pieces = 0;
    for (auto& r : layerPieces) if (r.endSample() > tIn && r.startSample < tOut && (! ss.on || ss.has (r.id))) ++pieces;
    // the stretch the line is drawn along, in seconds of the edit: marks 1 and 2, or the overdub from its first sample to its last
    const double fixIn = layer.isOverdub() ? (double) tIn / rate : e->fixIn, fixOut = layer.isOverdub() ? (double) tOut / rate : e->fixOut;
    const auto only = layer.tracks (*e);
    CurveContext c; c.allowPad = true; c.rate = rate; c.length = tOut - tIn;
    const juce::String lead = ss.on ? ss.label + ": the sound of the " + (slot == 0 ? "take that plays up to the edit point, carried on past it" : "take that plays from the edit point, started before it")
                                      + ", on its own. Draw its line here, the other stream's line in the other window, then Accept in BOTH; the edit point and its fades stay exactly where they are. " : juce::String();
    c.what = lead + (layer.isOverdub() ? "Draw how the pitch should change along the overdub you clicked, from its first sound to its last (" + juce::String (fixOut - fixIn, 2) + " s), on every track it has"
                                       : "Draw how the pitch should change along the audio between marks 1 and 2 (" + juce::String (fixOut - fixIn, 2) + " s, " + juce::String (pieces) + " piece(s)), on " + (only.empty() ? juce::String ("every track") : juce::String ((int) only.size()) + " chosen track(s)")) + ". "
             "The middle line is no change; up raises the pitch (+100 cents at the top), down lowers it. Press Preview (key R) to hear it, then Accept or Revert. "
             "The original files are never touched.";
    auto st = std::make_shared<EditCurveState>(); st->applied.app = &app;
    const auto fixFolder = app.project.audioFolder().getChildFile ("Fixes");
    const auto regionsCopy = std::make_shared<std::vector<EditRegion>> (layerPieces);
    c.load = [regionsCopy, tIn, tOut, only, ss] (AudioJob& j)
    {
        std::vector<float> mix ((size_t) (tOut - tIn), 0.0f);
        juce::int64 prevHi = tIn;
        for (auto& r : *regionsCopy)
        {
            if (r.endSample() <= tIn || r.startSample >= tOut || r.files.empty()) continue;
            if (ss.on && ! ss.has (r.id)) continue;
            if (j.cancelled()) break;
            juce::int64 from = juce::jmax (tIn, r.startSample), to = juce::jmin (tOut, r.endSample());
            if (ss.on) { ss.span (r, tIn, tOut, from, to); from = juce::jmax (from, prevHi); if (to > from) prevHi = to; }      // a stream: its own take, carried on past the edit (out) / started before it (in)
            if (to <= from) continue;
            const auto a = r.srcIn + (from - r.startSample), b = r.srcIn + (to - r.startSample);
            for (auto& f : r.files)
            {
                if (! only.empty() && std::find (only.begin(), only.end(), f.trackId) == only.end()) continue;
                auto rd = audioops::openReader (formats(), f.file); if (rd == nullptr) continue;
                juce::int64 rel = a - f.fileStart, n = b - a, dst = from - tIn;
                if (rel < 0) { n += rel; dst -= rel; rel = 0; }
                if (n <= 0) continue;
                std::vector<std::vector<float>> ch; audioops::readRange (*rd, rel, n, ch);
                for (auto& x : ch) for (size_t k = 0; k < x.size() && (size_t) dst + k < mix.size(); ++k) mix[(size_t) dst + k] += x[k];
            }
        }
        std::vector<std::vector<float>> out; out.push_back (std::move (mix)); return out;
    };
    c.prepare = [fixFolder, regionsCopy, tIn, tOut, rate, st, only, ss] (const FixSpec& spec, double padSec, AudioJob& j) -> juce::String
    {
        st->jobs.clear();
        const auto pad = (juce::int64) std::llround (padSec * rate);
        juce::int64 prevHi = tIn;
        for (auto& r : *regionsCopy)
        {
            if (r.endSample() <= tIn || r.startSample >= tOut) continue;
            if (ss.on && ! ss.has (r.id)) continue;
            const auto from = juce::jmax (tIn, r.startSample), to = juce::jmin (tOut, r.endSample());
            juce::int64 lo = from, hi = to;                                  // a stream also corrects the part of its take past the edit point, which its crossfade uses
            if (ss.on) { ss.span (r, tIn, tOut, lo, hi); lo = juce::jmax (lo, prevHi); if (hi > lo) prevHi = hi; }
            if (to <= from) continue;
            lo = juce::jmin (lo, from); hi = juce::jmax (hi, to);
            FixSpec sj = spec; sj.curveZero = (double) pad - (double) (lo - tIn);          // curve time 0 is mark 1, wherever this piece starts
            RegionJob rj; const auto a = r.srcIn + (from - r.startSample), b = r.srcIn + (to - r.startSample);
            const auto fa = r.srcIn + (lo - r.startSample), fb = r.srcIn + (hi - r.startSample);
            prepRegionJob (fixFolder, r, rj, a, b, fa - pad, fb + pad, fa - pad, fb + pad, sj, only);
            rj.curveZero = sj.curveZero;
            st->jobs.push_back (std::move (rj));
        }
        for (size_t i = 0; i < st->jobs.size(); ++i)
        {
            const auto err = runRegionJob (st->jobs[i], j, (float) i / (float) st->jobs.size(), (float) (i + 1) / (float) st->jobs.size());
            if (err.isNotEmpty()) { for (auto& done : st->jobs) for (auto& r : done.results) r.file.deleteFile(); st->jobs.clear(); return err; }
        }
        return {};
    };
    auto deleteFiles = [st] { for (auto& j : st->jobs) for (auto& r : j.results) r.file.deleteFile(); st->jobs.clear(); };
    if (pair != nullptr)
    {
        pair->jobsOf[slot] = [st] { return &st->jobs; };
        pair->suffix[slot] = "pitch curve";
        c.apply = [pair, slot, st] { if (st->jobs.empty()) return false; st->applied = true; return pair->put (slot, true); };
        c.revert = [pair, slot, st, deleteFiles] { if (st->applied) { st->applied = false; pair->put (slot, false); } deleteFiles(); };
        c.unapply = [pair, slot, st] { if (! st->applied) return; st->applied = false; pair->put (slot, false); };
        c.accept = [] {};
        c.pairWritten = [pair, slot] (std::function<bool()> commit) { pair->wrote (slot, std::move (commit)); };
    }
    else
    {
        // (4.2.26: through the layer - the main line's pieces as ever, or the one overdub: PieceLayer)
        c.apply = [&app, eid, st, deleteFiles, layer]
        {
            gApplyWhy = {};
            auto* e2 = app.project.findEdit (eid);
            if (e2 == nullptr || st->jobs.empty()) { gApplyWhy = e2 == nullptr ? "the edit is no longer in the project" : "no corrected audio was made for any piece"; deleteFiles(); return false; }
            st->old = layer.pieces (*e2);
            if (st->old.empty()) { gApplyWhy = "the overdub is no longer in the edit"; deleteFiles(); return false; }               // (the overdub was taken out of the edit meanwhile)
            const bool allOk = layer.applyJobs (*e2, st->old, st->jobs, "pitch curve");
            if (! allOk) { layer.put (*e2, st->old); deleteFiles(); return false; }
            st->applied = true; app.project.changed();
            return true;
        };
        c.revert = [&app, eid, st, deleteFiles, layer]
        {
            if (st->applied) { if (auto* e2 = app.project.findEdit (eid)) { layer.put (*e2, st->old); app.project.changed(); } st->applied = false; }
            deleteFiles();
        };
        c.unapply = [&app, eid, st, layer]
        {
            if (! st->applied) return;
            if (auto* e2 = app.project.findEdit (eid)) { layer.put (*e2, st->old); app.project.changed(); }
            st->applied = false;                                  // (the corrected files are kept, ready to be put back)
        };
        c.accept = [&app, eid, st, layer] { st->jobs.clear(); st->applied = false; layer.setUndo (app, eid, st->old, "pitch curve"); app.project.changed(); };
        c.whyNotApplied = [] { return gApplyWhy; };            // (4.2.27)
    }
    c.play = [&app, eid, fixIn, fixOut] (double fromSec, double toSec, bool loop)
    {
        const auto err = app.playEdit (eid, fixIn + fromSec, juce::jmin (fixOut, fixIn + toSec), loop);          // the part in view (inside the marked part), nothing either side
        if (err.isNotEmpty()) say ("Pitch curve", err);
    };
    c.setLooping = [&app] (bool on) { app.engine.setPlaybackLooping (on); };
    c.position = [&app, eid, fixIn]
    {
        if (! app.isPlaying() || app.playInfo.kind != AppContext::PlayInfo::Kind::Edit || app.playInfo.id != eid) return -1.0;
        return juce::jmax (0.0, app.playheadSeconds() - fixIn);
    };
    c.stop = [&app] { app.stopPlayback(); };
    c.hold = [&app] (bool on) { app.undoHold += on ? 1 : -1; };
    auto dlg = withPitchTabs (std::make_unique<CurveDialog> (std::move (c)), pair != nullptr);
    if (pair != nullptr) launchStream (pair, slot, std::move (dlg), "Pitch - " + ss.label, parent);
    else launchDialog (std::move (dlg), "Pitch", parent, true);
}

/** The Pitch button of the edit window: Pitch curve first, Pitch process on the second tab - on the pieces between marks 1 and 2, or (4.2.26) on one
    overdub, whole. */
static void pitchTabsOn (AppContext& app, const juce::Uuid& eid, juce::Component* parent, const PieceLayer& layer)
{
    if (heldByRec (app, "Pitch correction", parent, [ap = &app, eid, layer] (juce::Component* p) { pitchTabsOn (*ap, eid, p, layer); })) return;
    gProcessPage.reset(); gMakeProcessPage = true; pitchOn (app, eid, parent, layer); gMakeProcessPage = false;
    if (gProcessPage == nullptr) return;                                   // (a message was shown: nothing is marked)
    pitchCurveOn (app, eid, parent, layer);
    gProcessPage.reset();
}
void pitchTabsEdit (AppContext& app, const juce::Uuid& eid, juce::Component* parent) { pitchTabsOn (app, eid, parent, PieceLayer()); }
void pitchTabsOverdub (AppContext& app, const juce::Uuid& eid, const juce::Uuid& overdubId, juce::Component* parent) { pitchTabsOn (app, eid, parent, PieceLayer { overdubId }); }

void undoLastFix (AppContext& app)
{
    if (! app.fixUndo) { say ("Undo fix", "There is no pitch correction, repair or denoise to undo."); return; }
    if (! app.fixUndoStillValid())
    {
        // the edit has moved on since the fix: putting its pieces back as they were before the fix would take those changes with it (3.1.4)
        const auto label = app.fixUndoLabel;
        app.fixUndo = nullptr;
        say ("Undo fix", "It has changed since the " + label + ", so Undo fix cannot take just that out any more. Ctrl+Z steps back through the changes, the " + label + " among them.");
        return;
    }
    auto f = std::move (app.fixUndo); app.fixUndo = nullptr;
    f();
}

}} // namespace td::fixtools
