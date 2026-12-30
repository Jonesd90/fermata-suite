#include "MasterRender.h"
#include "CrashReport.h"
#include "MasterExport.h"
#include "Playback.h"
#include <map>
#include <set>
#include "AudioFormats.h"
#include "FileSync.h"

namespace td
{
namespace
{
juce::CriticalSection& storeLock() { static juce::CriticalSection l; return l; }

void removeKeys (juce::var& v, std::initializer_list<const char*> keys)
{
    if (auto* o = v.getDynamicObject()) for (auto k : keys) o->removeProperty (juce::Identifier (k));
}

// ---- the parts of a piece's description that keep changing by themselves (found by looking at it several times: see learnMasterRenderVolatile)
std::map<juce::String, std::set<juce::String>>& volatileParts() { static std::map<juce::String, std::set<juce::String>> m; return m; }
thread_local std::map<juce::String, juce::String>* g_capture = nullptr;

void flattenVar (const juce::var& v, const juce::String& path, std::map<juce::String, juce::String>& out)
{
    if (auto* o = v.getDynamicObject())
    {
        for (auto& nv : o->getProperties()) flattenVar (nv.value, path + "/" + nv.name.toString(), out);
        if (o->getProperties().size() == 0) out[path] = "{}";
    }
    else if (auto* a = v.getArray())
    {
        for (int i = 0; i < a->size(); ++i) flattenVar ((*a)[i], path + "/" + juce::String (i), out);
        if (a->isEmpty()) out[path] = "[]";
    }
    else out[path] = v.toString();
}

/** The fingerprint's hash, fed piece by piece (3.45.1): two 64-bit FNV-1a hashes with different starting values (128 bits in all), and the number of
    characters. It used to be worked out from one long text made by adding each part to the end of it - and a JUCE String grows by exactly what is
    added, so the whole text was copied again for every part: a mixer with a big reverb's settings in it (hundreds of kB, thousands of parts) took
    seconds on the main thread, every time the Mastering window looked at its renders (freezes of 9 November 2026). Fed the same characters in the same
    order, the result is the same as before, so the renders already made stay up to date. */
struct FpHash
{
    juce::uint64 h1 = 1469598103934665603ull, h2 = 0x9E3779B97F4A7C15ull;
    juce::int64 chars = 0;                                       // (what juce::String::length() counted: characters, not bytes)
    /** One step per character, with the low 8 bits of the character - as the loop over the whole text did (a CharPointer_UTF8 steps by character). */
    void add (const juce::String& s) noexcept
    {
        for (auto c = s.toUTF8(); *c != 0; ++c)
        {
            const auto b = (juce::uint8) *c;
            h1 = (h1 ^ b) * 1099511628211ull; h2 = (h2 ^ b) * 0x100000001B3ull + 0x7F4A7C15ull;
            ++chars;
        }
    }
    void add (const char* ascii) noexcept { add (juce::String (ascii)); }
    juce::String result() const { return juce::String::toHexString ((juce::int64) h1) + juce::String::toHexString ((juce::int64) h2) + "-" + juce::String (chars); }
};

/** The description, without the parts known to change by themselves, into the hash: "path=value\n" for each part, in order. */
void describe (const juce::var& v, const juce::String& tag, const juce::String& editId, FpHash& h)
{
    std::map<juce::String, juce::String> flat;
    flattenVar (v, tag, flat);
    if (g_capture != nullptr) for (auto& kv : flat) (*g_capture)[kv.first] = kv.second;
    const std::set<juce::String>* skip = nullptr;
    { const juce::ScopedLock sl (storeLock()); auto it = volatileParts().find (editId); if (it != volatileParts().end()) skip = &it->second; }
    for (auto& kv : flat) { if (skip != nullptr && skip->count (kv.first) != 0) continue; h.add (kv.first); h.add ("="); h.add (kv.second); h.add ("\n"); }
}
} // namespace

juce::StringArray learnMasterRenderVolatile (const Project& cp, const EditDef& e, const RenderParams& rp)
{
    std::map<juce::String, juce::String> a, b, c;
    auto sample = [&] (std::map<juce::String, juce::String>& m) { g_capture = &m; masterRenderFingerprint (cp, e, rp); g_capture = nullptr; };
    sample (a); juce::Thread::sleep (60); sample (b); juce::Thread::sleep (140); sample (c);
    juce::StringArray found;
    for (auto& kv : a)
    {
        auto ib = b.find (kv.first); auto ic = c.find (kv.first);
        if ((ib != b.end() && ib->second != kv.second) || (ic != c.end() && ic->second != kv.second)) found.add (kv.first);
    }
    if (! found.isEmpty())
    {
        { const juce::ScopedLock sl (storeLock()); for (auto& p : found) volatileParts()[e.id.toString()].insert (p); }
        for (int i = 0; i < found.size() && i < 12; ++i) juce::Logger::writeToLog ("Mastering: \"" + e.name + "\" keeps changing by itself at " + found[i] + " (left out when checking whether its render is up to date)");
    }
    return found;
}

MasterRenderParts masterRenderParts (const Project& cp, const EditDef& e, const RenderParams& rp)
{
    MasterRenderParts m;
    g_capture = &m; masterRenderFingerprint (cp, e, rp); g_capture = nullptr;
    return m;
}

bool masterRenderOnlyVolatileDiffers (const MasterRenderParts& before, const MasterRenderParts& now, const juce::Uuid& editId)
{
    std::set<juce::String> skip;
    { const juce::ScopedLock sl (storeLock()); auto it = volatileParts().find (editId.toString()); if (it != volatileParts().end()) skip = it->second; }
    auto differs = [&] (const MasterRenderParts& a, const MasterRenderParts& b)
    {
        for (auto& kv : a)
        {
            if (skip.count (kv.first) != 0) continue;
            auto ib = b.find (kv.first);
            if (ib == b.end() || ib->second != kv.second) return true;        // a part gone or changed (a part only in b is found the other way round)
        }
        return false;
    };
    return ! differs (before, now) && ! differs (now, before);
}

juce::String makeRenderParams (const Project& p, const MasteringDef& def, RenderParams& rp)
{
    rp = RenderParams();
    auto err = resolveRenderSource (p, def, rp.mixerId, rp.sourceId);
    rp.ownMixers = def.mixerId.isNull();
    rp.tailSeconds = def.tailSeconds;
    return err;
}

juce::String masterRenderFingerprint (const Project& cp, const EditDef& e, const RenderParams& rp)
{
    auto& p = const_cast<Project&> (cp);
    juce::var ev = p.editToVar (e);
    removeKeys (ev, { "name", "window", "insertIndex", "insertSample", "markIn", "markOut", "fixIn", "fixOut", "fixTracks", "playhead", "trackIds" });   // (where the cursor is does not change the sound)
    const auto editId = e.id.toString();
    FpHash h;                                                                        // (3.45.1: fed part by part - see FpHash)
    describe (ev, "E", editId, h);

    // the audio files the pieces use: a file mended in place changes the sound without changing the edit
    juce::StringArray files;                                                         // (each "|path:size:time", in order)
    auto addFiles = [&files] (const std::vector<EditRegion>& rs)
    {
        for (auto& r : rs)
            for (auto& f : r.files)
                files.add ("|" + f.file.getFullPathName() + ":" + juce::String (f.file.getSize()) + ":" + juce::String (f.file.getLastModificationTime().toMilliseconds()));
    };
    addFiles (e.regions); addFiles (e.overdubs);
    for (auto& f : files) h.add (f);
    if (g_capture != nullptr) (*g_capture)["~files"] = files.joinIntoString ({});   // (the parts outside describe() are captured whole, so a comparison of parts sees them too)

    // the mixers the sound goes through: the Edit's own (or the one chosen for everything), and any other mixer an automation lane drives
    std::vector<const MixerState*> ms;
    auto add = [&ms] (const MixerState* m) { if (m != nullptr && std::find (ms.begin(), ms.end(), m) == ms.end()) ms.push_back (m); };
    const MixerState* chosen = nullptr;
    if (rp.ownMixers) chosen = p.mixerOfEdit (e.id);
    if (chosen == nullptr) for (auto& m : p.mixers) if (m->id == rp.mixerId) chosen = m.get();
    if (chosen == nullptr && ! p.mixers.empty()) chosen = p.mixers.front().get();
    add (chosen);
    if (e.hasAutomation()) for (auto& l : e.lanes) if (! l.pts.empty() && ! l.mixerId.isNull()) for (auto& m : p.mixers) if (m->id == l.mixerId) add (m.get());
    for (auto* m : ms)
    {
        juce::var mv = p.mixerToVar (*m);
        removeKeys (mv, { "name", "ditherBits" });                                 // (the render is 32-bit float: no dither)
        // what the automation moves is not part of the mixer's own settings: playing the Edit leaves the controls wherever the automation got to
        if (e.hasAutomation())
            for (auto& l : e.lanes)
            {
                if (l.pts.empty()) continue;
                const bool theirs = l.mixerId.isNull() ? (m == p.mixerOfEdit (e.id) || (p.mixerOfEdit (e.id) == nullptr && m == p.mixers.front().get())) : l.mixerId == m->id;
                if (! theirs) continue;
                if (auto* vs = mv["vcaStates"].getArray())                              // a VCA's fader lane (the lane's trackId is the VCA's id)
                    if (const auto* vd = p.findVca (l.trackId); vd != nullptr && l.param == autoparam::fader)
                        for (auto& vo : *vs) if ((int) vo["number"] == vd->number) removeKeys (vo, { "gainDb" });
                if (auto* bst = mv["busStates"].getArray())                             // an Int Bus's lanes
                    for (auto& sv : *bst)
                    {
                        if (sv["bus"].toString() != l.trackId.toString()) continue;
                        if (l.param == autoparam::fader) removeKeys (sv, { "gainDb" });
                        else if (l.param == autoparam::pan) removeKeys (sv, { "pan" });
                        else if (l.param == autoparam::gain) removeKeys (sv, { "inGainDb" });
                        else if (autoparam::isPosition (l.param))                       // 4.3.0: the 3D panner's position, where a lane moves it
                        {
                            if (auto* po = sv["outSurroundPan"].getDynamicObject())
                                po->removeProperty (l.param == autoparam::posX ? "x" : l.param == autoparam::posY ? "y" : l.param == autoparam::posZ ? "z" : "spread");
                        }
                        else if (autoparam::isSend (l.param))
                        {
                            if (auto* sl = sv["sendList"].getArray())
                                for (auto& so : *sl) if (so["dest"].toString() == autoparam::sendDest (l.param).toString()) removeKeys (so, { "gainDb", "mutedGainDb" });
                        }
                        else if (int slot = 0, idx = 0; autoparam::parsePlugin (l.param, slot, idx))
                        {
                            if (slot == kPostSlot) { if (auto* ps = sv["postSlot"].getArray()) if (ps->size() > 0) removeKeys (ps->getReference (0), { "state" }); }     // (3.40.0: the post-fader slot is kept under its own key)
                            else if (auto* sl = sv["slots"].getArray()) if (slot < sl->size()) removeKeys (sl->getReference (slot), { "state" });
                        }
                    }
                if (auto* strips = mv["strips"].getArray())
                    for (auto& sv : *strips)
                    {
                        if (sv["track"].toString() != l.trackId.toString()) continue;
                        if (l.param == autoparam::fader) removeKeys (sv, { "gainDb" });
                        else if (l.param == autoparam::pan) removeKeys (sv, { "pan" });
                        else if (l.param == autoparam::gain) removeKeys (sv, { "inGainDb" });
                        else if (autoparam::isPosition (l.param))                       // 4.3.0: the 3D panner's position, where a lane moves it
                        {
                            if (auto* po = sv["outSurroundPan"].getDynamicObject())
                                po->removeProperty (l.param == autoparam::posX ? "x" : l.param == autoparam::posY ? "y" : l.param == autoparam::posZ ? "z" : "spread");
                        }
                        else if (autoparam::isSend (l.param))
                        {
                            if (auto* sl = sv["sendList"].getArray())
                                for (auto& so : *sl) if (so["dest"].toString() == autoparam::sendDest (l.param).toString()) removeKeys (so, { "gainDb", "mutedGainDb" });
                        }
                        else if (int slot = 0, idx = 0; autoparam::parsePlugin (l.param, slot, idx))
                        {
                            if (slot == kPostSlot) { if (auto* ps = sv["postSlot"].getArray()) if (ps->size() > 0) removeKeys (ps->getReference (0), { "state" }); }     // (3.40.0: the post-fader slot is kept under its own key)
                            else if (auto* sl = sv["slots"].getArray()) if (slot < sl->size()) removeKeys (sl->getReference (slot), { "state" });
                        }
                    }
            }
        h.add ("|M:"); describe (mv, "M" + m->id.toString(), editId, h);
    }

    // the design (formats, buses) and the render settings
    juce::String design;
    for (auto& t : p.tracks) design << "|T:" << t.id.toString() << ":" << (int) t.format << ":" << t.surroundChannels;
    for (auto& b : p.buses)  design << "|B:" << b.id.toString() << ":" << (b.external ? 1 : 0);
    design << "|S:" << rp.sourceId.toString() << ":" << juce::String (rp.tailSeconds, 4) << ":" << (rp.ownMixers ? "own" : rp.mixerId.toString());
    design << "|A:" << p.alignSignature (p.alignOwnerFor (true, e.id));              // the spot-mic delays it plays with
    if (p.postFaderSlots) design << "|P:1";                                         // 3.40.0: the post-fader slots are in the sound (only then: the fingerprints of the renders made before stay as they were)
    h.add (design);
    if (g_capture != nullptr) (*g_capture)["~design"] = design;
    return h.result();
}

// ----------------------------------------------------------------------------- the two slots
juce::File MasterRenders::folderFor (const Project& p) { return p.projectFolder().getChildFile ("Mastering renders"); }

std::map<juce::String, MasterRenders::Entry> MasterRenders::load() const
{
    std::map<juce::String, Entry> m;
    const auto v = juce::JSON::parse (dir.getChildFile ("renders.json"));
    if (auto* o = v["edits"].getDynamicObject())
        for (auto& kv : o->getProperties())
        {
            Entry e;
            e.active = (int) kv.value["active"]; e.pinned = (bool) kv.value["pinned"]; e.stale = (bool) kv.value["stale"];
            if (e.active < 0 || e.active > 1) e.active = -1;
            const auto* slots = kv.value["slots"].getArray();     // (checked: a var's [] with a number crashes on anything but a list long enough)
            for (int i = 0; i < 2; ++i)
            {
                const auto sv = slots != nullptr ? (*slots)[i] : juce::var();
                e.s[i].fp = sv["fp"].toString(); e.s[i].rate = (double) sv["rate"]; e.s[i].frames = (juce::int64) sv["frames"];
            }
            m[kv.name.toString()] = e;
        }
    return m;
}

void MasterRenders::save (const std::map<juce::String, Entry>& m) const
{
    auto* edits = new juce::DynamicObject();
    for (auto& kv : m)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("active", kv.second.active); o->setProperty ("pinned", kv.second.pinned); o->setProperty ("stale", kv.second.stale);
        juce::Array<juce::var> ss;
        for (int i = 0; i < 2; ++i)
        {
            auto* so = new juce::DynamicObject();
            so->setProperty ("fp", kv.second.s[i].fp); so->setProperty ("rate", kv.second.s[i].rate); so->setProperty ("frames", (juce::int64) kv.second.s[i].frames);
            ss.add (juce::var (so));
        }
        o->setProperty ("slots", juce::var (ss));
        edits->setProperty (juce::Identifier (kv.first), juce::var (o));
    }
    auto* root = new juce::DynamicObject();
    root->setProperty ("edits", juce::var (edits));
    dir.createDirectory();
    juce::String err;
    if (! filesync::replaceTextSafely (dir.getChildFile ("renders.json"), juce::JSON::toString (juce::var (root), false), false, &err))
        juce::Logger::writeToLog ("Mastering renders: " + err);          // (3.1.3: checked; a list that could not be written leaves the old one, and the renders are checked against their files anyway)
}

MasterRenders::Info MasterRenders::check (const juce::Uuid& id, const juce::String& fp)
{
    const juce::ScopedLock sl (storeLock());
    auto m = load();
    const auto before = m;
    auto& e = m[id.toString()];
    Info r;
    if (e.active >= 0 && ! valid (id, e, e.active)) e.active = -1;
    if (e.active < 0) for (int i = 0; i < 2; ++i) if (valid (id, e, i)) { e.active = i; break; }      // (the list lost track of which is current)
    if (e.active >= 0) r.hasBackup = valid (id, e, 1 - e.active);
    if (e.pinned && ! r.hasBackup) e.pinned = false;
    auto fill = [&] (int i) { r.file = slotFile (id, i); r.rate = e.s[i].rate; r.frames = e.s[i].frames; };
    if (e.active < 0) r.state = State::None;
    else if (e.pinned) { r.state = State::Previous; fill (e.active); }
    else if (! e.stale && e.s[e.active].fp == fp) { r.state = State::Ready; fill (e.active); }
    else if (! e.stale && valid (id, e, 1 - e.active) && e.s[1 - e.active].fp == fp) { e.active = 1 - e.active; r.state = State::Ready; fill (e.active); r.hasBackup = valid (id, e, 1 - e.active); }
    else { r.state = State::Stale; fill (e.active); }
    // 3.45.1: a piece with nothing rendered and nothing to remember is not added to the list: the first look at pieces not rendered yet rewrote the
    // list (with an fsync) on the main thread, and on a slow or busy drive that took 5 s (9 November 2026)
    if (e.active < 0 && ! e.pinned && ! e.stale && e.s[0].fp.isEmpty() && e.s[1].fp.isEmpty() && before.count (id.toString()) == 0) m.erase (id.toString());
    if (changed (m, before)) save (m);                            // (3.27.1: the list used to be rewritten, with an fsync, on every look)
    return r;
}

bool MasterRenders::changed (const std::map<juce::String, Entry>& a, const std::map<juce::String, Entry>& b)
{
    if (a.size() != b.size()) return true;
    auto ia = a.begin(); auto ib = b.begin();
    for (; ia != a.end(); ++ia, ++ib)
    {
        if (ia->first != ib->first || ia->second.active != ib->second.active || ia->second.pinned != ib->second.pinned || ia->second.stale != ib->second.stale) return true;
        for (int i = 0; i < 2; ++i)
            if (ia->second.s[i].fp != ib->second.s[i].fp || ia->second.s[i].rate != ib->second.s[i].rate || ia->second.s[i].frames != ib->second.s[i].frames) return true;
    }
    return false;
}

bool MasterRenders::commit (const juce::Uuid& id, const juce::String& fp, double rate, juce::int64 frames, const juce::File& produced)
{
    const juce::ScopedLock sl (storeLock());
    auto m = load();
    auto& e = m[id.toString()];
    const int target = e.active < 0 ? 0 : 1 - e.active;           // always the OLDER of the two
    const auto dest = slotFile (id, target);
    dest.getParentDirectory().createDirectory();
    // the older render is moved aside rather than deleted first, so a move that fails (the slot's file open in another program, an odd drive)
    // still leaves the backup where it was (3.27.1)
    const auto aside = dest.getSiblingFile ("mrtmp-aside-" + dest.getFileName());
    aside.deleteFile();
    const bool hadOld = dest.existsAsFile();
    if (hadOld && ! dest.moveFileTo (aside)) return false;
    if (! produced.moveFileTo (dest)) { if (hadOld) aside.moveFileTo (dest); return false; }
    aside.deleteFile();
    e.s[target].fp = fp; e.s[target].rate = rate; e.s[target].frames = frames;
    e.active = target; e.pinned = false; e.stale = false;
    save (m);
    return true;
}

void MasterRenders::prune (const std::vector<juce::Uuid>& liveEditIds)
{
    const juce::ScopedLock sl (storeLock());
    auto m = load();
    bool any = false;
    for (auto it = m.begin(); it != m.end();)
    {
        const juce::Uuid id (it->first);
        if (std::find (liveEditIds.begin(), liveEditIds.end(), id) != liveEditIds.end()) { ++it; continue; }
        for (int i = 0; i < 2; ++i) { slotFile (id, i).deleteFile(); slotFile (id, i).withFileExtension ("levels").deleteFile(); }      // (4.8.0: and what the Levels page kept of it - MasterLevels.h)
        it = m.erase (it); any = true;
    }
    if (any) save (m);
}

void MasterRenders::restamp (const juce::Uuid& id, const juce::String& fp)
{
    const juce::ScopedLock sl (storeLock());
    auto m = load();
    auto& e = m[id.toString()];
    if (e.active < 0 || ! valid (id, e, e.active) || e.pinned) return;
    e.s[e.active].fp = fp; e.stale = false;
    save (m);
}

bool MasterRenders::setUsePrevious (const juce::Uuid& id, bool on)
{
    const juce::ScopedLock sl (storeLock());
    auto m = load();
    auto& e = m[id.toString()];
    if (e.active < 0 || ! valid (id, e, 1 - e.active)) return false;
    if (on != e.pinned) { e.active = 1 - e.active; e.pinned = on; e.stale = false; }
    save (m);
    return true;
}

void MasterRenders::markStale (const juce::Uuid& id)
{
    const juce::ScopedLock sl (storeLock());
    auto m = load();
    auto& e = m[id.toString()];
    e.stale = true; e.pinned = false;
    save (m);
}

void MasterRenders::removeTemps() const
{
    for (auto& f : dir.findChildFiles (juce::File::findFiles, false, "mrtmp-*")) f.deleteFile();
}

// ----------------------------------------------------------------------------- the batch
MasterRenderBatch::MasterRenderBatch (const Project& live, const std::vector<juce::Uuid>& editIds, const RenderParams& rp, bool force,
                                      const std::vector<juce::Uuid>& stemIds, const juce::File& stemFolder, bool keepSurroundStems, bool stemsOnly, bool encoderFeeds)
    : folder (MasterRenders::folderFor (live)), stems (stemIds), stemDir (stemFolder), onlyStems (stemsOnly), withFeeds (encoderFeeds)
{
    if (! keepSurroundStems)      // (3.39.0: the Virtual Master's stems are stereo files; 3.40.0: the Atmos export keeps its surround buses, at their full width)
        stems.erase (std::remove_if (stems.begin(), stems.end(), [&live] (const juce::Uuid& id) { return surround::isSurround (live.busFormat (id)); }), stems.end());
    MasterRenders store (folder);
    auto& p = const_cast<Project&> (live);
    {
        std::vector<juce::Uuid> liveIds;                               // the renders of edits that are gone go too (3.27.1: the folder used to only grow)
        for (auto& e : p.edits) liveIds.push_back (e->id);
        store.prune (liveIds);
    }
    for (auto& id : editIds)
    {
        auto* e = p.findEdit (id);
        if (e == nullptr || e->isEmpty()) continue;
        Item it; it.editId = id; it.rate = e->sampleRate; it.name = e->name;
        if (onlyStems) { items.push_back (std::move (it)); continue; }      // (3.46.0: the master renders are not this batch's business)
        it.fp = masterRenderFingerprint (live, *e, rp);
        if (force) store.markStale (id);
        const auto info = store.check (id, it.fp);
        it.backup = info.hasBackup;
        if (info.state == MasterRenders::State::Ready || info.state == MasterRenders::State::Previous) { it.file = info.file; it.frames = info.frames; it.previous = info.state == MasterRenders::State::Previous; if (info.rate > 0.0) it.rate = info.rate; }
        else it.stale = true;
        items.push_back (std::move (it));
    }
    // the pieces that need rendering, one Bouncer per sample rate (a Bouncer renders at one rate) - and, with stems, per kind of pass: the master and the stems
    // together (its master render is out of date), or the stems alone (it is up to date: it, and the backup in the other slot, stay as they are)
    for (int i = 0; i < (int) items.size(); ++i)
    {
        const bool master = items[(size_t) i].stale;
        if (! master && stems.empty() && ! withFeeds) continue;
        Group* g = nullptr;
        for (auto& gr : groups) if (std::abs (gr.rate - items[(size_t) i].rate) < 0.5 && gr.master == master) g = &gr;
        if (g == nullptr) { groups.emplace_back(); g = &groups.back(); g->rate = items[(size_t) i].rate; g->master = master; }
        g->idx.push_back (i);
    }
    for (auto& g : groups)
    {
        BounceSettings bs;
        bs.folder = folder; bs.mixerId = rp.mixerId;
        // 4.3.0: a stereo deliverable (the Virtual Master, a listening copy, the DDP) is the STEREO mix of each edit, even while its immersive mix
        // is the one loaded; the Atmos export (keepSurroundStems) goes through the immersive one
        bs.mix = (keepSurroundStems || withFeeds) ? Project::MixChoice::Immersive : Project::MixChoice::Stereo;
        bs.encoderFeeds = withFeeds;                                 // (4.5.0: the Dolby Atmos file's own channels, one more file per piece)
        if (g.master) bs.sources.push_back (rp.sourceId);
        for (auto& sid : stems) bs.sources.push_back (sid);         // (one pass of the mixer makes them all: each output is captured into its own file)
        bs.addOutputName = false; bs.floatFiles = true; bs.normalise = false; bs.tailSeconds = rp.tailSeconds; bs.sampleRate = g.rate;
        for (int i : g.idx)
        {
            auto* e = p.findEdit (items[(size_t) i].editId);
            BounceItem bi;
            bi.name = "mrtmp-" + e->id.toString();
            bi.start = e->audibleStart(); bi.end = e->audibleEnd();           // (what playing the edit plays: the fades included, even where they reach outside the first and last piece)
            bi.segments = segmentsForEdit (live, *e);
            bi.automationEdit = e->hasAutomation() ? e->id : juce::Uuid::null();
            bi.alignOwner = live.alignOwnerFor (true, e->id);                 // the piece's own spot-mic alignment
            if (rp.ownMixers) if (auto* em = live.mixerOfEdit (e->id)) bi.mixerId = em->id;
            bs.items.push_back (std::move (bi));
        }
        g.bouncer = std::make_unique<Bouncer> (live, bs);
        if (g.bouncer->getPrepareError().isNotEmpty()) { prepareError = g.bouncer->getPrepareError(); break; }
    }
}

MasterRenderBatch::~MasterRenderBatch() = default;

int MasterRenderBatch::toRender() const
{
    int n = 0;
    for (auto& it : items) if (it.stale) ++n;
    return n;
}

juce::String MasterRenderBatch::run (std::atomic<float>* progress, const std::atomic<bool>* cancel)
{
    juce::ScopedNoDenormals noDenormals;                               // (as on the audio thread)
    if (prepareError.isNotEmpty()) return prepareError;
    MasterRenders store (folder);
    juce::AudioFormatManager fm; td::registerAudioFormats (fm);
    juce::String problem;
    if ((! stems.empty() || withFeeds) && ! stemDir.createDirectory()) return "Cannot create the folder " + stemDir.getFullPathName();
    for (auto& g : groups)
    {
        if (g.bouncer == nullptr) continue;
        auto br = g.bouncer->render (progress, cancel);
        // (the Bouncer, and with it the render copy's plug-in instances, is kept until the batch is destroyed on the message thread: plug-ins
        // expect to be released on the thread that made them - 3.27.1)
        if (br.cancelled) { store.removeTemps(); return "Cancelled."; }
        if (br.error.isNotEmpty()) { store.removeTemps(); return br.error; }
        const int perItem = (g.master ? 1 : 0) + (int) stems.size() + (withFeeds ? 1 : 0);     // (the files come piece by piece, each piece's outputs in the order asked for)
        if (br.files.size() != (int) g.idx.size() * perItem || (withFeeds && br.feeds.size() != g.idx.size())) { store.removeTemps(); return "The renderer made a different number of files than expected."; }
        for (int k = 0; k < (int) g.idx.size(); ++k)
        {
            const int i = g.idx[(size_t) k];
            auto& it = items[(size_t) i];
            int f = k * perItem;
            if (g.master)
            {
                const juce::File produced (br.files[f++]);
                juce::int64 frames = 0;
                if (std::unique_ptr<juce::AudioFormatReader> r { fm.createReaderFor (produced) }) frames = r->lengthInSamples;
                const bool stored = store.commit (it.editId, it.fp, it.rate, frames, produced);
                const auto info = store.check (it.editId, it.fp);
                if (! stored || info.state != MasterRenders::State::Ready)          // (3.27.1: it used to go on with the OLD render in the slot and say nothing)
                {
                    store.removeTemps();
                    return "The render of \"" + it.name + "\" could not be stored in the Mastering renders folder (is a file there open in another program, or the drive full?).";
                }
                it.file = info.file; it.frames = info.frames; it.stale = false; it.previous = false; it.backup = info.hasBackup;
            }
            it.stemFiles.clear();
            for (int s = 0; s < (int) stems.size(); ++s)                     // the stems leave the renders folder (where every "mrtmp-" file is tidied away below)
            {
                const juce::File produced (br.files[f++]);
                const auto dest = stemDir.getChildFile ("stem-" + juce::String (i + 1) + "-" + juce::String (s + 1) + ".wav");
                dest.deleteFile();
                if (! produced.moveFileTo (dest)) { store.removeTemps(); return "Cannot move a stem render to " + stemDir.getFullPathName() + " (is the drive full?)"; }
                it.stemFiles.push_back (dest);
            }
            if (withFeeds)                                               // 4.5.0: the encoder's feeds, the piece's last file
            {
                const juce::File produced (br.files[f++]);
                const auto dest = stemDir.getChildFile ("feeds-" + juce::String (i + 1) + ".wav");
                dest.deleteFile();
                if (! produced.moveFileTo (dest)) { store.removeTemps(); return "Cannot move a render to " + stemDir.getFullPathName() + " (is the drive full?)"; }
                it.feeds = br.feeds[(size_t) k];
                it.feeds.file = dest;
            }
        }
    }
    store.removeTemps();
    for (auto& it : items)
    {
        if (! onlyStems && (it.stale || ! it.file.existsAsFile())) problem = "A render is missing.";
        if (withFeeds && ! it.feeds.file.existsAsFile()) problem = "A render is missing.";
        if (! stems.empty()) { if ((int) it.stemFiles.size() != (int) stems.size()) problem = "A stem render is missing."; else for (auto& f : it.stemFiles) if (! f.existsAsFile()) problem = "A stem render is missing."; }
    }
    return problem;
}

// ----------------------------------------------------------------------------- the background job
MasterRenderJob::MasterRenderJob (std::unique_ptr<MasterRenderBatch> b, std::function<void (juce::String)> done)
    : juce::Thread ("Mastering renders"), batch (std::move (b)), onDone (std::move (done))
{
    startThread (juce::Thread::Priority::normal);
}

MasterRenderJob::~MasterRenderJob()
{
    cancelFlag = true;
    stopThread (15000);
}

void MasterRenderJob::run()
{
    td::crashreport::nameThisThread (getThreadName());                // (3.17.0: named for the log)
    const auto err = batch->run (&progress, &cancelFlag);
    auto fn = onDone;
    juce::MessageManager::callAsync ([fn, err] { if (fn) fn (err); });
}
} // namespace td
