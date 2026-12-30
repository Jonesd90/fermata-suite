#include "Project.h"
#include "TextBytes.h"
#include "EditVersions.h"
#include "FileSync.h"
#include "WavRepair.h"
#include "AudioRelink.h"
#include "StripOrder.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>
#include <tuple>
#include <unordered_map>
#include "AudioFormats.h"

namespace td
{
/** 3.47.0: the highest bar number a project file is believed (what the bars boxes take: five digits). A damaged file's bar of two thousand million
    made the take chart count that many bars. */
static constexpr int kMaxBar = 99999;
namespace
{
using juce::var; using juce::DynamicObject; using juce::String;

var obj() { return var (new DynamicObject()); }
/** The "format" a project file says it is: a Fermata project, or one from before the rename. */
bool isProjectFormat (const String& format) { return format == "Fermata project" || format == "TakeDAW project"; }
var markersToVar (const std::vector<Marker>& list)
{
    juce::Array<var> a;
    for (auto& m : list)
    {
        var o = new DynamicObject(); auto* d = o.getDynamicObject();
        d->setProperty ("id", m.id.toString()); d->setProperty ("name", m.name); d->setProperty ("t", m.seconds);
        if (m.flag || m.liveNote)                                     // fermata:Live's flag (contract 3) or note (0.5.0): only written for those, so other markers are as before
        {
            if (m.flag) d->setProperty ("flag", true);
            if (m.liveNote) d->setProperty ("liveNote", true);
            if (m.by.isNotEmpty()) d->setProperty ("by", m.by);
            if (m.station.isNotEmpty()) d->setProperty ("station", m.station);
            if (m.note.isNotEmpty()) d->setProperty ("note", m.note);
            if (m.pinnedAt.toMilliseconds() != 0) d->setProperty ("pinnedAt", m.pinnedAt.toMilliseconds());
            if (! m.replies.empty())
            {
                juce::Array<var> rs;
                for (auto& r : m.replies)
                {
                    var ro = new DynamicObject(); auto* rd = ro.getDynamicObject();
                    rd->setProperty ("text", r.text); if (r.by.isNotEmpty()) rd->setProperty ("by", r.by); rd->setProperty ("at", r.at.toMilliseconds());
                    rs.add (ro);
                }
                d->setProperty ("replies", rs);
            }
        }
        a.add (o);
    }
    return a;
}
void markersFromVar (const var& v, std::vector<Marker>& list)
{
    list.clear();
    if (auto* a = v.getArray())
        for (auto& o : *a)
        {
            Marker m; m.id = juce::Uuid (o["id"].toString()); m.name = o["name"].toString(); m.seconds = juce::jmax (0.0, (double) o["t"]);
            m.flag = (bool) o.getProperty ("flag", false);
            m.liveNote = (bool) o.getProperty ("liveNote", false);
            if (m.flag || m.liveNote)
            {
                m.by = o["by"].toString(); m.station = o["station"].toString();
                m.note = o["note"].toString();
                m.pinnedAt = juce::Time ((juce::int64) o["pinnedAt"]);
                if (auto* rs = o["replies"].getArray())
                    for (auto& rv : *rs) { FlagReply r; r.text = rv["text"].toString(); r.by = rv["by"].toString(); r.at = juce::Time ((juce::int64) rv["at"]); m.replies.push_back (r); }
            }
            list.push_back (m);
        }
}
var feedbackToVar (const std::vector<FeedbackNote>& list)
{
    juce::Array<var> a;
    for (auto& n : list)
    {
        var o = new DynamicObject(); auto* d = o.getDynamicObject();
        d->setProperty ("key", n.key); d->setProperty ("who", n.who); d->setProperty ("bar", n.bar); d->setProperty ("text", n.text);
        d->setProperty ("colour", n.colour); d->setProperty ("source", n.source); d->setProperty ("t", n.seconds); if (n.done) d->setProperty ("done", true);
        if (n.editor) d->setProperty ("editor", true);                     // 3.51.0: the editor's own notes and what a note answers (written only when set)
        if (n.replyTo.isNotEmpty()) d->setProperty ("replyTo", n.replyTo);
        if (n.madeIn > 0) d->setProperty ("madeIn", n.madeIn);
        a.add (o);
    }
    return a;
}
void feedbackFromVar (const var& v, std::vector<FeedbackNote>& list)
{
    list.clear();
    if (auto* a = v.getArray())
        for (auto& o : *a)
        {
            FeedbackNote n; n.key = o["key"].toString(); n.who = o["who"].toString(); n.bar = o["bar"].toString(); n.text = o["text"].toString();
            n.colour = o["colour"].toString(); n.source = o["source"].toString(); n.seconds = juce::jmax (0.0, (double) o["t"]); n.done = (bool) o["done"];
            n.editor = (bool) o["editor"]; n.replyTo = o["replyTo"].toString(); n.madeIn = juce::jlimit (0, 100000, (int) o["madeIn"]);
            list.push_back (n);
        }
}
// 4.2.38: nothing happens when 'o' is no object (it used to be a null pointer followed, the program gone). Everything written here is written
// into an object made a line or two before - but three readers wrote into what a FILE had given them, after asking var::isObject(), which
// JUCE answers "yes" for a list as well (see isRealObject).
void put (var& o, const char* k, const var& v) { if (auto* d = o.getDynamicObject()) d->setProperty (k, v); }
void put (var& o, const juce::Identifier& k, const var& v) { if (auto* d = o.getDynamicObject()) d->setProperty (k, v); }
/** 4.2.38: an object with properties - not a list. juce::var::isObject() is true for a list too (both are "objects" to JUCE), and
    getDynamicObject() is null for one: "mixer": [] in a file passed every isObject() test and was then written into. For anything from a
    file that is going to be written into, or handed to code that expects properties, this is the question to ask. */
bool isRealObject (const var& v) { return v.getDynamicObject() != nullptr; }

// The keys of the takes and pieces, made once: looking a key up by text goes through JUCE's locked string pool every time (a project with 100,000
// recordings read a million of them: a tenth of a second of opening time).
namespace key
{
static const juce::Identifier k_id ("id");
static const juce::Identifier k_number ("number");
static const juce::Identifier k_label ("label");
static const juce::Identifier k_start ("start");
static const juce::Identifier k_length ("length");
static const juce::Identifier k_rate ("rate");
static const juce::Identifier k_time ("time");
static const juce::Identifier k_fadeIn ("fadeIn");
static const juce::Identifier k_fadeOut ("fadeOut");
static const juce::Identifier k_dud ("dud");
static const juce::Identifier k_verified ("verified");
static const juce::Identifier k_barIn ("barIn");
static const juce::Identifier k_barOut ("barOut");
static const juce::Identifier k_roomTone ("roomTone"), k_roomToneIn ("roomToneIn"), k_roomToneOut ("roomToneOut");
static const juce::Identifier k_takeNotes ("notes");
static const juce::Identifier k_overruns ("overruns");
static const juce::Identifier k_lost ("lost");
static const juce::Identifier k_writeFailed ("writeFailed");
static const juce::Identifier k_files ("files");
static const juce::Identifier k_track ("track");
static const juce::Identifier k_trackName ("trackName");
static const juce::Identifier k_file ("file");
static const juce::Identifier k_rel ("rel");
static const juce::Identifier k_channels ("channels");
static const juce::Identifier k_orig ("orig");
static const juce::Identifier k_orig2 ("orig2");
static const juce::Identifier k_waiting ("waiting");
static const juce::Identifier k_window ("window");
static const juce::Identifier k_take ("take");
static const juce::Identifier k_takeName ("takeName");
static const juce::Identifier k_in ("in");
static const juce::Identifier k_out ("out");
static const juce::Identifier k_sourceLength ("sourceLength");
static const juce::Identifier k_curve ("curve");
static const juce::Identifier k_outCurve ("outCurve");
static const juce::Identifier k_fixIn ("fixIn");
static const juce::Identifier k_fixOut ("fixOut");
static const juce::Identifier k_snipIn ("snipIn");
static const juce::Identifier k_snipOut ("snipOut");
static const juce::Identifier k_normaliseIn ("normaliseIn");
static const juce::Identifier k_inStart ("inStart");
static const juce::Identifier k_inEnd ("inEnd");
static const juce::Identifier k_outStart ("outStart");
static const juce::Identifier k_outEnd ("outEnd");
static const juce::Identifier k_fileStart ("fileStart");
static const juce::Identifier k_gains ("gains");
static const juce::Identifier k_at ("at");
static const juce::Identifier k_ramp ("ramp");
static const juce::Identifier k_autoNorm ("autoNorm");
static const juce::Identifier k_gainGroup ("group");
static const juce::Identifier k_gainRole ("role");
static const juce::Identifier k_db ("db");
}

/** Runs fn (0 .. n-1). (It was tried on several threads: JUCE's JSON keys all go through one locked string pool, so parsing or reading vars on
    two threads at once took three times as long as on one. Kept as one place to try again should that change.) */
template <typename F> void parallelFor (int n, F&& fn) { for (int i = 0; i < n; ++i) fn (i); }

/** True while a quick (automatic) save writes the project: the plug-ins may hand over a cached state. */
thread_local bool quickPluginState = false;

/** A bus as data (3.39.0: with its format, written only when not stereo). */
var busDefToVar (const BusDef& f)
{
    var o = obj(); put (o, "id", f.id.toString()); put (o, "name", f.name); put (o, "external", f.external); put (o, "colour", (juce::int64) f.colour);
    if (f.format != BusFormat::Stereo) put (o, "format", surround::key (f.format));
    return o;
}
BusDef busDefFromVar (const var& v)
{
    BusDef f; f.id = juce::Uuid (v["id"].toString()); f.name = v["name"].toString(); f.external = (bool) v["external"]; f.colour = (juce::uint32) (juce::int64) v["colour"];
    f.format = surround::parse (v.getProperty ("format", "stereo").toString());
    if (! f.external && surround::isMonitorFormat (f.format)) f.format = BusFormat::Stereo;     // (an Int Bus cannot be one: a damaged file)
    return f;
}

/** 3.39.0: a send's panner into a surround bus (SendState::panX ...), written only once it differs from the defaults. */
void surroundPanToVar (var& o, const char* k, const SendState& s)
{
    const int binMode = binaural::cleanMode (s.binMode.load());
    if (s.panIsDefault() && ! s.bed.get() && binMode == binaural::kDefaultMode) return;
    var p = obj();
    put (p, "x", s.panX.get()); put (p, "y", s.panY.get()); put (p, "z", s.panZ.get()); put (p, "width", s.panWidth.get());
    put (p, "spread", s.panSpread.get()); put (p, "centre", s.panCentre.get()); put (p, "follow", s.panFollow.get());
    if (s.bed.get()) put (p, "bed", true);                         // 4.3.0 (the immersive mix): in the bed, not an object (only when it is: an object is what a source without the key is)
    if (binMode != binaural::kDefaultMode) put (p, "binaural", juce::String (binaural::modeKey (binMode)));     // 4.4.0: its binaural render mode (only when it is not Dolby's default, Mid)
    put (o, k, p);
}
void surroundPanFromVar (SendState& s, const var& v)
{
    const surround::PanPos d;
    auto num = [&] (const char* k, float lo, float hi, float def)
    {
        if (! v.isObject() || ! v.hasProperty (k)) return def;
        const double x = (double) v[k];
        return std::isfinite (x) ? (float) juce::jlimit ((double) lo, (double) hi, x) : def;
    };
    s.panX.set (num ("x", -1.0f, 1.0f, d.x)); s.panY.set (num ("y", -1.0f, 1.0f, d.y)); s.panZ.set (num ("z", 0.0f, 1.0f, d.z));
    s.panWidth.set (num ("width", 0.0f, 1.0f, d.width)); s.panSpread.set (num ("spread", 0.0f, 1.0f, d.spread)); s.panCentre.set (num ("centre", 0.0f, 1.0f, d.centre));
    s.panFollow.set (v.isObject() && v.hasProperty ("follow") ? (bool) v["follow"] : d.followPan);
    s.bed.set (v.isObject() && (bool) v.getProperty ("bed", false));
    s.binMode.store (v.isObject() && v.hasProperty ("binaural") ? binaural::parseMode (v["binaural"].toString().toStdString()) : (int) binaural::kDefaultMode);
}

/** 4.4.0 (the immersive mix, build 2): Dolby's own settings of an immersive mix (immersive::DolbySettings), everything by key. Only what
    differs from Dolby's defaults is written; anything missing, or not understood, is the default. */
var dolbyToVar (const immersive::DolbySettings& d)
{
    const immersive::DolbySettings def;
    var o = obj();
    if (d.downmix51 != def.downmix51) put (o, "downmix51", juce::String (immersive::downmix51Key (d.downmix51)));
    if (d.downmix20 != def.downmix20) put (o, "downmix20", juce::String (immersive::downmix20Key (d.downmix20)));
    var trims = obj(); bool anyTrim = false;
    for (int i = 0; i < immersive::kTrimLayouts; ++i)
    {
        const auto& t = d.trims[i];
        if (t == def.trims[i]) continue;
        var tv = obj();
        put (tv, "manual", t.manual); put (tv, "surroundDb", t.surroundDb); put (tv, "heightDb", t.heightDb);
        put (tv, "overhead", t.overhead); put (tv, "listener", t.listener);
        put (trims, immersive::trimLayoutKey (i), tv); anyTrim = true;
    }
    if (anyTrim) put (o, "trims", trims);
    bool anyMode = false;
    for (int i = 0; i < immersive::DolbySettings::kBedChannels; ++i) anyMode = anyMode || d.bedModes[i] != def.bedModes[i];
    if (anyMode)
    {
        juce::Array<var> modes;
        for (int i = 0; i < immersive::DolbySettings::kBedChannels; ++i) modes.add (juce::String (binaural::modeKey (d.bedModes[i])));
        put (o, "bedBinaural", modes);
    }
    return o;
}
immersive::DolbySettings dolbyFromVar (const var& v)
{
    immersive::DolbySettings d;
    if (! v.isObject()) return d;
    d.downmix51 = immersive::parseDownmix51 (v.getProperty ("downmix51", {}).toString());
    d.downmix20 = immersive::parseDownmix20 (v.getProperty ("downmix20", {}).toString());
    auto num = [] (const var& o, const char* k, float lo, float hi)
    {
        const double x = o.hasProperty (k) ? (double) o[k] : 0.0;
        return std::isfinite (x) ? (float) juce::jlimit ((double) lo, (double) hi, x) : 0.0f;
    };
    if (const var trims = v["trims"]; trims.isObject())
        for (int i = 0; i < immersive::kTrimLayouts; ++i)
            if (const var tv = trims[immersive::trimLayoutKey (i)]; tv.isObject())
            {
                auto& t = d.trims[i];
                t.manual = (bool) tv.getProperty ("manual", false);
                t.surroundDb = num (tv, "surroundDb", immersive::kTrimSurroundMin, 0.0f); t.heightDb = num (tv, "heightDb", immersive::kTrimHeightMin, 0.0f);
                t.overhead = num (tv, "overhead", -1.0f, 1.0f); t.listener = num (tv, "listener", -1.0f, 1.0f);
            }
    if (auto* modes = v["bedBinaural"].getArray())
        for (int i = 0; i < juce::jmin (modes->size(), (int) immersive::DolbySettings::kBedChannels); ++i)
            d.bedModes[i] = binaural::parseMode ((*modes)[i].toString().toStdString());
    d.bedModes[immersive::DolbySettings::kBedLfe] = binaural::Off;                 // (an LFE has no binaural mode)
    return d;
}

var slotsToVar (const InsertSlot* slots, int count = kNumSlots)
{
    juce::Array<var> arr;
    for (int i = 0; i < count; ++i)
    {
        var s = obj();
        if (auto* p = slots[i].getProcessorUnsafe())
        {
            put (s, "desc", p->getDescription());
            put (s, "state", quickPluginState ? p->getStateBase64Quick() : p->getStateBase64());
        }
        else
        {
            put (s, "desc", slots[i].savedDescription);
            put (s, "state", slots[i].savedState);
        }
        put (s, "bypass", slots[i].bypass.get());
        arr.add (s);
    }
    return arr;
}

// 3.27.1: a number from a file kept finite and within range before it reaches a control the audio thread reads (a damaged file saying "1e400" or "nan"
// used to put inf / NaN into a fader, and inf into the sound). Fermata's own writer never writes such a value, so nothing it wrote changes.
inline float finiteFloat (const var& v, float lo, float hi, float fallback = 0.0f)
{
    const double d = (double) v;
    return std::isfinite (d) ? (float) juce::jlimit ((double) lo, (double) hi, d) : fallback;
}
inline float dbFromVar (const var& v, float fallback = 0.0f) { return finiteFloat (v, -200.0f, 60.0f, fallback); }
inline float panFromVar (const var& v) { return finiteFloat (v, -1.0f, 1.0f); }
/** A sample rate from a file: 0 (= not known) unless it is a finite number between 1 and 1,000,000. */
inline double rateFromVar (const var& v) { const double d = (double) v; return std::isfinite (d) && d >= 1.0 && d <= 1.0e6 ? d : 0.0; }
/** A time in seconds from a file (a fade, a ramp): finite and within an hour either way, else 0. */
inline double secondsFromVar (const var& v) { const double d = (double) v; return std::isfinite (d) ? juce::jlimit (-3600.0, 3600.0, d) : 0.0; }

static thread_local bool g_clearEmptySlots = false;        // 3.27.1: set by applyMix (MixParts::clearEmptySlots): a slot the snapshot has empty is emptied too
/** 4.2.28: set by mixerToVar for the length of one mixer - the (owner, destination) of every send an Edit's automation lane with points drives in
    that mixer. Such a send is saved even while it is at Off: automation drawn on a send that sits at Off used to be lost with it (a send that is
    off was not saved, and a lane drives only a send that exists). */
static thread_local const std::set<std::pair<juce::String, juce::String>>* g_automatedSends = nullptr;
static thread_local bool g_keepAsSaved = false;            // 4.2.26: set by applyMix for a mixer that is asleep: what is read is kept as saved, in place of whatever the slot held
static thread_local Project::MixChoice g_mixChoice = Project::MixChoice::AsLoaded;   // 4.3.0: set by cloneForRender while it reads the copy - which of an Edit mixer's two mixes is loaded there
static thread_local const std::vector<juce::Uuid>* g_renderOnlyMixers = nullptr;   // 3.45.1: set by cloneForRender while it reads the copy (null: every mixer's plug-ins start)

void slotsFromVar (InsertSlot* slots, const var& v, const InsertFactory& factory, double sr = 48000.0, int maxBlock = 512, int count = kNumSlots)
{
    if (! v.isArray()) return;
    for (int i = 0; i < count && i < v.size(); ++i)
    {
        auto desc = v[i].getProperty ("desc", {}).toString();
        auto state = v[i].getProperty ("state", {}).toString();
        slots[i].bypass.set ((bool) v[i].getProperty ("bypass", false));
        if (desc.isEmpty())
        {
            if (g_clearEmptySlots && (slots[i].isLoaded() || slots[i].savedDescription.isNotEmpty())) slots[i].clear (sr, maxBlock, 2);
            continue;
        }
        std::unique_ptr<InsertProcessor> p;
        if (factory) p = factory (desc, state);
        if (p != nullptr) slots[i].set (std::move (p), sr, maxBlock, 2);
        else
        {
            // the plug-in could not be started (or is on the ignored list; 4.2.26: or its mixer is asleep, and nothing is started in it): the slot
            // keeps it, settings and all, so it is saved again as it was
            if (g_keepAsSaved && slots[i].isLoaded()) slots[i].clear (sr, maxBlock, 2);      // (a plug-in running in a sleeping mixer's slot makes way for what the mix puts there)
            slots[i].savedDescription = desc; slots[i].savedState = state;
            if (auto xml = juce::XmlDocument::parse (desc)) slots[i].savedName = xml->getStringAttribute ("name");
        }
    }
}

/** 3.40.0: the post-fader slot (slots[kPostSlot]) is written under its own key, "postSlot" (a list of one, as "slots"), and only when it holds
    something: the "slots" list keeps the four before the fader, so an older Fermata reads a project as it always did (it simply has no post-fader
    plug-in), and a project that does not use the slot is written exactly as before. */
static void postSlotToVar (var& o, const InsertSlot* slots)
{
    if (slotInUse (slots[kPostSlot])) put (o, "postSlot", slotsToVar (slots + kPostSlot, 1));
}
/** Read back: a missing key is an empty slot (emptied when a snapshot is applied with clearEmptySlots, as the other slots are). */
static void postSlotFromVar (InsertSlot* slots, const var& o, const InsertFactory& factory, double sr, int block)
{
    const var v = o["postSlot"];
    if (v.isArray()) { slotsFromVar (slots + kPostSlot, v, factory, sr, block, 1); return; }
    // no key: the slot is empty in what is read. A revert / undo (clearEmptySlots) empties it; a paste or an older snapshot leaves it as it is, as the
    // other slots are left when a snapshot has fewer entries (its bypass included)
    if (g_clearEmptySlots && slotInUse (slots[kPostSlot])) slots[kPostSlot].clear (sr, block, 2);
}

// ---- mixer pieces as data (used both for saving and for copying a mix)
var sendsToVar (const SendList& l, bool inserts, const juce::Uuid& owner = juce::Uuid::null())
{
    juce::Array<var> arr;
    for (auto& s : l.pool)
    {
        bool hasInserts = false;
        for (auto& sl : s->slots) hasInserts = hasInserts || sl.mightBeLoaded() || sl.savedDescription.isNotEmpty();
        const bool automated = g_automatedSends != nullptr && g_automatedSends->count ({ owner.toString(), s->dest.toString() }) != 0;     // (4.2.28)
        if (! s->active() && ! hasInserts && ! automated) continue;
        var o = obj();
        // a muted send is written with its level off and the level it keeps beside it, so an older Fermata (which knows no send mute) keeps it silent
        put (o, "dest", s->dest.toString()); put (o, "gainDb", s->mute.get() ? -100.0f : s->gainDb.get()); put (o, "pre", s->pre.get());
        if (! s->followMute.get()) put (o, "followMute", false);          // (only written when off: on is how every send always was)
        if (s->mute.get()) { put (o, "mute", true); put (o, "mutedGainDb", s->gainDb.get()); }
        if (inserts) put (o, "slots", slotsToVar (s->slots, kSendSlots));
        surroundPanToVar (o, "surroundPan", *s);
        arr.add (o);
    }
    return arr;
}

void sendsFromVar (SendList& l, const var& v, const InsertFactory& factory, double sr, int block, bool inserts, bool levels = true)
{
    if (! levels && ! inserts) return;
    std::vector<SendState*> seen;
    if (auto* a = v.getArray())
        for (auto& sv : *a)
        {
            auto* s = l.get (juce::Uuid (sv["dest"].toString()));
            if (levels)
            {
                const bool muted = sv.hasProperty ("mute") && (bool) sv["mute"];
                s->gainDb.set (dbFromVar (muted && sv.hasProperty ("mutedGainDb") ? sv["mutedGainDb"] : sv["gainDb"], (float) kSendOffDb));
                s->pre.set ((bool) sv["pre"]); s->followMute.set (sv.hasProperty ("followMute") ? (bool) sv["followMute"] : true);
                s->mute.set (muted);
                surroundPanFromVar (*s, sv["surroundPan"]);
            }
            if (inserts) slotsFromVar (s->slots, sv["slots"], factory, sr, block, kSendSlots);
            seen.push_back (s);
        }
    if (levels)
    for (auto& s : l.pool)                                         // sends the other side did not have are switched off
        if (std::find (seen.begin(), seen.end(), s.get()) == seen.end()) { s->gainDb.set (-100.0f); s->mute.set (false); }
}

/** The LC key's settings, saved only once they differ from the defaults (off, 80 Hz, 48 dB / octave). */
static void lowCutToVar (var& o, const LowCut& lc)
{
    if (! lc.on.get() && lc.hz.get() == lowcut::kDefaultHz && lc.slope.load() == lowcut::kDefaultSlope && ! lc.linear.get()) return;
    var l = obj();
    put (l, "on", lc.on.get()); put (l, "hz", lc.hz.get()); put (l, "slope", lc.slope.load());
    if (lc.linear.get()) put (l, "linear", true);
    put (o, "lowCut", l);
}
static void lowCutFromVar (LowCut& lc, const var& v, double sr, int block)
{
    const var l = v["lowCut"];
    const bool on = l.isObject() && (bool) l["on"];
    const float hz = l.isObject() && l.hasProperty ("hz") ? (float) (double) l["hz"] : lowcut::kDefaultHz;
    const int slope = l.isObject() && l.hasProperty ("slope") ? (int) l["slope"] : lowcut::kDefaultSlope;
    lc.hz.set (std::isfinite (hz) ? juce::jlimit (lowcut::kMinHz, (float) lowcut::maxHz (sr > 0.0 ? sr : 48000.0), hz) : lowcut::kDefaultHz);    // (as setDesign keeps it)
    lc.slope.store (juce::jlimit (0, lowcut::kNumSlopes - 1, slope));
    lc.linear.set (l.isObject() && (bool) l["linear"]);
    lc.prepare (sr, block, 2);
    lc.setOn (on);                                                    // (the filter is designed now, so it is in the plan at once)
}

var stripToVar (const StripState& s, const juce::Uuid& trackId, bool inserts)
{
    var so = obj();
    put (so, "track", trackId.toString()); put (so, "gainDb", s.gainDb.get()); if (s.inGainDb.get() != 0.0f) put (so, "inGainDb", s.inGainDb.get()); put (so, "pan", s.pan.get());
    put (so, "panL", s.panL.get()); put (so, "panR", s.panR.get());
    put (so, "mute", s.mute.get()); put (so, "solo", s.solo.get());
    put (so, "outOn", s.outOn.get()); put (so, "outDest", s.outDest.toString());
    surroundPanToVar (so, "outSurroundPan", s.outSend);
    if (const auto vm = s.vcaMask.load(); vm != 0) put (so, "vcaMask", (juce::int64) vm);
    put (so, "sendList", sendsToVar (s.sends, inserts, trackId));
    if (inserts) { put (so, "slots", slotsToVar (s.slots)); postSlotToVar (so, s.slots); }
    lowCutToVar (so, s.lowCut);
    if (s.polarity.get()) put (so, "polarity", true);               // 3.31.0 (only when on: a project without it reads as off)
    return so;
}

void stripFromVar (StripState& s, const var& sv, const InsertFactory& factory, double sr, int block, bool inserts, const std::vector<juce::Uuid>& legacyFx, bool faders = true, bool pan = true, bool sendLevels = true)
{
    if (pan) { s.pan.set (panFromVar (sv["pan"])); if (sv.hasProperty ("panL")) { s.panL.set (panFromVar (sv["panL"])); s.panR.set (panFromVar (sv["panR"])); } }
    if (faders)
    {
        s.gainDb.set (dbFromVar (sv["gainDb"]));
        s.inGainDb.set (sv.hasProperty ("inGainDb") ? dbFromVar (sv["inGainDb"]) : 0.0f);
        s.mute.set ((bool) sv["mute"]); s.solo.set ((bool) sv["solo"]);
        s.outOn.set (sv.hasProperty ("outOn") ? (bool) sv["outOn"] : false);          // older projects had no output button: nothing was routed that way
        s.outDest = juce::Uuid (sv["outDest"].toString());
        s.vcaMask.store ((juce::uint32) (juce::int64) sv.getProperty ("vcaMask", (juce::int64) 0));
    }
    if (pan) surroundPanFromVar (s.outSend, sv["outSurroundPan"]);
    if (sv.hasProperty ("sendList")) sendsFromVar (s.sends, sv["sendList"], factory, sr, block, inserts, sendLevels);
    else if (sendLevels)
        if (auto* old = sv["sends"].getArray())                   // projects from before buses: one send level per effects channel
        for (int k = 0; k < old->size() && k < (int) legacyFx.size(); ++k)
            if ((double) (*old)[k] > kSendOffDb) s.sends.get (legacyFx[(size_t) k])->gainDb.set (dbFromVar ((*old)[k], (float) kSendOffDb));
    if (inserts) { slotsFromVar (s.slots, sv["slots"], factory, sr, block); postSlotFromVar (s.slots, sv, factory, sr, block); }
    if (faders) { lowCutFromVar (s.lowCut, sv, sr, block); s.polarity.set ((bool) sv.getProperty ("polarity", false)); }
}

var busToVar (const BusState& s, const juce::Uuid& busId, bool inserts, bool withOutput)
{
    var o = obj();
    put (o, "bus", busId.toString()); put (o, "gainDb", s.gainDb.get()); put (o, "mute", s.mute.get()); put (o, "solo", s.solo.get());
    if (s.inGainDb.get() != 0.0f) put (o, "inGainDb", s.inGainDb.get());
    if (s.pan.get() != 0.0f) put (o, "pan", s.pan.get());
    if (withOutput) { put (o, "outFirst", s.outFirst.load()); if (s.isMain.get()) put (o, "main", true); if (s.hpFirst.load() >= 0) put (o, "hpFirst", s.hpFirst.load()); }
    // 4.3.0 (the immersive mix): the format this bus has in this mix alone, and the layout its encoder bus is heard in (only when set: a bus
    // without them is as every bus was). With the output: they belong to the mix as a whole, and a balance copied to another mixer leaves them.
    if (withOutput && s.fmt.load() != 0)     put (o, "mixFormat", surround::key ((BusFormat) s.fmt.load()));
    if (withOutput && s.monitor.load() != 0)                         // (4.4.0: or headphones - fermata's own binaural render)
        put (o, "monitor", immersive::monitorIsBinaural (s.monitor.load()) ? juce::String ("binaural") : surround::key ((BusFormat) s.monitor.load()));
    put (o, "outOn", s.outOn.get()); put (o, "outDest", s.outDest.toString());
    surroundPanToVar (o, "outSurroundPan", s.outSend);
    if (const auto vm = s.vcaMask.load(); vm != 0) put (o, "vcaMask", (juce::int64) vm);
    put (o, "sendList", sendsToVar (s.sends, inserts, busId));
    if (inserts) { put (o, "slots", slotsToVar (s.slots)); postSlotToVar (o, s.slots); }
    lowCutToVar (o, s.lowCut);
    if (s.polarity.get()) put (o, "polarity", true);                // 3.31.0 (Int Buses)
    return o;
}

void busFromVar (BusState& s, const var& v, const InsertFactory& factory, double sr, int block, bool inserts, bool withOutput, bool faders = true, bool sendLevels = true, bool pan = true)
{
    if (pan) s.pan.set (v.hasProperty ("pan") ? panFromVar (v["pan"]) : 0.0f);
    if (faders)
    {
        s.inGainDb.set (v.hasProperty ("inGainDb") ? dbFromVar (v["inGainDb"]) : 0.0f);
        s.gainDb.set (dbFromVar (v["gainDb"])); s.mute.set ((bool) v["mute"]); s.solo.set ((bool) v["solo"]);
        if (withOutput && v.hasProperty ("outFirst")) s.outFirst.store ((int) v["outFirst"]);
        if (withOutput) s.isMain.set ((bool) v.getProperty ("main", false));
        if (withOutput) s.hpFirst.store (juce::jlimit (-1, 4095, (int) v.getProperty ("hpFirst", -1)));
        if (withOutput)                                               // 4.3.0: see busToVar (a key that is missing: the project's format, the room's own layout)
        {
            const auto mf = v.getProperty ("mixFormat", {}).toString(), mo = v.getProperty ("monitor", {}).toString();
            s.fmt.store (mf.isNotEmpty() && surround::isSurround (surround::parse (mf)) && ! surround::isMonitorFormat (surround::parse (mf)) ? (int) surround::parse (mf) : 0);
            s.monitor.store (mo == "binaural" ? immersive::kMonitorBinaural : mo.isNotEmpty() ? (int) surround::parse (mo) : 0);
        }
        s.outOn.set (v.hasProperty ("outOn") ? (bool) v["outOn"] : false);
        s.outDest = juce::Uuid (v["outDest"].toString());
        s.vcaMask.store ((juce::uint32) (juce::int64) v.getProperty ("vcaMask", (juce::int64) 0));
    }
    if (pan) surroundPanFromVar (s.outSend, v["outSurroundPan"]);
    if (v.hasProperty ("sendList")) sendsFromVar (s.sends, v["sendList"], factory, sr, block, inserts, sendLevels);
    if (inserts) { slotsFromVar (s.slots, v["slots"], factory, sr, block); postSlotFromVar (s.slots, v, factory, sr, block); }
    if (faders) { lowCutFromVar (s.lowCut, v, sr, block); s.polarity.set ((bool) v.getProperty ("polarity", false)); }
}

var vcaStatesToVar (const MixerState& m, const std::vector<VcaDef>& defs)
{
    juce::Array<var> a;
    for (auto& d : defs)
    {
        const auto& s = m.vcas[juce::jlimit (0, kMaxVcas - 1, d.number - 1)];
        var o = obj();
        put (o, "number", d.number); put (o, "gainDb", s.gainDb.get()); put (o, "mute", s.mute.get()); put (o, "solo", s.solo.get());
        put (o, "shown", (m.vcaShown.load() & (1u << juce::jlimit (0, kMaxVcas - 1, d.number - 1))) != 0);
        a.add (o);
    }
    return a;
}
void vcaStatesFromVar (MixerState& m, const var& v)
{
    if (auto* a = v.getArray())
        for (auto& o : *a)
        {
            const int n = (int) o["number"];
            if (n < 1 || n > kMaxVcas) continue;
            auto& s = m.vcas[n - 1];
            s.gainDb.set (dbFromVar (o["gainDb"])); s.mute.set ((bool) o["mute"]);
            s.solo.set ((bool) o["solo"] && (bool) o["shown"]);          // (4.2.36: a VCA with no strip in this mixer is not soloed in it - see Project::showVca)
            if ((bool) o["shown"]) m.vcaShown.fetch_or (1u << (n - 1)); else m.vcaShown.fetch_and (~(1u << (n - 1)));
        }
}
} // namespace

Project::Project() { createDefaultDesign(); }

void Project::createDefaultDesign()
{
    inputs.clear(); tracks.clear(); buses.clear(); vcas.clear(); outputs.clear(); crMicInputs.clear(); tbOutputs.clear(); stageGainDb.clear(); stagePan.clear(); stagePlaybackDb = 0.0f; stageOutputDb = 0.0f; stageClickDb = 0.0f; stagePipeDb = 0.0f; altMixer = juce::Uuid::null(); ltcInput = -1; ltcOutput = -1; ltcOutOn = false; ltcInPort = {}; ltcOutPort = {}; lastImportWindow = juce::Uuid::null(); retireAllMixers(); takeWindows.clear(); edits.clear(); mastering = MasteringDef(); roomTone = RoomTone(); rxSeen.clear(); consonants.clear(); preampDevices.clear(); preampLinks.clear(); pitchPipe = PitchPipeDef(); click = ClickDef(); alignEnabled = true; alignSets.clear(); alignActive.clear();
    sampleRate = 0.0;                                                                                 // (3.9.0: chosen for the new project by the one making it)
    postFaderSlots = false;                                                                           // (3.40.0: a new project starts without the post-fader slots)
    windowFiles.clear(); missingWindowRefs.clear(); loadNotes.clear(); oldWindowFiles.clear();     // (nothing of the project that was open before: its missing files are not this one's)
    parkedMasterItems.clear(); parkedDdpClips.clear();                                                // (3.46.1: nor the mastering entries kept for its missing edits)
    layouts.clear();                                                                                  // (nor its saved Display Organiser layouts)
    ignoredMissing.clear(); windowBounds.clear(); filesMoved = false;                                // (3.18.2: nor its ignored missing files, its window places or its "moved" flag - they stayed, and were saved into the new project)
    setInputCount (8);
    setOutputCount (4);
    addMixer ("Processing mixer");
    addTakeWindow ("Piece 1");
    syncMixers();
}

BusDef& Project::addDefaultMainBus()
{
    auto& b = addBus ("Main", true);
    const auto id = b.id;
    for (auto& m : mixers)
        if (auto* bs = m->busFor (id)) { bs->isMain.set (true); bs->outFirst.store (0); }      // outputs 1-2 (the first pair of the audio driver)
    return *findBus (id);
}

void Project::syncWithDevice (const juce::StringArray& ins, const juce::StringArray& outs)
{
    if (ins.isEmpty() && outs.isEmpty()) return;
    bool differs = (int) inputs.size() != ins.size() || (int) outputs.size() != outs.size();
    for (int i = 0; i < ins.size() && ! differs; ++i) differs = inputs[(size_t) i].driverName != ins[i];
    for (int i = 0; i < outs.size() && ! differs; ++i) differs = outputs[(size_t) i].driverName != outs[i];
    if (! differs) return;
    inputs.resize ((size_t) juce::jmin (ins.size(), kMaxInputs));
    outputs.resize ((size_t) juce::jmin (outs.size(), 256));
    for (int i = 0; i < (int) inputs.size(); ++i)
    {
        inputs[(size_t) i].driverName = ins[i];
        if (inputs[(size_t) i].name == ins[i]) inputs[(size_t) i].name.clear();      // older projects stored the driver name here
    }
    for (int i = 0; i < (int) outputs.size(); ++i)
    {
        outputs[(size_t) i].driverName = outs[i];
        if (outputs[(size_t) i].name == outs[i]) outputs[(size_t) i].name.clear();     // older projects stored the driver name here
    }
    structureChanged();
}

void Project::setInputName (int i, const String& newName)
{
    if (! juce::isPositiveAndBelow (i, (int) inputs.size())) return;
    auto& in = inputs[(size_t) i];
    const auto old = in.name, trimmed = newName.trim();
    if (old == trimmed) return;
    in.name = trimmed;
    // a mono track fed by this input that still has an automatic name (or the old name) takes the new name,
    // so the name you give the input is the one at the top of the mixer strip
    if (trimmed.isNotEmpty())
        for (auto& t : tracks)
        {
            if (t.format != TrackFormat::Mono || t.inputOf (0) != i) continue;
            const bool automatic = t.name == old || t.name == in.driverName || (t.name.startsWith ("Mono ") && t.name.substring (5).containsOnly ("0123456789"));
            if (automatic) t.name = trimmed;
        }
    structureChanged();
}

String Project::inputLabel (int i) const
{
    if (i == kMaxInputs - 1 && ltcInPort.isNotEmpty()) return "LTC made from MIDI timecode (" + ltcInPort + ")";      // (3.56.0: AudioEngine::kLtcFromMidi)
    if (! juce::isPositiveAndBelow (i, (int) inputs.size())) return "(none)";
    const auto& in = inputs[(size_t) i];
    return String (i + 1) + " - " + inputShortName (i) + (in.name.isNotEmpty() ? " - " + in.name : String());
}

String Project::inputDeviceLabel (int i) const
{
    if (! juce::isPositiveAndBelow (i, (int) inputs.size())) return {};
    juce::String dev; int ch = 0;
    if (preampDriver != nullptr && preampDriver->deviceOf (i, dev, ch) && dev.isNotEmpty()) return dev + "-" + String (ch + 1);
    // not connected (or no driver yet): the setup's own patching
    for (auto& d : preampDevices)
        if (! d.map.empty()) { for (auto& pr : d.map) if (pr.second == i && d.name.isNotEmpty()) return d.name + "-" + String (pr.first + 1); }
    const PreampDeviceCfg* best = nullptr;                               // a device by its first input covers the inputs from there to the next device's first input
    for (auto& d : preampDevices)
        if (d.map.empty() && d.name.isNotEmpty() && d.firstInput <= i && (best == nullptr || d.firstInput > best->firstInput)) best = &d;
    if (best == nullptr) return {};
    for (auto& d : preampDevices) if (&d != best && d.map.empty() && d.firstInput > best->firstInput && d.firstInput <= i) return {};
    return best->name + "-" + String (i - best->firstInput + 1);
}

String Project::inputTag (int i) const
{
    if (! juce::isPositiveAndBelow (i, (int) inputs.size())) return {};
    const auto num = String (i + 1).paddedLeft ('0', 2);
    const auto dev = inputDeviceLabel (i);                               // "BHAP-12"
    const int dash = dev.lastIndexOfChar ('-');
    if (dash > 0 && dev.substring (dash + 1).containsOnly ("0123456789")) return num + "-" + dev.substring (0, dash) + "-" + dev.substring (dash + 1).paddedLeft ('0', 2);
    return num + "-" + inputShortName (i);
}

String Project::driverNamePrefix() const
{
    juce::uint64 key = (juce::uint64) inputs.size() * 0x9E3779B97F4A7C15ull;                       // the driver names as they are now (cheap: no copies)
    for (auto& in : inputs) key = (key ^ (juce::uint64) in.driverName.hashCode64()) * 1099511628211ull;
    if (prefixKnown && key == prefixKey) return prefixCache;
    prefixCache = findDriverNamePrefix(); prefixKey = key; prefixKnown = true;
    return prefixCache;
}

String Project::findDriverNamePrefix() const
{
    if (inputs.size() < 2) return {};
    String p = inputs.front().driverName;
    for (auto& in : inputs)
    {
        int n = 0;
        while (n < p.length() && n < in.driverName.length() && p[n] == in.driverName[n]) ++n;
        p = p.substring (0, n);
    }
    // only whole words come off, and what is left must still say something (a letter in it): "MAD Input 12" -> "Input 12", never "12"
    for (int sp = p.lastIndexOfChar (' '); sp > 0; sp = p.substring (0, sp).lastIndexOfChar (' '))
    {
        const auto cand = p.substring (0, sp + 1);
        bool ok = true;
        for (auto& in : inputs) ok = ok && in.driverName.length() > cand.length() && in.driverName.substring (cand.length()).containsAnyOf ("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ");
        if (ok) return cand;
    }
    return {};
}

String Project::inputShortName (int i) const
{
    if (! juce::isPositiveAndBelow (i, (int) inputs.size())) return {};
    const auto dev = inputDeviceLabel (i);
    if (dev.isNotEmpty()) return dev;
    const auto& in = inputs[(size_t) i];
    if (in.driverName.isEmpty()) return "Input " + String (i + 1);
    const auto pre = driverNamePrefix();
    return pre.isNotEmpty() && in.driverName.startsWith (pre) ? in.driverName.substring (pre.length()) : in.driverName;
}

String Project::outputLabel (int i) const
{
    if (! juce::isPositiveAndBelow (i, (int) outputs.size())) return String (i + 1);
    const auto& o = outputs[(size_t) i];
    return String (i + 1) + " - " + (o.driverName.isNotEmpty() ? o.driverName : "Output " + String (i + 1)) + (o.name.isNotEmpty() ? " - " + o.name : String());
}

void Project::setInputCount (int n)
{
    n = juce::jlimit (0, kMaxInputs, n);
    inputs.resize ((size_t) n);
    structureChanged();
}

void Project::setOutputCount (int n)
{
    n = juce::jlimit (0, 128, n);
    outputs.resize ((size_t) n);
    structureChanged();
}

std::pair<int, int> Project::matchMixerToEdit (MixerState& m, const EditDef& e) const
{
    const auto rows = editTracks (e);
    auto inEdit = [&rows] (const juce::Uuid& id) { return std::any_of (rows.begin(), rows.end(), [&id] (const TrackDef* t) { return t != nullptr && t->id == id; }); };
    int hidden = 0;
    for (auto& t : tracks)
        if (! inEdit (t.id) && ! m.isStripHidden (t.id)) { m.hiddenStrips.push_back (t.id); m.stripFor (t.id)->solo.set (false); ++hidden; }
    const auto before = m.hiddenStrips.size();
    m.hiddenStrips.erase (std::remove_if (m.hiddenStrips.begin(), m.hiddenStrips.end(), [&inEdit] (const juce::Uuid& id) { return inEdit (id); }), m.hiddenStrips.end());
    return { hidden, (int) (before - m.hiddenStrips.size()) };
}

std::vector<const TrackDef*> Project::editTracks (const EditDef& e) const
{
    std::vector<const TrackDef*> v;
    if (e.trackIds.empty()) { for (auto& t : tracks) if (e.showLtc || ! t.isLtc) v.push_back (&t); return v; }
    for (auto& id : e.trackIds) for (auto& t : tracks) if (t.id == id) { if (e.showLtc || ! t.isLtc) v.push_back (&t); break; }
    return v;
}

std::vector<std::pair<juce::Uuid, std::pair<juce::String, int>>> Project::missingTracksOf (const EditDef& e) const
{
    std::vector<std::pair<juce::Uuid, std::pair<juce::String, int>>> out;
    auto scan = [&] (const std::vector<EditRegion>& rs)
    {
        for (auto& r : rs) for (auto& f : r.files)
        {
            bool have = false; for (auto& t : tracks) if (t.id == f.trackId) { have = true; break; }
            if (have) continue;
            bool listed = false; for (auto& o : out) if (o.first == f.trackId) { listed = true; break; }
            if (! listed) out.push_back ({ f.trackId, { f.trackName.isNotEmpty() ? f.trackName : juce::String ("Track"), juce::jmax (1, f.numChannels) } });
        }
    };
    scan (e.regions); scan (e.overdubs);
    return out;
}

void Project::restoreTrack (const juce::Uuid& id, const juce::String& trackName, int channels)
{
    for (auto& t : tracks) if (t.id == id) return;
    auto& t = addTrack (trackName, channels >= 2 ? TrackFormat::Stereo : TrackFormat::Mono, 0);
    t.id = id; t.inputs.fill (-1);                       // a restored track has no input: it only plays the edit's audio
    syncMixers();
    structureChanged();
}

void Project::materialiseEditTracks (EditDef& e) const
{
    if (! e.trackIds.empty()) return;
    for (auto& t : tracks) e.trackIds.push_back (t.id);
}

TrackDef& Project::addTrack (const String& trackName, TrackFormat f, int firstInput)
{
    TrackDef t;
    t.name = trackName; t.format = f;
    assignInputsFrom (t, juce::jmax (0, firstInput));
    tracks.push_back (t);
    syncMixers();
    structureChanged();
    return tracks.back();
}

void Project::assignInputsFrom (TrackDef& t, int first) const
{
    t.inputs.fill (-1);
    const int n = (int) inputs.size();
    for (int c = 0; c < t.channelCount(); ++c)
        t.inputs[(size_t) c] = (first + c < n || n == 0) ? first + c : -1;
}

void Project::moveTrack (int from, int to)
{
    const int n = (int) tracks.size();
    if (! juce::isPositiveAndBelow (from, n) || ! juce::isPositiveAndBelow (to, n) || from == to) return;
    auto t = tracks[(size_t) from];
    tracks.erase (tracks.begin() + from);
    tracks.insert (tracks.begin() + to, t);
    structureChanged();
}

/** 4.1.0: several tracks moved together (the Project designer's drag, and Move up / Move down with several selected). 'rows' are taken out and put
    back, in the order they had, in front of the track that was at 'insertBefore' (the number of tracks: at the end). Returns where the first of them
    is afterwards (-1: nothing moved). */
int Project::moveTracks (std::vector<int> rows, int insertBefore)
{
    const int n = (int) tracks.size();
    std::sort (rows.begin(), rows.end()); rows.erase (std::unique (rows.begin(), rows.end()), rows.end());
    rows.erase (std::remove_if (rows.begin(), rows.end(), [n] (int r) { return ! juce::isPositiveAndBelow (r, n); }), rows.end());
    if (rows.empty()) return -1;
    insertBefore = juce::jlimit (0, n, insertBefore);
    std::vector<TrackDef> moving, staying;
    int at = 0;                                                        // how many of those staying are in front of the place
    for (int i = 0; i < n; ++i)
    {
        const bool moves = std::binary_search (rows.begin(), rows.end(), i);
        if (moves) moving.push_back (tracks[(size_t) i]);
        else { if (i < insertBefore) ++at; staying.push_back (tracks[(size_t) i]); }
    }
    std::vector<TrackDef> now (staying.begin(), staying.begin() + at);
    now.insert (now.end(), moving.begin(), moving.end());
    now.insert (now.end(), staying.begin() + at, staying.end());
    bool same = true;
    for (int i = 0; i < n && same; ++i) same = now[(size_t) i].id == tracks[(size_t) i].id;
    if (same) return -1;
    tracks = std::move (now);
    structureChanged();
    return at;
}

void Project::removeTrack (int index)
{
    if (juce::isPositiveAndBelow (index, (int) tracks.size()))
    {
        forgetStrips ({ tracks[(size_t) index].id });
        tracks.erase (tracks.begin() + index);
    }
    structureChanged();
}

void Project::forgetStrips (const std::vector<juce::Uuid>& going)
{
    for (auto& m : mixers) striporder::forget (m->stripPlaces, striporder::itemsOf (*this, *m), going);
    for (auto& m : mixers) for (auto& id : going) m->setPin (id, 0);      // 4.2.14: nor is it pinned any more
}

BusDef& Project::addBus (const String& busName, bool external, BusFormat format)
{
    BusDef f; f.name = busName; f.external = external;
    f.format = (! external && surround::isMonitorFormat (format)) ? BusFormat::Stereo : format;
    buses.push_back (f);
    syncMixers();
    structureChanged();
    return buses.back();
}

void Project::removeBus (int index)
{
    if (juce::isPositiveAndBelow (index, (int) buses.size()))
    {
        forgetStrips ({ buses[(size_t) index].id });
        buses.erase (buses.begin() + index);
    }
    structureChanged();
}

VcaDef* Project::addVca (const juce::String& vcaName, bool inProcessingAndEditMixers)
{
    for (int n = 1; n <= kMaxVcas; ++n)
        if (vcaByNumber (n) == nullptr)
        {
            VcaDef d; d.number = n; d.name = vcaName;
            vcas.push_back (d);
            std::sort (vcas.begin(), vcas.end(), [] (const VcaDef& x, const VcaDef& y) { return x.number < y.number; });
            if (inProcessingAndEditMixers)
                for (size_t i = 0; i < mixers.size(); ++i) if (i == 0 || ! mixers[i]->editId.isNull()) mixers[i]->vcaShown.fetch_or (1u << (n - 1));
            structureChanged();
            return findVca (d.id);
        }
    return nullptr;
}

void Project::removeVca (const juce::Uuid& id)
{
    for (size_t i = 0; i < vcas.size(); ++i)
        if (vcas[i].id == id)
        {
            const int bit = vcas[i].number - 1;
            for (auto& m : mixers)                                         // nothing is controlled by it any more, and a later VCA with this number starts fresh
            {
                for (auto& s : m->stripPool) s->vcaMask.fetch_and (~(1u << bit));
                for (auto& b : m->busPool)   b->vcaMask.fetch_and (~(1u << bit));
                m->vcaShown.fetch_and (~(1u << bit));
                m->vcas[bit].gainDb.set (0.0f); m->vcas[bit].mute.set (false); m->vcas[bit].solo.set (false);
            }
            forgetStrips ({ id });
            vcas.erase (vcas.begin() + (std::ptrdiff_t) i);
            break;
        }
    structureChanged();
}

void Project::showVca (MixerState& m, const VcaDef& vca, bool shown)
{
    const juce::uint32 bit = 1u << juce::jlimit (0, kMaxVcas - 1, vca.number - 1);
    if (shown) m.vcaShown.fetch_or (bit); else m.vcaShown.fetch_and (~bit);
    // 4.2.36: a VCA's strip taken out of a mixer lets go of its SOLO there, as an audio strip does when it is hidden (MixerStrip::hideStrips):
    // the solo went on silencing everything the VCA does not control, with no lit S anywhere in the window to say why. Its level and its MUTE
    // are kept, as the Remove strip button says (the strips it controls still show its number).
    if (! shown) m.vcas[juce::jlimit (0, kMaxVcas - 1, vca.number - 1)].solo.set (false);
    markDirty(); structureChanged();
}

VcaDef* Project::findVca (const juce::Uuid& id)             { for (auto& v : vcas) if (v.id == id) return &v; return nullptr; }
const VcaDef* Project::findVca (const juce::Uuid& id) const { for (auto& v : vcas) if (v.id == id) return &v; return nullptr; }
VcaDef* Project::vcaByNumber (int number)                    { for (auto& v : vcas) if (v.number == number) return &v; return nullptr; }

void Project::setVcaMember (MixerState& m, const VcaDef& vca, const juce::Uuid& node, bool on)
{
    const juce::uint32 bit = 1u << juce::jlimit (0, kMaxVcas - 1, vca.number - 1);
    std::atomic<juce::uint32>* mask = nullptr;
    switch (kindOf (node))
    {
        case NodeKind::Track:  mask = &m.stripFor (node)->vcaMask; break;
        case NodeKind::IntBus: mask = &m.busFor (node)->vcaMask; break;       // (an Ext Bus, being where sound leaves, is never controlled by a VCA)
        default: return;
    }
    if (on) mask->fetch_or (bit); else mask->fetch_and (~bit);
    markDirty();
}

bool Project::isVcaMember (const MixerState& m, const VcaDef& vca, const juce::Uuid& node) const
{
    const juce::uint32 bit = 1u << juce::jlimit (0, kMaxVcas - 1, vca.number - 1);
    for (auto& s : m.stripPool) if (s->trackId == node) return (s->vcaMask.load() & bit) != 0;
    for (auto& b : m.busPool)   if (b->busId == node)   return (b->vcaMask.load() & bit) != 0;
    return false;
}

std::vector<int> Project::busIndices (bool external) const
{
    std::vector<int> r;
    for (size_t i = 0; i < buses.size(); ++i) if (buses[i].external == external) r.push_back ((int) i);
    return r;
}

void Project::moveBus (int index, int delta)
{
    if (! juce::isPositiveAndBelow (index, (int) buses.size()) || delta == 0) return;
    const auto same = busIndices (buses[(size_t) index].external);
    const auto pos = (int) (std::find (same.begin(), same.end(), index) - same.begin());
    const int to = pos + delta;
    if (! juce::isPositiveAndBelow (to, (int) same.size())) return;
    std::swap (buses[(size_t) same[(size_t) pos]], buses[(size_t) same[(size_t) to]]);
    structureChanged();
}

BusDef* Project::findBus (const juce::Uuid& id)
{
    for (auto& b : buses) if (b.id == id) return &b;
    return nullptr;
}

NodeKind Project::kindOf (const juce::Uuid& id) const
{
    for (auto& t : tracks) if (t.id == id) return NodeKind::Track;
    for (auto& b : buses) if (b.id == id) return b.external ? NodeKind::ExtBus : NodeKind::IntBus;
    for (auto& v : vcas)  if (v.id == id) return NodeKind::Vca;
    return NodeKind::None;
}

void Project::setChannelColour (const juce::Uuid& id, juce::uint32 argb)
{
    for (auto& t : tracks) if (t.id == id) { t.colour = argb; changed(); return; }
    for (auto& b : buses)  if (b.id == id) { b.colour = argb; changed(); return; }
    for (auto& v : vcas)   if (v.id == id) { v.colour = argb; changed(); return; }
}

juce::uint32 Project::channelColour (const juce::Uuid& id) const
{
    for (auto& t : tracks) if (t.id == id) return t.colour;
    for (auto& b : buses)  if (b.id == id) return b.colour;
    for (auto& v : vcas)   if (v.id == id) return v.colour;
    return 0;
}

String Project::outputFedBy (int out) const
{
    juce::StringArray names;
    for (auto& m : mixers)
        for (auto& b : buses)
            if (b.external)
                for (auto& bs : m->busPool)
                    if (bs->busId == b.id)
                    {
                        const int f = bs->outFirst.load(), w = surround::speakerChannels (b.format), h = bs->hpFirst.load();
                        if ((f >= 0 && out >= f && out < f + w) || (surround::isMonitorFormat (b.format) && h >= 0 && (out == h || out == h + 1)))
                            names.add (m->name + ": " + b.name);
                    }
    return names.joinIntoString (", ");
}

String Project::mixerOutputsText (const MixerState& m) const
{
    juce::StringArray parts;
    for (auto& b : buses)
        if (b.external)
            for (auto& bs : m.busPool)
                if (bs->busId == b.id)
                {
                    const int f = bs->outFirst.load(), w = surround::speakerChannels (b.format), h = bs->hpFirst.load();
                    if (f >= 0) parts.add (b.name + " -> " + juce::String (f + 1) + "-" + juce::String (f + w));
                    if (surround::isMonitorFormat (b.format) && h >= 0) parts.add (b.name + " headphones -> " + juce::String (h + 1) + "-" + juce::String (h + 2));
                }
    return parts.isEmpty() ? juce::String ("(no outputs)") : parts.joinIntoString (", ");
}

String Project::nodeName (const juce::Uuid& id) const
{
    for (auto& t : tracks) if (t.id == id) return t.name;
    for (auto& b : buses) if (b.id == id) return b.name;
    for (auto& v : vcas)  if (v.id == id) return v.label();
    return {};
}

bool Project::faderFeeds (MixerState& m, const juce::Uuid& id, const juce::Uuid& bus) const
{
    bool outOn = false; juce::Uuid outDest;
    switch (kindOf (id))
    {
        case NodeKind::Track:  { auto* s = m.stripFor (id); outOn = s->outOn.get(); outDest = s->outDest; break; }
        case NodeKind::IntBus: { auto* b = m.busFor (id);   outOn = b->outOn.get(); outDest = b->outDest; break; }
        default: return false;
    }
    if (! outOn || bus == id) return false;
    if (! outDest.isNull()) return outDest == bus;
    for (auto& b : buses) if (b.id == bus) return b.external && m.busFor (b.id)->isMain.get();       // 'Main': every Ext Bus ticked Main out
    return false;
}

std::vector<juce::Uuid> Project::sendDialBuses (MixerState& m, const juce::Uuid& id) const
{
    std::vector<juce::Uuid> out;
    SendList* sends = nullptr;
    switch (kindOf (id))
    {
        case NodeKind::Track:  sends = &m.stripFor (id)->sends; break;
        case NodeKind::IntBus: sends = &m.busFor (id)->sends; break;
        default: return out;
    }
    std::set<juce::Uuid> fed;                                             // where the fader already sends
    for (auto& b : buses) if (faderFeeds (m, id, b.id)) fed.insert (b.id);
    auto shown = [&] (const juce::Uuid& bus)
    {
        if (fed.count (bus) == 0) return true;
        auto* s = sends->find (bus);
        return s != nullptr && s->active();                               // (a send there already turned up stays in sight)
    };
    auto has = [&] (const juce::Uuid& bus) { return std::find (out.begin(), out.end(), bus) != out.end(); };
    for (auto& b : buses) if (b.external && b.id != id && fed.count (b.id) == 0 && m.busFor (b.id)->isMain.get()) out.push_back (b.id);
    for (auto& b : buses) if (! b.external && b.id != id && shown (b.id)) out.push_back (b.id);
    for (auto& b : buses) if (b.external && b.id != id && ! has (b.id) && shown (b.id)) out.push_back (b.id);
    return out;
}

SendList* Project::sendsOf (MixerState& m, const juce::Uuid& id) const
{
    switch (kindOf (id))
    {
        case NodeKind::Track:  return &m.stripFor (id)->sends;
        case NodeKind::IntBus: return &m.busFor (id)->sends;
        default: break;
    }
    return nullptr;
}

bool Project::routeLeadsTo (const MixerState& cm, const juce::Uuid& from, const juce::Uuid& target) const
{
    auto& m = const_cast<MixerState&> (cm);
    std::vector<juce::Uuid> todo { from }, seen;
    while (! todo.empty())
    {
        const auto cur = todo.back(); todo.pop_back();
        if (cur == target) return true;
        if (std::find (seen.begin(), seen.end(), cur) != seen.end()) continue;
        seen.push_back (cur);
        if (auto* l = sendsOf (m, cur))
            for (auto& s : l->pool) if (s->active()) todo.push_back (s->dest);
        // 4.2.36: and where its fader goes, when its output is on and set to a bus of its own choosing ('Main' is the Ext Buses, which lead nowhere)
        bool on = false; juce::Uuid out = juce::Uuid::null();
        switch (kindOf (cur))
        {
            case NodeKind::Track:  { auto* st = m.stripFor (cur); on = st->outOn.get(); out = st->outDest; break; }
            case NodeKind::IntBus: { auto* bs = m.busFor (cur);   on = bs->outOn.get(); out = bs->outDest; break; }
            default: break;
        }
        if (on && ! out.isNull()) todo.push_back (out);
    }
    return false;
}

bool Project::sendAllowed (const MixerState& cm, const juce::Uuid& src, const juce::Uuid& dest) const
{
    const auto sk = kindOf (src), dk = kindOf (dest);
    if (src == dest || (sk != NodeKind::Track && sk != NodeKind::IntBus) || dk == NodeKind::None) return false;
    return ! routeLeadsTo (cm, dest, src);            // would dest (through the sends and the outputs that are on) already lead back to src?
}

bool Project::outputAllowed (const MixerState& cm, const juce::Uuid& src, const juce::Uuid& dest) const
{
    if (dest.isNull()) return true;                   // 'Main'
    const auto sk = kindOf (src), dk = kindOf (dest);
    if (sk != NodeKind::Track && sk != NodeKind::IntBus) return false;
    if (dk != NodeKind::IntBus && dk != NodeKind::ExtBus) return true;      // (a bus that is gone: the engine sends it to 'Main', as it always has)
    return src != dest && ! routeLeadsTo (cm, dest, src);
}

juce::String Project::backupWithCurrentWindows (const juce::String& backupText, const juce::String& currentText)
{
    var b, c;
    if (juce::JSON::parse (backupText, b).failed() || ! isRealObject (b) || juce::JSON::parse (currentText, c).failed() || ! isRealObject (c)) return backupText;      // (4.2.38: not a list - see isRealObject)
    for (auto* key : { "mixerFiles", "editMixerFiles", "takeWindowFiles", "editFiles", "mixers", "takeWindows", "edits" })
    {
        if (c.hasProperty (key)) b.getDynamicObject()->setProperty (key, c[key]);
        else b.getDynamicObject()->removeProperty (key);
    }
    return juce::JSON::toString (b);
}

SendResult Project::setSendLevel (MixerState& m, const juce::Uuid& src, const juce::Uuid& dest, float db)
{
    auto* l = sendsOf (m, src);
    if (l == nullptr) return SendResult::Refused;
    auto* s = l->find (dest);
    const bool turningOn = db > kSendOffDb && (s == nullptr || ! s->active());
    if (turningOn && ! sendAllowed (m, src, dest)) return SendResult::Refused;
    if (s == nullptr) { if (db <= kSendOffDb) return SendResult::Changed; s = l->get (dest); }
    s->gainDb.set (db <= kSendOffDb ? -100.0f : db);
    markDirty();
    return turningOn ? SendResult::RoutingChanged : SendResult::Changed;
}

MixerState& Project::addMixer (const String& mixerName)
{
    auto m = std::make_unique<MixerState>();
    m->name = mixerName;
    const auto at = (size_t) cueEnd();                  // cue mixers go before the Edit mixers
    mixers.insert (mixers.begin() + (std::ptrdiff_t) at, std::move (m));
    syncMixers();
    structureChanged();
    if (onNewWindow) onNewWindow();
    return *mixers[at];
}

void Project::removeMixer (int index)
{
    if (juce::isPositiveAndBelow (index, (int) mixers.size()))
        { retiredMixers.push_back (std::move (mixers[(size_t) index])); mixers.erase (mixers.begin() + index); }   // kept alive: the audio thread may still hold a pointer
    structureChanged();
}

TakeWindowDef& Project::addTakeWindow (const String& windowName)
{
    auto w = std::make_unique<TakeWindowDef>();
    w->name = windowName;
    takeWindows.push_back (std::move (w));
    structureChanged();
    if (onNewWindow) onNewWindow();
    return *takeWindows.back();
}

void Project::removeTakeWindow (int index)
{
    if (juce::isPositiveAndBelow (index, (int) takeWindows.size()))
        takeWindows.erase (takeWindows.begin() + index);
    structureChanged();
}

EditDef& Project::addEdit (const String& editName, const juce::Uuid& windowId)
{
    auto e = std::make_unique<EditDef>();
    e->name = editName; e->windowId = windowId;
    edits.push_back (std::move (e));
    if (syncEditMixers()) structureChanged();           // the new Edit gets its own mixer
    else changed();
    if (onNewWindow) onNewWindow();
    return *edits.back();
}

MixerState& Project::makeEditMixer (const EditDef& e)
{
    auto m = std::make_unique<MixerState>();
    m->name = e.name; m->editId = e.id;
    mixers.push_back (std::move (m));
    auto& mx = *mixers.back();
    syncMixers();
    // it starts as a copy of the processing mixer: levels, pans, mutes, sends, plug-ins, and the same Ext buses going to the same outputs
    for (auto& src : mixers)
    {
        if (! src->editId.isNull()) continue;
        applyMix (mx, mixSnapshot (*src, true), restoreSampleRate, restoreBlock);
        mx.ditherBits.store (src->ditherBits.load());
        for (auto& b : buses)
            if (b.external)
            {
                const BusState* sb = nullptr;
                for (auto& p : src->busPool) if (p->busId == b.id) sb = p.get();
                if (sb != nullptr) { mx.busFor (b.id)->outFirst.store (sb->outFirst.load()); mx.busFor (b.id)->isMain.set (sb->isMain.get()); }
            }
        break;                                           // (the first mixer that is not an Edit mixer is the processing mixer)
    }
    return mx;
}

bool Project::syncEditMixers()
{
    bool any = false;
    for (size_t i = mixers.size(); i-- > 0;)             // mixers whose Edit is gone
        if (! mixers[i]->editId.isNull() && findEdit (mixers[i]->editId) == nullptr)
        {
            retiredMixers.push_back (std::move (mixers[i])); mixers.erase (mixers.begin() + (std::ptrdiff_t) i); any = true;
        }
    if (cueEnd() == 0) return any;                       // no processing mixer to copy from (cannot normally happen)
    for (auto& e : edits)
    {
        if (auto* m = mixerOfEdit (e->id)) { if (m->name != e->name) { m->name = e->name; any = true; } }
        else { makeEditMixer (*e); any = true; }
    }
    return any;
}

EditDef* Project::findEdit (const juce::Uuid& id)
{
    for (auto& e : edits) if (e->id == id) return e.get();
    return nullptr;
}

EditDef* Project::editForWindow (const juce::Uuid& windowId)
{
    for (auto& e : edits) if (e->windowId == windowId) return e.get();
    return nullptr;
}

TakeGroup* Project::findTake (const juce::Uuid& windowId, const juce::Uuid& takeId)
{
    if (auto* w = findTakeWindow (windowId)) return w->findGroup (takeId);
    return nullptr;
}

bool Project::originalFileOf (const EditDef& e, const EditRegion& r, const RegionFile& f, RegionFile::Before& out)
{
    if (auto* g = findTake (r.windowId, r.takeId))
        for (auto& tf : g->files)
            if (tf.trackId == f.trackId && tf.file != juce::File()) { out.file = tf.file; out.fileStart = 0; return true; }
    // the take has gone from its take window: a piece of the same take that still plays this track's whole file (nothing swapped in, from the take's start)
    if (r.takeId.isNull()) return false;                    // (a piece that names no take - brought in from an AAF, say - has no such relatives)
    for (auto* list : { &e.regions, &e.overdubs })
        for (auto& o : *list)
        {
            if (o.takeId != r.takeId || o.windowId != r.windowId || o.sourceLength != r.sourceLength || o.waiting.active()) continue;
            for (auto& of : o.files)
                if (of.trackId == f.trackId && of.before.empty() && of.fileStart == 0 && of.rxFrom == juce::File() && of.file != f.file
                    && ! of.file.getParentDirectory().getFileName().equalsIgnoreCase ("Fixes"))
                { out.file = of.file; out.fileStart = 0; return true; }
        }
    return false;
}

TrackDef* Project::findTrack (const juce::Uuid& id)
{
    for (auto& t : tracks) if (t.id == id) return &t;
    return nullptr;
}

TakeWindowDef* Project::findTakeWindow (const juce::Uuid& id)
{
    for (auto& w : takeWindows) if (w->id == id) return w.get();
    return nullptr;
}

juce::String Project::canMoveTakeClips (const juce::Uuid& windowId, const juce::Uuid& fromTrack, const juce::Uuid& toTrack, const std::vector<juce::Uuid>& takes)
{
    auto* w = findTakeWindow (windowId);
    const auto* from = findTrack (fromTrack);
    const auto* to = findTrack (toTrack);
    if (w == nullptr || from == nullptr || to == nullptr) return "Nothing to move.";
    if (fromTrack == toTrack) return "Drop them on another track.";
    if (from->isLtc || to->isLtc) return "The LTC track holds the timecode: clips are not moved onto it or off it.";
    juce::StringArray busy; int clips = 0, channels = 0;
    for (auto& id : takes)
        if (auto* g = w->findGroup (id))
        {
            const TakeFile* f = nullptr; bool occupied = false;
            for (auto& tf : g->files) { if (tf.trackId == fromTrack) f = &tf; if (tf.trackId == toTrack) occupied = true; }
            if (f == nullptr) continue;
            ++clips;
            if (occupied) busy.add ("take " + pad3 (g->number));
            if (juce::jmax (1, f->numChannels) != to->channelCount()) channels = juce::jmax (1, f->numChannels);
        }
    if (clips == 0) return "None of these takes has a clip on " + from->name + ".";
    if (! busy.isEmpty())
        return to->name + " already has audio in " + (busy.size() <= 4 ? busy.joinIntoString (", ") : busy[0] + ", " + busy[1] + ", " + busy[2] + " and " + juce::String (busy.size() - 3) + " more")
               + ". Nothing was moved.";
    auto chName = [] (int n) { return n == 1 ? juce::String ("mono") : n == 2 ? juce::String ("stereo") : juce::String (n) + "-channel"; };
    if (channels > 0) return "The clips are " + chName (channels) + " and " + to->name + " is a " + chName (to->channelCount()) + " track. Nothing was moved.";
    return {};
}

int Project::moveTakeClips (const juce::Uuid& windowId, const juce::Uuid& fromTrack, const juce::Uuid& toTrack, const std::vector<juce::Uuid>& takes,
                            juce::String& why, int* editPieces)
{
    if (editPieces != nullptr) *editPieces = 0;
    why = canMoveTakeClips (windowId, fromTrack, toTrack, takes);
    if (why.isNotEmpty()) return 0;
    auto* w = findTakeWindow (windowId);
    const auto* to = findTrack (toTrack);
    std::set<juce::Uuid> moved;
    for (auto& id : takes)
        if (auto* g = w->findGroup (id); g != nullptr && moved.count (id) == 0)
        {
            bool any = false;
            for (auto& tf : g->files) if (tf.trackId == fromTrack) { tf.trackId = toTrack; tf.trackName = to->name; any = true; }
            if (! any) continue;
            for (auto& wp : g->waiting) for (auto& t : wp.tracks) if (t == fromTrack) t = toTrack;     // (a part waiting for corrected audio names its tracks)
            moved.insert (id);
        }
    if (moved.count (w->editTake) > 0)                                   // marks 1 - 2 on only some tracks: the marked track goes along
        for (auto& t : w->editTracks) if (t == fromTrack) t = toTrack;
    w->unhide (toTrack);
    // the pieces of edits made from these takes: the same audio, so the same track (left behind, they would be on a track that is then deleted)
    int pieces = 0;
    for (auto& e : edits)
    {
        bool touched = false;
        auto doRegions = [&] (std::vector<EditRegion>& rs)
        {
            for (auto& r : rs)
            {
                if (moved.count (r.takeId) == 0) continue;
                bool occupied = false; for (auto& rf : r.files) if (rf.trackId == toTrack) occupied = true;
                if (occupied) continue;                                  // (a piece that has audio on both tracks already is left as it is)
                bool any = false;
                for (auto& rf : r.files) if (rf.trackId == fromTrack) { rf.trackId = toTrack; rf.trackName = to->name; any = true; }
                if (! any) continue;
                for (auto& t : r.waiting.tracks) if (t == fromTrack) t = toTrack;
                ++pieces; touched = true;
            }
        };
        doRegions (e->regions); doRegions (e->overdubs);
        if (touched && ! e->trackIds.empty() && std::find (e->trackIds.begin(), e->trackIds.end(), toTrack) == e->trackIds.end())
        {
            const auto at = std::find (e->trackIds.begin(), e->trackIds.end(), fromTrack);
            e->trackIds.insert (at == e->trackIds.end() ? e->trackIds.end() : at + 1, toTrack);
        }
    }
    if (editPieces != nullptr) *editPieces = pieces;
    changed();
    return (int) moved.size();
}

const TrackDef* Project::trackNamedAtEndOf (const juce::Uuid& trackId) const
{
    for (auto& t : tracks) if (t.id == trackId) return trackNamedIn (t.name, 0, &t);
    return nullptr;
}

/** Takes one number word off the end ("... AB 20 19" -> "... AB 20"): digits with a space, '_', '-' or '.' before them. False if there is none. */
static bool dropEndNumber (juce::String& s)
{
    int i = s.length();
    while (i > 0 && juce::CharacterFunctions::isDigit (s[i - 1])) --i;
    if (i == s.length()) return false;
    int j = i;
    while (j > 0 && (s[j - 1] == ' ' || s[j - 1] == '_' || s[j - 1] == '-' || s[j - 1] == '.')) --j;
    if (j == i || j == 0) return false;                                  // ("SPOT4": the 4 is part of the name)
    s = s.substring (0, j);
    return true;
}

juce::String Project::withoutEndNumbers (const juce::String& name)
{
    auto s = name.trim();
    while (dropEndNumber (s)) {}
    return s.trim();
}

const TrackDef* Project::trackNamedIn (const juce::String& name, int channels, const TrackDef* except) const
{
    auto s = name.trim().toLowerCase();
    for (int level = 0; level < 8 && s.isNotEmpty(); ++level)
    {
        const TrackDef* best = nullptr; int bestLen = 0;
        for (auto& t : tracks)
        {
            if (&t == except || t.isLtc || (channels > 0 && t.channelCount() != channels)) continue;
            const auto other = t.name.trim().toLowerCase();
            if (other.isEmpty() || other.length() > s.length() || (level == 0 && other.length() == s.length()) || ! s.endsWith (other)) continue;
            if (other.length() > bestLen) { best = &t; bestLen = other.length(); }
        }
        if (best != nullptr) return best;
        if (! dropEndNumber (s)) break;
    }
    return nullptr;
}

bool Project::trackHasAudio (const juce::Uuid& trackId) const
{
    for (auto& w : takeWindows)
        for (auto& g : w->groups)
            for (auto& f : g.files) if (f.trackId == trackId) return true;
    auto inRegions = [&] (const std::vector<EditRegion>& rs)
    {
        for (auto& r : rs) for (auto& rf : r.files) if (rf.trackId == trackId) return true;
        return false;
    };
    for (auto& e : edits)
    {
        if (inRegions (e->regions) || inRegions (e->overdubs)) return true;
        // 3.47.0: a frozen version of the edit (Edit 1, Edit 2 ...) counts too. Moving clips onto another track takes the edit's pieces along but leaves
        // the frozen versions as they were, so the track the clips came from looked empty and was offered for deleting ("nothing is lost") while a
        // frozen version still played on it.
        for (auto& v : e->versions) if (v.edit != nullptr && (inRegions (v.edit->regions) || inRegions (v.edit->overdubs))) return true;
    }
    return false;
}

int Project::removeEmptyTracks (const std::vector<juce::Uuid>& ids)
{
    const auto before = tracks.size();
    {
        std::vector<juce::Uuid> going;                     // 3.58.0: a bus or VCA moved next to one of them in a mixer's window keeps its spot
        for (auto& t : tracks) if (! t.isLtc && std::find (ids.begin(), ids.end(), t.id) != ids.end() && ! trackHasAudio (t.id)) going.push_back (t.id);
        forgetStrips (going);
    }
    tracks.erase (std::remove_if (tracks.begin(), tracks.end(), [&] (const TrackDef& t)
                  { return ! t.isLtc && std::find (ids.begin(), ids.end(), t.id) != ids.end() && ! trackHasAudio (t.id); }), tracks.end());
    const int gone = (int) (before - tracks.size());
    if (gone > 0) structureChanged();
    return gone;
}

void Project::retireAllMixers()
{
    for (auto& m : mixers) retiredMixers.push_back (std::move (m));
    mixers.clear();
}

void Project::syncMixers()
{
    for (auto& m : mixers)
    {
        for (auto& t : tracks)
        {
            const auto n = m->stripPool.size();
            auto* st = m->stripFor (t.id);
            if (m->stripPool.size() != n && newStripsToMain) st->outOn.set (true);     // a new track is heard straight away
        }
        bool hasExt = false;                                // does this mixer have a (stereo) Ext Bus already? (its first one becomes its main output; 3.39.0: a surround one never does)
        for (auto& f : buses) if (f.external && ! surround::isSurround (f.format)) for (auto& p : m->busPool) if (p->busId == f.id) hasExt = true;
        for (auto& f : buses)
        {
            const auto n = m->busPool.size();
            auto* bs = m->busFor (f.id);
            if (m->busPool.size() != n && newStripsToMain && ! f.external) bs->outOn.set (true);
            if (m->busPool.size() != n && f.external && ! hasExt && ! surround::isSurround (f.format)) { bs->isMain.set (true); hasExt = true; }   // the mixer's first (stereo) Ext Bus: ticked as its main output
        }
    }
    matchLanesToMixes();                                    // (4.3.0: an edit's automation is the set of the mix its mixer holds)
    applySlotLayouts();
}

BusFormat Project::busFormat (const juce::Uuid& id) const
{
    for (auto& b : buses) if (b.id == id) return b.format;
    return BusFormat::Stereo;
}

BusFormat Project::busFormat (const MixerState& m, const juce::Uuid& id) const
{
    if (m.immersive)                                        // (only an immersive mix has formats of its own: a stereo mix never looks)
        for (auto& p : m.busPool)
            if (p->busId == id) { if (const int f = p->fmt.load (std::memory_order_relaxed); f != 0) return (BusFormat) f; break; }
    return busFormat (id);
}

bool Project::setMixBusFormat (MixerState& m, const juce::Uuid& id, BusFormat f)
{
    auto* b = findBus (id);
    if (b == nullptr || ! m.immersive || surround::isMonitorFormat (f)) return false;
    auto* bs = m.busFor (id);
    const int want = f == b->format ? 0 : (int) f;          // (the project's own format: no format of its own)
    if (bs->fmt.load() == want) return true;
    bs->fmt.store (want);
    if (b->external && ! surround::isSurround (f)) bs->monitor.store (0);
    juce::Logger::writeToLog ("Mixer '" + m.name + "' (immersive mix): bus '" + b->name + "' is now " + surround::name (f));
    applySlotLayouts();
    markDirty();
    structureChanged();
    return true;
}

BusState* Project::encoderBus (const MixerState& m) const
{
    if (! m.immersive) return nullptr;
    for (auto& b : buses)
        if (b.external)
            for (auto& p : m.busPool)
                if (p->busId == b.id && p->isMain.get()) return surround::isSurround (busFormat (m, b.id)) ? p.get() : nullptr;      // (the FIRST main output, as the engine takes it)
    return nullptr;
}

Project::AtmosLayout Project::atmosLayout (MixerState& m) const
{
    AtmosLayout L;
    auto* enc = encoderBus (m);
    if (enc == nullptr) return L;
    const auto& bed = surround::layout (immersive::kBedFormat);
    for (auto& s : encoderSources (m))
    {
        AtmosFeed f; f.send = s.send;
        const bool wide = (s.kind == NodeKind::IntBus && surround::isSurround (s.format)) || (s.kind == NodeKind::Track && s.channels > 2);
        if (! wide)
        {
            if (s.bed) { f.kind = AtmosFeed::Kind::Bed; ++L.bedSources; L.feeds.push_back (std::move (f)); continue; }
            const int ch = juce::jlimit (1, 2, s.channels);
            f.kind = AtmosFeed::Kind::Object; f.firstObject = (int) L.objects.size(); f.objects = ch;
            for (int c = 0; c < ch; ++c)
            {
                AtmosObject o;
                o.name = s.name + (ch == 2 ? (c == 0 ? " L" : " R") : "");
                o.binaural = binaural::cleanMode (s.send->binMode.load());
                o.source = s.id; o.kind = s.kind; o.sourceChannels = ch; o.sourceChannel = c; o.send = s.send;
                L.objects.push_back (std::move (o));
            }
            L.feeds.push_back (std::move (f));
            continue;
        }
        // a surround bus (or a track wider than stereo, which lies channel for channel across the encoder bus's own speakers)
        const auto format = s.kind == NodeKind::IntBus ? s.format : busFormat (m, enc->busId);
        const auto& lay = surround::layout (surround::speakersOf (format));
        int modes[kMaxBusChannels] = {};
        immersive::bedRoomModes (format, m.dolby, modes);
        f.kind = AtmosFeed::Kind::Bus; f.firstObject = (int) L.objects.size();
        const int n = juce::jmin (s.channels, lay.count);
        f.channelMap.assign ((size_t) s.channels, -1);
        for (int c = 0; c < n; ++c)
        {
            auto spk = lay.spk[c];
            if (spk == surround::Spk::Ls) spk = surround::Spk::Lss;           // (a 5.1 layout's surrounds: the bed's side surrounds, as a 5.1 mix is played in a 7.1 room)
            if (spk == surround::Spk::Rs) spk = surround::Spk::Rss;
            if (const int b = bed.indexOf (spk); b >= 0) { f.channelMap[(size_t) c] = b; continue; }
            if (surround::info (spk).phones) continue;
            AtmosObject o;
            o.name = s.name + " " + surround::info (spk).shortName;
            o.binaural = modes[c]; o.fixed = true;
            const auto& i = surround::info (spk); o.x = i.x; o.y = i.y; o.z = i.z;
            o.source = s.id; o.kind = s.kind; o.sourceChannels = s.channels; o.sourceChannel = c; o.send = s.send;
            f.channelMap[(size_t) c] = AtmosLayout::kBedChannels + (int) L.objects.size();
            L.objects.push_back (std::move (o));
            ++f.objects;
        }
        L.feeds.push_back (std::move (f));
    }
    return L;
}

std::vector<Project::EncoderSource> Project::encoderSources (MixerState& m) const
{
    std::vector<EncoderSource> out;
    auto* enc = encoderBus (m);
    if (enc == nullptr) return out;
    const auto encId = enc->busId;
    auto add = [&] (const juce::Uuid& id, const juce::String& name, NodeKind kind, int channels, BusFormat format, bool outOn, const juce::Uuid& outDest, SendState& outSend, SendList& sends)
    {
        // its output: 'Main' (no bus chosen) goes to every main output, the encoder bus among them; or the encoder bus chosen by name
        if (outOn && (outDest.isNull() || outDest == encId || kindOf (outDest) == NodeKind::None))
            out.push_back ({ id, name, kind, channels, format, outSend.bed.get(), &outSend, true });
        for (auto& sd : sends.pool)
            if (sd->dest == encId && sd->inPlan())
                out.push_back ({ id, name, kind, channels, format, sd->bed.get(), sd.get(), false });
    };
    for (auto& t : tracks)
    {
        if (m.isStripHidden (t.id)) continue;
        auto* st = m.stripFor (t.id);
        add (t.id, t.name, NodeKind::Track, t.channelCount(), BusFormat::Stereo, st->outOn.get(), st->outDest, st->outSend, st->sends);
    }
    for (auto& b : buses)
    {
        if (b.external) continue;
        auto* bs = m.busFor (b.id);
        const auto f = busFormat (m, b.id);
        add (b.id, b.name, NodeKind::IntBus, surround::channels (f), f, bs->outOn.get(), bs->outDest, bs->outSend, bs->sends);
    }
    return out;
}

bool Project::setBusFormat (const juce::Uuid& id, BusFormat f)
{
    auto* b = findBus (id);
    if (b == nullptr || (! b->external && surround::isMonitorFormat (f))) return false;
    if (b->format == f) return true;
    b->format = f;
    if (surround::isSurround (f))
        for (auto& m : mixers) if (! m->immersive) if (auto* bs = m->busFor (id)) bs->isMain.set (false);    // a surround Ext Bus is never a main output (4.3.0: but in an immersive mix, where it is the encoder bus)
    juce::Logger::writeToLog ("Bus '" + b->name + "' is now " + surround::name (f));
    applySlotLayouts();
    markDirty();
    structureChanged();
    return true;
}

void Project::applySlotLayouts()
{
    const double sr = restoreSampleRate > 0.0 ? restoreSampleRate : 48000.0;
    const int blk = restoreBlock > 0 ? restoreBlock : 512;
    // where a send or an output goes: a bus's format, else stereo (an audio track; 'Main', which is always a stereo Ext Bus)
    const MixerState* mixerNow = nullptr;                   // (4.3.0: a bus's format is the mixer's own in an immersive mix)
    auto codeOf = [this, &mixerNow] (const juce::Uuid& dest) { return (int) busFormat (*mixerNow, dest); };
    auto all = [&] (InsertSlot* sl, int count, int code) { for (int i = 0; i < count; ++i) sl[i].setLayout (code, sr, blk); };
    // 'Main': stereo, as every main output is - but for an immersive mix, whose main output is its encoder bus
    auto mainCode = [this] (const MixerState& m) { if (auto* enc = encoderBus (m)) return (int) busFormat (m, enc->busId); return 2; };
    for (auto& m : mixers)
    {
        mixerNow = m.get();
        for (auto& st : m->stripPool)
        {
            all (st->slots, kChanSlots, 2);                         // (3.40.0: the post-fader slot too - a track's is on its stereo signal after the fader)
            for (auto& sd : st->sends.pool) all (sd->slots, kSendSlots, codeOf (sd->dest));
            all (st->outSend.slots, kSendSlots, st->outDest.isNull() ? mainCode (*m) : codeOf (st->outDest));
        }
        const auto* encNow = m->immersive ? encoderBus (*m) : nullptr;
        for (auto& bs : m->busPool)
        {
            all (bs->slots, kChanSlots, codeOf (bs->busId));
            // 4.9.0: the plug-ins of an immersive mix's encoder bus are asked for their side-chain inputs (they go into the Dolby Atmos file
            // as copies on every bed channel and object, keyed by the whole mix: AudioEngine, "the print")
            for (int i = 0; i < kChanSlots; ++i) bs->slots[i].setKeyed (bs.get() == encNow, sr, blk);
            for (auto& sd : bs->sends.pool) all (sd->slots, kSendSlots, codeOf (sd->dest));
            all (bs->outSend.slots, kSendSlots, bs->outDest.isNull() ? mainCode (*m) : codeOf (bs->outDest));
        }
    }
}

Project::AtmosLink Project::atmosLinkOf (const juce::String& desc)
{
    if (desc.isEmpty()) return AtmosLink::None;
    juce::String nm, maker;
    if (auto x = juce::XmlDocument::parse (desc)) { nm = x->getStringAttribute ("name"); maker = x->getStringAttribute ("manufacturer"); }
    else nm = desc;
    // (the names as Fiedler Audio's manuals give them: "Dolby Atmos Composer" (and its Essential version), "Dolby Atmos Beam", "Spacelab" with its "Spacelab Beam")
    if (nm.containsIgnoreCase ("Atmos Composer")) return AtmosLink::Composer;
    if (nm.containsIgnoreCase ("Atmos Beam") || nm.containsIgnoreCase ("Spacelab Beam") || (maker.containsIgnoreCase ("Fiedler") && nm.containsIgnoreCase ("Beam"))) return AtmosLink::Beam;
    if (nm.startsWithIgnoreCase ("Spacelab")) return AtmosLink::Spacelab;
    return AtmosLink::None;
}

bool Project::hasAtmosComposer() const
{
    auto in = [] (const InsertSlot* sl, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            const auto d = sl[i].getProcessorUnsafe() != nullptr ? sl[i].getProcessorUnsafe()->getDescription() : sl[i].savedDescription;
            if (atmosLinkOf (d) == AtmosLink::Composer) return true;
        }
        return false;
    };
    for (auto& m : mixers)                                          // (3.40.0: a post-fader slot's too - a plug-in kept there is loaded, whether or not it runs)
    {
        for (auto& st : m->stripPool) if (in (st->slots, kChanSlots)) return true;
        for (auto& bs : m->busPool)   if (in (bs->slots, kChanSlots)) return true;
    }
    return false;
}

juce::StringArray Project::postSlotPlugins() const
{
    juce::StringArray out;
    auto one = [&out] (const InsertSlot& s, const juce::String& where)
    {
        if (! slotInUse (s)) return;
        out.add ((s.isLoaded() ? s.getName() : s.savedName.isNotEmpty() ? s.savedName : juce::String ("a plug-in")) + " on " + where);
    };
    auto trackName = [this] (const juce::Uuid& id) { for (auto& t : tracks) if (t.id == id) return t.name; return juce::String ("a track"); };
    auto busName   = [this] (const juce::Uuid& id) { for (auto& b : buses) if (b.id == id) return b.name; return juce::String ("a bus"); };
    for (auto& m : mixers)
    {
        const juce::String in = mixers.size() > 1 ? " (" + m->name + ")" : juce::String();        // (each mixer has its own slots)
        for (auto& st : m->stripPool) one (st->slots[kPostSlot], trackName (st->trackId) + in);
        for (auto& bs : m->busPool)   one (bs->slots[kPostSlot], busName (bs->busId) + in);
    }
    return out;
}

void Project::adoptPreamp (int inputIndex, const PreampSettings& s)
{
    if (! juce::isPositiveAndBelow (inputIndex, (int) inputs.size())) return;
    if (inputs[(size_t) inputIndex].preamp.line != s.line)       // for the log: who changed Mic / Line
        juce::Logger::writeToLog ("Preamp: input " + juce::String (inputIndex + 1) + " Mic/Line " + (s.line ? "MIC -> LINE" : "LINE -> MIC") + " reported by the HARDWARE (gain " + juce::String (s.gainDb, 1) + ")");
    inputs[(size_t) inputIndex].preamp = s;
    sendChangeMessage();                                  // refresh the windows; nothing to save, the hardware is the source of truth
}

void Project::setPreamp (int inputIndex, const PreampSettings& s)
{
    if (! juce::isPositiveAndBelow (inputIndex, (int) inputs.size())) return;
    auto one = [this, &s] (int i)
    {
        if (inputs[(size_t) i].preamp.line != s.line)
            juce::Logger::writeToLog ("Preamp: input " + juce::String (i + 1) + " Mic/Line " + (s.line ? "MIC -> LINE" : "LINE -> MIC") + " set from the program (gain " + juce::String (s.gainDb, 1) + ")");
        auto& cur = inputs[(size_t) i].preamp;
        PreampSettings kept = s;                          // what the input CAN do comes from the hardware, not from what is being set (a restored memory has none of it)
        kept.lineOnly = cur.lineOnly; kept.hasInstrument = cur.hasInstrument; kept.lowCutChoice = cur.lowCutChoice; kept.steppedPad = cur.steppedPad;
        cur = kept;
        if (preampDriver != nullptr) preampDriver->apply (i, kept);
    };
    one (inputIndex);
    if (const int other = preampPartner (inputIndex); other >= 0) one (other);      // 3.60.0: a stereo-linked pair - the other input too
    changed();
}

int Project::preampPartner (int input) const noexcept
{
    const int n = (int) inputs.size();
    if (! juce::isPositiveAndBelow (input, n)) return -1;
    for (auto& [l, r] : preampLinks)
    {
        if (! juce::isPositiveAndBelow (l, n) || ! juce::isPositiveAndBelow (r, n) || l == r) continue;
        if (l == input) return r;
        if (r == input) return l;
    }
    return -1;
}

bool Project::isPreampLeft (int input) const noexcept
{
    if (preampPartner (input) < 0) return false;
    for (auto& lr : preampLinks) if (lr.first == input) return true;
    return false;
}

bool Project::linkPreamps (int left, int right)
{
    const int n = (int) inputs.size();
    if (! juce::isPositiveAndBelow (left, n) || ! juce::isPositiveAndBelow (right, n) || left == right) return false;
    unlinkPreamps (left); unlinkPreamps (right);
    preampLinks.push_back ({ left, right });
    juce::Logger::writeToLog ("Preamp: inputs " + juce::String (left + 1) + " (left) and " + juce::String (right + 1) + " (right) stereo-linked");
    setPreamp (left, inputs[(size_t) left].preamp);       // the right takes the left's settings (and the hardware is told)
    return true;
}

void Project::unlinkPreamps (int input)
{
    const auto before = preampLinks.size();
    preampLinks.erase (std::remove_if (preampLinks.begin(), preampLinks.end(), [input] (const std::pair<int, int>& lr) { return lr.first == input || lr.second == input; }),
                       preampLinks.end());
    if (preampLinks.size() != before) changed();
}

var Project::mixSnapshot (const MixerState& m, bool withInserts) const
{
    var root = obj();
    juce::Array<var> strips, bs;
    for (auto& t : tracks)
    {
        const StripState* s = nullptr;
        for (auto& p : m.stripPool) if (p->trackId == t.id) s = p.get();
        if (s != nullptr) strips.add (stripToVar (*s, t.id, withInserts));
    }
    for (auto& f : buses)
    {
        const BusState* s = nullptr;
        for (auto& p : m.busPool) if (p->busId == f.id) s = p.get();
        if (s != nullptr) bs.add (busToVar (*s, f.id, withInserts, false));   // an Ext Bus keeps its own driver outputs
    }
    put (root, "strips", strips); put (root, "buses", bs); put (root, "inserts", withInserts);
    put (root, "vcaStates", vcaStatesToVar (m, vcas));
    return root;
}

void Project::applyMix (MixerState& to, const var& snap, double sampleRate, int maxBlock, const MixParts& parts)
{
    syncMixers();
    const bool withInserts = (bool) snap.getProperty ("inserts", false) && parts.inserts;
    if (withInserts && beforeInsertsReplaced) beforeInsertsReplaced (to);    // (3.27.1: a plug-in's window never outlives its plug-in - Paste mix, Undo copy, the quit box's revert all come through here)
    struct ClearFlag { ClearFlag (bool b) { g_clearEmptySlots = b; } ~ClearFlag() { g_clearEmptySlots = false; } } clearFlag (withInserts && parts.clearEmptySlots);
    // 4.2.26: a mix given to a mixer that is ASLEEP starts nothing there - its plug-ins go into the slots as saved (a copy to "every other mixer"
    // would otherwise start the plug-ins of every Edit's mixer, which is what being asleep is for). They start when the mixer is woken.
    struct SavedFlag { SavedFlag (bool b) { g_keepAsSaved = b; } ~SavedFlag() { g_keepAsSaved = false; } } savedFlag (to.asleep);
    const InsertFactory noPlugins;
    const InsertFactory& factory = to.asleep ? noPlugins : insertFactory;
    const std::vector<juce::Uuid> noLegacy;
    if (auto* ss = snap["strips"].getArray())
        for (auto& sv : *ss)
        {
            const juce::Uuid id (sv["track"].toString());
            StripState* s = nullptr;
            for (auto& p : to.stripPool) if (p->trackId == id) s = p.get();
            if (s != nullptr) stripFromVar (*s, sv, factory, sampleRate, maxBlock, withInserts, noLegacy, parts.faders, parts.pan, parts.sends);   // (a track that no longer exists is skipped)
        }
    if (auto* fs = snap["buses"].getArray())
        for (auto& fv : *fs)
        {
            const juce::Uuid id (fv["bus"].toString());
            BusState* f = nullptr;
            for (auto& p : to.busPool) if (p->busId == id) f = p.get();
            if (f != nullptr) busFromVar (*f, fv, factory, sampleRate, maxBlock, withInserts, false, parts.faders, parts.sends, parts.pan);
        }
    if (parts.faders) vcaStatesFromVar (to, snap["vcaStates"]);
    markDirty();
}

// ------------------------------------------------------------------ 4.3.0: the two mixes of an Edit's mixer (docs/IMMERSIVE.md)
namespace
{
/** The sends of a mixer that an Edit's automation drives, as (owner, destination): they are saved even at Off (4.2.28: g_automatedSends). */
std::set<std::pair<juce::String, juce::String>> automatedSendsOf (const Project& p, const MixerState& m)
{
    std::set<std::pair<juce::String, juce::String>> automated;
    for (auto& e : p.edits)
        for (auto& lane : e->lanes)
        {
            if (lane.pts.empty() || ! autoparam::isSend (lane.param)) continue;
            const MixerState* to = lane.mixerId.isNull() ? p.mixerOfEdit (e->id) : p.mixerById (lane.mixerId);
            if (to == nullptr && lane.mixerId.isNull() && ! p.mixers.empty()) to = p.mixers.front().get();
            if (to == &m) automated.insert ({ lane.trackId.toString(), autoparam::sendDest (lane.param).toString() });
        }
    return automated;
}
/** The three parts of a mixer's saved form that are its MIX - what its stereo and its immersive mix each have their own of. */
const char* const kMixKeys[] = { "strips", "busStates", "vcaStates" };
var mixPartsOf (const var& mixerVar)
{
    var o = obj();
    for (auto* k : kMixKeys) if (mixerVar.hasProperty (k)) put (o, k, mixerVar[k]);
    return o;
}
}

var Project::wholeMix (const MixerState& m) const
{
    const auto automated = automatedSendsOf (*this, m);
    struct Automated { Automated (const std::set<std::pair<juce::String, juce::String>>* a) { g_automatedSends = a; } ~Automated() { g_automatedSends = nullptr; } } automatedNow (&automated);
    var o = obj();
    juce::Array<var> strips, bs;
    for (auto& t : tracks)
        for (auto& p : m.stripPool) if (p->trackId == t.id) { strips.add (stripToVar (*p, t.id, true)); break; }
    for (auto& f : buses)
        for (auto& p : m.busPool) if (p->busId == f.id) { bs.add (busToVar (*p, f.id, true, true)); break; }
    put (o, "strips", strips); put (o, "busStates", bs); put (o, "vcaStates", vcaStatesToVar (m, vcas));
    return o;
}

var Project::stereoMixSnapshot (const MixerState& m) const
{
    if (! m.immersive || ! m.restingMix.isObject()) return mixSnapshot (m, true);
    // the resting (stereo) mix is a whole mix: its buses carry their outputs and are under "busStates". A balance has them under "buses"
    // and is read without the outputs (applyMix), so the extra keys do nothing there.
    var root = obj();
    put (root, "strips", m.restingMix["strips"]); put (root, "buses", m.restingMix["busStates"]); put (root, "inserts", true);
    put (root, "vcaStates", m.restingMix["vcaStates"]);
    return root;
}

void Project::keepStereoAutomation (EditDef& frozen)
{
    if (frozen.lanesImmersive) { frozen.lanes = std::move (frozen.restingLanes); frozen.autoBefore = std::move (frozen.restingAutoBefore); frozen.lanesImmersive = false; }
    frozen.restingLanes.clear(); frozen.restingAutoBefore.clear();
}

void Project::applyWholeMix (MixerState& to, const var& mix)
{
    syncMixers();
    if (beforeInsertsReplaced) beforeInsertsReplaced (to);                 // (a plug-in's window never outlives its plug-in)
    struct ClearFlag { ClearFlag() { g_clearEmptySlots = true; } ~ClearFlag() { g_clearEmptySlots = false; } } clearFlag;     // a slot the mix has empty is emptied
    struct SavedFlag { SavedFlag (bool b) { g_keepAsSaved = b; } ~SavedFlag() { g_keepAsSaved = false; } } savedFlag (to.asleep);   // asleep: kept as saved, nothing started
    const InsertFactory noPlugins;
    const InsertFactory& factory = to.asleep ? noPlugins : insertFactory;
    const std::vector<juce::Uuid> noLegacy;
    if (auto* ss = mix["strips"].getArray())
        for (auto& sv : *ss)
        {
            const juce::Uuid id (sv["track"].toString());
            for (auto& p : to.stripPool) if (p->trackId == id) { stripFromVar (*p, sv, factory, restoreSampleRate, restoreBlock, true, noLegacy); break; }
        }
    if (auto* fs = mix["busStates"].getArray())
        for (auto& fv : *fs)
        {
            const juce::Uuid id (fv["bus"].toString());
            for (auto& p : to.busPool) if (p->busId == id) { busFromVar (*p, fv, factory, restoreSampleRate, restoreBlock, true, true); break; }
        }
    vcaStatesFromVar (to, mix["vcaStates"]);
    markDirty();
}

bool Project::hasImmersiveMix (const juce::Uuid& editId) const
{
    const auto* m = mixerOfEdit (editId);
    return m != nullptr && (m->immersive || m->restingMix.isObject());
}

bool Project::isImmersive (const juce::Uuid& editId) const
{
    const auto* m = mixerOfEdit (editId);
    return m != nullptr && m->immersive;
}

bool Project::matchLanesToMixes()
{
    bool any = false;
    for (auto& e : edits)
        if (const auto* m = mixerOfEdit (e->id); m != nullptr && e->lanesImmersive != m->immersive)
        {
            std::swap (e->lanes, e->restingLanes); std::swap (e->autoBefore, e->restingAutoBefore);
            e->lanesImmersive = m->immersive;
            e->resolveAutomation();                                          // (the set that rested: its points are put where their audio is now)
            any = true;
        }
    return any;
}

juce::String Project::generateImmersiveMix (const juce::Uuid& editId, BusFormat room)
{
    auto* e = findEdit (editId);
    auto* m = mixerOfEdit (editId);
    if (e == nullptr || m == nullptr) return "This edit has no mixer of its own.";
    if (hasImmersiveMix (editId)) return "This edit has an immersive mix already.";
    if (! surround::isSurround (room) || surround::isMonitorFormat (room)) return "The immersive mix needs a surround format for its main output.";
    syncMixers();
    juce::Uuid mainId = juce::Uuid::null();
    for (auto& b : buses) if (b.external && mainId.isNull()) for (auto& p : m->busPool) if (p->busId == b.id && p->isMain.get()) mainId = b.id;
    if (mainId.isNull()) return "This edit's mixer has no main output (an Ext Bus ticked MAIN): the immersive mix is made from it.";

    // the stereo mix rests from here on, exactly as it is; what the mixer holds becomes the immersive mix - the same strips, levels, sends and
    // plug-ins (they keep running), with its main output as the encoder bus. The automation: the stereo set rests, a copy of it plays.
    m->restingMix = wholeMix (*m);
    m->immersive = true;
    m->dolby = immersive::DolbySettings();                                         // (4.4.0: a new immersive mix starts at Dolby's defaults)
    e->restingLanes = e->lanes; e->restingAutoBefore = e->autoBefore;
    {
        // the copy's lanes get ids of their own; what was remembered about a lane (autoBefore, by lane id) goes with its copy
        std::map<juce::String, juce::String> newId;
        auto copy = e->lanes;
        for (auto& l : copy) { const auto old = l.id.toString(); l.id = juce::Uuid(); newId[old] = l.id.toString(); for (auto& p : l.pts) p.id = juce::Uuid(); }
        std::map<juce::String, float> before;
        for (auto& kv : e->autoBefore) { auto it = newId.find (kv.first); before[it != newId.end() ? it->second : kv.first] = kv.second; }
        e->lanes = std::move (copy); e->autoBefore = std::move (before);
    }
    e->lanesImmersive = true;
    for (auto& b : buses)                                   // one main output: the encoder bus (any other main Ext Bus is no longer one in this mix)
        if (b.external && b.id != mainId) m->busFor (b.id)->isMain.set (false);
    auto* enc = m->busFor (mainId);
    enc->fmt.store ((int) room == (int) busFormat (mainId) ? 0 : (int) room);
    enc->monitor.store (0);
    juce::Logger::writeToLog ("Edit '" + e->name + "': immersive mix made from the stereo mix; its main output '" + nodeName (mainId) + "' is the encoder bus, " + surround::name (room));
    applySlotLayouts();
    markDirty();
    structureChanged();
    undoEdits[e->id] = snapOf (*e);                         // (not a change to the edit: the history carries on from here - after structureChanged, which settles the automation)
    return {};
}

juce::String Project::setImmersive (const juce::Uuid& editId, bool on)
{
    auto* e = findEdit (editId);
    auto* m = mixerOfEdit (editId);
    if (e == nullptr || m == nullptr) return "This edit has no mixer of its own.";
    if (m->immersive == on) return {};
    if (! m->restingMix.isObject()) return on ? "This edit has no immersive mix yet." : "This edit's stereo mix is missing.";
    const var loaded = wholeMix (*m);                       // the mix that is loaded, as it is at this moment
    const var other = m->restingMix;
    m->immersive = on;                                      // (first: the formats the other mix's buses have are read through it)
    applyWholeMix (*m, other);
    m->restingMix = loaded;
    matchLanesToMixes();
    juce::Logger::writeToLog ("Edit '" + e->name + "': the " + (on ? "immersive" : "stereo") + " mix is loaded");
    applySlotLayouts();
    markDirty();
    structureChanged();
    undoEdits[e->id] = snapOf (*e);                         // (the swap is no step of the edit's history)
    return {};
}

juce::String Project::removeImmersiveMix (const juce::Uuid& editId)
{
    auto* e = findEdit (editId);
    auto* m = mixerOfEdit (editId);
    if (e == nullptr || m == nullptr) return "This edit has no mixer of its own.";
    if (! hasImmersiveMix (editId)) return {};
    if (m->immersive) if (const auto why = setImmersive (editId, false); why.isNotEmpty()) return why;
    m->restingMix = var(); e->restingLanes.clear(); e->restingAutoBefore.clear();
    m->dolby = immersive::DolbySettings();                                         // (4.4.0: its Dolby settings go with it)
    juce::Logger::writeToLog ("Edit '" + e->name + "': its immersive mix was removed");
    markDirty();
    structureChanged();
    return {};
}

juce::StringArray Project::pluginsMissingFromSnapshot (const MixerState& m, const var& snap) const
{
    juce::StringArray out;
    if (! (bool) snap.getProperty ("inserts", false)) return out;
    const bool composer = hasAtmosComposer();
    auto leftOut = [composer] (const juce::String& d) { const auto k = atmosLinkOf (d); return k == AtmosLink::Composer || k == AtmosLink::Beam || (k == AtmosLink::Spacelab && composer); };
    auto look = [&] (const var& slotsVar, const InsertSlot* slots, int first, int count, const juce::String& where)
    {
        if (! slotsVar.isArray()) return;
        for (int i = 0; i < count && i < slotsVar.size(); ++i)
        {
            const auto desc = slotsVar[i].getProperty ("desc", {}).toString();
            if (desc.isEmpty() || (bool) slotsVar[i].getProperty ("bypass", false) || leftOut (desc)) continue;
            if (! slots[first + i].isLoaded()) out.add (desc.upToFirstOccurrenceOf ("\n", false, false).substring (0, 80) + " on " + where);
        }
    };
    if (auto* ss = snap["strips"].getArray())
        for (auto& sv : *ss)
        {
            const juce::Uuid id (sv["track"].toString());
            juce::String nm = "a track"; for (auto& t : tracks) if (t.id == id) nm = t.name;
            for (auto& p : m.stripPool) if (p->trackId == id) { look (sv["slots"], p->slots, 0, kNumSlots, nm); if (postFaderSlots) look (sv["postSlot"], p->slots, kPostSlot, 1, nm); }
        }
    if (auto* bs = snap["buses"].getArray())
        for (auto& bv : *bs)
        {
            const juce::Uuid id (bv["bus"].toString());
            juce::String nm = "a bus"; for (auto& b : buses) if (b.id == id) nm = b.name;
            for (auto& p : m.busPool) if (p->busId == id) { look (bv["slots"], p->slots, 0, kNumSlots, nm); if (postFaderSlots) look (bv["postSlot"], p->slots, kPostSlot, 1, nm); }
        }
    return out;
}

juce::File Project::audioFolder() const
{
    auto base = projectFile != juce::File() ? projectFile.getParentDirectory()
                                            : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Fermata");
    return base.getChildFile ("Recorded Media");
}

juce::File Project::projectFolder() const
{
    return projectFile != juce::File() ? projectFile.getParentDirectory() : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Fermata");
}
juce::File Project::commentsFolderFor (const EditDef& e) const
{
    const auto id = e.id.toString().substring (0, 8);
    auto name = juce::File::createLegalFileName (e.name.trim()).trim(); if (name.isEmpty()) name = "Edit";
    const auto base = projectFolder().getChildFile ("comments");
    for (auto& d : base.findChildFiles (juce::File::findDirectories, false, "* [" + id + "]")) return d;          // the edit may have been renamed since
    return base.getChildFile (name + " [" + id + "]");
}
void Project::saveCommentsCopy (const EditDef& e, const std::vector<juce::File>& importedFiles) const
{
    const auto dir = commentsFolderFor (e);
    dir.deleteRecursively();
    if (! dir.createDirectory().wasOk()) return;
    for (auto& f : importedFiles) f.copyFileTo (dir.getChildFile (f.getFileName()));
    auto json = dir.getChildFile ("comments.json");
    juce::String err;
    if (! filesync::writeTextChecked (json, juce::JSON::toString (feedbackToVar (e.feedback)), &err)) juce::Logger::writeToLog ("Comments copy: " + err);     // (3.1.3: checked; the comments themselves are in the edit)
}
void Project::refreshCommentsCopy (const EditDef& e) const
{
    const auto json = commentsFolderFor (e).getChildFile ("comments.json");
    if (! json.existsAsFile()) return;                                    // (no copy was ever kept for this edit: none is started here)
    if (e.feedback.empty()) { json.deleteFile(); return; }
    juce::String err;
    if (! filesync::writeTextChecked (json, juce::JSON::toString (feedbackToVar (e.feedback)), &err)) juce::Logger::writeToLog ("Comments copy: " + err);
}
// ---- 3.53.0: what is written about a take while it records -------------------------------------------------------------------------------------
juce::File Project::takeNotesFile (const juce::Uuid& takeId) const
{
    const auto folder = projectFolder();
    return folder == juce::File() ? juce::File() : folder.getChildFile ("Recovery").getChildFile ("take-" + takeId.toString() + ".json");
}

bool Project::saveTakeNotes (const TakeWindowDef& w, const TakeGroup& g)
{
    const auto file = takeNotesFile (g.id);
    if (file == juce::File()) return true;
    std::vector<Marker> mine;                                  // the markers on this take: everything from its start on (it is the last on the timeline while it records)
    for (auto& m : w.markers) if (m.seconds >= g.startSeconds - 1.0e-3) mine.push_back (m);
    const bool nothing = mine.empty() && g.barIn == 0 && g.barOut == 0 && g.label.isEmpty() && g.notes.isEmpty() && ! g.dud && g.barMarks.empty();
    auto* o = new juce::DynamicObject();
    o->setProperty ("fermata", "take notes");
    o->setProperty ("take", g.id.toString()); o->setProperty ("window", w.id.toString());
    o->setProperty ("markers", markersToVar (mine));
    o->setProperty ("barIn", g.barIn); o->setProperty ("barOut", g.barOut);
    o->setProperty ("label", g.label); o->setProperty ("notes", g.notes); o->setProperty ("dud", g.dud);
    if (! g.barMarks.empty()) o->setProperty ("barMarks", barMarksToVar (g.barMarks));      // (4.2.11: bar marks set while it records)
    const auto text = g.id.toString() + "\n" + juce::JSON::toString (var (o), false);
    if (text == lastTakeNotes) return true;                    // as it was last written
    if (nothing && ! lastTakeNotes.startsWith (g.id.toString())) { lastTakeNotes = text; return true; }      // (nothing to keep yet, and no file of this take to bring up to date)
    file.getParentDirectory().createDirectory();
    juce::String error;
    if (! filesync::replaceTextSafely (file, text.fromFirstOccurrenceOf ("\n", false, false), false, &error))
    {
        juce::Logger::writeToLog ("The take's markers could not be kept safe (" + file.getFullPathName() + "): " + error);
        return false;                                          // (tried again the next time: lastTakeNotes is as it was)
    }
    lastTakeNotes = text;
    return true;
}

// ---- 3.54.0: the working mixer, kept while an older version's is in it ---------------------------------------------------------------------------
juce::File Project::mixerStashFile (const juce::Uuid& mixerId) const
{
    if (projectFile == juce::File()) return {};                // (never saved: there is no project to open again, so nothing is kept - projectFolder() would be the Documents folder)
    return projectFolder().getChildFile ("Recovery").getChildFile ("mixer-" + mixerId.toString() + ".json");
}

bool Project::stashMixer (const MixerState& m, const juce::var& workingState)
{
    const auto file = mixerStashFile (m.id);
    if (file == juce::File()) return true;                     // (a project with no folder yet has nothing to open again)
    auto* o = new juce::DynamicObject();
    o->setProperty ("fermata", "working mixer");
    o->setProperty ("mixer", m.id.toString()); o->setProperty ("name", m.name);
    o->setProperty ("state", workingState);
    file.getParentDirectory().createDirectory();
    juce::String error;
    if (filesync::replaceTextSafely (file, juce::JSON::toString (var (o), false), false, &error)) return true;
    juce::Logger::writeToLog ("The working mixer could not be kept in a file (" + file.getFullPathName() + "): " + error);
    return false;
}

void Project::dropMixerStash (const juce::Uuid& mixerId)
{
    const auto file = mixerStashFile (mixerId);
    if (file != juce::File()) file.deleteFile();
}

void Project::forgetTakeNotes (const juce::Uuid& keep)
{
    const auto folder = projectFolder();
    if (folder == juce::File()) return;
    const auto mine = takeNotesFile (keep);
    for (auto& f : folder.getChildFile ("Recovery").findChildFiles (juce::File::findFiles, false, "take-*.json"))
        if (f != mine) f.deleteFile();
    if (! lastTakeNotes.startsWith (keep.toString())) lastTakeNotes.clear();
}

int Project::recoverTakeNotes()
{
    const auto folder = projectFolder();
    if (folder == juce::File() || readOnlyLoads) return 0;
    const auto dir = folder.getChildFile ("Recovery");
    if (! dir.isDirectory()) return 0;
    int takes = 0;
    for (auto& f : dir.findChildFiles (juce::File::findFiles, false, "take-*.json"))
    {
        const auto v = juce::JSON::parse (f.loadFileAsString());
        TakeWindowDef* w = v.isObject() ? findTakeWindow (juce::Uuid (v["window"].toString())) : nullptr;
        TakeGroup* g = w != nullptr ? w->findGroup (juce::Uuid (v["take"].toString())) : nullptr;
        // only a take that was still recording when the program stopped (saved with length 0: Stop writes the length). One that ended as it should has
        // everything in the project already - and a marker deleted since must not come back: its file is simply removed.
        if (g == nullptr && backupIsNewer()) continue;         // (4.0.0: the take may be one only the backup has - it is asked about, and its notes are wanted then)
        if (g == nullptr || g->lengthSamples > 0) { f.deleteFile(); continue; }
        std::vector<Marker> kept;
        markersFromVar (v["markers"], kept);
        int added = 0;
        for (auto& m : kept) if (findMarker (w->markers, m.id) == nullptr) { w->markers.push_back (m); ++added; }
        bool other = false;
        if (g->barIn == 0 && (int) v["barIn"] > 0) { g->barIn = (int) v["barIn"]; g->barOut = (int) v["barOut"]; other = true; }
        if (g->label.isEmpty() && v["label"].toString().isNotEmpty()) { g->label = v["label"].toString(); other = true; }
        if (g->notes.isEmpty() && v["notes"].toString().isNotEmpty()) { g->notes = v["notes"].toString(); other = true; }
        if (g->barMarks.empty() && v["barMarks"].isArray()) { barMarksFromVar (v["barMarks"], g->barMarks); other = other || ! g->barMarks.empty(); }      // (4.2.11)
        if (! g->dud && (bool) v["dud"]) { g->dud = true; other = true; }
        if (added == 0 && ! other) continue;                   // (already given back at an earlier opening that was never saved: the file stays until the take is whole)
        ++takes;
        markDirty();
        loadNotes.add (w->name + " - take " + w->displayName (*g) + " was still recording when Fermata stopped. What was written on it during the take was kept: "
                       + (added > 0 ? String (added) + (added == 1 ? " marker" : " markers") : String ()) + (added > 0 && other ? " and " : "") + (other ? "its bars / name / note" : "") + ".");
    }
    return takes;
}

void Project::restoreSavedComments()
{
    for (auto& e : edits)
    {
        if (e == nullptr) continue;
        if (editversions::settleMadeIn (*e))                   // 3.53.0: replies stamped with a version the edit no longer has (see settleMadeIn)
        {
            if (! readOnlyLoads) markDirty();
            juce::Logger::writeToLog ("Comments: replies on \"" + e->name + "\" were marked as written in a version it no longer has - put right (they are in its listening copies again)");
        }
        // 3.52.0 (found on 10 November 2026, from a listening copy that showed Edit 1's comments again under Edit 3): the copy is the comments as
        // they were IMPORTED - and after a freeze the edit has no comments on purpose (they went to the frozen version's lane with it), so at the
        // next opening of the project the copy was "given back" to the edit: the comments about Edit 1 stood on Edit 2 or 3 as well, and went
        // out twice in the next listening copy. An edit that has frozen versions never gets the copy back; and the doubles a project already
        // has are taken off the edit here - a comment that also stands, with the same key, on one of its frozen versions (the editor's own
        // notes are never touched, and a reply to such a comment still finds it: on the version).
        if (! e->versions.empty())
        {
            const auto before = e->feedback.size();
            e->feedback.erase (std::remove_if (e->feedback.begin(), e->feedback.end(), [&e] (const FeedbackNote& n)
            {
                if (n.editor) return false;
                for (auto& v : e->versions) if (v.edit != nullptr) for (auto& f : v.edit->feedback) if (f.key == n.key && ! f.editor) return true;
                return false;
            }), e->feedback.end());
            if (e->feedback.size() != before)
                juce::Logger::writeToLog ("Comments: " + String ((int) (before - e->feedback.size())) + " taken off \"" + e->name + "\" - they are the comments of one of its frozen versions, put onto the edit a second time by an earlier build");
            continue;
        }
        if (! e->feedback.empty()) continue;
        auto json = commentsFolderFor (*e).getChildFile ("comments.json");
        juce::var v;
        if (json.existsAsFile() && ! juce::JSON::parse (json.loadFileAsString(), v).failed()) { feedbackFromVar (v, e->feedback); e->showFeedback = true; }
    }
}
juce::File Project::pdfsFolder() const { return projectFolder().getChildFile ("PDFs"); }
juce::File Project::tempoMapsFolder() const { return projectFolder().getChildFile ("Tempo maps"); }
juce::File Project::scoreFileFor (const EditDef& e) const { return e.score.isNotEmpty() ? pdfsFolder().getChildFile (e.score) : juce::File(); }
juce::String Project::addScore (EditDef& e, const juce::File& pdf)
{
    if (! pdf.existsAsFile()) return "The file is not there: " + pdf.getFullPathName();
    const auto dir = pdfsFolder();
    auto pagesGo = [&e] (const juce::String& name) { if (name != e.score) { e.scoreFirstPage = 0; e.scoreLastPage = 0; } };     // (3.66.0: another PDF - its pages are not the old one's)
    if (pdf.getParentDirectory() == dir) { pagesGo (pdf.getFileName()); e.score = pdf.getFileName(); e.scoreTop = 0.0; markDirty(); return {}; }      // (chosen from the PDFs folder itself: no copy)
    if (! dir.createDirectory().wasOk()) return "The folder could not be made: " + dir.getFullPathName();
    auto name = juce::File::createLegalFileName (pdf.getFileName()); if (name.isEmpty()) name = "Score.pdf";
    auto dest = dir.getChildFile (name);
    // the same file chosen again (the same name, size and contents) is not copied twice; another file of that name gets "(2)"
    if (dest.existsAsFile() && ! (dest.getSize() == pdf.getSize() && dest.hasIdenticalContentTo (pdf))) dest = dir.getNonexistentChildFile (dest.getFileNameWithoutExtension(), dest.getFileExtension(), true);
    if (! dest.existsAsFile() && ! pdf.copyFileTo (dest)) return "The file could not be copied into the project's PDFs folder (" + dir.getFullPathName() + ").";
    pagesGo (dest.getFileName());
    e.score = dest.getFileName(); e.scoreTop = 0.0; markDirty();
    return {};
}
juce::File Project::processingFolder() const { return projectFolder().getChildFile ("Processing Media"); }
// 4.1.0 (asked for on 6 December 2026: "Could the 'Bounced Media' folder have an _ underscore before the name so that it sits at the top of the list
// in file explorer?"): the folder is "_Bounced Media". A project made before that has "Bounced Media": it goes on being used as it is until it is
// renamed (fermata asks when the project is opened - AppContext::openProject), and once it is, what was saved as being in "Bounced Media" is found
// in "_Bounced Media" (getFilePath and mapOldBouncedPath below).
static const char* const kBouncedName = "_Bounced Media";
static const char* const kOldBouncedName = "Bounced Media";
namespace
{
struct BouncedNameCache { juce::SpinLock lock; juce::String base; bool gone = false; juce::uint32 at = 0; bool valid = false; std::atomic<int> mapped { 0 }; };
BouncedNameCache& bouncedNameCache() { static BouncedNameCache c; return c; }
}
/** Has this project folder's "Bounced Media" been renamed (it is not there, and "_Bounced Media" is)? Asked for every file path read, on any
    thread, so the answer is kept for a second (and thrown away by renameOldBouncedFolder). */
static bool oldBouncedNameGone (const juce::File& base)
{
    auto& c = bouncedNameCache();
    const juce::SpinLock::ScopedLockType sl (c.lock);
    const auto now = juce::Time::getMillisecondCounter();
    if (! c.valid || c.base != base.getFullPathName() || now - c.at > 1000)
    {
        c.base = base.getFullPathName(); c.at = now; c.valid = true;
        c.gone = ! base.getChildFile (kOldBouncedName).isDirectory() && base.getChildFile (kBouncedName).isDirectory();
    }
    return c.gone;
}
bool Project::hasOldBouncedFolder (const juce::File& folder)
{
    return folder != juce::File() && folder.getChildFile (kOldBouncedName).isDirectory() && ! folder.getChildFile (kBouncedName).exists();
}
bool Project::renameOldBouncedFolder (const juce::File& folder, juce::String& error)
{
    if (! hasOldBouncedFolder (folder)) { error = "There is no \"Bounced Media\" folder to rename (or \"_Bounced Media\" is already there)."; return false; }
    const bool ok = folder.getChildFile (kOldBouncedName).moveFileTo (folder.getChildFile (kBouncedName));
    { auto& c = bouncedNameCache(); const juce::SpinLock::ScopedLockType sl (c.lock); c.valid = false; }
    if (! ok) error = "Windows would not rename the folder: a file in it is probably open in another program (or a window of File Explorer is showing it).";
    return ok;
}
juce::String Project::mapOldBouncedPath (const juce::String& path) const
{
    const auto folder = projectFolder();
    if (path.isEmpty() || folder == juce::File() || ! oldBouncedNameGone (folder)) return path;
    const auto oldPath = folder.getChildFile (kOldBouncedName).getFullPathName();
    if (path.length() < oldPath.length() || ! path.substring (0, oldPath.length()).equalsIgnoreCase (oldPath)) return path;
    const auto rest = path.substring (oldPath.length());
    if (rest.isNotEmpty() && rest[0] != '/' && rest[0] != '\\') return path;                       // ("Bounced Media 2": another folder)
    return folder.getChildFile (kBouncedName).getFullPathName() + rest;
}
juce::File Project::bouncedFolder() const
{
    const auto folder = projectFolder();
    return folder.getChildFile (hasOldBouncedFolder (folder) ? kOldBouncedName : kBouncedName);      // (a project not renamed yet goes on using its folder)
}
juce::File Project::masteredFolder() const { return bouncedFolder().getChildFile ("Mastered Audio"); }
void Project::createFolders() const
{
    audioFolder().createDirectory(); processingFolder().createDirectory(); bouncedFolder().createDirectory(); masteredFolder().createDirectory();
}

/** A file path as saved: the full path, and (for a file inside the project folder) the path from the project folder, so the whole folder can be moved or copied. */
/** A sample count or position read from a file (3.18.3): kept within +-2^50 (about 300 years at 96 kHz), so arithmetic on it (lengths, ripples,
    fades) can never overflow - a garbled value near the limits of an int64 did, which is undefined behaviour. */
static juce::int64 samplesFromVar (const var& v)
{
    if (v.isDouble()) { const double d = (double) v; if (! std::isfinite (d)) return 0; return (juce::int64) juce::jlimit (-(double) (1LL << 50), (double) (1LL << 50), d); }   // (3.27.1: clamped as a double first - a cast past 2^63 is undefined)
    return juce::jlimit ((juce::int64) -(1LL << 50), (juce::int64) (1LL << 50), (juce::int64) v);
}

static void putFilePath (var& o, const juce::File& file, const juce::File& base)
{
    put (o, "file", file.getFullPathName());
    if (base != juce::File() && file.isAChildOf (base)) put (o, "rel", file.getRelativePathFrom (base).replaceCharacter ('\\', '/'));
}
static var waitingToVar (const WaitingPiece& w, const juce::File& base)
{
    var o = obj();
    put (o, "name", w.name); put (o, "from", (juce::int64) w.from); put (o, "to", (juce::int64) w.to);
    juce::Array<var> fs;
    for (auto& f : w.files) { var fo = obj(); putFilePath (fo, f, base); put (fo, key::k_channels, 1); fs.add (fo); }      // ("channels" marks it as an audio file for the project copy)
    put (o, "files", fs);
    if (! w.tracks.empty()) { juce::Array<var> ts; for (auto& t : w.tracks) ts.add (t.toString()); put (o, "tracks", ts); }
    if (w.rx) { put (o, "rx", true); put (o, "fileFrom", (juce::int64) w.fileFrom); put (o, "fileLen", (juce::int64) w.fileLen); put (o, "program", w.program); }       // 3.22.0 / 3.24.0: sent to a linked program
    return o;
}
/** The file for a saved path: inside the project folder it is found from the relative path (so a moved or copied project uses its OWN files). */
static juce::File getFilePath (const var& fv, const juce::File& base, bool* moved = nullptr)
{
    const auto rel = fv[key::k_rel].toString();
    if (rel.isNotEmpty() && base != juce::File())
    {
        if (rel.startsWith ("Bounced Media/") && oldBouncedNameGone (base))      // 4.1.0: the folder is "_Bounced Media" now - the file went with it
        {
            if (moved != nullptr) *moved = true;
            ++bouncedNameCache().mapped;                                           // (the project's window files are written anew at its next save: see load)
            return base.getChildFile ("_" + rel);
        }
        auto f = base.getChildFile (rel);
        if (f.getFullPathName() == fv[key::k_file].toString()) return f;      // the project is still where it was saved: no need to ask the disk (thousands of files)
        if (f.existsAsFile())
        {
            if (moved != nullptr) *moved = true;
            ++bouncedNameCache().mapped;                                           // (4.2.3: the window files are written anew at the next save - see load)
            return f;
        }
    }
    return juce::File (fv[key::k_file].toString());
}

static WaitingPiece waitingFromVar (const var& o, const juce::File& base)
{
    WaitingPiece w;
    w.name = o["name"].toString(); w.from = samplesFromVar (o["from"]); w.to = samplesFromVar (o["to"]);
    if (auto* fs = o["files"].getArray()) for (auto& fv : *fs) w.files.push_back (getFilePath (fv, base));
    if (auto* ts = o["tracks"].getArray()) for (auto& t : *ts) w.tracks.push_back (juce::Uuid (t.toString()));
    if (! w.tracks.empty() && w.tracks.size() != w.files.size()) w.tracks.clear();   // (3.27.1: a damaged file - the lists are written as long as each other, or tracks empty = every file)
    if ((bool) o["rx"]) { w.rx = true; w.fileFrom = samplesFromVar (o["fileFrom"]); w.fileLen = juce::jmax ((juce::int64) 0, samplesFromVar (o["fileLen"])); w.program = o["program"].toString(); }
    return w;
}

/** fermata:Live's fix versions (contract 3): see FixVersion in Takes.h. Every file is written like a take's file (its path, relative to the project
    folder too, and "channels", which marks it as audio for the project copy). */
static var fixVersionToVar (const FixVersion& f, const juce::File& base)
{
    var o = obj();
    put (o, "id", f.id.toString()); put (o, "take", f.takeId.toString()); put (o, "takeNumber", f.takeNumber);
    put (o, "from", (juce::int64) f.startSample); put (o, "to", (juce::int64) f.endSample); put (o, "rate", f.sampleRate);
    juce::Array<var> fs;
    for (auto& x : f.files)
    {
        var fo = obj();
        put (fo, key::k_track, x.trackId.toString()); put (fo, key::k_trackName, x.trackName);
        putFilePath (fo, x.file, base); put (fo, key::k_channels, x.numChannels);
        fs.add (fo);
    }
    put (o, "files", fs);
    if (f.what.isNotEmpty()) put (o, "what", f.what);
    if (f.note.isNotEmpty()) put (o, "note", f.note);
    if (! f.flagId.isNull()) put (o, "flag", f.flagId.toString());
    if (! f.replaces.isNull()) put (o, "replaces", f.replaces.toString());
    put (o, "version", f.versionNumber);
    if (f.by.isNotEmpty()) put (o, "by", f.by);
    put (o, "madeAt", f.madeAt.toMilliseconds());
    put (o, "state", f.state);
    if (f.reviewNote.isNotEmpty()) put (o, "reviewNote", f.reviewNote);
    return o;
}
static FixVersion fixVersionFromVar (const var& o, const juce::File& base, bool* moved)
{
    FixVersion f;
    f.id = juce::Uuid (o["id"].toString()); f.takeId = juce::Uuid (o["take"].toString()); f.takeNumber = (int) o["takeNumber"];
    f.startSample = juce::jmax ((juce::int64) 0, samplesFromVar (o["from"])); f.endSample = juce::jmax (f.startSample, samplesFromVar (o["to"]));
    if (const double r = rateFromVar (o["rate"]); r > 0.0) f.sampleRate = r;
    if (auto* fs = o["files"].getArray())
        for (auto& fv : *fs)
        {
            FixFile x; x.trackId = juce::Uuid (fv[key::k_track].toString()); x.trackName = fv[key::k_trackName].toString();
            x.file = getFilePath (fv, base, moved); x.numChannels = juce::jlimit (1, kMaxTrackChannels, (int) fv.getProperty (key::k_channels, 1));
            f.files.push_back (x);
        }
    f.what = o["what"].toString(); f.note = o["note"].toString();
    if (o.hasProperty ("flag")) f.flagId = juce::Uuid (o["flag"].toString());
    if (o.hasProperty ("replaces")) f.replaces = juce::Uuid (o["replaces"].toString());
    f.versionNumber = juce::jmax (1, (int) o.getProperty ("version", 1));
    f.by = o["by"].toString(); f.madeAt = juce::Time ((juce::int64) o["madeAt"]);
    f.state = juce::jlimit (0, 2, (int) o["state"]); f.reviewNote = o["reviewNote"].toString();
    return f;
}

juce::File Project::takeFolder (const TakeWindowDef& w) const
{
    return audioFolder().getChildFile (sanitiseForFile (w.name));
}

// ---------------------------------------------------------------- persistence
var Project::mixerToVar (const MixerState& mref) const
{
    const MixerState* m = &mref;
    // 4.2.28: the sends an Edit's automation drives in this mixer are saved even at Off (g_automatedSends); a lane finds its mixer as automationPlanFor does
    std::set<std::pair<juce::String, juce::String>> automated;
    for (auto& e : edits)
        for (auto& lane : e->lanes)
        {
            if (lane.pts.empty() || ! autoparam::isSend (lane.param)) continue;
            const MixerState* to = lane.mixerId.isNull() ? mixerOfEdit (e->id) : mixerById (lane.mixerId);
            if (to == nullptr && lane.mixerId.isNull() && ! mixers.empty()) to = mixers.front().get();
            if (to == m) automated.insert ({ lane.trackId.toString(), autoparam::sendDest (lane.param).toString() });
        }
    struct Automated { Automated (const std::set<std::pair<juce::String, juce::String>>* s) { g_automatedSends = s; } ~Automated() { g_automatedSends = nullptr; } } automatedNow (&automated);
    var o = obj();
    put (o, "id", m->id.toString()); put (o, "name", m->name);
    if (! m->editId.isNull()) put (o, "editId", m->editId.toString());
    juce::Array<var> strips;
    for (auto& t : tracks)
    {
        const StripState* s = nullptr;
        for (auto& p : m->stripPool) if (p->trackId == t.id) s = p.get();
        if (s != nullptr) strips.add (stripToVar (*s, t.id, true));
    }
    put (o, "strips", strips);
    put (o, "mainFlags", true);                            // (the main outputs are the Ext buses' own "main" ticks; older projects had one "mainBus")
    if (m->followProcessing.get()) put (o, "followProcessing", true);
    put (o, "ditherBits", m->ditherBits.load());
    if (! m->hiddenStrips.empty())                         // tracks taken out of this mixer (only those the project still has)
    {
        juce::Array<var> hid;
        for (auto& h : m->hiddenStrips) for (auto& t : tracks) if (t.id == h) { hid.add (h.toString()); break; }
        if (! hid.isEmpty()) put (o, "hiddenStrips", hid);
    }
    if (! m->stripPlaces.empty())                          // 3.58.0: buses and VCAs moved among the strips of this mixer's window (only those the project still has)
    {
        const auto items = striporder::itemsOf (*this, *m);
        juce::Array<var> pl;
        for (auto& p : m->stripPlaces)
        {
            if (striporder::indexOf (items, p.strip) < 0) continue;
            var e = obj(); put (e, "strip", p.strip.toString());
            if (! p.after.isNull()) put (e, "after", p.after.toString());
            pl.add (e);
        }
        if (! pl.isEmpty()) put (o, "stripPlaces", pl);
    }
    if (! m->pinnedLeft.empty() || ! m->pinnedRight.empty())      // 4.2.14: the strips pinned at the left / right of this mixer's window (only those the project still has)
    {
        const auto items = striporder::itemsOf (*this, *m);
        auto ids = [&] (const std::vector<juce::Uuid>& list)
        {
            juce::Array<var> a;
            for (auto& id : list) if (striporder::indexOf (items, id) >= 0) a.add (id.toString());
            return a;
        };
        const auto l = ids (m->pinnedLeft), r = ids (m->pinnedRight);
        if (! l.isEmpty()) { put (o, "pinnedLeft", l);  if (m->pinLeftWidth > 0)  put (o, "pinLeftWidth", m->pinLeftWidth); }
        if (! r.isEmpty()) { put (o, "pinnedRight", r); if (m->pinRightWidth > 0) put (o, "pinRightWidth", m->pinRightWidth); }
    }
    juce::Array<var> fxs;
    for (auto& f : buses)
    {
        const BusState* s = nullptr;
        for (auto& p : m->busPool) if (p->busId == f.id) s = p.get();
        if (s != nullptr) fxs.add (busToVar (*s, f.id, true, true));
    }
    put (o, "busStates", fxs);
    put (o, "vcaStates", vcaStatesToVar (*m, vcas));
    // 4.3.0 (docs/IMMERSIVE.md): an Edit's mixer with an immersive mix. The STEREO mix is always written where a mixer's mix always was - so an
    // older fermata, fermata:Live and every render of a stereo deliverable read it as they always did - and the immersive one beside it;
    // "immersiveOn" says the immersive one is the one loaded.
    if (m->immersive && m->restingMix.isObject())
    {
        put (o, "immersiveMix", mixPartsOf (o));
        for (auto* k : kMixKeys) if (m->restingMix.hasProperty (k)) put (o, k, m->restingMix[k]);
        put (o, "immersiveOn", true);
    }
    else if (m->restingMix.isObject()) put (o, "immersiveMix", m->restingMix);
    // 4.4.0: Dolby's own settings of the immersive mix (the downmixes, the trims, the bed's binaural modes) - only when there is one, and
    // only once they differ from Dolby's defaults
    if ((m->immersive || m->restingMix.isObject()) && ! m->dolby.isDefault()) put (o, "dolby", dolbyToVar (m->dolby));
    return o;
}

var Project::editToVar (const EditDef& e, bool withVersions) const { return editToVarIn (e, projectFile.getParentDirectory(), withVersions); }
var Project::takeWindowToVar (const TakeWindowDef& w) const { return takeWindowToVarIn (w, projectFile.getParentDirectory()); }

var Project::editToVarIn (const EditDef& eref, const juce::File& base, bool withVersions)
{
    const EditDef* e = &eref;
    var o = obj();
    put (o, "id", e->id.toString()); put (o, "name", e->name); put (o, "window", e->windowId.toString());
    put (o, "rate", e->sampleRate); put (o, "insertIndex", e->insertIndex);
    if (e->insertSample >= 0) put (o, "insertSample", (juce::int64) e->insertSample);      // (4.1.0: a free insert point - only when there is one)
    put (o, "fixIn", e->fixIn); put (o, "fixOut", e->fixOut);
    if (! e->fixTracks.empty()) { juce::Array<var> ft; for (auto& t : e->fixTracks) ft.add (t.toString()); put (o, "fixTracks", ft); }
    auto regionToVar = [&base] (const EditRegion& r)
    {
        var ro = obj();
        put (ro, key::k_id, r.id.toString()); put (ro, key::k_window, r.windowId.toString()); put (ro, key::k_take, r.takeId.toString());
        put (ro, key::k_takeName, r.takeName); put (ro, key::k_in, (juce::int64) r.srcIn); put (ro, key::k_out, (juce::int64) r.srcOut);
        put (ro, key::k_start, (juce::int64) r.startSample); put (ro, key::k_sourceLength, (juce::int64) r.sourceLength); put (ro, key::k_barIn, r.barIn); put (ro, key::k_barOut, r.barOut);
        put (ro, key::k_rate, r.sampleRate); put (ro, key::k_curve, (int) r.curve); if (r.outCurveOwn) put (ro, key::k_outCurve, (int) r.outCurve); if (r.fixIn) put (ro, key::k_fixIn, true); if (r.fixOut) put (ro, key::k_fixOut, true); if (r.snipIn) put (ro, key::k_snipIn, true); if (r.snipOut) put (ro, key::k_snipOut, true); if (r.normaliseIn) put (ro, key::k_normaliseIn, true);
        put (ro, key::k_inStart, r.inStart); put (ro, key::k_inEnd, r.inEnd); put (ro, key::k_outStart, r.outStart); put (ro, key::k_outEnd, r.outEnd);
        juce::Array<var> rf;
        for (auto& f : r.files)
        {
            var fo = obj();
            put (fo, key::k_track, f.trackId.toString()); put (fo, key::k_trackName, f.trackName);
            putFilePath (fo, f.file, base); put (fo, key::k_channels, f.numChannels);
            if (f.fileStart != 0) put (fo, key::k_fileStart, (juce::int64) f.fileStart);
            if (f.rxFrom != juce::File()) { var rxo = obj(); putFilePath (rxo, f.rxFrom, base); put (fo, "rxFrom", rxo); }      // 3.22.0: a copy of a file saved in a linked program
            if (! f.before.empty())                                                    // 3.76.0: what this track played before each offline change (RegionFile::before), oldest first
            {
                juce::Array<var> bs;
                for (auto& b : f.before) { var bo = obj(); putFilePath (bo, b.file, base); put (bo, key::k_channels, f.numChannels); if (b.fileStart != 0) put (bo, key::k_fileStart, (juce::int64) b.fileStart); if (b.name.isNotEmpty()) put (bo, "name", b.name); bs.add (bo); }
                put (fo, "before", bs);
            }
            rf.add (fo);
        }
        put (ro, key::k_files, rf);
        if (r.waiting.active()) put (ro, key::k_waiting, waitingToVar (r.waiting, base));
        juce::Array<var> gs;
        for (auto& g : r.gains)
        {
            var go = obj();
            put (go, key::k_at, (juce::int64) g.at); put (go, key::k_ramp, g.ramp); if (g.autoNorm) put (go, key::k_autoNorm, true); if (g.group.isNotEmpty()) { put (go, key::k_gainGroup, g.group); put (go, key::k_gainRole, g.role); }
            juce::Array<var> dbs; for (float d : g.db) dbs.add ((double) d);
            put (go, key::k_db, dbs);
            gs.add (go);
        }
        put (ro, key::k_gains, gs);
        return ro;
    };
    juce::Array<var> rs, ods;
    for (auto& r : e->regions)  rs.add (regionToVar (r));
    for (auto& r : e->overdubs) ods.add (regionToVar (r));
    put (o, "overdubs", ods); put (o, "playhead", e->playheadSeconds);
    { juce::Array<var> ti; for (auto& id : e->trackIds) ti.add (id.toString()); put (o, "trackIds", ti); }
    put (o, "automationOn", e->automationOn); if (e->showLtc) put (o, "showLtc", true);
    if (! e->markers.empty()) put (o, "markers", markersToVar (e->markers));
    if (! e->barMarks.empty()) put (o, "barMarks", barMarksToVar (e->barMarks));          // 4.2.11: the edit's bar marks (a new key: written only when there are some)
    if (! e->areas.empty())                                                            // 3.50.0: the volume areas (VolumeArea, Edit.h). A new key: written only when there is one
    {
        juce::Array<var> as;
        for (auto& a : e->areas)
        {
            var ao = obj();
            put (ao, "id", a.id.toString()); put (ao, "from", (juce::int64) a.from); put (ao, "to", (juce::int64) a.to); put (ao, "fadeIn", a.fadeIn); put (ao, "fadeOut", a.fadeOut);
            juce::Array<var> ts;
            for (auto& d : a.db) { var t = obj(); put (t, "track", d.first.toString()); put (t, "db", (double) d.second); ts.add (t); }
            put (ao, "tracks", ts);
            if (a.fade != 0) put (ao, "fade", a.fade);                                 // 4.2.17: a long fade of the edit (written only for one)
            if (a.drawn())                                                             // 4.2.25: a change drawn by hand - each track's points (a new key, written only for one)
            {
                juce::Array<var> ss;
                for (auto& sh : a.shapes)
                {
                    var so = obj(); put (so, "track", sh.first.toString());
                    juce::Array<var> ps;
                    for (auto& p : sh.second) { var po = obj(); put (po, "at", (juce::int64) p.at); put (po, "db", (double) p.db); put (po, "key", p.key); ps.add (po); }
                    put (so, "points", ps); ss.add (so);
                }
                put (ao, "shapes", ss);
            }
            as.add (ao);
        }
        put (o, "volumeAreas", as);
    }
    if (! e->specGains.empty())                                                        // 3.76.0: the Spectrogram Editing (Mastering) window's gain boxes (EditDef::SpecGain), only when there are any
    {
        juce::Array<var> gs;
        for (auto& g : e->specGains)
        {
            var go = obj();
            put (go, key::k_id, g.id.toString()); put (go, "when", (juce::int64) g.when); put (go, "gainDb", g.gainDb); put (go, "at", (juce::int64) g.at);
            if (g.shaped) put (go, "shaped", true);
            juce::Array<var> bs; for (auto& b : g.boxes) { var bo = obj(); put (bo, "t0", b.t0); put (bo, "t1", b.t1); put (bo, "f0", b.f0); put (bo, "f1", b.f1); bs.add (bo); }
            put (go, "boxes", bs);
            juce::Array<var> ts; for (auto& t : g.tracks) ts.add (t.toString());
            if (! ts.isEmpty()) put (go, "tracks", ts);
            juce::Array<var> fs; for (auto& f : g.files) { var fo = obj(); putFilePath (fo, f, base); fs.add (fo); }
            put (go, "files", fs);
            gs.add (go);
        }
        put (o, "specGains", gs);
    }
    if (! e->feedback.empty()) put (o, "feedback", feedbackToVar (e->feedback));
    if (! e->showFeedback) put (o, "showFeedback", false);
    if (! e->showMarkers) put (o, "showMarkers", false);
    if (! e->showFxJoins) put (o, "showFxJoins", false);                                // (3.84.0)
    if (e->score.isNotEmpty())                                                         // 3.51.0: the edit's score (a PDF in the project's PDFs folder), written only when there is one
    {
        put (o, "score", e->score);
        if (e->scoreTop > 0.0) put (o, "scoreTop", e->scoreTop);
        if (e->scoreZoom > 0.0) put (o, "scoreZoom", e->scoreZoom);
        if (e->scoreFirstPage > 0) put (o, "scoreFirstPage", e->scoreFirstPage);       // 3.66.0: this edit's pages of the score (written only when set)
        if (e->scoreLastPage > 0) put (o, "scoreLastPage", e->scoreLastPage);
    }
    if (e->guide.active())                                                             // the visual guide (2.102)
    {
        const auto& gd = e->guide;
        var go = obj();
        put (go, "window", gd.windowId.toString()); put (go, "take", gd.takeId.toString()); put (go, "track", gd.trackId.toString());
        put (go, "takeName", gd.takeName); put (go, "trackName", gd.trackName);
        putFilePath (go, gd.file, base); put (go, key::k_channels, gd.numChannels);      // ("channels" marks it as an audio file for the project copy)
        put (go, "rate", gd.sampleRate); put (go, "in", (juce::int64) gd.srcIn); put (go, "out", (juce::int64) gd.srcOut); put (go, "start", (juce::int64) gd.start);
        put (o, "guide", go);
    }
    if (! e->showGuide) put (o, "showGuide", false);
    if (! e->videos.empty())                                                           // 3.68.0: the video lane's clips (written only when there are any)
    {
        juce::Array<var> vs, snd;
        for (auto& v : e->videos)
        {
            if (! v.active()) continue;
            var vo = obj();
            put (vo, "id", v.id.toString()); putFilePath (vo, v.file, base);             // (no "channels": the project copy leaves video files where they are)
            put (vo, "start", v.start); put (vo, "length", v.length);
            if (v.fps > 0.0) put (vo, "fps", v.fps);
            if (v.width > 0 && v.height > 0) { put (vo, "width", v.width); put (vo, "height", v.height); }
            if (! v.locked) put (vo, "locked", false);
            put (vo, "synced", v.synced);
            if (v.hasSound())
            {
                var so = obj(); putFilePath (so, v.sound, base); put (so, key::k_channels, v.soundChannels); put (so, "rate", v.soundRate);    // ("channels": an audio file, copied with the project)
                if (v.soundLtc >= 0) put (so, "ltc", v.soundLtc);
                put (vo, "sound", so);
            }
            vs.add (vo);
            if (v.soundOn || v.soundDb != 0.0f) { var lo = obj(); put (lo, "id", v.id.toString()); put (lo, "on", v.soundOn); put (lo, "db", (double) v.soundDb); snd.add (lo); }
        }
        if (! vs.isEmpty()) put (o, "video", vs);
        if (! snd.isEmpty()) put (o, "videoSound", snd);                                // (whether the camera's sound is heard: a view key, never undone)
    }
    if (! e->showVideo) put (o, "showVideo", false);
    if (e->leadIn) put (o, "leadIn", true);                                            // 3.16.0: "Leave space before the first edit"
    if (e->leadInSeconds > 0.0) put (o, "leadInSeconds", e->leadInSeconds);
    // 4.3.0 (docs/IMMERSIVE.md): the STEREO mix's automation is always written where an edit's automation always was ("autoLanes",
    // "autoBefore"), whichever mix is loaded; the immersive mix's beside it ("immersiveLanes", "immersiveAutoBefore": only when there is any).
    const auto& stereoLanes    = e->lanesImmersive ? e->restingLanes : e->lanes;
    const auto& immersiveLanes = e->lanesImmersive ? e->lanes : e->restingLanes;
    const auto& stereoBefore    = e->lanesImmersive ? e->restingAutoBefore : e->autoBefore;
    const auto& immersiveBefore = e->lanesImmersive ? e->autoBefore : e->restingAutoBefore;
    auto lanesVar = [] (const std::vector<AutoLane>& lanes)
    {
        juce::Array<var> ls;
        for (auto& l : lanes)
        {
            var lo = obj();
            put (lo, "id", l.id.toString()); put (lo, "track", l.trackId.toString()); put (lo, "param", l.param);
            put (lo, "mixer", l.mixerId.toString()); put (lo, "locked", l.locked);
            if (! l.snap) put (lo, "snap", false);                                    // 3.60.0 (only when off: on is what a lane without the key has)
            juce::Array<var> ps;
            for (auto& p : l.pts)
            {
                var po = obj();
                put (po, "id", p.id.toString()); put (po, "region", p.region.toString()); put (po, "take", p.take.toString()); put (po, "src", (juce::int64) p.srcPos);
                put (po, "time", (juce::int64) p.time); put (po, "value", (double) p.value); put (po, "floating", p.floating);
                ps.add (po);
            }
            put (lo, "points", ps);
            ls.add (lo);
        }
        return ls;
    };
    put (o, "autoLanes", lanesVar (stereoLanes));
    if (! immersiveLanes.empty()) put (o, "immersiveLanes", lanesVar (immersiveLanes));
    {
        juce::Array<var> lr;                                                           // the rows of the lane view (a view: only what differs from one row showing the fader)
        for (auto& kv : e->laneRows)
        {
            if (EditDef::isDefaultRows (kv.second)) continue;
            var lo = obj(); put (lo, "node", kv.first);
            juce::Array<var> rows;
            for (auto& sh : kv.second) { var so = obj(); put (so, "param", sh.param); put (so, "mixer", sh.mixer.toString()); rows.add (so); }
            put (lo, "rows", rows); lr.add (lo);
        }
        if (lr.size() > 0) put (o, "laneRows", lr);
    }
    auto beforeVar = [] (const std::map<juce::String, float>& before)
    {
        juce::Array<var> ab;
        for (auto& kv : before) { var ao = obj(); put (ao, "lane", kv.first); put (ao, "value", (double) kv.second); ab.add (ao); }
        return ab;
    };
    if (! stereoBefore.empty()) put (o, "autoBefore", beforeVar (stereoBefore));       // 3.27.0: where the automated controls were before their lanes took them over
    if (! immersiveBefore.empty()) put (o, "immersiveAutoBefore", beforeVar (immersiveBefore));
    put (o, "regions", rs);
    if (e->subheading.isNotEmpty()) put (o, "subheading", e->subheading);                     // 3.42.0: the versions (keys only added: a program from before reads the edit as it is)
    if (e->compareWith > 0) put (o, "compareWith", e->compareWith);
    if (withVersions && ! e->versions.empty())
    {
        juce::Array<var> vs;
        for (auto& ver : e->versions)
        {
            if (ver.edit == nullptr) continue;
            var vo = obj();
            put (vo, "number", ver.number); if (ver.subheading.isNotEmpty()) put (vo, "subheading", ver.subheading);
            put (vo, "frozenAt", ver.frozenAt.toMilliseconds()); if (! ver.laneShown) put (vo, "laneShown", false);
            put (vo, "edit", editToVarIn (*ver.edit, base));
            if (! ver.mixer.isVoid()) put (vo, "mixer", ver.mixer);
            vs.add (vo);
        }
        put (o, "versions", vs);
    }
    return o;
}

var Project::takeWindowToVarIn (const TakeWindowDef& w, const juce::File& base)
{
    var o = obj();
    put (o, "id", w.id.toString()); put (o, "name", w.name); put (o, "defaultLabel", w.defaultLabel);
    put (o, "nextNumber", w.nextNumber);
    put (o, "targetEdit", w.targetEdit.toString());
    put (o, "editTake", w.editTake.toString()); put (o, "editIn", w.editIn); put (o, "editOut", w.editOut); put (o, "overdub", w.overdub);
    if (! w.editTracks.empty()) { juce::Array<var> et; for (auto& t : w.editTracks) et.add (t.toString()); put (o, "editTracks", et); }       // Alt + drag: the marked tracks
    put (o, "cursorTake", w.cursorTake.toString()); put (o, "cursorSeconds", w.cursorSeconds); put (o, "playhead", w.playheadSeconds);
    { juce::Array<var> hid; for (auto& h : w.hiddenTracks) hid.add (h.toString()); put (o, "hiddenTracks", hid); }
    if (w.showLtc) put (o, "showLtc", true);
    if (! w.markers.empty()) put (o, "markers", markersToVar (w.markers));
    if (! w.showMarkers) put (o, "showMarkers", false);
    if (w.pieceBars > 0) put (o, "pieceBars", w.pieceBars);                // (3.8.0: the take chart)
    if (w.findMusic) put (o, "findMusic", true);                          // (4.2.0: the music finder is on for this window)
    if (w.takeMatching) put (o, "takeMatching", true);                    // (3.18.0: switched on for this window; older projects: off)
    if (! w.tempoClick.isDefault()) put (o, "tempoClick", w.tempoClick.toVar());      // (4.0.0: the tempo map click)
    if (! w.fixVersions.empty())                                             // (fermata:Live's fixes, contract 3)
    {
        juce::Array<var> fv; for (auto& f : w.fixVersions) fv.add (fixVersionToVar (f, base));
        put (o, "fixVersions", fv);
    }
    juce::Array<var> gs;
    for (auto& g : w.groups)
    {
        var go = obj();
        put (go, key::k_id, g.id.toString()); put (go, key::k_number, g.number); put (go, key::k_label, g.label);
        put (go, key::k_start, g.startSeconds); put (go, key::k_length, (juce::int64) g.lengthSamples);
        put (go, key::k_rate, g.sampleRate); put (go, key::k_time, g.recordedAt.toMilliseconds());
        put (go, key::k_fadeIn, g.fadeInSeconds); put (go, key::k_fadeOut, g.fadeOutSeconds); put (go, key::k_dud, g.dud); put (go, key::k_barIn, g.barIn); put (go, key::k_barOut, g.barOut);
        if (g.verified) put (go, key::k_verified, true);
        if (g.notes.isNotEmpty()) put (go, key::k_takeNotes, g.notes);
        if (! g.barMarks.empty()) put (go, "barMarks", barMarksToVar (g.barMarks));      // 4.2.11: the take's bar marks (a new key: written only when there are some)
        if (g.musicState != 0)                                             // 4.2.0: where the music is (only once it has been looked for)
        {
            var mo = obj(); put (mo, "state", g.musicState); put (mo, "in", (juce::int64) g.musicIn); put (mo, "out", (juce::int64) g.musicOut);
            if (g.musicByHand) put (mo, "hand", true);
            put (go, "music", mo);
        }
        if (g.roomTone) { put (go, key::k_roomTone, true); put (go, key::k_roomToneIn, g.roomToneIn); put (go, key::k_roomToneOut, g.roomToneOut); }
        if (g.overruns > 0) { put (go, key::k_overruns, g.overruns); put (go, key::k_lost, (juce::int64) g.lostSamples); }
        if (g.writeFailed) put (go, key::k_writeFailed, true);
        juce::Array<var> fs;
        for (auto& f : g.files)
        {
            var fo = obj();
            put (fo, key::k_track, f.trackId.toString()); put (fo, key::k_trackName, f.trackName);
            putFilePath (fo, f.file, base); put (fo, key::k_channels, f.numChannels);
            if (f.sourceName.isNotEmpty()) put (fo, key::k_orig, f.sourceName);
            if (f.sourceName2.isNotEmpty()) put (fo, key::k_orig2, f.sourceName2);
            fs.add (fo);
        }
        put (go, key::k_files, fs);
        if (! g.waiting.empty())
        {
            juce::Array<var> ws; for (auto& wp : g.waiting) ws.add (waitingToVar (wp, base));
            put (go, key::k_waiting, ws);
        }
        gs.add (go);
    }
    put (o, "groups", gs);
    return o;
}

var Project::toVar (bool withWindows) const
{
    var root = obj();
    put (root, "format", "Fermata project");
    put (root, "version", 1);
    put (root, "name", name);

    {                                                     // the design: inputs, outputs, tracks, buses, mixers and their plug-in states ...
    { var wb = obj(); for (auto& kv : windowBounds) put (wb, kv.first.toRawUTF8(), kv.second); put (root, "windowBounds", wb); }
    { juce::Array<var> la; for (auto& l : layouts) la.add (l.toVar()); put (root, "layouts", la); }
    juce::Array<var> in;
    for (auto& i : inputs)
    {
        var o = obj();
        put (o, "name", i.name); put (o, "driverName", i.driverName);
        put (o, "gainDb", i.preamp.gainDb); put (o, "phantom", i.preamp.phantom); put (o, "line", i.preamp.line);
        put (o, "lowCut", i.preamp.lowCut); put (o, "polarity", i.preamp.polarity); put (o, "boost", i.preamp.boost); put (o, "pad", i.preamp.pad); put (o, "zHigh", i.preamp.zHigh);
        if (i.preamp.lowCutHz != 80) put (o, "lowCutHz", i.preamp.lowCutHz);
        in.add (o);
    }
    put (root, "inputs", in);
    if (! preampLinks.empty())                            // 3.60.0: stereo-linked preamps (only when there are any)
    {
        juce::Array<var> pl;
        for (auto& [l, r] : preampLinks) { var o = obj(); put (o, "left", l); put (o, "right", r); pl.add (o); }
        put (root, "preampLinks", pl);
    }
    {
        juce::Array<var> pd;
        for (auto& d : preampDevices) pd.add (d.toVar());
        put (root, "preampDevices", pd);
    }

    juce::Array<var> tr;
    for (auto& t : tracks)
    {
        var o = obj();
        put (o, "id", t.id.toString()); put (o, "name", t.name); put (o, "format", (int) t.format);
        put (o, "surround", t.surroundChannels); put (o, "colour", (juce::int64) t.colour); put (o, "armed", t.isArmed()); put (o, "monitor", (int) t.monitor()); if (t.isLtc) put (o, "ltc", true);
        if (t.alignRole != 0) put (o, "alignRole", t.alignRole);
        if (! t.mics.isEmpty()) put (o, "mics", t.mics.joinIntoString ("|"));                 // (3.57.0: written only when there are some)
        if (! t.micsLeft.isEmpty()) put (o, "micsL", t.micsLeft.joinIntoString ("|"));
        if (! t.micsRight.isEmpty()) put (o, "micsR", t.micsRight.joinIntoString ("|"));
        juce::Array<var> ins;
        for (int c = 0; c < t.channelCount(); ++c) ins.add (t.inputOf (c));
        put (o, "inputs", ins);
        tr.add (o);
    }
    put (root, "tracks", tr);

    juce::Array<var> fx;
    for (auto& f : buses) fx.add (busDefToVar (f));
    put (root, "buses", fx);
    {
        juce::Array<var> va;
        for (auto& d : vcas) { var o = obj(); put (o, "id", d.id.toString()); put (o, "number", d.number); put (o, "name", d.name); put (o, "colour", (juce::int64) d.colour); va.add (o); }
        put (root, "vcas", va);
    }

    juce::Array<var> outs;
    for (auto& o : outputs) { var oo = obj(); put (oo, "name", o.name); put (oo, "driverName", o.driverName); outs.add (oo); }
    put (root, "outputs", outs);
    {
        juce::Array<juce::var> cr; for (int i : crMicInputs) cr.add (i);
        put (root, "crMicInputs", juce::var (cr));
    }
    {
        juce::Array<juce::var> sg, sp; for (float v : stageGainDb) sg.add ((double) v); for (float v : stagePan) sp.add ((double) v);
        put (root, "stageGainDb", juce::var (sg)); put (root, "stagePan", juce::var (sp));
        put (root, "stagePlaybackDb", (double) stagePlaybackDb); put (root, "stageOutputDb", (double) stageOutputDb); put (root, "stageClickDb", (double) stageClickDb); put (root, "stagePipeDb", (double) stagePipeDb);
    }
    put (root, "altMixer", altMixer.toString());
    put (root, "ltcInput", ltcInput); put (root, "ltcOutput", ltcOutput); put (root, "ltcOutOn", ltcOutOn); put (root, "ltcOutFormat", ltcOutFormat);
    put (root, "ltcOutStartMode", ltcOutStartMode); put (root, "ltcOutStartSeconds", ltcOutStartSeconds);
    if (ltcInPort.isNotEmpty()) put (root, "ltcInPort", ltcInPort);
    if (ltcOutPort.isNotEmpty()) put (root, "ltcOutPort", ltcOutPort);
    if (! lastImportWindow.isNull()) put (root, "lastImportWindow", lastImportWindow.toString());
    {
        auto outList = [] (const std::vector<int>& v) { juce::Array<var> a; for (int o : v) a.add (o); return var (a); };
        var pp = obj();
        put (pp, "refA", pitchPipe.refA); put (pp, "temperament", pitchPipe.temperament); put (pp, "key", pitchPipe.key); put (pp, "chordMode", pitchPipe.chordMode);
        put (pp, "chordTuning", pitchPipe.chordTuning); put (pp, "levelDb", (double) pitchPipe.levelDb); put (pp, "outputs", outList (pitchPipe.outputs)); put (pp, "lowestC", pitchPipe.lowestC); put (pp, "tone", (double) pitchPipe.tone); put (pp, "keyboard", pitchPipe.keyboard); put (pp, "toTalkback", pitchPipe.toTalkback);
        put (root, "pitchPipe", pp);
        var ck = obj();
        put (ck, "bpm", click.bpm); put (ck, "beatsPerBar", click.beatsPerBar); put (ck, "beatUnit", click.beatUnit); put (ck, "accent", click.accent);
        put (ck, "sound", click.sound); put (ck, "levelDb", (double) click.levelDb); put (ck, "outputs", outList (click.outputs));
        put (ck, "quaverTicks", click.quaverTicks); put (ck, "tickDb", (double) click.tickDb); put (ck, "toTalkback", click.toTalkback);
        put (root, "click", ck);
        put (root, "alignEnabled", alignEnabled);
        put (root, "alignActive", alignActive);
        var sets = obj();
        for (auto& [owner, set] : alignSets)
        {
            const juce::Uuid oid (owner);
            bool exists = false;
            for (auto& w : takeWindows) exists = exists || w->id == oid;
            for (auto& e : edits) exists = exists || e->id == oid;
            for (auto& m : missingWindowRefs) exists = exists || m["id"].toString() == owner;      // (3.46.1: a piece whose file is missing is not deleted: its set waits for it)
            if (! exists) continue;                                                       // (a piece that was deleted: its measurements go with it)
            var so = obj(); put (so, "measuredOn", set.measuredOn);
            var trs = obj();
            for (auto& [tid, at] : set.tracks)
            {
                var al = obj(); const auto& ar = at.result;
                put (al, "ms", at.ms); put (al, "on", at.on);
                if (ar.measured || ar.message.isNotEmpty())
                {
                    put (al, "measured", ar.measured); if (ar.hasLeft) put (al, "left", ar.leftMs); if (ar.hasRight) put (al, "right", ar.rightMs);
                    put (al, "arrival", ar.arrivalMs); put (al, "spread", ar.spreadMs); put (al, "clarity", (double) ar.clarity); put (al, "pan", (double) ar.suggestedPan);
                    if (ar.suggestedStereo) put (al, "panR", (double) ar.suggestedPanR);
                    put (al, "inverted", ar.inverted); put (al, "severity", ar.severity); put (al, "message", ar.message);
                }
                trs.getDynamicObject()->setProperty (juce::Identifier (tid), al);
            }
            put (so, "tracks", trs);
            sets.getDynamicObject()->setProperty (juce::Identifier (owner), so);
        }
        put (root, "alignSets", sets);
    }
    { juce::Array<var> tb; for (int o : tbOutputs) tb.add (o); put (root, "tbOutputs", juce::var (tb)); }

    juce::Array<var> mx;
    for (auto& m : mixers) mx.add (mixerToVar (*m));
    put (root, "mixers", mx);
    }

    if (withWindows) addWindowsToVar (root);
    {
        var mv = mastering.toVar();
        // 3.46.1: the entries kept aside for edits whose file is missing go back where they were (see parkedMasterItems)
        auto unpark = [] (const var& list, const std::vector<ParkedMastering>& from)
        {
            if (auto* a = list.getArray()) for (auto& pk : from) a->insert (juce::jlimit (0, a->size(), pk.index), pk.entry);
        };
        unpark (mv["items"], parkedMasterItems); unpark (mv["ddp"]["clips"], parkedDdpClips);
        put (root, "mastering", mv);
    }
    if (roomTone.valid()) put (root, "roomTone", roomToneToVar (roomTone));
    if (! rxSeen.empty())                                                       // 3.22.0: the saves in linked programs already dealt with
    {
        // 3.27.1: an entry is kept while some piece still waits for the file or follows it (whether or not the file is there this moment - a program
        // that writes a new file and renames it leaves the path missing for an instant, and a save made while Fermata was closed must still be
        // noticed); entries nothing refers to any more are dropped. (It used to ask the disk about every entry at every save snapshot.)
        std::set<juce::String> referred;
        for (auto& e : edits)
            for (auto* list : { &e->regions, &e->overdubs })
                for (auto& r : *list)
                {
                    if (r.waiting.active() && r.waiting.rx) for (auto& f : r.waiting.files) referred.insert (f.getFullPathName());
                    for (auto& f : r.files) if (f.rxFrom != juce::File()) referred.insert (f.rxFrom.getFullPathName());
                }
        const auto base = projectFile.getParentDirectory();
        juce::Array<var> rs;
        for (auto& kv : rxSeen)
        {
            const juce::File f (kv.first);
            if (! juce::File::isAbsolutePath (kv.first) || referred.count (kv.first) == 0) continue;
            var ro = obj(); putFilePath (ro, f, base); put (ro, "seen", (juce::int64) kv.second); rs.add (ro);
        }
        if (! rs.isEmpty()) put (root, "rxSeen", rs);
    }
    if (! consonants.empty())
    {
        const auto base = projectFile.getParentDirectory();
        juce::Array<var> cs;
        for (auto& c : consonants)
        {
            var co = obj();
            put (co, "id", c.id.toString()); put (co, "name", c.name); put (co, "from", c.from); put (co, "rate", c.sampleRate);
            put (co, "length", (juce::int64) c.length); put (co, "lead", (juce::int64) c.lead); put (co, "made", (juce::int64) c.made.toMilliseconds());
            juce::Array<var> ts;
            for (auto& t : c.tracks)
            {
                var to = obj(); put (to, "track", t.trackId.toString()); put (to, "trackName", t.trackName);
                putFilePath (to, t.file, base); put (to, key::k_channels, t.numChannels);          // ("file" + "channels": the project copy takes it along)
                ts.add (to);
            }
            put (co, "tracks", ts);
            cs.add (co);
        }
        put (root, "consonants", cs);
    }
    if (! ignoredMissing.empty())                                                // 3.15.0: the missing files the user chose to ignore
    {
        juce::Array<var> ig; for (auto& pth : ignoredMissing) ig.add (pth);
        put (root, "ignoredMissingAudio", ig);
    }
    if (const double r = audioRate(); r > 0.0) put (root, "sampleRate", r);      // (3.9.0; a project from before it gets the rate of its takes written once it is saved)
    if (postFaderSlots) put (root, "postFaderSlots", true);                     // 3.40.0 (only when on: a project without it reads as off)
    return root;
}

// the room tone: each profile's noise powers as 32-bit floats, base64 (about 16 KB per channel)
static juce::String profileToString (const denoise::Profile& p)
{
    juce::MemoryBlock mb; std::vector<float> v (p.psd.size()); for (size_t i = 0; i < v.size(); ++i) v[i] = (float) p.psd[i];
    mb.append (v.data(), v.size() * sizeof (float));
    return mb.toBase64Encoding();
}
static denoise::Profile profileFromString (const juce::String& s, int fftSize, double sr)
{
    denoise::Profile p; juce::MemoryBlock mb;
    if (! mb.fromBase64Encoding (s) || mb.getSize() < sizeof (float)) return p;
    const auto n = mb.getSize() / sizeof (float);
    if ((int) n != fftSize / 2 + 1) return p;
    p.fftSize = fftSize; p.sampleRate = sr; p.psd.resize (n);
    const float* f = static_cast<const float*> (mb.getData());
    for (size_t i = 0; i < n; ++i) p.psd[i] = juce::jmax (1.0e-20, (double) f[i]);
    return p;
}
var Project::roomToneToVar (const RoomTone& rt)
{
    var o = obj(); put (o, "source", rt.source);
    juce::Array<var> ts;
    for (auto& t : rt.tracks)
    {
        if (! t.mono.valid()) continue;
        var to = obj(); put (to, "track", t.trackId.toString()); put (to, "name", t.trackName); put (to, "fft", t.mono.fftSize); put (to, "rate", t.mono.sampleRate);
        put (to, "mono", profileToString (t.mono));
        juce::Array<var> ch; for (auto& c : t.perChannel) ch.add (profileToString (c)); put (to, "channels", ch);
        ts.add (to);
    }
    put (o, "tracks", ts);
    return o;
}
Project::RoomTone Project::roomToneFromVar (const var& v)
{
    RoomTone rt;
    if (! v.isObject()) return rt;
    rt.source = v["source"].toString();
    if (auto* a = v["tracks"].getArray())
        for (auto& to : *a)
        {
            RoomToneTrack t; t.trackId = juce::Uuid (to["track"].toString()); t.trackName = to["name"].toString();
            const int fft = (int) to["fft"]; const double sr = (double) to["rate"];
            if (fft < 64 || sr <= 0.0) continue;
            t.mono = profileFromString (to["mono"].toString(), fft, sr);
            if (auto* ch = to["channels"].getArray()) for (auto& c : *ch) { auto p = profileFromString (c.toString(), fft, sr); if (p.valid()) t.perChannel.push_back (p); }
            if (t.mono.valid() && ! t.perChannel.empty()) rt.tracks.push_back (std::move (t));
        }
    return rt;
}

void Project::addWindowsToVar (var& root) const
{
    juce::Array<var> tw;
    for (auto& w : takeWindows) tw.add (takeWindowToVar (*w));
    put (root, "takeWindows", tw);
    juce::Array<var> eds;
    for (auto& e : edits) eds.add (editToVar (*e));
    put (root, "edits", eds);
}

/** 3.42.0: the reader of one edit (an edit saved in the project file or in its own .fmedit file), on its own so that a frozen version's edit
    ("versions": the same shape, inside) is read by the same code. */
static std::unique_ptr<EditDef> editFromVarIn (const var& v, const juce::File& base)
{
    auto e = std::make_unique<EditDef>();
    e->id = juce::Uuid (v["id"].toString()); e->name = v["name"].toString(); e->windowId = juce::Uuid (v["window"].toString());
    e->sampleRate = rateFromVar (v["rate"]); e->insertIndex = (int) v["insertIndex"];
    e->insertSample = v.hasProperty ("insertSample") ? juce::jmax ((juce::int64) -1, samplesFromVar (v["insertSample"])) : -1;
    if (v.hasProperty ("fixIn")) { e->fixIn = (double) v["fixIn"]; e->fixOut = (double) v["fixOut"]; }
    if (auto* ft = v["fixTracks"].getArray()) for (auto& t : *ft) e->fixTracks.push_back (juce::Uuid (t.toString()));
    auto regionFromVar = [&base] (const var& rv)
    {
        EditRegion r;
        r.id = juce::Uuid (rv[key::k_id].toString()); r.windowId = juce::Uuid (rv[key::k_window].toString()); r.takeId = juce::Uuid (rv[key::k_take].toString());
        r.takeName = rv[key::k_takeName].toString(); r.srcIn = samplesFromVar (rv[key::k_in]); r.srcOut = samplesFromVar (rv[key::k_out]);
        r.startSample = samplesFromVar (rv[key::k_start]); r.sourceLength = samplesFromVar (rv[key::k_sourceLength]);
        r.barIn = juce::jlimit (0, kMaxBar, (int) rv[key::k_barIn]); r.barOut = juce::jlimit (0, kMaxBar, (int) rv[key::k_barOut]);
        r.sampleRate = rateFromVar (rv[key::k_rate]); r.curve = (FadeCurve) juce::jlimit (0, (int) FadeCurve::Count - 1, (int) rv[key::k_curve]);
        r.fixIn = (bool) rv[key::k_fixIn]; r.fixOut = (bool) rv[key::k_fixOut]; r.snipIn = (bool) rv[key::k_snipIn]; r.snipOut = (bool) rv[key::k_snipOut]; r.normaliseIn = (bool) rv[key::k_normaliseIn];
        if (rv.hasProperty (key::k_outCurve)) r.setOutCurve ((FadeCurve) juce::jlimit (0, (int) FadeCurve::Count - 1, (int) rv[key::k_outCurve]));
        r.inStart = secondsFromVar (rv[key::k_inStart]); r.inEnd = secondsFromVar (rv[key::k_inEnd]); r.outStart = secondsFromVar (rv[key::k_outStart]); r.outEnd = secondsFromVar (rv[key::k_outEnd]);
        if (auto* fs = rv[key::k_files].getArray())
            for (auto& fv : *fs)
            {
                RegionFile f; f.trackId = juce::Uuid (fv[key::k_track].toString()); f.trackName = fv[key::k_trackName].toString();
                f.file = getFilePath (fv, base); f.numChannels = (int) fv[key::k_channels];
                f.fileStart = samplesFromVar (fv[key::k_fileStart]);
                if (fv.hasProperty ("rxFrom")) f.rxFrom = getFilePath (fv["rxFrom"], base);
                if (auto* bs = fv["before"].getArray())
                    for (auto& bv : *bs) { if (f.before.size() >= 64) break; RegionFile::Before b; b.file = getFilePath (bv, base); b.fileStart = samplesFromVar (bv[key::k_fileStart]); b.name = bv["name"].toString(); if (b.file != juce::File()) f.before.push_back (b); }
                r.files.push_back (f);
            }
        if (rv.hasProperty (key::k_waiting)) r.waiting = waitingFromVar (rv[key::k_waiting], base);
        if (auto* gs = rv[key::k_gains].getArray())
            for (auto& gv : *gs)
            {
                GainChange g; g.at = samplesFromVar (gv[key::k_at]); g.ramp = secondsFromVar (gv[key::k_ramp]); g.autoNorm = (bool) gv[key::k_autoNorm]; g.group = gv[key::k_gainGroup].toString(); g.role = gv.hasProperty (key::k_gainRole) ? juce::jlimit (0, 3, (int) gv[key::k_gainRole]) : 0;
                if (auto* dbs = gv[key::k_db].getArray()) for (auto& d : *dbs) g.db.push_back (dbFromVar (d));
                g.db.resize (r.files.size(), 0.0f);
                r.gains.push_back (g);
            }
        return r;
    };
    if (auto* rs = v["regions"].getArray())  for (auto& rv : *rs) e->regions.push_back (regionFromVar (rv));
    if (auto* os = v["overdubs"].getArray()) for (auto& rv : *os) e->overdubs.push_back (regionFromVar (rv));
    if (auto* ta = v["trackIds"].getArray()) for (auto& tv : *ta) { juce::Uuid u (tv.toString()); if (! u.isNull()) e->trackIds.push_back (u); }
    if (v.hasProperty ("playhead")) e->playheadSeconds = juce::jmax (0.0, (double) v["playhead"]);
    e->automationOn = (bool) v["automationOn"]; e->showLtc = v.hasProperty ("showLtc") && (bool) v["showLtc"]; markersFromVar (v["markers"], e->markers); barMarksFromVar (v["barMarks"], e->barMarks); feedbackFromVar (v["feedback"], e->feedback); e->showFeedback = v["showFeedback"].isVoid() ? true : (bool) v["showFeedback"]; e->showMarkers = v["showMarkers"].isVoid() ? true : (bool) v["showMarkers"]; e->showFxJoins = v["showFxJoins"].isVoid() ? true : (bool) v["showFxJoins"];
    if (auto* sgs = v["specGains"].getArray())                                 // 3.76.0
        for (auto& gv : *sgs)
        {
            if (e->specGains.size() >= 4096) break;
            EditDef::SpecGain g; g.id = juce::Uuid (gv[key::k_id].toString()); if (g.id.isNull()) g.id = juce::Uuid();
            g.when = (juce::int64) gv["when"]; g.gainDb = (double) dbFromVar (gv["gainDb"]); g.at = samplesFromVar (gv["at"]); g.shaped = (bool) gv["shaped"];
            if (auto* bs = gv["boxes"].getArray())
                for (auto& bv : *bs)
                {
                    if (g.boxes.size() >= 256) break;
                    auto num = [&bv] (const char* k) { const double d = (double) bv[k]; return std::isfinite (d) ? juce::jlimit (0.0, 1.0e7, d) : 0.0; };
                    g.boxes.push_back ({ num ("t0"), num ("t1"), num ("f0"), num ("f1") });
                }
            if (auto* ts = gv["tracks"].getArray()) for (auto& tv : *ts) { juce::Uuid u (tv.toString()); if (! u.isNull()) g.tracks.push_back (u); }
            if (auto* fs = gv["files"].getArray()) for (auto& fv : *fs) { const auto f = getFilePath (fv, base); if (f != juce::File()) g.files.push_back (f); }
            e->specGains.push_back (std::move (g));
        }
    if (const var gv = v["guide"]; gv.isObject())                              // the visual guide (2.102)
    {
        auto& gd = e->guide;
        gd.windowId = juce::Uuid (gv["window"].toString()); gd.takeId = juce::Uuid (gv["take"].toString()); gd.trackId = juce::Uuid (gv["track"].toString());
        gd.takeName = gv["takeName"].toString(); gd.trackName = gv["trackName"].toString();
        gd.file = getFilePath (gv, base); gd.numChannels = juce::jmax (1, (int) gv[key::k_channels]);
        gd.sampleRate = rateFromVar (gv["rate"]); gd.srcIn = samplesFromVar (gv["in"]); gd.srcOut = samplesFromVar (gv["out"]); gd.start = samplesFromVar (gv["start"]);
        if (! gd.active()) gd = EditGuide();
    }
    e->showGuide = v["showGuide"].isVoid() ? true : (bool) v["showGuide"];
    if (auto* vs = v["video"].getArray())                                              // 3.68.0: the video lane's clips
        for (auto& vv : *vs)
        {
            if (! vv.isObject()) continue;
            EditVideo c;
            const juce::Uuid id (vv["id"].toString()); if (! id.isNull()) c.id = id;
            c.file = getFilePath (vv, base);
            const double st = (double) vv["start"], len = (double) vv["length"], fps = (double) vv["fps"];
            c.start = std::isfinite (st) ? juce::jlimit (-86400.0, 86400.0 * 7.0, st) : 0.0;
            c.length = std::isfinite (len) ? juce::jlimit (0.0, 86400.0, len) : 0.0;
            c.fps = std::isfinite (fps) ? juce::jlimit (0.0, 1000.0, fps) : 0.0;
            c.width = juce::jlimit (0, 100000, (int) vv["width"]); c.height = juce::jlimit (0, 100000, (int) vv["height"]);
            c.locked = vv["locked"].isVoid() ? true : (bool) vv["locked"];
            c.synced = juce::jlimit (0, 5, (int) vv["synced"]);
            if (const var so = vv["sound"]; so.isObject())
            {
                c.sound = getFilePath (so, base); c.soundChannels = juce::jlimit (0, 64, (int) so[key::k_channels]); c.soundRate = rateFromVar (so["rate"]);
                c.soundLtc = so["ltc"].isVoid() ? -1 : juce::jlimit (-1, 63, (int) so["ltc"]);
                if (! c.hasSound()) { c.sound = juce::File(); c.soundChannels = 0; c.soundRate = 0.0; c.soundLtc = -1; }
            }
            if (c.active() && e->findVideo (c.id) == nullptr) e->videos.push_back (c);
        }
    if (auto* ls = v["videoSound"].getArray())
        for (auto& lv : *ls)
            if (auto* c = e->findVideo (juce::Uuid (lv["id"].toString())))
            {
                c->soundOn = (bool) lv["on"];
                const double db = (double) lv["db"]; c->soundDb = std::isfinite (db) ? (float) juce::jlimit (-60.0, 12.0, db) : 0.0f;
            }
    e->showVideo = v["showVideo"].isVoid() ? true : (bool) v["showVideo"];
    e->leadIn = (bool) v["leadIn"]; e->leadInSeconds = juce::jlimit (0.0, 3600.0, (double) v["leadInSeconds"]);
    e->score = juce::File::createLegalFileName (v["score"].toString());               // (a name only: never a path out of the PDFs folder)
    e->scoreTop = juce::jlimit (0.0, 100000.0, (double) v["scoreTop"]); e->scoreZoom = juce::jlimit (0.0, 40.0, (double) v["scoreZoom"]);
    e->scoreFirstPage = juce::jlimit (0, 100000, (int) v["scoreFirstPage"]); e->scoreLastPage = juce::jlimit (0, 100000, (int) v["scoreLastPage"]);     // (3.66.0)
    if (e->scoreFirstPage > 0 && e->scoreLastPage > 0 && e->scoreLastPage < e->scoreFirstPage) std::swap (e->scoreFirstPage, e->scoreLastPage);
    // 4.3.0: read as the stereo mix's set loaded and the immersive mix's resting; Project::matchLanesToMixes swaps them once the mixers are
    // there, when the edit's mixer holds its immersive mix
    for (int set = 0; set < 2; ++set)
    if (auto* ls = v[set == 0 ? "autoLanes" : "immersiveLanes"].getArray())
        for (auto& lv : *ls)
        {
            AutoLane l; l.id = juce::Uuid (lv["id"].toString()); l.trackId = juce::Uuid (lv["track"].toString());
            l.param = lv["param"].toString(); l.mixerId = juce::Uuid (lv["mixer"].toString()); l.locked = (bool) lv["locked"];
            l.snap = lv["snap"].isVoid() || (bool) lv["snap"];                       // 3.60.0: on unless saved off
            if (auto* ps = lv["points"].getArray())
                for (auto& pv : *ps)
                {
                    AutoPoint p; p.id = juce::Uuid (pv["id"].toString()); p.region = juce::Uuid (pv["region"].toString()); p.take = juce::Uuid (pv["take"].toString());
                    p.srcPos = samplesFromVar (pv["src"]); p.time = samplesFromVar (pv["time"]); p.value = finiteFloat (pv["value"], -1.0e6f, 1.0e6f);
                    p.floating = (bool) pv["floating"];
                    l.pts.push_back (p);
                }
            l.sortPoints();
            (set == 0 ? e->lanes : e->restingLanes).push_back (std::move (l));
        }
    if (auto* lr = v["laneRows"].getArray())
        for (auto& lv : *lr)
        {
            const auto node = lv["node"].toString();
            auto* rows = lv["rows"].getArray();
            if (node.isEmpty() || rows == nullptr || rows->isEmpty()) continue;
            auto& dst = e->laneRows[node];
            for (auto& rv : *rows)
            {
                EditDef::LaneShown sh; sh.param = rv["param"].toString(); sh.mixer = juce::Uuid (rv["mixer"].toString());
                if (sh.param.isEmpty()) sh.param = autoparam::fader;
                if ((int) dst.size() < EditDef::kMaxLaneRows) dst.push_back (sh);
            }
        }
    for (int set = 0; set < 2; ++set)
    if (auto* ab = v[set == 0 ? "autoBefore" : "immersiveAutoBefore"].getArray())
        for (auto& av : *ab)
            if (const auto key = av["lane"].toString(); key.isNotEmpty() && ! av["value"].isVoid()) (set == 0 ? e->autoBefore : e->restingAutoBefore)[key] = finiteFloat (av["value"], -1.0e6f, 1.0e6f);
    if (auto* as = v["volumeAreas"].getArray())                                 // 3.50.0: the volume areas (a project from before has none)
        for (auto& av : *as)
        {
            VolumeArea a;
            a.id = juce::Uuid (av["id"].toString()); if (a.id.isNull()) a.id = juce::Uuid();
            a.from = juce::jmax ((juce::int64) 0, samplesFromVar (av["from"])); a.to = juce::jmax ((juce::int64) 0, samplesFromVar (av["to"]));
            a.fadeIn = juce::jmax (0.0, secondsFromVar (av["fadeIn"])); a.fadeOut = juce::jmax (0.0, secondsFromVar (av["fadeOut"]));
            if (auto* ts = av["tracks"].getArray())
                for (auto& tv : *ts) if (const juce::Uuid t (tv["track"].toString()); ! t.isNull()) a.setDb (t, dbFromVar (tv["db"]));
            if (const int f = (int) av["fade"]; f == VolumeArea::kFadeOut || f == VolumeArea::kFadeIn) { a.fade = f; a.db.clear(); a.fadeIn = a.fadeOut = 0.0; }      // (4.2.17)
            if (auto* ss = av["shapes"].getArray(); ss != nullptr && a.fade == 0)       // 4.2.25: drawn by hand (a project from before has none: the plain shape)
            {
                for (auto& sv : *ss)
                {
                    const juce::Uuid t (sv["track"].toString());
                    auto* ps = sv["points"].getArray();
                    if (t.isNull() || ps == nullptr || a.shapeOf (t) != nullptr) continue;
                    std::vector<VolumeArea::Point> pts;
                    for (auto& pv : *ps) pts.push_back ({ juce::jmax ((juce::int64) 0, samplesFromVar (pv["at"])), dbFromVar (pv["db"]), juce::jlimit (0, 1 << 24, (int) pv["key"]) });
                    std::stable_sort (pts.begin(), pts.end(), [] (const VolumeArea::Point& x, const VolumeArea::Point& y) { return x.at < y.at; });
                    if (pts.size() >= 3) a.shapes.push_back ({ t, std::move (pts) });
                }
                a.tidy();                                                               // (its ends at 0 dB, its span, each track's level; a track with nothing in it dropped)
            }
            if (! a.isEmpty()) e->areas.push_back (a);
        }
    e->hardenEnds();                                    // older projects: the ends of the edit get their short fades too
    e->clampAll();
    e->commitAllJoins();                                // older projects: the edit points that were moved in the trim window get their pieces' edges moved with them (the sound does not change)
    e->subheading = v["subheading"].toString();         // 3.42.0: the versions (a project from before has none: this edit is Edit 1)
    e->compareWith = juce::jmax (0, (int) v["compareWith"]);
    if (auto* vs = v["versions"].getArray())
        for (auto& vv : *vs)
        {
            if (! vv["edit"].isObject()) continue;
            EditVersion ver;
            ver.number = juce::jmax (1, (int) vv["number"]); ver.subheading = vv["subheading"].toString();
            ver.frozenAt = juce::Time ((juce::int64) vv["frozenAt"]); ver.laneShown = vv["laneShown"].isVoid() || (bool) vv["laneShown"];
            ver.edit = editFromVarIn (vv["edit"], base);
            ver.edit->versions.clear(); ver.edit->subheading = ver.subheading;
            ver.mixer = vv["mixer"];
            e->versions.push_back (std::move (ver));
        }
    std::sort (e->versions.begin(), e->versions.end(), [] (const EditVersion& a, const EditVersion& b) { return a.number < b.number; });
    for (size_t i = 0; i < e->versions.size(); ++i) e->versions[i].number = (int) i + 1;      // (always Edit 1, 2, 3 ... with no gaps)
    if (e->compareWith > (int) e->versions.size()) e->compareWith = 0;
    return e;
}

bool Project::fromVar (const var& root)
{
    if (! root.isObject() || ! isProjectFormat (root.getProperty ("format", {}).toString()))
        return false;

    inputs.clear(); tracks.clear(); buses.clear(); vcas.clear(); outputs.clear(); crMicInputs.clear(); tbOutputs.clear(); stageGainDb.clear(); stagePan.clear(); stagePlaybackDb = 0.0f; stageOutputDb = 0.0f; stageClickDb = 0.0f; stagePipeDb = 0.0f; altMixer = juce::Uuid::null(); ltcInput = -1; ltcOutput = -1; ltcOutOn = false; ltcInPort = {}; ltcOutPort = {}; lastImportWindow = juce::Uuid::null(); retireAllMixers(); takeWindows.clear(); edits.clear(); mastering = MasteringDef(); roomTone = RoomTone(); rxSeen.clear(); consonants.clear();
    sampleRate = juce::jmax (0.0, (double) root.getProperty ("sampleRate", 0.0));
    postFaderSlots = (bool) root.getProperty ("postFaderSlots", false);
    ignoredMissing.clear();
    if (auto* ig = root["ignoredMissingAudio"].getArray()) for (auto& x : *ig) if (x.toString().isNotEmpty()) ignoredMissing.insert (x.toString());
    filesMoved = false;
    name = root.getProperty ("name", "Untitled").toString();
    windowBounds.clear();
    if (auto* wb = root["windowBounds"].getDynamicObject())
        for (auto& pr : wb->getProperties()) windowBounds[pr.name.toString()] = pr.value.toString();
    layouts.clear();
    if (auto* la = root["layouts"].getArray()) for (auto& v : *la) { auto l = LayoutDef::fromVar (v); if (l.name.isNotEmpty()) layouts.push_back (l); }

    preampDevices.clear();
    if (auto* a = root["preampDevices"].getArray())
        for (auto& v : *a) preampDevices.push_back (PreampDeviceCfg::fromVar (v));
    if (auto* a = root["inputs"].getArray())
        for (auto& v : *a)
        {
            InputChannel i; i.name = v["name"].toString(); i.driverName = v["driverName"].toString();
            i.preamp.gainDb = dbFromVar (v["gainDb"]); i.preamp.phantom = (bool) v["phantom"];
            i.preamp.line = (bool) v["line"]; i.preamp.lowCut = (bool) v["lowCut"]; i.preamp.polarity = (bool) v["polarity"]; i.preamp.boost = (bool) v["boost"]; i.preamp.pad = (bool) v["pad"]; i.preamp.zHigh = (bool) v["zHigh"];
            i.preamp.lowCutHz = v.hasProperty ("lowCutHz") ? (int) v["lowCutHz"] : 80;
            if (i.name == i.driverName) i.name.clear();          // older projects stored the driver name as 'your name'
            inputs.push_back (i);
        }
    if (auto* a = root["tracks"].getArray())
        for (auto& v : *a)
        {
            TrackDef t; t.id = juce::Uuid (v["id"].toString()); t.name = v["name"].toString();
            t.format = (TrackFormat) (int) v["format"]; t.surroundChannels = (int) v["surround"]; t.colour = (juce::uint32) (juce::int64) v["colour"]; t.isLtc = v.hasProperty ("ltc") && (bool) v["ltc"];
            t.setArmed ((bool) v["armed"]); t.setMonitor ((Monitor) juce::jlimit (0, 3, (int) v["monitor"]));
            t.alignRole = juce::jlimit (0, 3, (int) v.getProperty ("alignRole", 0));
            auto micList = [&v] (const char* k) { juce::StringArray a; a.addTokens (v.getProperty (k, juce::String()).toString(), "|", ""); a.removeEmptyStrings(); return a; };
            t.mics = micList ("mics"); t.micsLeft = micList ("micsL"); t.micsRight = micList ("micsR");
            if (auto* ins = v["inputs"].getArray())
                for (int c = 0; c < kMaxTrackChannels && c < ins->size(); ++c) t.inputs[(size_t) c] = (int) (*ins)[c];
            else for (int c = 0; c < t.channelCount(); ++c) t.inputs[(size_t) c] = (int) v["firstInput"] + c;   // older project files
            tracks.push_back (t);
        }
    std::vector<juce::Uuid> legacyFx;                      // projects from before Int / Ext buses stored 'effects channels'
    if (auto* a = root["buses"].getArray())
        for (auto& v : *a) buses.push_back (busDefFromVar (v));
    else if (auto* a = root["fx"].getArray())
        for (auto& v : *a) { BusDef f; f.id = juce::Uuid (v["id"].toString()); f.name = v["name"].toString(); buses.push_back (f); legacyFx.push_back (f.id); }
    if (auto* a = root["vcas"].getArray())
        for (auto& v : *a)
        {
            VcaDef d; d.id = juce::Uuid (v["id"].toString()); d.number = (int) v["number"]; d.name = v["name"].toString(); d.colour = (juce::uint32) (juce::int64) v["colour"];
            if (d.number >= 1 && d.number <= kMaxVcas) vcas.push_back (d);
        }
    std::sort (vcas.begin(), vcas.end(), [] (const VcaDef& x, const VcaDef& y) { return x.number < y.number; });
    if (auto* a = root["outputs"].getArray())
        for (auto& v : *a)
        {
            OutputDef o;
            if (v.isObject()) { o.name = v["name"].toString(); o.driverName = v["driverName"].toString(); if (o.name == o.driverName) o.name.clear(); } else o.name = v.toString();   // older files stored just the name
            outputs.push_back (o);
        }
    crMicInputs.clear();
    if (auto* ca = root["crMicInputs"].getArray()) { for (auto& v : *ca) if ((int) v >= 0 && (int) v < (int) inputs.size() && ! isCrMic ((int) v)) crMicInputs.push_back ((int) v); }
    else if (! root["crMicInput"].isVoid() && (int) root["crMicInput"] >= 0) crMicInputs.push_back ((int) root["crMicInput"]);      // older projects: one CR input
    if (auto* ta = root["tbOutputs"].getArray()) { for (auto& v : *ta) tbOutputs.push_back ((int) v); }
    else if (! root["tbOutput"].isVoid() && (int) root["tbOutput"] >= 0) tbOutputs.push_back ((int) root["tbOutput"]);          // older projects: one pair
    stageGainDb.clear(); stagePan.clear();
    if (auto* sg = root["stageGainDb"].getArray()) for (auto& v : *sg) stageGainDb.push_back (dbFromVar (v));
    if (auto* sp = root["stagePan"].getArray())    for (auto& v : *sp) stagePan.push_back (panFromVar (v));
    stagePlaybackDb = dbFromVar (root.getProperty ("stagePlaybackDb", 0.0)); stageOutputDb = dbFromVar (root.getProperty ("stageOutputDb", 0.0));
    {   // the Click and Pitch pipe boxes (3.1.1); a project saved by 3.1.0 had one box for both ("stageAuxDb"): it sets both
        const double both = (double) root.getProperty ("stageAuxDb", 0.0);
        stageClickDb = (float) juce::jlimit (-60.0, 10.0, (double) root.getProperty ("stageClickDb", both));
        stagePipeDb  = (float) juce::jlimit (-60.0, 10.0, (double) root.getProperty ("stagePipeDb", both));
    }
    crMicInputs.erase (std::remove_if (crMicInputs.begin(), crMicInputs.end(), [this] (int i) { return i < 0 || i >= (int) inputs.size(); }), crMicInputs.end());
    preampLinks.clear();                                  // 3.60.0: stereo-linked preamps - two different inputs, each in one pair at most
    if (auto* pl = root["preampLinks"].getArray())
        for (auto& v : *pl)
        {
            const int l = (int) v.getProperty ("left", -1), r = (int) v.getProperty ("right", -1);
            if (l < 0 || r < 0 || l == r || l >= (int) inputs.size() || r >= (int) inputs.size()) continue;
            bool clash = false;
            for (auto& lr : preampLinks) clash = clash || lr.first == l || lr.second == l || lr.first == r || lr.second == r;
            if (! clash) preampLinks.push_back ({ l, r });
        }
    tbOutputs.erase (std::remove_if (tbOutputs.begin(), tbOutputs.end(), [this] (int o) { return o < 0 || o >= (int) outputs.size(); }), tbOutputs.end());
    std::sort (tbOutputs.begin(), tbOutputs.end()); tbOutputs.erase (std::unique (tbOutputs.begin(), tbOutputs.end()), tbOutputs.end());
    ltcInput = (int) root.getProperty ("ltcInput", -1); ltcOutput = (int) root.getProperty ("ltcOutput", -1); ltcOutOn = (bool) root.getProperty ("ltcOutOn", false);
    ltcOutFormat = (int) root.getProperty ("ltcOutFormat", 1); ltcOutStartMode = (int) root.getProperty ("ltcOutStartMode", 0); ltcOutStartSeconds = (double) root.getProperty ("ltcOutStartSeconds", 0.0);
    ltcInPort = root.getProperty ("ltcInPort", juce::String()).toString(); ltcOutPort = root.getProperty ("ltcOutPort", juce::String()).toString();
    lastImportWindow = root.hasProperty ("lastImportWindow") ? juce::Uuid (root["lastImportWindow"].toString()) : juce::Uuid::null();
    {
        auto outs = [this] (const var& v) { std::vector<int> r; if (auto* a = v.getArray()) for (auto& x : *a) { const int o = (int) x; if (o >= 0 && o < (int) outputs.size() && std::find (r.begin(), r.end(), o) == r.end()) r.push_back (o); } return r; };
        pitchPipe = PitchPipeDef();
        if (auto pp = root["pitchPipe"]; pp.isObject())
        {
            pitchPipe.refA = juce::jlimit (380.0, 500.0, (double) pp.getProperty ("refA", 440.0));
            pitchPipe.temperament = juce::jlimit (0, 6, (int) pp.getProperty ("temperament", 0)); pitchPipe.key = juce::jlimit (0, 11, (int) pp.getProperty ("key", 0));
            pitchPipe.chordMode = (bool) pp.getProperty ("chordMode", false); pitchPipe.chordTuning = juce::jlimit (0, 2, (int) pp.getProperty ("chordTuning", 0));
            pitchPipe.levelDb = (float) juce::jlimit (-60.0, 0.0, (double) pp.getProperty ("levelDb", -14.0)); pitchPipe.outputs = outs (pp["outputs"]);
            pitchPipe.lowestC = juce::jlimit (24, 84, (int) pp.getProperty ("lowestC", 48));
            pitchPipe.tone = (float) juce::jlimit (0.0, 1.0, (double) pp.getProperty ("tone", 0.35));
            pitchPipe.keyboard = (bool) pp.getProperty ("keyboard", false);
            pitchPipe.toTalkback = (bool) pp.getProperty ("toTalkback", false);
        }
        alignEnabled = (bool) root.getProperty ("alignEnabled", true);
        alignActive = root.getProperty ("alignActive", "").toString();
        alignSets.clear();
        if (auto* so = root["alignSets"].getDynamicObject())
            for (auto& sp : so->getProperties())
            {
                AlignSet set; set.measuredOn = sp.value.getProperty ("measuredOn", "").toString();
                if (auto* to = sp.value["tracks"].getDynamicObject())
                    for (auto& tp : to->getProperties())
                    {
                        const auto& al = tp.value;
                        AlignTrack at;
                        at.ms = juce::jlimit (0.0, 200.0, (double) al.getProperty ("ms", 0.0)); at.on = (bool) al.getProperty ("on", false);
                        auto& ar = at.result;
                        ar.measured = (bool) al.getProperty ("measured", false);
                        ar.hasLeft = al.hasProperty ("left"); ar.leftMs = (double) al.getProperty ("left", 0.0);
                        ar.hasRight = al.hasProperty ("right"); ar.rightMs = (double) al.getProperty ("right", 0.0);
                        ar.arrivalMs = (double) al.getProperty ("arrival", 0.0); ar.spreadMs = (double) al.getProperty ("spread", 0.0);
                        ar.clarity = (float) (double) al.getProperty ("clarity", 0.0); ar.suggestedPan = (float) (double) al.getProperty ("pan", 0.0);
                        ar.suggestedStereo = al.hasProperty ("panR"); ar.suggestedPanR = (float) (double) al.getProperty ("panR", 0.0);
                        ar.inverted = (bool) al.getProperty ("inverted", false); ar.severity = (int) al.getProperty ("severity", 0);
                        ar.message = al.getProperty ("message", "").toString();
                        set.tracks[tp.name.toString()] = at;
                    }
                alignSets[sp.name.toString()] = set;
            }
        click = ClickDef();
        if (auto ck = root["click"]; ck.isObject())
        {
            click.bpm = juce::jlimit (20.0, 400.0, (double) ck.getProperty ("bpm", 100.0));
            click.beatsPerBar = juce::jlimit (1, 32, (int) ck.getProperty ("beatsPerBar", 4)); click.beatUnit = juce::jlimit (1, 32, (int) ck.getProperty ("beatUnit", 4));
            click.accent = (bool) ck.getProperty ("accent", true); click.sound = juce::jlimit (0, 4, (int) ck.getProperty ("sound", 2));       // (0 .. 4: Click, Woodblock, Soft, Low pulse, Drum kit)
            click.levelDb = (float) juce::jlimit (-60.0, 0.0, (double) ck.getProperty ("levelDb", -14.0)); click.outputs = outs (ck["outputs"]);
            click.quaverTicks = (bool) ck.getProperty ("quaverTicks", false); click.tickDb = (float) juce::jlimit (-60.0, 20.0, (double) ck.getProperty ("tickDb", -20.0));      // (4.2.13: up to +20)
            click.toTalkback = (bool) ck.getProperty ("toTalkback", false);
        }
    }
    altMixer = root["altMixer"].toString().isEmpty() ? juce::Uuid::null() : juce::Uuid (root["altMixer"].toString());

    if (auto* a = root["mixers"].getArray())
        for (auto& v : *a)
        {
            auto m = std::make_unique<MixerState>();
            m->id = juce::Uuid (v["id"].toString()); m->name = v["name"].toString();
            m->mainBus = juce::Uuid (v["mainBus"].toString());
            if (v["editId"].toString().isNotEmpty()) m->editId = juce::Uuid (v["editId"].toString());
            if (v.hasProperty ("ditherBits")) { const int db = (int) v["ditherBits"]; m->ditherBits.store (db == 16 || db == 0 ? db : 24); }
            // 3.45.1: a render copy starts the plug-ins of the mixers it renders through only (see cloneForRender); the others keep theirs as saved
            const bool startPlugins = g_renderOnlyMixers == nullptr || g_renderOnlyMixers->empty()
                                      || std::find (g_renderOnlyMixers->begin(), g_renderOnlyMixers->end(), m->id) != g_renderOnlyMixers->end();
            // 4.2.26: an Edit's mixer is read ASLEEP when the program asks for that (lazyEditMixers; never a render copy, which starts what it
            // renders through): its plug-ins stay in their slots as saved, and start the first time the mixer is called on (wakeMixer)
            const bool sleeps = lazyEditMixers && g_renderOnlyMixers == nullptr && ! m->editId.isNull() && insertFactory != nullptr;
            const InsertFactory noPlugins;
            const InsertFactory& factory = (startPlugins && ! sleeps) ? insertFactory : noPlugins;
            // 4.3.0 (docs/IMMERSIVE.md): an Edit's mixer may have two mixes - the stereo one where a mix always was, the immersive one in
            // "immersiveMix". The one that was loaded when it was saved is loaded again ("immersiveOn"), unless a render copy asks for one of
            // the two (cloneForRender: MixChoice); the other rests as data. Only the mix that is loaded has its plug-ins started.
            const var immersiveMix = m->editId.isNull() ? var() : v["immersiveMix"];
            const bool loadImmersive = immersiveMix.isObject()
                                       && (g_mixChoice == MixChoice::Immersive || (g_mixChoice == MixChoice::AsLoaded && (bool) v.getProperty ("immersiveOn", false)));
            m->immersive = loadImmersive;
            if (immersiveMix.isObject()) m->restingMix = loadImmersive ? mixPartsOf (v) : immersiveMix;
            m->dolby = immersiveMix.isObject() ? dolbyFromVar (v["dolby"]) : immersive::DolbySettings();          // 4.4.0
            const var& mixVar = loadImmersive ? immersiveMix : v;
            if (auto* ss = mixVar["strips"].getArray())
                for (auto& sv : *ss)
                    stripFromVar (*m->stripFor (juce::Uuid (sv["track"].toString())), sv, factory, restoreSampleRate, restoreBlock, true, legacyFx);
            for (const char* key : { "busStates", "fxReturns" })
                if (auto* fs = mixVar[key].getArray())
                    for (auto& fv : *fs)
                        busFromVar (*m->busFor (juce::Uuid (fv.hasProperty ("bus") ? fv["bus"].toString() : fv["fx"].toString())), fv, factory, restoreSampleRate, restoreBlock, true, true);
            vcaStatesFromVar (*m, mixVar["vcaStates"]);
            if (! v.hasProperty ("mainFlags"))                // a project from before 2.65: its one main bus (or the first Ext Bus) becomes the ticked one
            {
                auto mainId = juce::Uuid::null();               // (a default juce::Uuid is a NEW random id, not "none")
                for (auto& b : buses) if (b.external && b.id == m->mainBus) mainId = b.id;
                if (mainId.isNull()) for (auto& b : buses) if (b.external) { mainId = b.id; break; }
                if (! mainId.isNull()) m->busFor (mainId)->isMain.set (true);
            }
            m->followProcessing.set ((bool) v.getProperty ("followProcessing", false) && m->editId.isNull());
            if (auto* hs = v["hiddenStrips"].getArray())
                for (auto& h : *hs) if (h.toString().isNotEmpty()) m->hiddenStrips.push_back (juce::Uuid (h.toString()));
            if (auto* ps = v["stripPlaces"].getArray())     // 3.58.0
                for (auto& pv : *ps)
                    if (pv["strip"].toString().isNotEmpty())
                        m->stripPlaces.push_back ({ juce::Uuid (pv["strip"].toString()),
                                                    pv["after"].toString().isNotEmpty() ? juce::Uuid (pv["after"].toString()) : juce::Uuid::null() });
            for (int side = 1; side <= 2; ++side)           // 4.2.14: the pinned strips
                if (auto* ps = v[side == 1 ? "pinnedLeft" : "pinnedRight"].getArray())
                    for (auto& pv : *ps) if (pv.toString().isNotEmpty()) m->setPin (juce::Uuid (pv.toString()), side);
            if (! m->pinnedLeft.empty())  m->pinLeftWidth  = juce::jlimit (0, 20000, (int) v.getProperty ("pinLeftWidth", 0));
            if (! m->pinnedRight.empty()) m->pinRightWidth = juce::jlimit (0, 20000, (int) v.getProperty ("pinRightWidth", 0));
            m->asleep = sleeps && waitingPlugins (*m) > 0;      // (4.2.26: one with no plug-in at all has nothing to wait for)
            mixers.push_back (std::move (m));
        }

    // The take windows and the edits are built from their vars one by one (makeTakeWindow / makeEdit read only 'base', nothing of the project).
    const auto base = loadBase();
    auto makeTakeWindow = [&base] (const var& v, bool& moved)
    {
            auto w = std::make_unique<TakeWindowDef>();
            w->id = juce::Uuid (v["id"].toString()); w->name = v["name"].toString();
            w->defaultLabel = v["defaultLabel"].toString(); w->nextNumber = (int) v["nextNumber"];
            if (v.hasProperty ("targetEdit")) w->targetEdit = juce::Uuid (v["targetEdit"].toString());
            if (v.hasProperty ("cursorTake")) { w->cursorTake = juce::Uuid (v["cursorTake"].toString()); w->cursorSeconds = (double) v["cursorSeconds"]; }      // (older projects also had separate Bounce I / O flags here: gone, the 1 / 2 flags do that job)
            if (v.hasProperty ("editTake")) { w->editTake = juce::Uuid (v["editTake"].toString()); w->editIn = (double) v["editIn"]; w->editOut = (double) v["editOut"]; }
            if (auto* et = v["editTracks"].getArray()) for (auto& t : *et) w->editTracks.push_back (juce::Uuid (t.toString()));
            w->overdub = (bool) v["overdub"];
            if (v.hasProperty ("playhead")) w->playheadSeconds = juce::jmax (0.0, (double) v["playhead"]);
            w->showLtc = v.hasProperty ("showLtc") && (bool) v["showLtc"];
            markersFromVar (v["markers"], w->markers); w->showMarkers = v["showMarkers"].isVoid() ? true : (bool) v["showMarkers"];
            w->pieceBars = juce::jlimit (0, kMaxBar, (int) v["pieceBars"]);
            w->takeMatching = v.hasProperty ("takeMatching") && (bool) v["takeMatching"];
            w->findMusic = v.hasProperty ("findMusic") && (bool) v["findMusic"];
            w->tempoClick = TempoClickDef::fromVar (v["tempoClick"]);
            if (auto* fv = v["fixVersions"].getArray()) for (auto& f : *fv) w->fixVersions.push_back (fixVersionFromVar (f, base, &moved));     // (fermata:Live's fixes, contract 3)
            if (auto* hid = v["hiddenTracks"].getArray()) for (auto& h : *hid) w->hiddenTracks.push_back (juce::Uuid (h.toString()));
            if (auto* gs = v["groups"].getArray())
                for (auto& gv : *gs)
                {
                    TakeGroup g;
                    g.id = juce::Uuid (gv[key::k_id].toString()); g.number = (int) gv[key::k_number]; g.label = gv[key::k_label].toString();
                    g.startSeconds = (double) gv[key::k_start]; g.lengthSamples = juce::jmax<juce::int64> (0, samplesFromVar (gv[key::k_length]));
                    g.sampleRate = rateFromVar (gv[key::k_rate]); g.recordedAt = juce::Time ((juce::int64) gv[key::k_time]);
                    if (gv.hasProperty (key::k_fadeIn))  g.fadeInSeconds  = juce::jmax (0.0, (double) gv[key::k_fadeIn]);
                    if (g.fadeInSeconds <= 0.0011 && g.fadeInSeconds > 0.0) g.fadeInSeconds = kDefaultEdgeFade;       // the old 1 ms default becomes the new one
                    if (gv.hasProperty (key::k_fadeOut)) g.fadeOutSeconds = juce::jmax (0.0, (double) gv[key::k_fadeOut]);
                    if (g.fadeOutSeconds <= 0.0011 && g.fadeOutSeconds > 0.0) g.fadeOutSeconds = kDefaultEdgeFade;
                    g.dud = (bool) gv[key::k_dud]; g.verified = (bool) gv[key::k_verified]; g.barIn = juce::jlimit (0, kMaxBar, (int) gv[key::k_barIn]); g.barOut = juce::jlimit (0, kMaxBar, (int) gv[key::k_barOut]);
                    g.notes = gv[key::k_takeNotes].toString();
                    g.roomTone = (bool) gv[key::k_roomTone]; g.roomToneIn = gv.hasProperty (key::k_roomToneIn) ? (double) gv[key::k_roomToneIn] : -1.0; g.roomToneOut = gv.hasProperty (key::k_roomToneOut) ? (double) gv[key::k_roomToneOut] : -1.0;
                    g.overruns = juce::jmax (0, (int) gv[key::k_overruns]); g.lostSamples = juce::jmax<juce::int64> (0, samplesFromVar (gv[key::k_lost])); g.writeFailed = (bool) gv[key::k_writeFailed];
                    if (auto* fs = gv[key::k_files].getArray())
                        for (auto& fv : *fs)
                        {
                            TakeFile f; f.trackId = juce::Uuid (fv[key::k_track].toString()); f.trackName = fv[key::k_trackName].toString();
                            f.file = getFilePath (fv, base, &moved); f.numChannels = (int) fv[key::k_channels]; f.sourceName = fv[key::k_orig].toString(); f.sourceName2 = fv[key::k_orig2].toString();
                            g.files.push_back (f);
                        }
                    if (auto* ws = gv[key::k_waiting].getArray()) for (auto& wv : *ws) g.waiting.push_back (waitingFromVar (wv, base));
                    barMarksFromVar (gv["barMarks"], g.barMarks);                    // (4.2.11)
                    if (const auto mo = gv["music"]; mo.isObject())                 // 4.2.0: where the music is (kept inside the take, whatever the file says)
                    {
                        g.musicState = juce::jlimit (0, 2, (int) mo["state"]);
                        g.musicIn = juce::jlimit ((juce::int64) 0, juce::jmax ((juce::int64) 0, g.lengthSamples), samplesFromVar (mo["in"]));
                        g.musicOut = juce::jlimit (g.musicIn, juce::jmax (g.musicIn, g.lengthSamples), samplesFromVar (mo["out"]));
                        g.musicByHand = (bool) mo["hand"];
                        if (g.musicState == 1 && g.musicOut <= g.musicIn) g.musicState = 0;      // (nothing left of it: looked at again)
                    }
                    w->groups.push_back (std::move (g));
                }
            return w;
    };
    if (auto* a = root["takeWindows"].getArray())
    {
        std::vector<std::unique_ptr<TakeWindowDef>> made ((size_t) a->size()); std::vector<char> moved ((size_t) a->size(), 0);
        parallelFor (a->size(), [&] (int i) { bool m = false; made[(size_t) i] = makeTakeWindow (a->getReference (i), m); moved[(size_t) i] = m ? 1 : 0; });
        for (size_t i = 0; i < made.size(); ++i) { takeWindows.push_back (std::move (made[i])); if (moved[i]) filesMoved = true; }
    }

    auto makeEdit = [&base] (const var& v) { return editFromVarIn (v, base); };
    if (auto* a = root["edits"].getArray())
    {
        std::vector<std::unique_ptr<EditDef>> made ((size_t) a->size());
        parallelFor (a->size(), [&] (int i) { made[(size_t) i] = makeEdit (a->getReference (i)); });
        for (auto& e : made) edits.push_back (std::move (e));
    }

    mastering.fromVar (root["mastering"]);
    {   // 3.46.1: the entries of edits whose file could not be read (missingWindowRefs) are kept aside as they were written, with their places:
        // mastering.sync below takes them out of the lists (those edits are not here), and toVar puts them back into every save
        parkedMasterItems.clear(); parkedDdpClips.clear();
        std::set<String> missingEdits;
        for (auto& m : missingWindowRefs) if (m["kind"].toString() == "edit" && m["id"].toString().isNotEmpty()) missingEdits.insert (m["id"].toString());
        auto park = [&missingEdits] (const var& list, std::vector<ParkedMastering>& into)
        {
            if (auto* a = list.getArray())
                for (int i = 0; i < a->size(); ++i)
                    if (missingEdits.count (a->getReference (i)["edit"].toString()) > 0) into.push_back ({ i, a->getReference (i) });
        };
        if (! missingEdits.empty()) { park (root["mastering"]["items"], parkedMasterItems); park (root["mastering"]["ddp"]["clips"], parkedDdpClips); }
    }
    roomTone = roomToneFromVar (root["roomTone"]);
    rxSeen.clear();
    if (auto* ra = root["rxSeen"].getArray())
    {
        const auto base = loadBase();
        for (auto& ro : *ra) { const auto f = getFilePath (ro, base); if (f != juce::File()) rxSeen[f.getFullPathName()] = samplesFromVar (ro["seen"]); }
    }
    consonants.clear();
    if (auto* ca = root["consonants"].getArray())
    {
        const auto base = loadBase();
        for (auto& co : *ca)
        {
            ConsonantDef c;
            c.id = juce::Uuid (co["id"].toString()); c.name = co["name"].toString(); c.from = co["from"].toString();
            c.sampleRate = rateFromVar (co["rate"]); c.length = samplesFromVar (co["length"]); c.lead = samplesFromVar (co["lead"]);
            c.made = juce::Time ((juce::int64) co["made"]);
            if (auto* ta = co["tracks"].getArray())
                for (auto& to : *ta)
                {
                    ConsonantTrack t; t.trackId = juce::Uuid (to["track"].toString()); t.trackName = to["trackName"].toString();
                    t.file = getFilePath (to, base); t.numChannels = juce::jmax (1, (int) to[key::k_channels]);
                    c.tracks.push_back (t);
                }
            if (c.id.isNull() || c.sampleRate <= 0.0 || c.tracks.empty()) continue;
            consonants.push_back (std::move (c));
        }
    }
    mastering.sync (edits);
    std::stable_partition (mixers.begin(), mixers.end(), [] (const std::unique_ptr<MixerState>& m) { return m->editId.isNull(); });     // the Edit mixers come last
    syncMixers();
    syncEditMixers();                                    // projects from before Edit mixers: every Edit gets one (a copy of the processing mixer)
    structureChanged();
    dirty = false; backupDirty = false; backupBooks = {}; backupStarted = false;
    return true;
}

// ------------------------------------------------------------------------------------------------ undo
namespace
{
/** A 64-bit FNV-1a style mix over the fields the undo history looks at. Strings and paths go in by their own 64-bit hash. */
struct UndoHasher
{
    juce::uint64 h = 1469598103934665603ull;
    void mix (juce::uint64 x) noexcept { h ^= x; h *= 1099511628211ull; }
    void add (bool b) noexcept { mix (b ? 0x9e3779b97f4a7c15ull : 0x2545f4914f6cdd1dull); }
    void add (int i) noexcept { mix ((juce::uint64) (juce::int64) i ^ 0xa0761d6478bd642full); }
    void add (juce::int64 i) noexcept { mix ((juce::uint64) i ^ 0xe7037ed1a0b428dbull); }
    void add (double d) noexcept { juce::uint64 b; std::memcpy (&b, &d, sizeof b); mix (b ^ 0x8ebc6af09c88c6e3ull); }
    void add (float f) noexcept { add ((double) f); }
    void add (const juce::String& s) noexcept
    {
        // The string's bytes as they are stored (UTF-8), eight at a time. This used to be hashCode64() + length(): two walks of the text, each
        // decoding every character, and a big project hashes 47,000 file entries (four strings each) at every undo tick and every save
        // snapshot - most of their 20 ms on the message thread (3.1.6: measured in scratchpad/savebench, see the notes).
        const auto* p = reinterpret_cast<const juce::uint8*> (s.toRawUTF8());
        juce::uint64 acc = 0x9e3779b97f4a7c15ull; size_t n = 0;
        for (;;)
        {
            juce::uint64 chunk = 0; int k = 0;
            for (; k < 8 && p[k] != 0; ++k) chunk |= (juce::uint64) p[k] << (8 * k);
            acc = (acc ^ chunk) * 0x9fb21c651e98df25ull; acc ^= acc >> 29;          // (multiply and fold: every byte moves every bit of the result)
            n += (size_t) k;
            if (k < 8) break;
            p += 8;
        }
        mix (acc); mix ((juce::uint64) n + 0x589965cc75374cc3ull);
    }
    void add (const juce::Uuid& u) noexcept { juce::uint64 a, b; std::memcpy (&a, u.getRawData(), 8); std::memcpy (&b, u.getRawData() + 8, 8); mix (a); mix (b ^ 0x1d8e4e27c47d124full); }
    void add (const juce::File& f) noexcept { add (f.getFullPathName()); }
    void add (const juce::Time& t) noexcept { add (t.toMilliseconds()); }
    void count (size_t n) noexcept { mix ((juce::uint64) n ^ 0xc6a4a7935bd1e995ull); }
    void add (const WaitingPiece& w) noexcept
    {
        add (w.name); add (w.from); add (w.to);
        count (w.files.size()); for (auto& f : w.files) add (f);
        count (w.tracks.size()); for (auto& t : w.tracks) add (t);
        if (w.rx) { add (true); add (w.fileFrom); add (w.fileLen); add (w.program); }     // (3.22.0: only for pieces sent to a program, so other hashes stay as they were)
    }
};
/** 4.2.11: a take's or an edit's bar marks (BarMarks.h). Nothing for a list with none, so the hashes of everything without bar marks stay as they were. */
template <typename Hasher> static void hashBarMarks (Hasher& h, const std::vector<BarMark>& list)
{
    if (list.empty()) return;
    h.add (juce::String ("barMarks")); h.count (list.size());
    for (auto& m : list) { h.add (m.id); h.add (m.seconds); h.add (m.bar); h.add (m.repeat); }
}
/** fermata:Live's flag fields of a marker (contract 3): nothing for an ordinary marker, so the hashes of other markers stay as they were. */
void hashFlag (UndoHasher& h, const Marker& m) noexcept
{
    if (! m.flag && ! m.liveNote) return;
    h.add (true); h.add (m.note); h.add (m.pinnedAt);
    if (m.liveNote || m.by.isNotEmpty() || m.station.isNotEmpty()) { h.add (m.liveNote); h.add (m.by); h.add (m.station); }   // (0.5.0: only when set, so older flags hash as before)
    h.count (m.replies.size()); for (auto& r : m.replies) { h.add (r.text); h.add (r.by); h.add (r.at); }
}
}

juce::uint64 Project::undoHash (const TakeWindowDef& w)
{
    UndoHasher h;
    h.add (w.id); h.add (w.name); h.add (w.defaultLabel); h.add (w.nextNumber); h.add (w.targetEdit); h.add (w.showLtc); h.add (w.pieceBars);
    h.count (w.groups.size());
    for (auto& g : w.groups)
    {
        h.add (g.id); h.add (g.number); h.add (g.label); h.add (g.startSeconds); h.add (g.sampleRate); h.add (g.recordedAt);
        h.add (g.fadeInSeconds); h.add (g.fadeOutSeconds); h.add (g.dud); h.add (g.barIn); h.add (g.barOut); h.add (g.notes);
        hashBarMarks (h, g.barMarks);                                              // (4.2.11: the take's bar marks are part of undo)
        h.add (g.roomTone); h.add (g.roomToneIn); h.add (g.roomToneOut);
        // (not here: lengthSamples, overruns, lostSamples, writeFailed, verified - what the recorder and the recovery write, never the person; they are
        //  saved (saveHash) but a take ending is not an undo step: 3.1.4)
        h.count (g.files.size());
        for (auto& f : g.files) { h.add (f.trackId); h.add (f.trackName); h.add (f.file); h.add (f.numChannels); h.add (f.sourceName); h.add (f.sourceName2); }
        h.count (g.waiting.size());
        for (auto& wp : g.waiting) h.add (wp);
    }
    return h.h;
}

juce::uint64 Project::undoHash (const EditDef& e)
{
    UndoHasher h;
    h.add (e.id); h.add (e.name); h.add (e.windowId); h.add (e.sampleRate); h.add (e.automationOn); h.add (e.showLtc); h.add (e.leadIn); h.add (e.leadInSeconds);
    hashBarMarks (h, e.barMarks);                                                  // (4.2.11: the edit's bar marks are part of undo, unlike its markers)
    h.count (e.trackIds.size()); for (auto& t : e.trackIds) h.add (t);
    auto region = [&h] (const EditRegion& r)
    {
        h.add (r.id); h.add (r.windowId); h.add (r.takeId); h.add (r.takeName); h.add (r.srcIn); h.add (r.srcOut); h.add (r.startSample); h.add (r.sourceLength);
        h.add (r.barIn); h.add (r.barOut); h.add (r.sampleRate); h.add ((int) r.curve); h.add (r.outCurveOwn); if (r.outCurveOwn) h.add ((int) r.outCurve);
        h.add (r.fixIn); h.add (r.fixOut); h.add (r.snipIn); h.add (r.snipOut); h.add (r.normaliseIn); h.add (r.inStart); h.add (r.inEnd); h.add (r.outStart); h.add (r.outEnd);
        h.count (r.files.size());
        for (auto& f : r.files)
        {
            h.add (f.trackId); h.add (f.trackName); h.add (f.file); h.add (f.numChannels); h.add (f.fileStart); if (f.rxFrom != juce::File()) h.add (f.rxFrom);
            for (auto& b : f.before) { h.add (b.file); h.add (b.fileStart); }             // (3.76.0: only when there is any - what came before hashes as it did)
        }
        h.add (r.waiting.active()); if (r.waiting.active()) h.add (r.waiting);
        h.count (r.gains.size());
        for (auto& g : r.gains) { h.add (g.at); h.add (g.ramp); h.add (g.autoNorm); h.add (g.group); h.add (g.role); h.count (g.db.size()); for (float d : g.db) h.add (d); }
    };
    h.count (e.regions.size());  for (auto& r : e.regions)  region (r);
    h.count (e.overdubs.size()); for (auto& r : e.overdubs) region (r);
    h.add (e.guide.active());                                                          // the visual guide (2.102)
    if (e.guide.active())
    {
        const auto& gd = e.guide;
        h.add (gd.windowId); h.add (gd.takeId); h.add (gd.trackId); h.add (gd.takeName); h.add (gd.trackName); h.add (gd.file); h.add (gd.numChannels);
        h.add (gd.sampleRate); h.add (gd.srcIn); h.add (gd.srcOut); h.add (gd.start);
    }
    if (! e.videos.empty())                                                            // 3.68.0: the video lane (not whether its sound is heard: a view)
    {
        h.add (0x71de0);
        h.count (e.videos.size());
        for (auto& v : e.videos)
        {
            h.add (v.id); h.add (v.file); h.add (v.start); h.add (v.length); h.add (v.fps); h.add (v.width); h.add (v.height); h.add (v.locked); h.add (v.synced);
            h.add (v.sound); h.add (v.soundChannels); h.add (v.soundRate); h.add (v.soundLtc);
        }
    }
    h.count (e.lanes.size());
    for (auto& l : e.lanes)
    {
        h.add (l.id); h.add (l.trackId); h.add (l.param); h.add (l.mixerId); h.add (l.locked);
        if (! l.snap) h.add (0x5a17);                                                // 3.60.0: snap off is a step of its own (on: the hash is as before)
        h.count (l.pts.size());
        for (auto& p : l.pts) { h.add (p.id); h.add (p.region); h.add (p.take); h.add (p.srcPos); h.add (p.time); h.add (p.value); h.add (p.floating); }
    }
    if (! e.areas.empty())                                                             // 3.50.0: the volume areas (an edit without any hashes as it did before)
    {
        h.count (e.areas.size());
        for (auto& a : e.areas)
        {
            h.add (a.id); h.add (a.from); h.add (a.to); h.add (a.fadeIn); h.add (a.fadeOut);
            h.count (a.db.size()); for (auto& d : a.db) { h.add (d.first); h.add (d.second); }
            if (a.fade != 0) h.add (a.fade);                                           // (4.2.17: only for a long fade - the others hash as they did)
            if (a.drawn())                                                             // (4.2.25: only for a drawn change - the others hash as they did)
            {
                h.count (a.shapes.size());
                for (auto& sh : a.shapes) { h.add (sh.first); h.count (sh.second.size()); for (auto& p : sh.second) { h.add (p.at); h.add (p.db); h.add (p.key); } }
            }
        }
    }
    for (auto& g : e.specGains)                                                        // 3.76.0 (only when there are any)
    {
        h.add (g.id); h.add (g.gainDb); h.add (g.at); h.add (g.shaped);
        h.count (g.boxes.size()); for (auto& b : g.boxes) { h.add (b.t0); h.add (b.t1); h.add (b.f0); h.add (b.f1); }
        h.count (g.tracks.size()); for (auto& t : g.tracks) h.add (t);
        h.count (g.files.size()); for (auto& f : g.files) h.add (f);
    }
    return h.h;
}

juce::uint64 Project::undoHash (const MasteringDef& m)
{
    var v = m.toVar();                                     // (small: a list of pieces and the disc's details; the text is the cheapest exact hash)
    if (auto* o = v.getDynamicObject()) o->removeProperty ("view");
    return (juce::uint64) juce::JSON::toString (v, true).hashCode64();
}

juce::uint64 Project::saveHash (const TakeWindowDef& w)
{
    UndoHasher h; h.mix (undoHash (w));                    // everything the history looks at, plus the view state that is saved with the window
    for (auto& g : w.groups) { h.add (g.lengthSamples); h.add (g.overruns); h.add (g.lostSamples); h.add (g.writeFailed); h.add (g.verified); }     // (the recorder's fields: saved, not undone)
    for (auto& g : w.groups) { h.add (g.musicState); h.add (g.musicIn); h.add (g.musicOut); h.add (g.musicByHand); }                              // (4.2.0: where the music is - the same)
    h.add (w.findMusic);
    h.add (w.editTake); h.add (w.editIn); h.add (w.editOut); h.count (w.editTracks.size()); for (auto& t : w.editTracks) h.add (t);
    h.add (w.cursorTake); h.add (w.cursorSeconds); h.add (w.playheadSeconds); h.add (w.overdub); h.add (w.showMarkers); h.add (w.takeMatching);
    if (! w.tempoClick.isDefault()) h.add (juce::JSON::toString (w.tempoClick.toVar(), true));
    h.count (w.hiddenTracks.size()); for (auto& t : w.hiddenTracks) h.add (t);
    h.count (w.markers.size()); for (auto& m : w.markers) { h.add (m.id); h.add (m.name); h.add (m.seconds); hashFlag (h, m); }
    h.count (w.fixVersions.size()); for (auto& f : w.fixVersions) h.add (juce::JSON::toString (fixVersionToVar (f, juce::File()), true));     // (fermata:Live's fixes: saved, not undone)
    return h.h;
}

juce::uint64 Project::saveHash (const EditDef& e)
{
    UndoHasher h; h.mix (undoHash (e));
    h.add (e.fixIn); h.add (e.fixOut); h.count (e.fixTracks.size()); for (auto& t : e.fixTracks) h.add (t);
    h.add (e.playheadSeconds); h.add (e.insertIndex); h.add (e.insertSample); h.add (e.showFeedback); h.add (e.showMarkers); h.add (e.showFxJoins); h.add (e.showGuide);
    h.count (e.markers.size()); for (auto& m : e.markers) { h.add (m.id); h.add (m.name); h.add (m.seconds); hashFlag (h, m); }
    for (auto& kv : e.laneRows)                                                      // (an entry that only says "one fader row" is the same as none)
        if (! EditDef::isDefaultRows (kv.second)) { h.add (kv.first); h.count (kv.second.size()); for (auto& sh : kv.second) { h.add (sh.param); h.add (sh.mixer); } }
    h.count (e.feedback.size());
    for (auto& n : e.feedback) { h.add (n.key); h.add (n.who); h.add (n.bar); h.add (n.text); h.add (n.colour); h.add (n.source); h.add (n.seconds); h.add (n.done); h.add (n.editor); h.add (n.replyTo); h.add (n.madeIn); }
    h.add (e.score); h.add (e.scoreTop); h.add (e.scoreZoom);                        // 3.51.0: the edit's score
    h.add (e.scoreFirstPage); h.add (e.scoreLastPage);                                // 3.66.0: its pages
    h.count (e.autoBefore.size()); for (auto& kv : e.autoBefore) { h.add (kv.first); h.add (kv.second); }
    if (e.lanesImmersive || ! e.restingLanes.empty() || ! e.restingAutoBefore.empty())    // 4.3.0: the other mix's automation (an edit without any hashes as it did)
    {
        h.add (0x1dd3); h.add (e.lanesImmersive);
        h.count (e.restingLanes.size());
        for (auto& l : e.restingLanes)
        {
            h.add (l.id); h.add (l.trackId); h.add (l.param); h.add (l.mixerId); h.add (l.locked); h.add (l.snap);
            h.count (l.pts.size());
            for (auto& p : l.pts) { h.add (p.id); h.add (p.region); h.add (p.take); h.add (p.srcPos); h.add (p.time); h.add (p.value); h.add (p.floating); }
        }
        h.count (e.restingAutoBefore.size()); for (auto& kv : e.restingAutoBefore) { h.add (kv.first); h.add (kv.second); }
    }
    h.add (e.subheading); h.add (e.compareWith);                                     // 3.42.0: the versions (saved, never undone - a frozen version's comments change, so all of it is hashed)
    h.count (e.versions.size());
    for (auto& ver : e.versions)
    {
        h.add (ver.number); h.add (ver.subheading); h.add (ver.frozenAt.toMilliseconds()); h.add (ver.laneShown);
        if (ver.edit != nullptr) h.mix (saveHash (*ver.edit));
        if (! ver.mixer.isVoid()) h.add (juce::JSON::toString (ver.mixer, true));
    }
    return h.h;
}

namespace
{
void strip (const var& o, std::initializer_list<const char*> keys)
{
    if (auto* d = o.getDynamicObject()) for (auto* k : keys) d->removeProperty (juce::Identifier (k));
}
const std::initializer_list<const char*> kTakeViewKeys = { "editTake", "editIn", "editOut", "editTracks", "cursorTake", "cursorSeconds", "playhead", "hiddenTracks", "overdub", "markers", "showMarkers", "takeMatching", "findMusic", "fixVersions", "tempoClick" };   // (fixVersions: fermata:Live's, made outside - saved, never undone)
const std::initializer_list<const char*> kTakeMachineKeys = { "length", "overruns", "lost", "writeFailed", "verified", "music" };     // per take: the recorder's, not the person's (3.1.4)
const std::initializer_list<const char*> kEditViewKeys = { "markIn", "markOut", "fixIn", "fixOut", "fixTracks", "playhead", "insertIndex", "insertSample", "markers", "feedback", "showFeedback", "showMarkers", "showFxJoins", "laneRows", "showGuide", "autoBefore",
                                                           "versions", "subheading", "compareWith",
                                                           "score", "scoreTop", "scoreZoom", "scoreFirstPage", "scoreLastPage",          // (3.42.0: the frozen versions are saved, never undone)
                                                           "videoSound", "showVideo" };                                                 // (3.68.0)
}

juce::String Project::undoText (const TakeWindowDef& w) const
{
    var v = takeWindowToVar (w);                           // (one window's var, by the same code that saves it)
    strip (v, kTakeViewKeys);
    if (auto* takes = v["groups"].getArray()) for (auto& t : *takes) strip (t, kTakeMachineKeys);
    return juce::JSON::toString (v, true);
}

juce::String Project::undoText (const EditDef& e) const
{
    var v = editToVar (e, false);                          // (3.42.0: without the frozen versions - they are never undone, and each is a whole edit)
    strip (v, kEditViewKeys);
    return juce::JSON::toString (v, true);
}

juce::String Project::undoText (const MasteringDef& m) const
{
    var v = m.toVar();
    strip (v, { "view" });
    return juce::JSON::toString (v, true);
}

Project::UndoSnap Project::snapOf (const TakeWindowDef& w) { UndoSnap s; s.hash = undoHash (w); s.takeCopy = std::make_shared<TakeWindowDef> (w); s.marks = marksOf (w); return s; }
Project::TakeMarks Project::marksOf (const TakeWindowDef& w) { TakeMarks m; m.take = w.editTake; m.in = w.editIn; m.out = w.editOut; m.tracks = w.editTracks; return m; }
void Project::putMarks (TakeWindowDef& w, const TakeMarks& m)
{
    const auto* g = m.take.isNull() ? nullptr : w.findGroup (m.take);
    if (g == nullptr) { w.editTake = juce::Uuid::null(); w.editIn = w.editOut = -1.0; w.editTracks.clear(); return; }      // (no marks, or their take is gone since)
    const double len = g->lengthSeconds();
    w.editTake = m.take; w.editTracks = m.tracks;
    w.editIn = m.in < 0.0 ? -1.0 : juce::jmin (m.in, len);
    w.editOut = m.out < 0.0 ? -1.0 : juce::jmin (m.out, len);
    if (w.editIn >= 0.0 && w.editOut >= 0.0 && w.editOut <= w.editIn) w.editOut = -1.0;                                    // (the take is shorter than it was)
}
void Project::trimUndo()
{
    auto marksOnly = [] (const UndoStep& st) { return std::all_of (st.pieces.begin(), st.pieces.end(), [] (const UndoPiece& pc) { return pc.kind == UndoKind::takeMarks; }); };
    int full = 0;
    for (auto& st : undoStack) if (! marksOnly (st)) ++full;
    while (full > kUndoLevels && ! undoStack.empty()) { if (! marksOnly (undoStack.front())) --full; undoStack.erase (undoStack.begin()); }      // (with the steps of marks older than it)
    while ((int) undoStack.size() > kUndoLevels + kUndoMarkLevels) undoStack.erase (undoStack.begin());
}
Project::UndoSnap Project::snapOf (const EditDef& e)       { UndoSnap s; s.hash = undoHash (e); s.editCopy = std::make_shared<EditDef> (e); s.made = s.fresh = timesOf (e); return s; }
Project::UndoTimes Project::timesOf (const EditDef& e)
{
    UndoTimes t; t.set = true;
    for (auto& m : e.markers) t.markers[m.id.toString()] = m.seconds;
    for (auto& n : e.feedback) t.feedback[n.key] = n.seconds;
    t.fixIn = e.fixIn; t.fixOut = e.fixOut; t.playhead = e.playheadSeconds;
    return t;
}
Project::UndoSnap Project::masteringSnap() const   { UndoSnap s; s.hash = undoHash (mastering); s.text = undoText (mastering); return s; }
Project::UndoPiece Project::pieceOf (UndoKind kind, const juce::Uuid& id, const UndoSnap& s)
{
    UndoPiece p; p.kind = kind; p.id = id; p.text = s.text; p.take = s.takeCopy; p.edit = s.editCopy; p.before = s.fresh;
    p.marks = s.marks;
    return p;
}

void Project::undoReset()
{
    undoStack.clear(); redoStack.clear(); undoPending = false;
    undoTakes.clear(); undoEdits.clear();
    // every window is copied, not serialised: a copy costs about a millisecond, the text of a big window several hundred
    for (auto& w : takeWindows) undoTakes[w->id] = snapOf (*w);
    for (auto& e : edits)       undoEdits[e->id] = snapOf (*e);
    undoMastering = masteringSnap();
}

void Project::undoAbsorb (const juce::Uuid& takeWindowId)
{
    if (auto* w = findTakeWindow (takeWindowId)) undoTakes[w->id] = snapOf (*w);
}

void Project::undoTick (bool recording, bool force)
{
    if (! undoPending) return;
    if (! force && juce::Time::getMillisecondCounter() - undoDirtyAt < 500) return;
    undoPending = false;
    if (recording) { undoPending = true; undoDirtyAt = juce::Time::getMillisecondCounter(); return; }     // the take growing is not an undo step: look again after it stops
    UndoStep step;
    // the take windows: a changed hash means the window is serialised again and its previous text becomes part of the step
    std::set<juce::Uuid> seen;
    for (auto& w : takeWindows)
    {
        seen.insert (w->id);
        const auto hash = undoHash (*w);
        auto it = undoTakes.find (w->id);
        if (it == undoTakes.end()) { undoTakes[w->id] = snapOf (*w); continue; }                    // a new window: nothing to go back to
        if (it->second.hash == hash)
        {
            // 4.2.10: nothing an undo covered until now has changed - but marks 1 / 2 may have been set, moved or taken away: a step of their
            // own, holding only the marks as they were
            auto marks = marksOf (*w);
            if (! (marks == it->second.marks))
            {
                UndoPiece m; m.kind = UndoKind::takeMarks; m.id = w->id; m.marks = it->second.marks;
                step.pieces.push_back (std::move (m));
                it->second.marks = std::move (marks);
            }
            continue;
        }
        step.pieces.push_back (pieceOf (UndoKind::takeWindow, w->id, it->second));
        it->second = snapOf (*w);
    }
    for (auto it = undoTakes.begin(); it != undoTakes.end();) it = seen.count (it->first) ? std::next (it) : undoTakes.erase (it);     // (removed windows are not undone: their files went with them)
    seen.clear();
    for (auto& e : edits)
    {
        seen.insert (e->id);
        const auto hash = undoHash (*e);
        auto it = undoEdits.find (e->id);
        if (it == undoEdits.end()) { undoEdits[e->id] = snapOf (*e); continue; }
        if (it->second.hash == hash) { it->second.fresh = timesOf (*e); continue; }      // (3.47.0: nothing an undo covers changed - but a marker or a mark may have been moved)
        step.pieces.push_back (pieceOf (UndoKind::edit, e->id, it->second));
        it->second = snapOf (*e);
    }
    for (auto it = undoEdits.begin(); it != undoEdits.end();) it = seen.count (it->first) ? std::next (it) : undoEdits.erase (it);
    {
        const auto hash = undoHash (mastering);
        if (hash != undoMastering.hash)
        {
            UndoPiece m; m.kind = UndoKind::mastering; m.id = juce::Uuid::null(); m.text = undoMastering.text;
            step.pieces.push_back (std::move (m));
            undoMastering = masteringSnap();
        }
    }
    if (step.pieces.empty()) return;
    undoStack.push_back (std::move (step));
    trimUndo();
    redoStack.clear();
}

namespace
{
var rootWith (const char* key, const var& v, bool asArray)
{
    var root = obj(); put (root, "format", "Fermata project");
    if (asArray) { juce::Array<var> a; a.add (v); put (root, key, a); } else put (root, key, v);
    return root;
}

/** What a snapshot of an edit does not cover - the marks, the playhead, the place the next piece goes, the markers and comment flags, what is
    shown, the frozen versions, the score - is the live edit's, as it is now. (Out of restorePiece, unchanged, for 4.2.24: writing the Trim
    window's copy back keeps exactly the same things - Project::writeBackEdit.) */
void keepOutsideUndo (EditDef& te, EditDef& live)
{
    te.fixIn = live.fixIn; te.fixOut = live.fixOut; te.fixTracks = live.fixTracks;
    te.playheadSeconds = live.playheadSeconds; te.insertIndex = live.insertIndex; te.insertSample = live.insertSample; te.markers = live.markers; te.feedback = live.feedback; te.showFxJoins = live.showFxJoins; te.showFeedback = live.showFeedback; te.showMarkers = live.showMarkers;
    if (live.insertIndex >= 0 && live.insertIndex < (int) live.regions.size())      // the insert point stays in front of the same piece (2.103: undoing a retime or a snip
        if (const int k = te.indexOf (live.regions[(size_t) live.insertIndex].id); k >= 0) te.insertIndex = k;     //  changes how many pieces there are before it)
    te.laneRows = live.laneRows;                                // (the automation rows shown: a view setting, like the ones above)
    te.autoBefore = live.autoBefore;                            // (3.27.0: where the automated controls were: an undo that takes a lane's points away puts the control back from here)
    // 4.3.0 (the immersive mix): the automation of the mix that is NOT loaded is never undone - and a snapshot made while the other mix was
    // loaded leaves the automation of both as it is now (its lanes are the other mix's: putting them back would give this mix the other's)
    if (te.lanesImmersive != live.lanesImmersive) te.lanes = live.lanes;
    te.restingLanes = live.restingLanes; te.restingAutoBefore = live.restingAutoBefore; te.lanesImmersive = live.lanesImmersive;
    te.showGuide = live.showGuide;                              // (the Guide button: a view; the guide itself is part of undo)
    te.showVideo = live.showVideo;                              // 3.68.0: the video lane shown (a view) and, for each clip still there, whether its sound is heard
    for (auto& tv : te.videos)
        if (auto* lv = live.findVideo (tv.id))
        {
            tv.soundOn = lv->soundOn; tv.soundDb = lv->soundDb;
            if (! tv.file.existsAsFile() && lv->file.existsAsFile()) tv.file = lv->file;          // (found again since: an undo never puts back a path that is gone)
            if (tv.sound != juce::File() && ! tv.sound.existsAsFile() && lv->sound.existsAsFile()) tv.sound = lv->sound;
        }
        else tv.soundOn = false;
    te.versions = live.versions; te.subheading = live.subheading; te.compareWith = live.compareWith;     // (3.42.0: the frozen versions: saved, never undone)
    te.score = live.score; te.scoreTop = live.scoreTop; te.scoreZoom = live.scoreZoom;                    // (3.51.0: the edit's score: a view)
    te.scoreFirstPage = live.scoreFirstPage; te.scoreLastPage = live.scoreLastPage;                       // (3.66.0: and its pages)
}

/** Puts one window back as its snapshot says, keeping what the snapshot does not cover (view state, the take being recorded).
    True when the project's structure changed (an edit came back, which needs a mixer): the caller then raises structureChanged rather than changed. */
bool restorePiece (Project& p, const Project::UndoPiece& piece, const juce::Uuid& liveTake, const Project::UndoTimes* made = nullptr)
{
    if (piece.kind == Project::UndoKind::mastering)
    {
        const var snapshot = juce::JSON::parse (piece.text);
        if (! snapshot.isObject()) return false;
        const int view = p.mastering.view; const auto selI = p.mastering.selectedItem, selC = p.mastering.selectedClip;
        p.mastering.fromVar (snapshot);
        p.mastering.view = view; p.mastering.selectedItem = selI; p.mastering.selectedClip = selC;
        p.mastering.sync (p.edits);
        return false;
    }
    // a window: from the copy the step holds (2.102); a step that has only text is read from it, as before
    Project tmp;
    tmp.restoreSampleRate = p.restoreSampleRate; tmp.restoreBlock = p.restoreBlock; tmp.projectFile = p.projectFile;
    auto fromText = [&] (const char* key) { const var snapshot = juce::JSON::parse (piece.text); return snapshot.isObject() && tmp.fromVar (rootWith (key, snapshot, true)); };
    if (piece.kind == Project::UndoKind::edit)
    {
        std::unique_ptr<EditDef> te;
        if (piece.edit != nullptr) te = std::make_unique<EditDef> (*piece.edit);
        else { if (! fromText ("edits") || tmp.edits.empty()) return false; te = std::move (tmp.edits.front()); }
        bool structural = false;
        if (auto* live = p.findEdit (te->id))
        {
            // a piece's file on a track that has been deleted since (its clips were moved onto another track, then the old track deleted) stays on
            // the track it is on now: put back on the deleted track it would be silent, and the edit would ask to bring the track back
            // (4.2.39: the two lists below are made only when something asks for them - the first file on a deleted track, the first file that is
            // gone. They were made for every file of every piece at every undo and redo, and hardly ever looked at: on an edit of 400 pieces of 40
            // files that was most of what Ctrl+Z cost. And the disk is asked about each file once, not once for every piece that plays it.)
            std::map<std::pair<juce::Uuid, juce::String>, std::pair<juce::Uuid, juce::String>> now;          // (piece, file) -> (track, its name)
            bool nowMade = false;
            for (auto* rs : { &te->regions, &te->overdubs })
                for (auto& r : *rs)
                    for (auto& rf : r.files)
                    {
                        if (p.findTrack (rf.trackId) != nullptr) continue;
                        if (! nowMade)
                        {
                            nowMade = true;
                            for (auto* ls : { &live->regions, &live->overdubs })
                                for (auto& lr : *ls) for (auto& lf : lr.files) now[{ lr.id, lf.file.getFullPathName() }] = { lf.trackId, lf.trackName };
                        }
                        const auto it = now.find ({ r.id, rf.file.getFullPathName() });
                        if (it == now.end() || p.findTrack (it->second.first) == nullptr) continue;
                        const auto gone = rf.trackId;
                        rf.trackId = it->second.first; rf.trackName = it->second.second;
                        for (auto& t : r.waiting.tracks) if (t == gone) t = rf.trackId;
                        auto& ids = te->trackIds;                                   // (an edit with rows of its own: the track the piece stays on is one of them)
                        if (! ids.empty() && std::find (ids.begin(), ids.end(), rf.trackId) == ids.end())
                        {
                            const auto at = std::find (ids.begin(), ids.end(), gone);
                            if (at != ids.end()) *at = rf.trackId; else ids.push_back (rf.trackId);
                        }
                    }
            // 3.27.1: a snapshot that points at a file that is gone (the take was renamed since, or its file found again elsewhere) keeps the file the
            // same piece plays now: an undo never puts a path back that nothing can read
            std::map<std::pair<juce::Uuid, juce::Uuid>, juce::File> liveFile;                                       // (piece, track) -> the file playing now
            bool liveFileMade = false;
            std::unordered_map<juce::String, bool> isThere;                                                         // (a file's path -> it is on the disk: asked once)
            auto there = [&isThere] (const juce::File& f)
            {
                const auto it = isThere.find (f.getFullPathName());
                if (it != isThere.end()) return it->second;
                const bool yes = f.existsAsFile();
                isThere.emplace (f.getFullPathName(), yes);
                return yes;
            };
            for (auto* rs : { &te->regions, &te->overdubs })
                for (auto& r : *rs)
                    for (auto& rf : r.files)
                        if (! there (rf.file))
                        {
                            if (! liveFileMade)
                            {
                                liveFileMade = true;
                                for (auto* ls : { &live->regions, &live->overdubs })
                                    for (auto& lr : *ls) for (auto& lf : lr.files) liveFile[{ lr.id, lf.trackId }] = lf.file;
                            }
                            if (const auto it = liveFile.find ({ r.id, rf.trackId }); it != liveFile.end() && there (it->second)) rf.file = it->second;
                        }
            if (te->guide.active() && ! te->guide.file.existsAsFile() && live->guide.file.existsAsFile() && live->guide.takeId == te->guide.takeId && live->guide.trackId == te->guide.trackId)
                te->guide.file = live->guide.file;
            keepOutsideUndo (*te, *live);
            // 3.47.0: the markers, comment flags, marks 1 / 2 and the playhead are not part of an undo - they are kept as they are now (above). But a
            // change that moved the music along (a piece put in, or deleted) took them with it, and undoing it left them where the change had put
            // them: the piece's length away from their music. Each one now stays ON ITS MUSIC through the undo (editversions::mapSeconds: the take
            // and the place in it under it now, found in the edit as it comes back) - except one that the change did not move and that has not been
            // moved since, which stays exactly where it is (a piece slid along under a marker leaves the marker alone, and so does undoing that).
            // 'made': where they stood when the state being left was made; piece.before: just before the change being undone.
            if (piece.before.set && made != nullptr && made->set)
            {
                auto at = [] (const std::map<juce::String, double>& m, const juce::String& k) -> const double* { const auto it = m.find (k); return it != m.end() ? &it->second : nullptr; };
                auto place = [&] (double now, const double* was, const double* after)
                {
                    if (now < 0.0) return now;                                                       // (a mark that is not set)
                    if (was != nullptr && after != nullptr && std::abs (now - *after) < 1.0e-9 && std::abs (now - *was) < 1.0e-9) return now;
                    return editversions::mapSeconds (*live, *te, now);
                };
                for (auto& m : te->markers)  { const auto k = m.id.toString(); m.seconds = place (m.seconds, at (piece.before.markers, k), at (made->markers, k)); }
                for (auto& n : te->feedback) n.seconds = place (n.seconds, at (piece.before.feedback, n.key), at (made->feedback, n.key));
                te->fixIn = place (te->fixIn, &piece.before.fixIn, &made->fixIn);
                te->fixOut = place (te->fixOut, &piece.before.fixOut, &made->fixOut);
                if (te->fixIn >= 0.0 && te->fixOut >= 0.0 && te->fixOut <= te->fixIn) te->fixOut = -1.0;
                te->playheadSeconds = juce::jmax (0.0, place (te->playheadSeconds, &piece.before.playhead, &made->playhead));
            }
            *live = std::move (*te);
        }
        else { p.edits.push_back (std::move (te)); p.syncEditMixers(); structural = true; }
        p.mastering.sync (p.edits);
        return structural;
    }
    const TakeWindowDef* tw = piece.take.get();
    if (tw == nullptr) { if (! fromText ("takeWindows") || tmp.takeWindows.empty()) return false; tw = tmp.takeWindows.front().get(); }
    auto* live = p.findTakeWindow (tw->id);
    if (live == nullptr) return false;
    for (auto& tg : tw->groups)
    {
        if (tg.id == liveTake) continue;
        if (auto* lg = live->findGroup (tg.id))
        {
            lg->label = tg.label; lg->startSeconds = tg.startSeconds; lg->fadeInSeconds = tg.fadeInSeconds; lg->fadeOutSeconds = tg.fadeOutSeconds;
            lg->dud = tg.dud; lg->barIn = tg.barIn; lg->barOut = tg.barOut; lg->number = tg.number; lg->notes = tg.notes;
            lg->barMarks = tg.barMarks;                                      // (4.2.11: the take's bar marks as they were)
            lg->roomTone = tg.roomTone; lg->roomToneIn = tg.roomToneIn; lg->roomToneOut = tg.roomToneOut;
            lg->waiting = tg.waiting;                                        // (Export for Processing's marks on the take: 3.1.4)
            // The take's files as the snapshot has them (3.1.4): a track's clips taken out of the window, a fix's files, a pitch curve - put back when
            // every file the snapshot names is still on the disk and on a track that still exists (a relink's old paths are not pointed at again; a
            // clip on a track deleted since stays where it is). Until 3.1.4 only the track of each file was put back (clips moved to another track),
            // so those steps said "Undone" and changed nothing.
            auto sameFiles = [] (const std::vector<TakeFile>& a, const std::vector<TakeFile>& b)
            {
                if (a.size() != b.size()) return false;
                for (size_t i = 0; i < a.size(); ++i) if (a[i].file != b[i].file || a[i].trackId != b[i].trackId || a[i].numChannels != b[i].numChannels) return false;
                return true;
            };
            if (! sameFiles (lg->files, tg.files))
            {
                const bool allThere = std::all_of (tg.files.begin(), tg.files.end(), [&p] (const TakeFile& f) { return p.findTrack (f.trackId) != nullptr && f.file.existsAsFile(); });
                if (allThere)
                {
                    for (auto& tf : tg.files)                                // a track whose clips come back is shown again (removing them hid its row)
                        if (std::none_of (lg->files.begin(), lg->files.end(), [&tf] (const TakeFile& lf) { return lf.trackId == tf.trackId; })) live->unhide (tf.trackId);
                    lg->files = tg.files;
                }
                else                                                         // as before: only the track each file is on
                    for (auto& tf : tg.files)
                        for (auto& lf : lg->files)
                            if (lf.file == tf.file && lf.trackId != tf.trackId && p.findTrack (tf.trackId) != nullptr) { lf.trackId = tf.trackId; lf.trackName = tf.trackName; }
            }
        }
        else live->groups.push_back (tg);                    // a take that was removed from the window comes back
    }
    std::stable_sort (live->groups.begin(), live->groups.end(), [] (const TakeGroup& a, const TakeGroup& b) { return a.number < b.number; });
    live->targetEdit = tw->targetEdit; live->showLtc = tw->showLtc; live->pieceBars = tw->pieceBars;      // (pieceBars: in the undo hash since 3.8.0, put back since 3.27.1)
    live->name = tw->name; live->defaultLabel = tw->defaultLabel;
    live->nextNumber = juce::jmax (live->nextNumber, tw->nextNumber);     // (never back: a take recorded since the snapshot keeps its number to itself - 3.1.4)
    return false;
}
}

/** fermata 4.2.24: the Trim window's copy of an edit, written back (see TrimCopy.h for the story).

    'work' is the copy as the trim left it; 'base' is the same copy as it was taken from the live edit. Everything an undo snapshot covers
    - the pieces, their fades, levels and places, the overdubs, the volume areas, the automation, the bar marks - is work's: the Trim window
    is the only thing that changes the edit while it is open (the edit window is locked, the history held, and a change that comes all the
    same makes the Trim window start again - TrimComponent looks at undoHash). What a snapshot does not cover is the live edit's, as it is
    NOW (keepOutsideUndo - the same list an undo keeps). Of that, what lies over the music - the markers, the comment flags, marks 1 / 2,
    the playhead, the place the next piece goes - the trim moved in its copy when it slid the music: one that nothing outside the Trim
    window has touched since the copy was taken goes where the trim put it; one that was added or moved meanwhile stays on its music
    (editversions::mapSeconds from the copy as taken to the copy as left).

    The caller makes the undo step (Project::changed, then undoTick): one step for everything done on the join. False: the edit has gone. */
bool Project::writeBackEdit (const EditDef& work, const EditDef& base)
{
    auto* live = findEdit (work.id);
    if (live == nullptr) return false;
    auto te = std::make_unique<EditDef> (work);
    keepOutsideUndo (*te, *live);
    auto moved = [&] (double liveNow, const double* inBase, const double* inWork)
    {
        if (liveNow < 0.0) return liveNow;                                                 // (a mark that is not set)
        if (inBase != nullptr && inWork != nullptr && std::abs (liveNow - *inBase) < 1.0e-9) return *inWork;
        return editversions::mapSeconds (base, work, liveNow);
    };
    for (auto& m : te->markers)
    {
        const double* b = nullptr; const double* w = nullptr;
        for (auto& x : base.markers) if (x.id == m.id) { b = &x.seconds; break; }
        for (auto& x : work.markers) if (x.id == m.id) { w = &x.seconds; break; }
        m.seconds = moved (m.seconds, b, w);
    }
    for (auto& n : te->feedback)
    {
        const double* b = nullptr; const double* w = nullptr;
        for (auto& x : base.feedback) if (x.key == n.key) { b = &x.seconds; break; }
        for (auto& x : work.feedback) if (x.key == n.key) { w = &x.seconds; break; }
        n.seconds = moved (n.seconds, b, w);
    }
    te->fixIn = moved (live->fixIn, &base.fixIn, &work.fixIn);
    te->fixOut = moved (live->fixOut, &base.fixOut, &work.fixOut);
    if (te->fixIn >= 0.0 && te->fixOut >= 0.0 && te->fixOut <= te->fixIn) te->fixIn = te->fixOut = -1.0;      // (as editversions::Riders: the marked music is the wrong way round now)
    te->playheadSeconds = juce::jmax (0.0, moved (live->playheadSeconds, &base.playheadSeconds, &work.playheadSeconds));
    if (live->insertIndex == base.insertIndex && live->insertSample == base.insertSample) { te->insertIndex = work.insertIndex; te->insertSample = work.insertSample; }
    *live = std::move (*te);
    mastering.sync (edits);
    return true;
}

bool Project::undo (const juce::Uuid& liveTake) { return takeStep (undoStack, redoStack, liveTake); }
bool Project::redo (const juce::Uuid& liveTake) { return takeStep (redoStack, undoStack, liveTake); }

/** Ctrl+Z and Ctrl+Y: the newest step of 'from' is put back, and the way back from it goes onto 'to'. (4.2.40: undo and redo were this body
    twice, word for word but for the two names - every change to one had to be made to the other by hand.) */
bool Project::takeStep (std::vector<UndoStep>& from, std::vector<UndoStep>& to, const juce::Uuid& liveTake)
{
    undoTick (false, true);                                // (a change still waiting for its step becomes that step first)
    if (from.empty()) return false;
    const auto step = std::move (from.back()); from.pop_back();
    lastStepWasMarks = std::all_of (step.pieces.begin(), step.pieces.end(), [] (const UndoPiece& pc) { return pc.kind == UndoKind::takeMarks; });
    UndoStep back; bool structural = false;                // the way back: the windows as they are now
    for (auto& piece : step.pieces)
    {
        const UndoTimes* made = nullptr;                   // (3.47.0: an edit - where its markers and marks stood when the state being left was made)
        if (piece.kind == UndoKind::takeWindow) { auto it = undoTakes.find (piece.id); if (it != undoTakes.end()) back.pieces.push_back (pieceOf (piece.kind, piece.id, it->second)); }
        else if (piece.kind == UndoKind::takeMarks)                // (4.2.10: the way back is the marks as they are now)
        {
            if (auto it = undoTakes.find (piece.id); it != undoTakes.end()) { UndoPiece m; m.kind = UndoKind::takeMarks; m.id = piece.id; m.marks = it->second.marks; back.pieces.push_back (std::move (m)); }
            if (auto* w = findTakeWindow (piece.id)) putMarks (*w, piece.marks);
            continue;
        }
        else if (piece.kind == UndoKind::edit) { auto it = undoEdits.find (piece.id); if (it != undoEdits.end()) { back.pieces.push_back (pieceOf (piece.kind, piece.id, it->second)); made = &it->second.made; } }
        else { UndoPiece m; m.kind = piece.kind; m.id = piece.id; m.text = undoMastering.text; back.pieces.push_back (m); }
        structural = restorePiece (*this, piece, liveTake, made) || structural;
        if (piece.kind == UndoKind::takeWindow) if (auto* w = findTakeWindow (piece.id)) putMarks (*w, piece.marks);      // (4.2.10: a take window comes back with its marks of then)
    }
    to.push_back (std::move (back));
    if (structural) structureChanged(); else changed();           // (a structure change rebuilds the main window's strips, the mixer windows and the engine's plan: only when an edit came back)
    undoPending = false;
    for (auto& piece : step.pieces)                        // the snapshots follow (what was just put back is the state as of now)
    {
        if (piece.kind == UndoKind::takeWindow || piece.kind == UndoKind::takeMarks) { if (auto* w = findTakeWindow (piece.id)) undoTakes[piece.id] = snapOf (*w); }
        else if (piece.kind == UndoKind::edit) { if (auto* e = findEdit (piece.id)) undoEdits[piece.id] = snapOf (*e); }
        else undoMastering = masteringSnap();
    }
    return true;
}

bool Project::saveAs (const juce::File& f, juce::String& error)
{
    projectFile = f;
    return save (error);
}

bool Project::save (juce::String& error, bool quick)
{
    if (projectFile == juce::File()) { error = "No project file chosen"; return false; }
    if (settleBackgroundSaves) settleBackgroundSaves();   // (in order: what was handed to the saver's thread is written first, and its result known)
    auto job = prepareSave (quick);
    bool windowsFailed = false;
    if (writeSave (*job, error, &windowsFailed)) return true;
    saveFailed (*job);
    if (! windowsFailed) return false;
    // A window file could not be written: the project is written whole instead, the windows inside the project file (it opens the same way).
    quickPluginState = quick;
    const var whole = toVar (true);
    quickPluginState = false;
    juce::String e2;
    if (! filesync::replaceTextSafely (projectFile, juce::JSON::toString (whole, false), true, &e2)) { if (e2.isNotEmpty()) error = e2; return false; }
    dirty = false;
    tidyWindowFiles (oldWindowFiles, projectFolder());
    error.clear();
    return true;
}

juce::String Project::alignOwnerFor (bool isEdit, const juce::Uuid& id) const
{
    if (! isEdit) return id.toString();
    const auto own = id.toString();
    if (const auto* s = alignSetOf (own); s != nullptr && (s->measured() || s->hasDelays())) return own;     // measured on the edit itself (in post)
    // the take window most of the edit's audio comes from (each piece knows its window)
    const EditDef* e = nullptr;
    for (auto& ep : edits) if (ep->id == id) e = ep.get();
    if (e == nullptr) return own;
    std::map<juce::String, juce::int64> weight;
    for (auto& r : e->regions) if (! r.windowId.isNull()) weight[r.windowId.toString()] += r.length();
    if (weight.empty() && ! e->windowId.isNull()) return e->windowId.toString();
    juce::String best; juce::int64 bestW = -1;
    for (auto& [w, n] : weight) if (n > bestW) { bestW = n; best = w; }
    return best.isNotEmpty() ? best : own;
}

std::unique_ptr<Project> Project::cloneForRender (double sampleRate, int maxBlock, const std::vector<juce::Uuid>& onlyMixers, MixChoice mix) const
{
    auto c = std::make_unique<Project>();
    c->insertFactory = insertFactory;                      // the copy gets its own plug-in instances, built from the saved state of the live ones
    // 3.39.0: ... except the plug-ins that join the live Dolby Atmos mix by themselves: only one Dolby Atmos Composer can run on a computer, and a copy of a
    // Beam (or of Spacelab, while a Composer is in the project) would join the live Atmos mix for as long as the render ran. They are left out of the
    // copy (their slots pass the sound through); pluginsMissingFrom does not count them.
    if (insertFactory)
        c->insertFactory = [f = insertFactory, composer = hasAtmosComposer()] (const juce::String& desc, const juce::String& state) -> std::unique_ptr<InsertProcessor>
        {
            const auto k = atmosLinkOf (desc);
            if (k == AtmosLink::Composer || k == AtmosLink::Beam || (k == AtmosLink::Spacelab && composer)) return nullptr;
            return f (desc, state);
        };
    c->restoreSampleRate = sampleRate; c->restoreBlock = maxBlock;
    {
        g_renderOnlyMixers = &onlyMixers;                 // (3.45.1: the plug-ins of the other mixers are not started - a render never runs those mixers)
        g_mixChoice = mix;                                // (4.3.0: which of an Edit mixer's two mixes the copy holds)
        struct Reset { ~Reset() { g_renderOnlyMixers = nullptr; g_mixChoice = MixChoice::AsLoaded; } } reset;
        c->fromVar (toVar());
    }
    c->projectFile = projectFile;
    return c;
}

juce::StringArray Project::pluginsMissingFrom (const Project& copy, const juce::Uuid& mixerId) const
{
    juce::StringArray out;
    const MixerState* live = nullptr; const MixerState* other = nullptr;
    for (auto& m : mixers) if (m->id == mixerId) live = m.get();
    for (auto& m : copy.mixers) if (m->id == mixerId) other = m.get();
    if (live == nullptr) return out;
    const bool composer = hasAtmosComposer();
    auto leftOut = [composer] (const juce::String& d) { const auto k = atmosLinkOf (d); return k == AtmosLink::Composer || k == AtmosLink::Beam || (k == AtmosLink::Spacelab && composer); };
    const int count = kNumSlots + (postFaderSlots ? 1 : 0);        // (3.40.0: the post-fader slot counts while it is part of the sound)
    // 4.2.26: a mixer that is ASLEEP plays with the plug-ins its slots keep as saved, once it is woken - so for a render through it those are
    // the ones the copy must have. (Without this a plug-in that would not start in the copy went missing from the bounce without a word: none
    // of a sleeping mixer's is "running".) In a mixer that is awake a slot that keeps one as saved is one that could not be started, which the
    // mix plays without: not counted, as before.
    const bool asleep = live->asleep;
    auto compare = [&] (const InsertSlot* a, const InsertSlot* b, const juce::String& where)       // b null: the copy has no such strip at all
    {
        for (int i = 0; i < count; ++i)
        {
            const bool waits = asleep && ! a[i].isLoaded() && a[i].savedDescription.isNotEmpty();
            if (! a[i].isLoaded() && ! waits) continue;
            const auto desc = waits ? a[i].savedDescription : a[i].getProcessorUnsafe()->getDescription();
            if (! a[i].bypass.get() && (b == nullptr || ! b[i].isLoaded())
                && desc.isNotEmpty()                                                              // (one with no description is not saved and not re-created: nothing was asked for)
                && ! leftOut (desc))                                                              // (3.39.0: an Atmos link, left out on purpose: see cloneForRender)
                out.add ((waits ? (a[i].savedName.isNotEmpty() ? a[i].savedName : juce::String ("A plug-in")) : a[i].getName()) + " on " + where);
        }
    };
    for (auto& s : live->stripPool)
    {
        const StripState* o = nullptr;
        if (other != nullptr) for (auto& c : other->stripPool) if (c->trackId == s->trackId) o = c.get();
        juce::String nm = "a track";
        for (auto& t : tracks) if (t.id == s->trackId) nm = t.name;
        compare (s->slots, o != nullptr ? o->slots : nullptr, nm);
    }
    for (auto& b : live->busPool)
    {
        const BusState* o = nullptr;
        if (other != nullptr) for (auto& c : other->busPool) if (c->busId == b->busId) o = c.get();
        juce::String nm = "a bus";
        for (auto& d : buses) if (d.id == b->busId) nm = d.name;
        compare (b->slots, o != nullptr ? o->slots : nullptr, nm);
    }
    return out;
}

int Project::waitingPlugins (const MixerState& m) const
{
    int n = 0;
    auto in = [&n] (const InsertSlot* slots, int count) { for (int i = 0; i < count; ++i) if (! slots[i].isLoaded() && slots[i].savedDescription.isNotEmpty()) ++n; };
    for (auto& st : m.stripPool) { in (st->slots, kChanSlots); for (auto& sd : st->sends.pool) in (sd->slots, kSendSlots); }
    for (auto& bs : m.busPool)   { in (bs->slots, kChanSlots); for (auto& sd : bs->sends.pool) in (sd->slots, kSendSlots); }
    return n;
}

Project::Woken Project::wakeMixer (MixerState& m)
{
    Woken w;
    if (! m.asleep) return w;
    // whether the mixer is as it was last kept: it still is afterwards (a plug-in that runs is hashed by its parameters, one kept as saved by its
    // settings as saved - mixKeepHash - so the hash moves though nothing of the mix did)
    const auto kt = kept.find (m.id);
    const bool asKept = kt != kept.end() && kt->second.mixHash == mixKeepHash (m, &kt->second.mixParts);
    const double sr = restoreSampleRate > 0.0 ? restoreSampleRate : 48000.0;
    const int blk = restoreBlock > 0 ? restoreBlock : 512;
    auto start = [&] (InsertSlot* slots, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            auto& s = slots[i];
            if (s.isLoaded() || s.savedDescription.isEmpty()) continue;
            const auto desc = s.savedDescription, state = s.savedState, name = s.savedName;      // (copies: set() forgets the slot's own)
            std::unique_ptr<InsertProcessor> p;
            if (insertFactory) p = insertFactory (desc, state);
            if (p != nullptr && s.set (std::move (p), sr, blk, 2)) { ++w.started; continue; }
            s.savedDescription = desc; s.savedState = state; s.savedName = name;                  // not started (or the slot was busy): kept as saved, "not loaded"
            ++w.failed;
        }
    };
    for (auto& st : m.stripPool) { start (st->slots, kChanSlots); for (auto& sd : st->sends.pool) start (sd->slots, kSendSlots); }
    for (auto& bs : m.busPool)   { start (bs->slots, kChanSlots); for (auto& sd : bs->sends.pool) start (sd->slots, kSendSlots); }
    m.asleep = false;
    if (asKept) kt->second.mixHash = mixKeepHash (m, &kt->second.mixParts);
    return w;
}

juce::StringArray Project::repairInterruptedRecordings()
{
    juce::StringArray report;
    size_t total = 0, done = 0;
    for (auto& w : takeWindows) total += w->groups.size();
    const auto inside = projectFolder();
    for (auto& w : takeWindows)
        for (auto& g : w->groups)
        {
            if ((done++ % 32) == 0) reportLoad ("Checking the recordings (" + String ((int) done) + " of " + String ((int) total) + " takes)", total > 0 ? (double) done / (double) total : 1.0);
            const double tTake = juce::Time::getMillisecondCounterHiRes();
            struct SlowTake                                                    // (3.17.0: a take that takes over half a second is named in the opening log)
            {
                const Project& p; const TakeWindowDef& w; const TakeGroup& g; double t0;
                ~SlowTake()
                {
                    const double ms = juce::Time::getMillisecondCounterHiRes() - t0;
                    if (ms >= 500.0 && p.slowTakeLog) p.slowTakeLog ("checking take " + w.displayName (g) + " of " + w.name + " took " + String (ms / 1000.0, 1) + " s");
                }
            } slowTake { *this, *w, g, tTake };
            // A take that was still recording when the program stopped was saved with length 0. A finished take only needs a look if one of its files is
            // shorter than its length says (the computer lost power before everything reached the disk). Asking for a file's size is quick; opening
            // thousands of files one by one is what made big projects slow to open. A take found whole once is marked verified and saved so: the next
            // open does not ask the disk about it at all (3000 takes of 20 files were 60,000 questions, half a second even on a quick drive) - unless the
            // project has moved or been copied since (filesMoved), when every take is looked at again.
            bool look = g.lengthSamples <= 0;
            if (! look && g.verified && ! filesMoved) continue;
            bool allThere = true;
            for (size_t i = 0; ! look && i < g.files.size(); ++i)
            {
                const auto& f = g.files[i];
                if (! f.file.hasFileExtension ("wav;wave;bwf")) continue;                     // (only WAV files can be mended)
                const auto size = f.file.getSize();
                if (size <= 0) { allThere = false; continue; }                                 // missing: nothing to mend (and not verified: it may come back)
                const int bytes = (inside != juce::File() && f.file.isAChildOf (inside)) ? 3 : 2;  // Fermata writes 24-bit; a linked original may be 16-bit
                if (size < 44 + g.lengthSamples * (juce::int64) juce::jmax (1, f.numChannels) * bytes) look = true;
            }
            if (! look) { if (allThere && ! g.files.empty() && ! g.verified) { g.verified = true; markDirty(); } continue; }
            bool mended = false; juce::int64 longest = 0;
            const bool wasRecording = g.lengthSamples <= 0;                                // (saved so when Record was pressed; Stop writes the length)
            for (auto& f : g.files)
            {
                if (! f.file.existsAsFile()) continue;
                const bool ours = inside != juce::File() && f.file.isAChildOf (inside);
                const auto r = wavrepair::inspect (f.file, true, wasRecording && ours);
                if (! r.ok) continue;
                if (r.wasBroken) mended = true;
                longest = juce::jmax (longest, r.frames);
            }
            // a take that was recorded when the program stopped was saved with length 0; a mended one is given the length of what was kept
            if (longest > 0 && (mended || g.lengthSamples == 0) && g.lengthSamples != longest)
            {
                g.lengthSamples = longest; mended = true;
            }
            if (longest > 0 && g.verified == mended) { g.verified = ! mended; markDirty(); }          // looked at and whole: verified; mended: looked at again next time
            if (mended)
            {
                const double secs = g.sampleRate > 0 ? (double) longest / g.sampleRate : 0.0;
                const int h = (int) (secs / 3600.0), m = (int) std::fmod (secs / 60.0, 60.0), sec = (int) std::fmod (secs, 60.0);
                report.add (w->name + " - take " + w->displayName (g) + ":  " + juce::String::formatted ("%d:%02d:%02d", h, m, sec) + " of audio kept");
            }
        }
    if (! report.isEmpty()) markDirty();
    return report;
}

bool Project::load (const juce::File& f, juce::String& error)
{
    if (settleBackgroundSaves) settleBackgroundSaves();   // (the project that is open may still be being written)
    const int bouncedMappedBefore = bouncedNameCache().mapped.load();
    juce::var v;
    reportLoad ("Reading the project file", 0.02);
    const auto t0 = juce::Time::getMillisecondCounterHiRes(); double tMain = 0.0, tWindows = 0.0, tSetup = 0.0, tHashes = 0.0;
    // A damaged (or missing) project file: the save before it is in <name>.fermata.bak and is used instead
    const int read = filesync::readJsonWithBackup (f, v, [] (const juce::var& x) { return x.isObject(); }, ! readOnlyLoads);
    tMain = juce::Time::getMillisecondCounterHiRes() - t0;
    readingFrom = f.getParentDirectory();
    // (a file that reads as an object but is not a Fermata project - some other program's .json renamed, say - is turned away here, before anything of
    // the open project is touched; fromVar checks the same thing again)
    bool ok = read > 0 && isProjectFormat (v["format"].toString());
    // The lists of window files are the open project's until the new one has been read whole: a load that fails after this point puts them back
    // (with the other file's lists in place, the next save of the project that stayed open would write every window under a new "(2)" name and
    // list the other project's missing windows as its own).
    const auto keptWindowFiles = windowFiles; const auto keptMissing = missingWindowRefs; const auto keptNotes = loadNotes; const auto keptOld = oldWindowFiles;
    if (ok) { windowFiles.clear(); missingWindowRefs.clear(); loadNotes.clear(); oldWindowFiles.clear(); }    // (only once the file has been read: a failed Open leaves the open project's files list alone)
    if (read == 2)
        loadNotes.add ("The project file " + f.getFileName() + " could not be read, so the save before it (" + filesync::backupOf (f).getFileName() + ") was used. "
                       "Anything changed after that save is not in the project. The unreadable file was kept as " + filesync::damagedCopyOf (f).getFileName() + ".");
    if (ok)
    {
        const bool oldStyle = ! v.hasProperty ("takeWindowFiles") && ! v.hasProperty ("editFiles")
                              && ((v["takeWindows"].isArray() && v["takeWindows"].size() > 0) || (v["edits"].isArray() && v["edits"].size() > 0));
        if (oldStyle && ! readOnlyLoads)                   // a project from before window files: keep the old file as it was, once
        {
            auto bak = f.getSiblingFile (f.getFileName() + ".before-window-files");
            if (! bak.exists()) f.copyFileTo (bak);
        }
        const auto t1 = juce::Time::getMillisecondCounterHiRes();
        mergeWindowFiles (v);
        tWindows = juce::Time::getMillisecondCounterHiRes() - t1;
        reportLoad ("Setting up the tracks, mixers and plug-ins", -1.0);
        const auto t2 = juce::Time::getMillisecondCounterHiRes();
        ok = fromVar (v);
        tSetup = juce::Time::getMillisecondCounterHiRes() - t2;
        if (ok && cueEnd() == 0)                           // the processing mixer's file is missing: start a fresh one (the missing file stays listed only if it is not replaced)
        {
            auto m = std::make_unique<MixerState>(); m->name = "Processing mixer";
            mixers.insert (mixers.begin(), std::move (m));
            syncMixers(); syncEditMixers();
            missingWindowRefs.erase (std::remove_if (missingWindowRefs.begin(), missingWindowRefs.end(), [] (const var& r) { return r["kind"].toString() == "mixer"; }), missingWindowRefs.end());
            loadNotes.add ("A new, empty processing mixer was made. Put the missing mixer file back and open the project again to get the old one.");
        }
    }
    readingFrom = juce::File();
    if (! ok)
    {
        windowFiles = keptWindowFiles; missingWindowRefs = keptMissing; loadNotes = keptNotes; oldWindowFiles = keptOld;     // (the open project's again: see above)
        error = read == 0 && ! f.existsAsFile() && ! filesync::backupOf (f).existsAsFile() ? "The file does not exist: " + f.getFullPathName()
              : "Not a valid Fermata project file: " + f.getFileName();
        return false;
    }
    projectFile = f;
    {   // 4.1.0: the export folders typed into the Exports window, when they were inside "Bounced Media" and that is "_Bounced Media" now
        bool mapped = false;
        for (auto* path : { &mastering.vm.folder, &mastering.vm.formFolder, &mastering.ddp.folder, &mastering.atmos.folder })
            if (const auto now = mapOldBouncedPath (*path); now != *path) { *path = now; mapped = true; }
        if (mapped) { filesMoved = true; markDirty(); }
    }
    restoreSavedComments();
    recoverTakeNotes();                              // (3.53.0; before the application mends the take's files and gives it its length)
    const auto t3 = juce::Time::getMillisecondCounterHiRes();
    quickPluginState = true; refreshWindowFileHashes(); quickPluginState = false;      // (the plug-ins' states as just loaded, not asked for again)
    if (bouncedNameCache().mapped.load() != bouncedMappedBefore)      // 4.1.0: files were found in "_Bounced Media" that the window files say are in "Bounced Media":
    {                                                                 // every window file is written again at the next save, with where its files are now
        // 4.2.3 (found on 7 December 2026, from a freeze report: a project copied to another drive took 15 s to open, and would have every time): and
        // files found inside the project's folder but not where they were saved - the project was moved or copied. Its window files were read and
        // their hashes set to what is in memory (the files' new places), so no save wrote them again, and every opening asked the disc about every
        // file, three times over. An edit's files count too (filesMoved was set for the takes' only).
        for (auto& kv : windowFiles) kv.second.hash = {};
        filesMoved = true;
        markDirty();
    }
    tHashes = juce::Time::getMillisecondCounterHiRes() - t3;
    juce::Logger::writeToLog ("Project read in " + String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t0)) + " ms: project file " + String (juce::roundToInt (tMain))
                              + " ms, " + String ((int) windowFiles.size()) + " window files " + String (juce::roundToInt (tWindows)) + " ms, set up " + String (juce::roundToInt (tSetup))
                              + " ms, file hashes " + String (juce::roundToInt (tHashes)) + " ms");
    return true;
}

// ------------------------------------------------------------------------------------------------ window files
namespace
{
const char* const kEditFormat = "Fermata edit";
const char* const kTakeFormat = "Fermata take window";
const char* const kMixerFormat = "Fermata mixer";

/** Calls f for every audio file the takes and edits use. */
template <typename F> void forEachAudioFile (std::vector<std::unique_ptr<TakeWindowDef>>& tws, std::vector<std::unique_ptr<EditDef>>& eds, F&& f)
{
    for (auto& w : tws)
        for (auto& g : w->groups)
        {
            for (auto& tf : g.files) f (tf.file);
            for (auto& wp : g.waiting) for (auto& wf : wp.files) f (wf);
        }
    for (auto& e : eds)
        withVersions (*e, [&] (EditDef& ed)                             // (3.42.0: the frozen versions' pieces too - they play and are put back)
        {
            auto doRegion = [&] (EditRegion& r)
            {
                for (auto& rf : r.files) { f (rf.file); for (auto& b : rf.before) f (b.file); }     // (3.76.0: and what each track played before its fixes)
                for (auto& wf : r.waiting.files) f (wf);
            };
            for (auto& r : ed.regions) doRegion (r);
            for (auto& r : ed.overdubs) doRegion (r);
            for (auto& sg : ed.specGains) for (auto& gf : sg.files) f (gf);                        // (3.76.0: the gain boxes' own note of their files)
            if (ed.guide.active()) f (ed.guide.file);                   // (the visual guide's clip: found again by a relink like the rest)
        });
}

/** A fingerprint of what a window file would hold, worked out from the data itself (quicker than writing all of it out as text first). Only used to
    tell whether a window changed since it was last written, so an unchanged take window with thousands of takes costs almost nothing to save. */
void fingerprint (const var& v, juce::uint64& h)
{
    auto mix = [&h] (juce::uint64 x) { h ^= x + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2); };
    if (v.isVoid() || v.isUndefined()) { mix (1); return; }
    if (v.isBool())   { mix ((bool) v ? 3 : 2); return; }
    if (v.isInt() || v.isInt64()) { mix (4); mix ((juce::uint64) (juce::int64) v); return; }
    if (v.isDouble()) { const double d = (double) v; juce::uint64 b = 0; std::memcpy (&b, &d, sizeof (b)); mix (5); mix (b); return; }
    if (v.isString()) { mix (6); mix ((juce::uint64) v.toString().hashCode64()); return; }
    if (auto* a = v.getArray())
    {
        mix (7); mix ((juce::uint64) a->size());
        for (auto& x : *a) fingerprint (x, h);
        return;
    }
    if (auto* o = v.getDynamicObject())
    {
        mix (8); mix ((juce::uint64) o->getProperties().size());
        for (auto& p : o->getProperties()) { mix ((juce::uint64) p.name.toString().hashCode64()); fingerprint (p.value, h); }
        return;
    }
    mix (9); mix ((juce::uint64) v.toString().hashCode64());
}
String fingerprintOf (const var& v) { juce::uint64 h = 1469598103934665603ull; fingerprint (v, h); return String::toHexString ((juce::int64) h); }

/** Which of the 'wanted' ids (track ids) are used anywhere in v: as a value, as a name, or after a "kind:" prefix. */
void findIds (const var& v, const std::set<String>& wanted, std::set<String>& found)
{
    if (v.isString())
    {
        const auto t = v.toString();
        if (wanted.count (t) > 0) found.insert (t);
        else if (t.containsChar (':')) { const auto tail = t.fromLastOccurrenceOf (":", false, false); if (wanted.count (tail) > 0) found.insert (tail); }
        return;
    }
    if (auto* a = v.getArray()) { for (auto& x : *a) findIds (x, wanted, found); return; }
    if (auto* o = v.getDynamicObject())
        for (auto& p : o->getProperties())
        {
            const auto nm = p.name.toString();
            if (wanted.count (nm) > 0) found.insert (nm);
            findIds (p.value, wanted, found);
        }
}

void collectIds (const var& o, std::vector<String>& out, const char* arrayKey)
{
    if (auto* a = o[arrayKey].getArray()) for (auto& x : *a) { auto i = x["id"].toString(); if (i.isNotEmpty()) out.push_back (i); }
}
}

// ---- 3.19.0: what the person last kept of each window ---------------------------------------------------------------------------------------
MixerState* Project::mixerById (const juce::Uuid& id) const { for (auto& m : mixers) if (m->id == id) return m.get(); return nullptr; }

juce::String Project::mixKeepHash (const MixerState& m, const std::set<juce::String>* only, std::set<juce::String>* partsOut) const
{
    // what playback moves by itself: every value an automation lane of an edit writes into THIS mixer (a lane finds its mixer as automationPlanFor does)
    std::set<std::pair<juce::String, juce::String>> automated;
    for (auto& e : edits)
        for (auto& lane : e->lanes)
        {
            if (lane.pts.empty()) continue;
            const MixerState* to = lane.mixerId.isNull() ? mixerOfEdit (e->id) : mixerById (lane.mixerId);
            if (to == nullptr && lane.mixerId.isNull() && ! mixers.empty()) to = mixers.front().get();
            if (to == &m) automated.insert ({ lane.trackId.toString(), lane.param });
        }
    auto isAuto = [&automated] (const juce::Uuid& owner, const juce::String& param) { return automated.count ({ owner.toString(), param }) != 0; };
    auto value = [&isAuto] (const juce::Uuid& owner, const juce::String& param, const var& v) { return isAuto (owner, param) ? var ("automated") : v; };
    auto take = [only, partsOut] (const juce::String& part) { if (partsOut != nullptr) partsOut->insert (part); return only == nullptr || only->count (part) != 0; };
    auto slotsOf = [&] (const juce::Uuid& owner, const InsertSlot* slots, int count, bool laneable)
    {
        juce::Array<var> arr;
        for (int i = 0; i < count; ++i)
        {
            var o = obj();
            put (o, "bypass", slots[i].bypass.get());
            if (auto* p = slots[i].getProcessorUnsafe())
            {
                put (o, "desc", p->getDescription());
                juce::Array<var> ps;                      // its settings, as its automatable parameters (never its saved state: see above)
                for (int k = 0; k < p->numParams(); ++k)
                    if (p->paramAutomatable (k))
                    {
                        const var v (juce::roundToInt (p->getParamNorm (k) * 10000.0f));
                        ps.add (laneable ? value (owner, autoparam::plugin (i, k), v) : v);
                    }
                put (o, "params", ps);
            }
            else { put (o, "desc", slots[i].savedDescription); put (o, "state", slots[i].savedState); }     // (one that could not be loaded: kept as it was saved)
            arr.add (o);
        }
        return var (arr);
    };
    auto sendsOf = [&] (const juce::Uuid& owner, const SendList& l)
    {
        juce::Array<var> arr;
        for (auto& sd : l.pool)
        {
            bool hasInserts = false;
            for (auto& sl : sd->slots) hasInserts = hasInserts || sl.mightBeLoaded() || sl.savedDescription.isNotEmpty();
            if (! sd->active() && ! hasInserts && ! isAuto (owner, autoparam::send (sd->dest))) continue;     // (as saving: a send that is off is no send)
            var o = obj();
            put (o, "dest", sd->dest.toString()); put (o, "gainDb", value (owner, autoparam::send (sd->dest), sd->gainDb.get()));
            put (o, "pre", sd->pre.get()); put (o, "followMute", sd->followMute.get()); put (o, "mute", sd->mute.get());
            put (o, "slots", slotsOf (owner, sd->slots, kSendSlots, false));
            arr.add (o);
        }
        return var (arr);
    };
    auto lowCutOf = [] (const LowCut& lc) { var o = obj(); put (o, "on", lc.on.get()); put (o, "hz", lc.hz.get()); put (o, "slope", lc.slope.load()); put (o, "linear", lc.linear.get()); return o; };

    juce::Array<var> strips, bs, vs;
    for (auto& t : tracks)
    {
        const StripState* st = nullptr;
        for (auto& p : m.stripPool) if (p->trackId == t.id) st = p.get();
        if (st == nullptr || ! take ("t:" + t.id.toString())) continue;
        var o = obj();
        put (o, "track", t.id.toString());
        put (o, "gainDb", value (t.id, autoparam::fader, st->gainDb.get())); put (o, "inGainDb", value (t.id, autoparam::gain, st->inGainDb.get()));
        put (o, "pan", value (t.id, autoparam::pan, st->pan.get())); put (o, "panL", st->panL.get()); put (o, "panR", st->panR.get());
        put (o, "mute", st->mute.get()); put (o, "solo", st->solo.get()); put (o, "outOn", st->outOn.get()); put (o, "outDest", st->outDest.toString());
        put (o, "vcaMask", (juce::int64) st->vcaMask.load());
        put (o, "sends", sendsOf (t.id, st->sends)); put (o, "slots", slotsOf (t.id, st->slots, slotInUse (st->slots[kPostSlot]) ? kChanSlots : kNumSlots, true)); put (o, "lowCut", lowCutOf (st->lowCut));
        if (st->polarity.get()) put (o, "polarity", true);          // (only when on: the kept mixers of older versions still match)
        strips.add (o);
    }
    for (auto& f : buses)
    {
        const BusState* b = nullptr;
        for (auto& p : m.busPool) if (p->busId == f.id) b = p.get();
        if (b == nullptr || ! take ("b:" + f.id.toString())) continue;
        var o = obj();
        put (o, "bus", f.id.toString());
        put (o, "gainDb", value (f.id, autoparam::fader, b->gainDb.get())); put (o, "inGainDb", value (f.id, autoparam::gain, b->inGainDb.get()));
        put (o, "pan", value (f.id, autoparam::pan, b->pan.get()));
        put (o, "mute", b->mute.get()); put (o, "solo", b->solo.get()); put (o, "outOn", b->outOn.get()); put (o, "outDest", b->outDest.toString());
        put (o, "vcaMask", (juce::int64) b->vcaMask.load());
        put (o, "sends", sendsOf (f.id, b->sends)); put (o, "slots", slotsOf (f.id, b->slots, slotInUse (b->slots[kPostSlot]) ? kChanSlots : kNumSlots, true)); put (o, "lowCut", lowCutOf (b->lowCut));     // (3.40.0: the post-fader slot only when it holds something: the kept mixers of older versions still match)
        if (b->polarity.get()) put (o, "polarity", true);
        bs.add (o);
    }
    for (auto& d : vcas)
    {
        if (! take ("v:" + d.id.toString())) continue;
        const auto& vc = m.vcas[juce::jlimit (0, kMaxVcas - 1, d.number - 1)];
        var o = obj();
        put (o, "vca", d.id.toString()); put (o, "gainDb", value (d.id, autoparam::fader, vc.gainDb.get())); put (o, "mute", vc.mute.get()); put (o, "solo", vc.solo.get());
        put (o, "shown", (m.vcaShown.load() & (1u << juce::jlimit (0, kMaxVcas - 1, d.number - 1))) != 0);
        vs.add (o);
    }
    var root = obj(); put (root, "strips", strips); put (root, "buses", bs); put (root, "vcas", vs);
    return fingerprintOf (root);
}

Project::KeptWindow Project::keptMixer (const MixerState& m) const
{
    KeptWindow k;
    quickPluginState = true;                              // (the plug-ins' states as last fetched - by the save just made, or as loaded - not asked for again)
    k.mix = mixSnapshot (m, true);
    quickPluginState = false;
    k.mixHash = mixKeepHash (m, nullptr, &k.mixParts);
    return k;
}

void Project::keepAllWindows()
{
    std::map<juce::Uuid, KeptWindow> next;
    for (auto& w : takeWindows) { KeptWindow k; k.snap = snapOf (*w); next[w->id] = std::move (k); }
    for (auto& e : edits)       { KeptWindow k; k.snap = snapOf (*e); next[e->id] = std::move (k); }
    for (auto& m : mixers)      next[m->id] = keptMixer (*m);
    kept = std::move (next);                              // (a window gone since is forgotten with it)
}

bool Project::keepWindow (const juce::Uuid& id)
{
    if (auto* w = findTakeWindow (id)) { KeptWindow k; k.snap = snapOf (*w); kept[id] = std::move (k); return true; }
    if (auto* e = findEdit (id))       { KeptWindow k; k.snap = snapOf (*e); kept[id] = std::move (k); return true; }
    if (auto* m = mixerById (id))      { kept[id] = keptMixer (*m); return true; }
    return false;
}

std::vector<Project::ChangedWindow> Project::windowsChangedSinceKept() const
{
    std::vector<ChangedWindow> out;
    for (auto& w : takeWindows) { auto it = kept.find (w->id); if (it != kept.end() && it->second.snap.hash != undoHash (*w)) out.push_back ({ "take", w->name, w->id }); }
    for (auto& e : edits)       { auto it = kept.find (e->id); if (it != kept.end() && it->second.snap.hash != undoHash (*e)) out.push_back ({ "edit", e->name, e->id }); }
    for (auto& m : mixers)      { auto it = kept.find (m->id); if (it != kept.end() && it->second.mixHash != mixKeepHash (*m, &it->second.mixParts)) out.push_back ({ "mixer", m->name, m->id }); }
    return out;
}

bool Project::revertWindowToKept (const juce::Uuid& id, const juce::Uuid& liveTake, double sampleRate, int maxBlock)
{
    auto it = kept.find (id);
    if (it == kept.end()) return false;
    const auto& k = it->second;
    // A take window or an edit is put back the way undo puts a step back (restorePiece: the view stays, takes recorded since stay); the change is
    // an undo step of its own (the pending changes are ticked into a step first, then the revert makes the next one), so Ctrl+Z brings the work
    // back. What the window is now - the kept state plus the recordings since - becomes its kept state, so it is not listed as changed again.
    if (auto* w = findTakeWindow (id))
    {
        if (k.snap.takeCopy == nullptr) return false;
        undoTick (false, true);
        restorePiece (*this, pieceOf (UndoKind::takeWindow, id, k.snap), liveTake);
        changed(); undoTick (false, true);
        it->second.snap = snapOf (*w);
        return true;
    }
    if (auto* e = findEdit (id))
    {
        if (k.snap.editCopy == nullptr) return false;
        undoTick (false, true);
        const bool structural = restorePiece (*this, pieceOf (UndoKind::edit, id, k.snap), liveTake);
        if (structural) structureChanged(); else changed();
        undoTick (false, true);
        it->second.snap = snapOf (*e);
        return true;
    }
    if (auto* m = mixerById (id))
    {
        if (! k.mix.isObject()) return false;
        const auto parts = k.mixParts;
        MixParts all; all.clearEmptySlots = true;                     // (3.27.1: a plug-in added since it was kept goes too - the kept mixer had that slot empty)
        applyMix (*m, k.mix, sampleRate, maxBlock, all);              // (a mixer is not part of the undo history)
        it->second.mixHash = mixKeepHash (*m, &parts);               // (as it is now: back where it was kept)
        return true;
    }
    return false;
}

String Project::takeFileHash (const TakeWindowDef& w, const String& tracksHash) const
{
    return tracksHash + "-" + String::toHexString ((juce::int64) saveHash (w));
}

String Project::editFileHash (const EditDef& e, const String& tracksHash, const var& rootMixers, var* mixerOut, String* mixerHashOut) const
{
    String mixerHash;                                      // (the mixers' vars come from root: built once per save, the plug-ins asked for their state once)
    if (auto* ma = rootMixers.getArray())
        for (auto& mv : *ma)
            if (mv["editId"].toString() == e.id.toString()) { mixerHash = fingerprintOf (mv); if (mixerOut != nullptr) *mixerOut = mv; break; }
    if (mixerHashOut != nullptr) *mixerHashOut = mixerHash;
    return tracksHash + "-" + String::toHexString ((juce::int64) saveHash (e)) + "-" + mixerHash;
}

namespace
{
/** 3.82.0: the hash of an Edit's mixer file - the mixer, and the tracks and buses the file lists beside it. */
String editMixerFileHash (const String& tracksHash, const String& busesHash, const String& mixerHash) { return tracksHash + "-" + busesHash + "-" + mixerHash; }
}

void Project::refreshWindowFileHashes()
{
    // after a project is read: what is in memory is what the files hold, so the hashes are set to it and the first save writes only what changes
    var root = toVar (false);
    const auto tracksHash = fingerprintOf (root["tracks"]);
    for (auto& w : takeWindows) { auto it = windowFiles.find (w->id.toString()); if (it != windowFiles.end()) it->second.hash = takeFileHash (*w, tracksHash); }
    const auto busesHash = fingerprintOf (root["buses"]);
    const auto base = projectFolder();
    for (auto& e : edits)
    {
        var mixer; String mixerHash;
        const auto hash = editFileHash (*e, tracksHash, root["mixers"], &mixer, &mixerHash);
        if (auto it = windowFiles.find (e->id.toString()); it != windowFiles.end()) it->second.hash = hash;
        if (! mixer.isObject()) continue;
        // 3.82.0: the Edit's mixer has a file of its own too. In step when the project file listed it with the fingerprint the mixer has now
        // (the project file is written last in a save, after the Edit's file and after the mixer's: what it lists was written). Otherwise the
        // file is taken as this mixer's but with no hash, and writeEditMixerFiles (or the next save) writes it.
        const auto mid = mixer["id"].toString();
        auto rd = editMixerFilesRead.find (mid);
        if (rd != editMixerFilesRead.end() && rd->second.rel.isNotEmpty() && base.getChildFile (rd->second.rel).existsAsFile())
            windowFiles[mid] = { rd->second.rel, rd->second.print == mixerHash ? editMixerFileHash (tracksHash, busesHash, mixerHash) : String() };
        else
        {
            // not listed (a project from before 3.82.0, or saved since by an older program, which drops the list and leaves the files): a file
            // with the name this mixer's file would get is taken back when it holds this very mixer - it would otherwise be left beside a "(2)"
            const auto rel = "Mixer Windows/" + sanitiseForFile (mixer["name"].toString()) + ".fmmix";
            const auto f = base.getChildFile (rel);
            bool owned = ! f.existsAsFile();
            if (! owned) for (auto& kv : windowFiles) owned = owned || kv.second.rel.equalsIgnoreCase (rel);
            var fv;
            if (! owned && ! juce::JSON::parse (f.loadFileAsString(), fv).failed() && fv.isObject()
                && fv["format"].toString() == kMixerFormat && fv["mixer"]["id"].toString() == mid)
                windowFiles[mid] = { rel, {} };
        }
    }
    editMixerFilesRead.clear();
    if (! readOnlyLoads) writeEditMixerFiles (root);
}

void Project::writeEditMixerFiles (var& root)
{
    if (projectFile == juce::File() || ! projectFolder().isDirectory()) return;
    std::set<String> ids;                                  // the Edits' mixers
    if (auto* ma = root["mixers"].getArray()) for (auto& m : *ma) if (m["editId"].toString().isNotEmpty()) ids.insert (m["id"].toString());
    if (ids.empty()) return;
    // the plan a save would make, and of it only the Edits' mixer files that need writing (planWindowFiles changes nothing of the project)
    SaveJob job; job.projectFile = projectFile; job.folder = projectFolder();
    std::map<String, WindowFile> next; std::vector<OldWindowFile> old;
    planWindowFiles (root, job, next, old);
    juce::StringArray wrote; String error;
    for (auto& w : job.windows)
    {
        if (! w.mixerFile.isObject() || ids.count (w.id) == 0) continue;
        if (! filesync::replaceTextSafely (w.file, juce::JSON::toString (w.mixerFile, false), true, &error))
        { juce::Logger::writeToLog ("Mixer files: could not write " + w.file.getFullPathName() + " (" + error + "): the next save writes it"); continue; }
        // (a file under another name that this mixer had - the Edit was renamed by an older program - goes, as a save would have it)
        if (auto had = windowFiles.find (w.id); had != windowFiles.end() && ! had->second.rel.equalsIgnoreCase (next[w.id].rel))
        { auto of = job.folder.getChildFile (had->second.rel); filesync::backupOf (of).deleteFile(); of.deleteFile(); }
        windowFiles[w.id] = next[w.id];
        wrote.add (w.file.getFileName());
    }
    if (! wrote.isEmpty())
        juce::Logger::writeToLog ("Mixer files: " + String (wrote.size()) + " of the Edits' " + String ((int) ids.size()) + " mixers had no file of their own in step with the project; written now into Mixer Windows: " + wrote.joinIntoString (", "));
}

void Project::planWindowFiles (var& root, SaveJob& job, std::map<String, WindowFile>& next, std::vector<OldWindowFile>& old)
{
    next.clear(); old.clear();
    const auto folder = planFolder != juce::File() ? planFolder : projectFolder();      // (3.91.0: a backup save's files go to the backup folder)
    std::set<String> used;
    juce::Array<var> takeRefs, editRefs;
    std::set<String> editMixerIds;

    std::map<String, String> ownerOf;                      // the files the windows have (lower case) -> whose: another window's is never taken, whether it is on the disk yet or not
    for (auto& kv : windowFiles) ownerOf[kv.second.rel.toLowerCase()] = kv.first;
    // 3.46.1: nor the file of a window that could not be read when the project was opened (missingWindowRefs: the person is told to put it back) -
    // a new window of the same name used to take that very name while the file was away, so putting the file back meant writing over one of them
    for (auto& m : missingWindowRefs) if (const auto rel = m["file"].toString(); rel.isNotEmpty()) ownerOf[rel.replaceCharacter ('\\', '/').toLowerCase()] = m["id"].toString();
    auto place = [&] (const String& id, const String& nm, const String& sub, const String& ext)
    {
        const auto base = sanitiseForFile (nm);
        auto it = windowFiles.find (id);
        for (int n = 1; n < 10000; ++n)
        {
            const auto rel = sub + "/" + base + (n > 1 ? " (" + String (n) + ")" : String()) + ext;
            if (used.count (rel.toLowerCase()) > 0) continue;
            const bool ours = it != windowFiles.end() && it->second.rel.equalsIgnoreCase (rel);
            if (! ours)
            {
                if (auto o = ownerOf.find (rel.toLowerCase()); o != ownerOf.end() && o->second != id) continue;     // another window's file (perhaps not written yet)
                if (folder.getChildFile (rel).exists()) continue;       // never overwrite a file that is not this window's
            }
            used.insert (rel.toLowerCase());
            return rel;
        }
        return sub + "/" + id + ext;
    };

    job.tracks = root["tracks"];                           // (the tracks a window uses are written into its file, so another project can match them by name)
    if (auto* ta = job.tracks.getArray()) for (auto& t : *ta) { auto tid = t["id"].toString(); if (tid.isNotEmpty()) job.trackIds.insert (tid); }
    const auto tracksHash = fingerprintOf (job.tracks);    // (a renamed track is in every window's file: they are all written again)

    // A window's file is written only when the window changed: a hash of the window itself (saveHash: cheap, no text) with the tracks' and, for an
    // edit, its mixer's. An unchanged window is not even copied, which is what makes saving a project with thousands of takes quick. A changed one
    // is copied into the job (a millisecond or so): its text is made by writeSave, wherever that runs.
    auto consider = [&] (const String& id, const String& nm, const String& hash, const char* sub, const char* ext, juce::Array<var>& refs,
                         const std::function<void (SaveJob::Window&)>& fill)
    {
        const auto rel = place (id, nm, sub, ext);
        auto prev = windowFiles.find (id);
        const bool same = prev != windowFiles.end() && prev->second.rel == rel && prev->second.hash == hash && folder.getChildFile (rel).existsAsFile();
        if (! same) { SaveJob::Window w; w.file = folder.getChildFile (rel); w.id = id; fill (w); job.windows.push_back (std::move (w)); }
        next[id] = { rel, hash };
        var ref = obj(); put (ref, "id", id); put (ref, "name", nm); put (ref, "file", rel);
        refs.add (ref);
    };
    for (auto& w : takeWindows)
        consider (w->id.toString(), w->name, takeFileHash (*w, tracksHash), "Take Windows", ".fmtake", takeRefs,
                  [&] (SaveJob::Window& jw) { jw.take = std::make_shared<const TakeWindowDef> (*w); });
    struct EditMixer { var mixer; String hash; };
    std::vector<EditMixer> editMixers;
    for (auto& e : edits)
    {
        var mixer; String mixerHash;
        const auto hash = editFileHash (*e, tracksHash, root["mixers"], &mixer, &mixerHash);
        if (mixer.isObject()) { editMixerIds.insert (mixer["id"].toString()); editMixers.push_back ({ mixer, mixerHash }); }
        consider (e->id.toString(), e->name, hash, "Edit Windows", ".fmedit", editRefs,
                  [&] (SaveJob::Window& jw) { jw.edit = std::make_shared<const EditDef> (*e); jw.mixer = mixer; });
    }
    juce::Array<var> mixerRefs;
    if (auto* ma = root["mixers"].getArray())              // the mixers that are not an Edit's own (the processing mixer, the cue mixers)
        for (auto& m : *ma)
        {
            if (m["editId"].toString().isNotEmpty()) continue;
            var fr = obj();
            put (fr, "format", kMixerFormat); put (fr, "version", 1); put (fr, "mixer", m);
            put (fr, "tracks", root["tracks"]); put (fr, "buses", root["buses"]);       // (what the strips refer to: lets another project match them by name)
            consider (m["id"].toString(), m["name"].toString(), fingerprintOf (fr), "Mixer Windows", ".fmmix", mixerRefs, [&] (SaveJob::Window& jw) { jw.mixerFile = fr; });
        }
    // 3.82.0: every mixer in a file of its own - the Edits' mixers too. An Edit's file still holds its mixer (that is the one read: an older
    // program opens the project as it always did, an Edit's file still brings its mixer into another project, and an Edit and its mixer are
    // still written in one piece), and the same mixer is written here as a mixer file like the others, which "Import a mixer file" reads. They
    // are listed apart ("editMixerFiles": an older program would read "mixerFiles" as more mixers and have each of these twice), each with the
    // mixer's fingerprint, so the next opening knows the file is in step without reading it. Placed after the other mixers (which keep their
    // names) and, in job.windows, after the Edits' files: a save that stops between the two leaves an Edit's file newer than what the project
    // file lists, and the mixer's file is written again.
    juce::Array<var> editMixerRefs;
    if (! editMixers.empty())
    {
        const auto busesHash = fingerprintOf (root["buses"]);
        for (auto& em : editMixers)
        {
            var fr = obj();
            put (fr, "format", kMixerFormat); put (fr, "version", 1); put (fr, "mixer", em.mixer);
            put (fr, "tracks", root["tracks"]); put (fr, "buses", root["buses"]);
            consider (em.mixer["id"].toString(), em.mixer["name"].toString(), editMixerFileHash (tracksHash, busesHash, em.hash), "Mixer Windows", ".fmmix", editMixerRefs,
                      [&] (SaveJob::Window& jw) { jw.mixerFile = fr; });
            auto ref = editMixerRefs.getReference (editMixerRefs.size() - 1);
            put (ref, "print", em.hash); put (ref, "edit", em.mixer["editId"].toString());
        }
    }
    for (auto& m : missingWindowRefs)                      // files that could not be read: still listed
    {
        const auto k = m["kind"].toString();
        (k == "edit" ? editRefs : k == "mixer" ? mixerRefs : takeRefs).add (m);
    }

    // files of windows that are gone (or that moved to a new name): tidied away once the project file is written
    for (auto& kv : windowFiles)
    {
        auto it = next.find (kv.first);
        if (it != next.end() && it->second.rel.equalsIgnoreCase (kv.second.rel)) continue;
        old.push_back ({ folder.getChildFile (kv.second.rel), it != next.end() });
    }

    juce::Array<var> keepMixers;
    if (auto* ma = root["mixers"].getArray()) for (auto& m : *ma) if (m["editId"].toString().isNotEmpty() && editMixerIds.count (m["id"].toString()) == 0) keepMixers.add (m);   // (an Edit mixer whose edit is not there)
    put (root, "mixers", keepMixers); put (root, "mixerFiles", mixerRefs);
    if (! editMixerRefs.isEmpty()) put (root, "editMixerFiles", editMixerRefs);
    put (root, "takeWindows", juce::Array<var>()); put (root, "edits", juce::Array<var>());
    put (root, "takeWindowFiles", takeRefs); put (root, "editFiles", editRefs);
}

std::unique_ptr<Project::SaveJob> Project::prepareSave (bool quick)
{
    if (projectFile == juce::File()) return nullptr;
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    auto job = std::make_unique<SaveJob>();
    job->projectFile = projectFile; job->folder = planFolder != juce::File() ? planFolder : projectFolder(); job->pathsFrom = projectFolder();
    dirty = false;                                         // (cleared before the snapshot: a change made after it is kept for the next save)
    quickPluginState = quick;
    job->root = toVar (false);                             // (the windows go to their own files)
    quickPluginState = false;
    std::map<String, WindowFile> next; std::vector<OldWindowFile> old;
    planWindowFiles (job->root, *job, next, old);
    job->tidy = std::move (oldWindowFiles);                // (also what an earlier save that failed left behind)
    job->tidy.insert (job->tidy.end(), old.begin(), old.end());
    oldWindowFiles.clear();
    {                                                      // never tidy away a file this save lists (a window may have taken over a path another one left)
        std::set<String> listed;
        for (auto& kv : next) listed.insert (job->folder.getChildFile (kv.second.rel).getFullPathName().toLowerCase());
        job->tidy.erase (std::remove_if (job->tidy.begin(), job->tidy.end(), [&] (const OldWindowFile& o) { return listed.count (o.file.getFullPathName().toLowerCase()) > 0; }), job->tidy.end());
    }
    windowFiles = std::move (next);                        // (as if written already, so the next save does not write them again: saveFailed puts that right)
    job->prepareMs = juce::Time::getMillisecondCounterHiRes() - t0;
    return job;
}

void Project::tidyWindowFiles (std::vector<OldWindowFile>& list, const juce::File& folder)
{
    for (auto& o : list)
    {
        filesync::backupOf (o.file).deleteFile();
        if (! o.file.existsAsFile()) continue;
        if (o.renamed) { o.file.deleteFile(); continue; }
        auto dir = folder.getChildFile ("_removed"); dir.createDirectory();
        o.file.moveFileTo (dir.getNonexistentChildFile (o.file.getFileNameWithoutExtension(), o.file.getFileExtension()));
    }
    list.clear();
}

namespace
{
/** A window's file: the window, its mixer (an edit's), and the tracks it uses (so another project can match them by name). */
var windowFileVar (const char* format, const char* key, const var& wv, const var& mixer, const Project::SaveJob& job)
{
    var fr = obj();
    put (fr, "format", format); put (fr, "version", 1); put (fr, key, wv);
    if (mixer.isObject()) put (fr, "mixer", mixer);
    std::set<String> usedIds; findIds (wv, job.trackIds, usedIds);
    juce::Array<var> tl;
    if (auto* ta = job.tracks.getArray())
        for (auto& t : *ta) { auto tid = t["id"].toString(); if (tid.isNotEmpty() && usedIds.count (tid) > 0) tl.add (t); }
    put (fr, "tracks", tl);
    return fr;
}
}

bool Project::writeSave (SaveJob& job, juce::String& error, bool* windowsFailed)
{
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    if (windowsFailed != nullptr) *windowsFailed = false;
    job.folder.createDirectory();
    // The order matters for a save that is interrupted (the program or the computer stops half way): first the window files, then the project file,
    // and only then are the old window files tidied away. Stopped after any step, the folder still opens: a window file is always complete
    // (replaceTextSafely), the project file either the old one, its .bak, or the new one, and no file it lists is gone.
    for (auto& w : job.windows)
    {
        String text;
        if (w.take != nullptr)      text = juce::JSON::toString (windowFileVar (kTakeFormat, "window", takeWindowToVarIn (*w.take, job.pathsFrom != juce::File() ? job.pathsFrom : job.folder), var(), job), false);
        else if (w.edit != nullptr) text = juce::JSON::toString (windowFileVar (kEditFormat, "edit", editToVarIn (*w.edit, job.pathsFrom != juce::File() ? job.pathsFrom : job.folder), w.mixer, job), false);
        else if (w.mixerFile.isObject()) text = juce::JSON::toString (w.mixerFile, false);
        else continue;
        if (! filesync::replaceTextSafely (w.file, text, true, &error))
        {
            if (windowsFailed != nullptr) *windowsFailed = true;
            job.writeMs = juce::Time::getMillisecondCounterHiRes() - t0;
            return false;
        }
    }
    if (! filesync::replaceTextSafely (job.projectFile, juce::JSON::toString (job.root, false), true, &error))
    {
        job.writeMs = juce::Time::getMillisecondCounterHiRes() - t0;
        return false;
    }
    tidyWindowFiles (job.tidy, job.folder);
    job.writeMs = juce::Time::getMillisecondCounterHiRes() - t0;
    return true;
}

void Project::saveFailed (const SaveJob& job)
{
    if (job.backup)                                        // 3.91.0: a backup save - the backup's own record, and the project is no more or less saved than it was
    {
        backupDirty = true;
        for (auto& w : job.windows) { auto it = backupBooks.windowFiles.find (w.id); if (it != backupBooks.windowFiles.end()) it->second.hash = {}; }
        backupBooks.oldWindowFiles.insert (backupBooks.oldWindowFiles.begin(), job.tidy.begin(), job.tidy.end());
        return;
    }
    dirty = true; backupDirty = true;
    for (auto& w : job.windows) { auto it = windowFiles.find (w.id); if (it != windowFiles.end()) it->second.hash = {}; }    // (written again next time)
    oldWindowFiles.insert (oldWindowFiles.begin(), job.tidy.begin(), job.tidy.end());
}

std::unique_ptr<Project::SaveJob> Project::prepareBackupSave()
{
    if (projectFile == juce::File()) return nullptr;
    const bool wasDirty = dirty.load();
    if (! backupStarted)                                   // what an earlier session left in the backup folder: its window files and project file go (only files of those kinds)
    {
        backupStarted = true; backupBooks = {};
        for (const auto& entry : juce::RangedDirectoryIterator (backupFolder(), true, "*", juce::File::findFiles))
        {
            const auto f = entry.getFile(); const auto nm = f.getFileName().toLowerCase();
            if (nm.endsWith (".fmtake") || nm.endsWith (".fmedit") || nm.endsWith (".fmmix") || nm.endsWith (".bak") || nm.endsWith (".tmp") || f == backupProjectFile()) f.deleteFile();
        }
    }
    std::swap (windowFiles, backupBooks.windowFiles); std::swap (oldWindowFiles, backupBooks.oldWindowFiles);     // (the backup's record in place of the project's while the files are planned)
    planFolder = backupFolder();
    backupDirty = false;                                   // (before the snapshot, as dirty is)
    auto job = prepareSave (true);
    planFolder = juce::File();
    std::swap (windowFiles, backupBooks.windowFiles); std::swap (oldWindowFiles, backupBooks.oldWindowFiles);
    if (wasDirty) dirty = true;                            // (the project's own files are as unsaved as they were)
    if (job == nullptr) return nullptr;
    job->backup = true;
    job->projectFile = backupProjectFile();
    for (auto& o : job->tidy) o.renamed = true;            // (a backup's old window file is simply deleted: nothing is kept in a _removed folder there)
    return job;
}

bool Project::backupIsNewer() const
{
    if (projectFile == juce::File()) return false;
    const auto b = backupProjectFile();
    return b.existsAsFile() && b.getLastModificationTime() >= projectFile.getLastModificationTime();      // (a save of the project itself deletes it: forgetBackup; some drives keep times to the second only)
}

void Project::forgetBackup()
{
    backupDirty = false;
    if (projectFile == juce::File()) return;
    const auto b = backupProjectFile();
    filesync::backupOf (b).deleteFile(); b.deleteFile();
}

bool Project::putBackupInPlace (const juce::File& projectFile, juce::String& error)
{
    const auto folder = projectFile.getParentDirectory(), from = folder.getChildFile (kBackupFolderName);
    const auto top = from.getChildFile (projectFile.getFileName());
    if (! top.existsAsFile()) { error = "There is no backup of this project."; return false; }
    // 4.2.33 (the whole-program check, saving): everything is READ first, and nothing is put in place unless all of it read properly. Each
    // file used to be read and written in one go, with no look at what had been read - a backup file that could not be read (held by another
    // program, a drive that had gone, a file cut off by the stop that made the backup necessary) came back as an empty text, and that was
    // written over the project's good file. (The file it replaced was kept as its .bak, and a load falls back to that, so nothing was lost;
    // but the person had asked for the backup and got a patchwork.) The project's own kinds of file must be whole: text that reads as an
    // object. Anything else in the folder is copied as it is, as before.
    auto whole = [] (const juce::File& f, const juce::String& text)
    {
        const auto nm = f.getFileName().toLowerCase();
        if (! (nm.endsWith (".fmtake") || nm.endsWith (".fmedit") || nm.endsWith (".fmmix") || nm.endsWith (".fermata") || nm.endsWith (".takedaw"))) return true;
        var v;
        return text.trim().isNotEmpty() && juce::JSON::parse (text, v).wasOk() && v.getDynamicObject() != nullptr;      // (a list is an "object" to var::isObject)
    };
    std::vector<std::pair<juce::File, juce::String>> put;
    for (const auto& entry : juce::RangedDirectoryIterator (from, true, "*", juce::File::findFiles))
    {
        const auto f = entry.getFile();
        if (f == top || f.getFileName().endsWithIgnoreCase (".bak") || f.getFileName().endsWithIgnoreCase (".tmp")) continue;
        const auto rel = f.getRelativePathFrom (from);
        if (rel.startsWith ("_removed")) continue;
        const auto text = filesync::readTextPatiently (f);
        if (! whole (f, text)) { error = "The backup's file \"" + rel + "\" could not be read, so nothing was changed."; return false; }
        put.push_back ({ folder.getChildFile (rel), text });
    }
    const auto topText = filesync::readTextPatiently (top);
    if (! whole (top, topText)) { error = "The backup's project file could not be read, so nothing was changed."; return false; }
    // the window files first, the project file last (as a save writes them): stopped half way, the project still opens as it was saved
    for (auto& p : put) if (! filesync::replaceTextSafely (p.first, p.second, true, &error)) return false;
    if (! filesync::replaceTextSafely (projectFile, topText, true, &error)) return false;
    filesync::backupOf (top).deleteFile(); top.deleteFile();
    return true;
}

std::vector<std::unique_ptr<TakeWindowDef>> Project::backupTakeWindows() const
{
    std::vector<std::unique_ptr<TakeWindowDef>> none;
    if (projectFile == juce::File()) return none;
    var v;
    if (filesync::readJsonWithBackup (backupProjectFile(), v, [] (const var& x) { return x.isObject(); }, false) <= 0 || ! isProjectFormat (v["format"].toString())) return none;
    juce::Array<var> tws;
    if (auto* old = v["takeWindows"].getArray()) for (auto& w : *old) tws.add (w);
    if (auto* refs = v["takeWindowFiles"].getArray())
        for (auto& r : *refs)
        {
            var fv;
            if (filesync::readJsonWithBackup (backupFolder().getChildFile (r["file"].toString()), fv,
                                              [] (const var& x) { return x.isObject() && x["format"].toString() == kTakeFormat && x["window"].isObject(); }, false) > 0)
                tws.add (fv["window"]);
        }
    // read with a private project (as an imported window is); audio paths in a backup are relative to the project folder
    Project tmp;
    tmp.readOnlyLoads = true;
    tmp.readingFrom = projectFolder();
    var root = obj();
    put (root, "format", "Fermata project"); put (root, "version", 1); put (root, "name", "backup");
    put (root, "tracks", v["tracks"].isArray() ? v["tracks"] : var (juce::Array<var>()));
    put (root, "takeWindows", tws); put (root, "edits", juce::Array<var>()); put (root, "mixers", juce::Array<var>());
    if (! tmp.fromVar (root)) return none;
    return std::move (tmp.takeWindows);
}

int Project::takesOnlyInBackup() const
{
    std::set<String> have;
    for (auto& w : takeWindows) for (auto& g : w->groups) have.insert (g.id.toString());
    int n = 0;
    for (auto& w : backupTakeWindows()) for (auto& g : w->groups) if (have.count (g.id.toString()) == 0) ++n;
    return n;
}

Project::BackupTakes Project::adoptBackupTakes (bool intoWindows)
{
    BackupTakes out;
    std::set<String> have;
    for (auto& w : takeWindows) for (auto& g : w->groups) have.insert (g.id.toString());
    const auto inside = projectFolder();
    for (auto& bw : backupTakeWindows())
    {
        std::vector<TakeGroup> fresh;
        for (auto& g : bw->groups) if (have.count (g.id.toString()) == 0) fresh.push_back (g);
        if (fresh.empty()) continue;
        double from = fresh.front().startSeconds;
        for (auto& g : fresh)
        {
            from = juce::jmin (from, g.startSeconds);
            ++out.takes; out.names.add (bw->name + " - take " + bw->displayName (g));
            if (! intoWindows)                                // only the files: their headers put right, so that they play
            {
                for (auto& f : g.files)
                {
                    if (! f.file.hasFileExtension ("wav;wave;bwf") || ! f.file.existsAsFile()) continue;
                    const bool ours = inside != juce::File() && f.file.isAChildOf (inside);
                    if (wavrepair::inspect (f.file, true, g.lengthSamples <= 0 && ours).wasBroken) { ++out.mended; break; }
                }
                continue;
            }
            bool strange = false;
            for (auto& f : g.files) if (findTrack (f.trackId) == nullptr) strange = true;
            if (strange) ++out.strangeTracks;
        }
        if (! intoWindows) continue;
        auto* w = findTakeWindow (bw->id);
        if (w == nullptr)                                     // a window made since the last save: made again, with these takes alone
        {
            auto made = std::make_unique<TakeWindowDef> (*bw);
            made->groups.clear(); made->markers.clear();
            w = made.get(); takeWindows.push_back (std::move (made)); ++out.newWindows;
        }
        for (auto& g : fresh) { g.verified = false; w->groups.push_back (g); }
        w->nextNumber = juce::jmax (w->nextNumber, bw->nextNumber);
        for (auto& m : bw->markers) if (m.seconds >= from - 1.0e-6 && findMarker (w->markers, m.id) == nullptr) w->markers.push_back (m);
    }
    if (intoWindows && out.takes > 0) { recoverTakeNotes(); structureChanged(); }
    return out;
}

void Project::mergeWindowFiles (var& root)
{
    const auto base = loadBase();
    // Every window file is read and parsed first, then they are merged into the project in their saved order. A file that is missing or damaged is replaced by its .bak (the save before)
    // when there is one; the note says so.
    struct Read { const char* format; const char* fileKey; var ref; String rel; var fv; int result = 0; };
    std::vector<Read> reads;
    auto queue = [&] (const char* refsKey, const char* format, const char* fileKey)
    {
        if (auto* refs = root[refsKey].getArray()) for (auto& r : *refs) reads.push_back ({ format, fileKey, r, r["file"].toString(), var(), 0 });
    };
    queue ("mixerFiles", kMixerFormat, "mixer");
    queue ("takeWindowFiles", kTakeFormat, "window");
    queue ("editFiles", kEditFormat, "edit");
    reportLoad ("Reading " + String ((int) reads.size()) + " window files", 0.05);
    parallelFor ((int) reads.size(), [&] (int i)
    {
        auto& rd = reads[(size_t) i];
        rd.result = filesync::readJsonWithBackup (base.getChildFile (rd.rel), rd.fv, [&] (const var& x) { return x.isObject() && x["format"].toString() == rd.format && x[rd.fileKey].isObject(); }, ! readOnlyLoads);
    });
    reportLoad ("Reading " + String ((int) reads.size()) + " window files", 0.5);

    size_t next = 0;
    auto take = [&] (const String& what, const char* kind) -> var*            // the next read, in order; a missing one is listed and skipped
    {
        auto& rd = reads[next++];
        const String name = what + " \"" + rd.ref["name"].toString() + "\"";
        if (rd.result == 2)
            loadNotes.add (name + " had a file that could not be read, so the save before it was used (" + rd.rel + ".bak). "
                           "Anything changed in it after that save is not there. The unreadable file was kept as " + rd.rel + ".damaged.");
        if (rd.result > 0) { windowFiles[rd.fv[rd.fileKey]["id"].toString()] = { rd.rel, {} }; return &rd.fv; }
        loadNotes.add (name + " is missing its file:  " + rd.rel);
        var m = obj(); put (m, "id", rd.ref["id"]); put (m, "name", rd.ref["name"]); put (m, "file", rd.rel); put (m, "kind", kind);
        missingWindowRefs.push_back (m);
        return nullptr;
    };
    if (auto* refs = root["mixerFiles"].getArray())         // the mixers first, in their saved order (the first is the processing mixer)
    {
        juce::Array<var> all;
        for (int i = 0; i < refs->size(); ++i) if (auto* fv = take ("The mixer", "mixer")) all.add ((*fv)["mixer"]);
        if (auto* old = root["mixers"].getArray()) for (auto& m : *old) all.add (m);
        put (root, "mixers", all);
    }
    auto go = [&] (const char* arrayKey, const char* refsKey, const char* fileKey, const char* what, const char* kind)
    {
        auto* refs = root[refsKey].getArray();
        if (refs == nullptr) return;
        var arr = root[arrayKey];
        if (! arr.isArray()) { arr = var (juce::Array<var>()); put (root, arrayKey, arr); }
        for (int i = 0; i < refs->size(); ++i)
            if (auto* fv = take (what, kind))
            {
                arr.getArray()->add ((*fv)[fileKey]);
                if ((*fv)["mixer"].isObject() && root["mixers"].isArray()) root["mixers"].getArray()->add ((*fv)["mixer"]);
            }
    };
    go ("takeWindows", "takeWindowFiles", "window", "The take window", "take");
    go ("edits", "editFiles", "edit", "The edit", "edit");
    // 3.82.0: the Edits' mixers' own files are not read (each Edit's file holds its mixer): what is listed is kept for refreshWindowFileHashes
    editMixerFilesRead.clear();
    if (auto* refs = root["editMixerFiles"].getArray())
        for (auto& r : *refs)
            if (const auto id = r["id"].toString(); id.isNotEmpty())
                editMixerFilesRead[id] = { r["file"].toString().replaceCharacter ('\\', '/'), r["print"].toString() };
}

void Project::forgetWindowFile (const String& id)
{
    if (settleBackgroundSaves) settleBackgroundSaves();   // (a save being written may be writing this very file)
    auto it = windowFiles.find (id);
    if (it == windowFiles.end()) return;
    auto f = projectFolder().getChildFile (it->second.rel);
    windowFiles.erase (it);
    if (f.existsAsFile() && ! f.moveToTrash()) f.deleteFile();
}

bool Project::deleteEditAndFile (const juce::Uuid& id)
{
    for (size_t i = 0; i < edits.size(); ++i)
        if (edits[i]->id == id)
        {
            const auto* em = mixerOfEdit (id);
            const auto mixerId = em != nullptr ? em->id.toString() : String();
            edits.erase (edits.begin() + (std::ptrdiff_t) i);
            syncEditMixers();
            mastering.sync (edits);
            forgetWindowFile (id.toString());
            if (mixerId.isNotEmpty()) forgetWindowFile (mixerId);          // (3.82.0: its mixer's own file goes with it)
            structureChanged();
            return true;
        }
    return false;
}

bool Project::deleteTakeWindowAndFile (const juce::Uuid& id)
{
    for (size_t i = 0; i < takeWindows.size(); ++i)
        if (takeWindows[i]->id == id)
        {
            removeTakeWindow ((int) i);
            forgetWindowFile (id.toString());
            return true;
        }
    return false;
}

/** (the quick missing-file checks) Whether a file's folder is there, asked once per folder; and the files of the takes found whole at the last open whose folder
    is still there, which are not asked about one by one: a Recorded Media folder that was moved or renamed is found out at once, a single file gone from it
    when it is played. Not when the project has moved since (filesMoved): then every take is looked at again. */
namespace
{
struct QuickAudioCheck
{
    std::map<juce::String, bool> folderThere;
    std::set<juce::String> trusted;
    bool folderExists (const juce::File& f)
    {
        const auto dir = f.getParentDirectory().getFullPathName();
        auto it = folderThere.find (dir);
        if (it == folderThere.end()) it = folderThere.emplace (dir, f.getParentDirectory().isDirectory()).first;
        return it->second;
    }
    QuickAudioCheck (const std::vector<std::unique_ptr<TakeWindowDef>>& takeWindows, bool quick)
    {
        if (quick) for (auto& w : takeWindows) for (auto& g : w->groups) if (g.verified && g.lengthSamples > 0) for (auto& tf : g.files) if (folderExists (tf.file)) trusted.insert (tf.file.getFullPathName());
    }
};
} // namespace

double Project::audioRate() const
{
    if (sampleRate > 0.0) return sampleRate;                   // (3.9.0: chosen with the project)
    std::vector<std::pair<long long, int>> votes;              // rate (Hz), how many takes / edits are at it
    auto vote = [&votes] (double r)
    {
        if (r <= 0.0) return;
        const auto k = std::llround (r);
        for (auto& v : votes) if (v.first == k) { ++v.second; return; }
        votes.push_back ({ k, 1 });
    };
    for (auto& w : takeWindows) for (auto& g : w->groups) vote (g.sampleRate);
    for (auto& e : edits) if (! e->isEmpty()) vote (e->sampleRate);
    long long best = 0; int most = 0;
    for (auto& v : votes) if (v.second > most) { most = v.second; best = v.first; }
    return (double) best;
}

int Project::missingAudioCount (bool quick) const
{
    auto& self = const_cast<Project&> (*this);
    quick = quick && ! filesMoved;
    QuickAudioCheck qc (takeWindows, quick);
    std::set<String> seen; int n = 0;
    forEachAudioFile (self.takeWindows, self.edits, [&] (juce::File& f)
    {
        const auto path = f.getFullPathName();
        if (path.isEmpty() || ! seen.insert (path).second || qc.trusted.count (path) > 0 || ignoredMissing.count (path) > 0) return;     // (3.15.0: ignored ones too)
        if (quick && ! qc.folderExists (f)) { ++n; return; }                          // (its folder is gone: no need to ask about the file)
        if (! f.existsAsFile()) ++n;
    });
    return n;
}

int Project::ignoreMissingAudio()
{
    int added = 0;
    forEachAudioFile (takeWindows, edits, [&] (juce::File& f)
    {
        const auto path = f.getFullPathName();
        if (path.isNotEmpty() && ignoredMissing.count (path) == 0 && ! f.existsAsFile()) { ignoredMissing.insert (path); ++added; }
    });
    if (added > 0) markDirty();
    return added;
}

juce::StringArray Project::missingAudioList (int atMost, bool quick) const
{
    QuickAudioCheck qc (takeWindows, quick && ! filesMoved);                       // (quick: the same files left out as missingAudioCount (true) leaves out)
    juce::StringArray out; std::set<String> seen; int more = 0;
    auto add = [&] (const juce::File& f, const String& where)
    {
        if (f == juce::File() || ! seen.insert (f.getFullPathName()).second || qc.trusted.count (f.getFullPathName()) > 0 || ignoredMissing.count (f.getFullPathName()) > 0
            || f.existsAsFile()) return;
        if (out.size() < atMost) out.add (f.getFileName() + "   (" + where + ")"); else ++more;
    };
    for (auto& w : takeWindows)
        for (auto& g : w->groups)
        {
            for (auto& tf : g.files) add (tf.file, "Takes - " + w->name + ", " + w->displayName (g) + ", " + tf.trackName);
            for (auto& wp : g.waiting) for (auto& wf : wp.files) add (wf, "Takes - " + w->name + ", " + w->displayName (g) + ", waiting for corrected audio");
        }
    for (auto& e : edits)
    {
        auto doRegion = [&] (const EditRegion& r)
        {
            for (auto& rf : r.files) add (rf.file, "Edit - " + e->name + ", " + r.takeName + ", " + rf.trackName);
            for (auto& wf : r.waiting.files) add (wf, "Edit - " + e->name + ", " + r.takeName + ", waiting for corrected audio");
        };
        for (auto& r : e->regions) doRegion (r);
        for (auto& r : e->overdubs) doRegion (r);
        if (e->guide.active()) add (e->guide.file, "Edit - " + e->name + ", its visual guide (" + e->guide.takeName + ", " + e->guide.trackName + ")");     // (counted by missingAudioCount too)
    }
    if (more > 0) out.add ("... and " + String (more) + " more");
    return out;
}

juce::String Project::RelinkReport::summary() const
{
    juce::StringArray s;
    if (byName > 0) s.add (String (byName) + (byName == 1 ? " file found by its name" : " files found by their names"));
    if (renamed > 0) s.add (String (renamed) + (renamed == 1 ? " renamed file found" : " renamed files found") + " (by length, rate, depth and channels)");
    if (unsure > 0) s.add (String (unsure) + (unsure == 1 ? " file fits" : " files fit") + " several files in the folder: not linked, so nothing is guessed");
    if (stillMissing > 0) s.add (String (stillMissing) + (stillMissing == 1 ? " file is" : " files are") + " still missing");
    if (s.isEmpty()) return "Nothing was missing.";
    return s.joinIntoString (".\n") + ".";
}

bool Project::renameTake (TakeWindowDef& w, const juce::Uuid& takeId, const juce::String& label)
{
    std::vector<std::pair<juce::File, juce::File>> moved;
    const bool ok = w.setLabel (takeId, label, &moved);
    if (moved.empty()) return ok;
    auto renamed = [&moved] (juce::File& f)
    {
        for (auto& m : moved) if (m.first == f) { f = m.second; return; }
    };
    for (auto& e : edits)
        withVersions (*e, [&] (EditDef& ed)
        {
            for (auto* rs : { &ed.regions, &ed.overdubs })
                for (auto& r : *rs)
                {
                    for (auto& rf : r.files) { renamed (rf.file); for (auto& b : rf.before) renamed (b.file); }     // (3.76.0)
                    for (auto& wf : r.waiting.files) renamed (wf);
                }
            for (auto& sg : ed.specGains) for (auto& gf : sg.files) renamed (gf);
            renamed (ed.guide.file);
        });
    return ok;
}

Project::RelinkReport Project::relinkAudio (const juce::File& searchFolder, const std::function<void (const juce::String&, double)>& progress)
{
    RelinkReport rep;
    // what the project knows about each missing file, once per file (an edit's piece usually uses a take's own file: the take says the most about it);
    // the files that ARE there are remembered too, so none of them is taken for a missing one
    std::vector<relink::Wanted> wanted;
    std::map<String, size_t> index;                                                // full path -> wanted
    std::set<juce::File> inUse;
    std::set<String> names, fromTakes;                                             // every track name the project knows (as recorded, and as the tracks are called now); the paths a take described
    for (auto& t : tracks) names.insert (t.name);
    auto want = [&] (const juce::File& f) -> relink::Wanted*
    {
        if (f == juce::File()) return nullptr;
        if (f.existsAsFile()) { inUse.insert (f); return nullptr; }
        const auto path = f.getFullPathName();
        auto it = index.find (path);
        if (it != index.end()) return &wanted[it->second];
        index[path] = wanted.size();
        relink::Wanted w; w.file = f;
        wanted.push_back (w);
        return &wanted.back();
    };
    for (auto& w : takeWindows)
        for (auto& g : w->groups)
        {
            for (auto& tf : g.files)
            {
                names.insert (tf.trackName);
                if (auto* x = want (tf.file))
                {
                    fromTakes.insert (tf.file.getFullPathName());
                    x->sampleRate = g.sampleRate; x->numChannels = juce::jmax (1, tf.numChannels); x->lengthSamples = g.lengthSamples;
                    // (not imported from another file. 3.67.0: nor made from an imported right-hand file alone - a stereo file joined from only the
                    // right of two mono tracks has its one name in sourceName2, and was taken for a recording made here)
                    x->ownRecording = tf.sourceName.isEmpty() && tf.sourceName2.isEmpty();
                    x->bitsPerSample = x->ownRecording ? 24 : 0;                                  // (recorded by Fermata: always 24 bit)
                    x->trackName = tf.trackName; x->takeTag = pad3 (g.number); x->windowName = w->name; x->recordedAt = g.recordedAt;
                }
            }
            for (auto& wp : g.waiting) for (auto& wf : wp.files) want (wf);                       // (name only: nothing else is known about them)
        }
    for (auto& e : edits)
    {
        auto doRegion = [&] (EditRegion& r)
        {
            for (auto& rf : r.files)
            {
                names.insert (rf.trackName);
                if (auto* x = want (rf.file))
                    if (fromTakes.count (rf.file.getFullPathName()) == 0)                         // (not a take's file: what the piece knows)
                    {
                        // The take's length is the file's only for the take's own, whole file. A piece that was processed (de-clicked, pitch-corrected, sent out and
                        // back) has "(what was done)" after its take name and its files may be short ones starting at the take's start: their length is not known.
                        const juce::int64 len = rf.fileStart == 0 && ! r.takeName.contains (" (") ? r.sourceLength : 0;
                        if (x->sampleRate > 0.0) { if (len <= 0) x->lengthSamples = 0; continue; }       // (another piece described it already: the doubt wins)
                        x->sampleRate = r.sampleRate; x->numChannels = juce::jmax (1, rf.numChannels); x->lengthSamples = len;
                        x->trackName = rf.trackName;
                        if (r.takeName.length() >= 4 && r.takeName.substring (0, 3).containsOnly ("0123456789") && r.takeName[3] == ' ') x->takeTag = r.takeName.substring (0, 3);
                        for (auto& w : takeWindows) if (w->id == r.windowId) x->windowName = w->name;
                    }
            }
            for (auto& wf : r.waiting.files) want (wf);
        };
        withVersions (*e, [&] (EditDef& ed) { for (auto& r : ed.regions) doRegion (r); for (auto& r : ed.overdubs) doRegion (r); });     // (3.42.0: the frozen versions' pieces too)
    }
    if (wanted.empty()) return rep;

    juce::StringArray trackNames;
    for (auto& n : names) if (n.trim().isNotEmpty()) trackNames.add (n);
    juce::AudioFormatManager formats; td::registerAudioFormats (formats);
    const auto results = relink::find (wanted, searchFolder, formats, progress, inUse, trackNames);
    std::map<String, juce::File> replace;
    for (size_t k = 0; k < wanted.size(); ++k)
    {
        const auto& w = wanted[k]; const auto& r = results[k];
        if (r.found != juce::File())
        {
            replace[w.file.getFullPathName()] = r.found;
            if (r.how.startsWith ("the same name")) ++rep.byName; else ++rep.renamed;
            rep.found.add (w.file.getFileName() + "  ->  " + r.found.getFileName() + "  (" + r.how + ")");
            juce::Logger::writeToLog ("Relink: " + w.file.getFullPathName() + " -> " + r.found.getFullPathName() + " (" + r.how + ")");
        }
        else if (! r.alternatives.isEmpty())
        {
            ++rep.unsure;
            rep.unsureLines.add (w.file.getFileName() + ": fits " + String (r.alternatives.size()) + " files (" + r.alternatives.joinIntoString (", ") + ")");
            juce::Logger::writeToLog ("Relink: " + w.file.getFullPathName() + " fits several files, not linked: " + r.alternatives.joinIntoString (", "));
        }
        else
        {
            ++rep.stillMissing; rep.missing.add (w.file.getFileName());
            if (rep.stillMissing <= 100) juce::Logger::writeToLog ("Relink: " + w.file.getFullPathName() + " not found in " + searchFolder.getFullPathName());
        }
    }
    if (rep.stillMissing > 100) juce::Logger::writeToLog ("Relink: ... and " + String (rep.stillMissing - 100) + " more files not found");
    if (replace.empty()) return rep;
    for (auto& w : takeWindows)
        for (auto& g : w->groups)
            for (auto& tf : g.files) if (replace.count (tf.file.getFullPathName()) > 0) g.verified = false;      // (looked at again at the next open)
    forEachAudioFile (takeWindows, edits, [&] (juce::File& f)
    {
        auto it = replace.find (f.getFullPathName());
        if (it != replace.end()) f = it->second;
    });
    structureChanged();
    undoReset();           // not an undo step: Ctrl+Z must never quietly put the missing paths back (the save before is in the project's .bak)
    keepAllWindows();      // (3.27.1: nor the quit box - the kept copies held the missing paths, so every relinked window was listed as changed, and unticking one put them back)
    return rep;
}

juce::StringArray Project::mixerSheet (const MixerState& m) const
{
    juce::StringArray out;
    auto dB = [] (float v) { return v <= kSendOffDb ? String ("off") : String (v >= 0.0f ? "+" : "") + String (v, 1) + " dB"; };
    auto plugs = [] (const InsertSlot* sl, int n)
    {
        juce::StringArray a;
        for (int i = 0; i < n; ++i)
            if (sl[i].isLoaded()) a.add ((n == kChanSlots && i == kPostSlot ? String ("after the fader") : "slot " + String (i + 1)) + " " + sl[i].getName() + (sl[i].bypass.get() ? " (BYPASSED)" : ""));
        return a.joinIntoString (", ");
    };
    auto dest = [&] (const juce::Uuid& d) { const auto n = nodeName (d); return d.isNull() ? String ("Main") : n.isEmpty() ? String ("(something that is gone)") : n; };
    auto sendsOf = [&] (const SendList& l)
    {
        juce::StringArray a;
        for (auto& sd : l.pool)
        {
            if (! sd->active() && ! sd->autoHeld.load()) continue;
            String t = dest (sd->dest) + " " + dB (sd->gainDb.get());
            if (sd->pre.get()) t << " before the fader";
            if (sd->mute.get()) t << " MUTED";
            if (! sd->followMute.get()) t << " (carries on when the channel is muted)";
            if (! sd->active()) t << " (held open for automation)";
            if (const auto pl = plugs (sd->slots, kSendSlots); pl.isNotEmpty()) t << " through " << pl;
            a.add (t);
        }
        return a;
    };
    juce::StringArray idle;
    bool anySolo = false;
    auto line = [&] (const String& kind, const String& name, float inDb, float faderDb, bool mute, bool solo, bool polarity, juce::uint32 vcaMask,
                     const InsertSlot* slots, bool hasOut, bool outOn, const juce::Uuid& outDest, const SendList* sends, const String& extra)
    {
        const auto sl = sends != nullptr ? sendsOf (*sends) : juce::StringArray();
        const auto pl = plugs (slots, kChanSlots);
        anySolo = anySolo || solo;
        if (hasOut && ! outOn && sl.isEmpty() && pl.isEmpty() && ! solo) { idle.add (name); return; }
        String t = "  " + kind + " \"" + name + "\": ";
        if (std::abs (inDb) > 0.05f) t << "gain " << dB (inDb) << ", ";
        t << "fader " << dB (faderDb);
        if (vcaMask != 0) t << " (its VCAs add " << String (juce::Decibels::gainToDecibels (m.vcaGain (vcaMask), -200.0f), 1) << " dB)";
        if (mute) t << ", MUTE";
        if (solo) t << ", SOLO";
        if (polarity) t << ", polarity turned";
        if (pl.isNotEmpty()) t << "; plug-ins: " << pl;
        if (hasOut) t << "; output " << (outOn ? "to " + dest (outDest) : String ("not connected"));
        if (! sl.isEmpty()) t << "; sends: " << sl.joinIntoString (", ");
        if (extra.isNotEmpty()) t << "; " << extra;
        out.add (t);
    };
    for (auto& st : m.stripPool)
    {
        const TrackDef* td = nullptr;
        for (auto& t : tracks) if (t.id == st->trackId) td = &t;
        if (td == nullptr) continue;
        line (td->channelCount() > 1 ? "Track (stereo)" : "Track", td->name, st->inGainDb.get(), st->gainDb.get(), st->mute.get(), st->solo.get(), st->polarity.get(), st->vcaMask.load(),
              st->slots, true, st->outOn.get(), st->outDest, &st->sends, {});
    }
    for (auto& b : buses)                                  // (in the project's order: the Ext Buses and the Int Buses as the mixer shows them)
        for (auto& bs : m.busPool)
        {
            if (bs->busId != b.id) continue;
            if (b.external)
            {
                const int of = bs->outFirst.load();
                line (bs->isMain.get() ? "Ext Bus (a MAIN output)" : "Ext Bus", b.name, bs->inGainDb.get(), bs->gainDb.get(), bs->mute.get(), false, false, 0, bs->slots, false, false, {}, nullptr,
                      of >= 0 ? "driver outputs from " + String (of + 1) : String ("goes to no driver output"));
            }
            else
                line ("Int Bus", b.name, bs->inGainDb.get(), bs->gainDb.get(), bs->mute.get(), bs->solo.get(), bs->polarity.get(), bs->vcaMask.load(), bs->slots, true, bs->outOn.get(), bs->outDest, &bs->sends, {});
        }
    out.insert (0, "Mixer \"" + m.name + "\"" + (m.editId.isNull() ? String() : " (the mixer of Edit \"" + [&] { for (auto& e : edits) if (e->id == m.editId) return e->name; return String ("?"); }() + "\")")
                   + (anySolo ? " - SOLO IS ON: only what is soloed, and what it feeds and is fed by, sounds" : String()) + ":");
    if (! idle.isEmpty()) out.add ("  Connected to nothing (output off, no sends): " + idle.joinIntoString (", "));
    return out;
}

bool Project::importMixerFile (const juce::File& file, String& message)
{
    var fv;
    if (juce::JSON::parse (textFromFile (file), fv).failed() || ! isRealObject (fv) || fv["format"].toString() != kMixerFormat || ! isRealObject (fv["mixer"]))
    { message = "That is not a Fermata mixer file."; return false; }
    // tracks and buses of the file are matched with this project's by name; the strips of the ones that are not here are left out
    std::vector<std::pair<String, String>> subs;
    if (auto* ta = fv["tracks"].getArray())
        for (auto& t : *ta)
        {
            const auto nm = t["name"].toString(); const int ch = t["inputs"].isArray() ? t["inputs"].size() : 1;
            for (auto& mine : tracks) if (mine.name.equalsIgnoreCase (nm) && mine.channelCount() == ch) { subs.push_back ({ t["id"].toString(), mine.id.toString() }); break; }
        }
    if (auto* ba = fv["buses"].getArray())
        for (auto& b : *ba)
        {
            const auto nm = b["name"].toString(); const bool ext = (bool) b["external"];
            for (auto& mine : buses) if (mine.name.equalsIgnoreCase (nm) && mine.external == ext) { subs.push_back ({ b["id"].toString(), mine.id.toString() }); break; }
        }
    auto text = juce::JSON::toString (fv, true);
    // (3.46.1: only real ids - a track or bus written with no id, in a damaged or hand-made file, made this replace "nothing" by an id for ever)
    for (auto& sb : subs) if (sb.first.length() >= 8 && sb.first != sb.second) text = text.replace (sb.first, sb.second);
    // 4.2.38 (the whole-program check, files from outside): looked at again after the ids were exchanged. The exchange is done in the TEXT, and
    // an "id" written to match more than an id (the end of one string and the start of the next) can take a whole property away with it: the
    // file was only checked before, and a mixer that was no longer there was then written into (put: a null pointer, the program gone).
    if (juce::JSON::parse (text, fv).failed() || ! isRealObject (fv) || ! isRealObject (fv["mixer"])) { message = "Could not read that file."; return false; }
    // keep only what exists here
    juce::Array<var> tk, bs;
    if (auto* ta = fv["tracks"].getArray()) for (auto& t : *ta) if (findTrack (juce::Uuid (t["id"].toString())) != nullptr) tk.add (t);
    for (auto& b : buses) bs.add (busDefToVar (b));
    Project tmp;
    tmp.restoreSampleRate = restoreSampleRate; tmp.restoreBlock = restoreBlock; tmp.insertFactory = insertFactory;
    var root = obj();
    put (root, "format", "Fermata project"); put (root, "version", 1); put (root, "name", "import");
    put (root, "tracks", tk); put (root, "buses", bs);
    var mv = fv["mixer"];
    put (mv, "editId", ""); put (mv, "id", juce::Uuid().toString());
    juce::Array<var> mxs; mxs.add (mv); put (root, "mixers", mxs);
    if (! tmp.fromVar (root) || tmp.mixers.empty()) { message = "Could not read that file."; return false; }
    String nm = fv["mixer"]["name"].toString(); if (nm.isEmpty()) nm = "Mixer";
    auto taken = [&] (const String& n) { for (auto& m : mixers) if (m->name == n) return true; return false; };
    String use = nm; for (int i = 2; taken (use); ++i) use = nm + " (" + String (i) + ")";
    auto& m = addMixer (use);
    applyMix (m, tmp.mixSnapshot (*tmp.mixers.front(), true), restoreSampleRate, restoreBlock);
    m.ditherBits.store (tmp.mixers.front()->ditherBits.load());
    message = "Mixer \"" + use + "\" added as a new mixer. Its output buttons and driver outputs are as in the file for the strips that matched; check the outputs of its Ext Buses.";
    structureChanged();
    return true;
}

bool Project::importWindowFile (const juce::File& file, String& message, juce::Uuid* newId, int* missingFiles)
{
    var fv;
    if (juce::JSON::parse (textFromFile (file), fv).failed() || ! isRealObject (fv)) { message = "That is not a Fermata edit or take window file."; return false; }
    const auto format = fv["format"].toString();
    const bool isEdit = format == kEditFormat, isTake = format == kTakeFormat;
    if (! isEdit && ! isTake) { message = "That is not a Fermata edit or take window file."; return false; }
    var win = fv[isEdit ? "edit" : "window"];
    if (! isRealObject (win)) { message = "That file is damaged (it has no " + String (isEdit ? "edit" : "take window") + " in it)."; return false; }

    // ids to change: tracks are matched with this project's tracks by name; clashing window / region / take ids get new ones
    std::vector<std::pair<String, String>> subs;
    std::vector<std::tuple<juce::Uuid, String, int>> toRestore;
    if (auto* ta = fv["tracks"].getArray())
        for (auto& t : *ta)
        {
            juce::Uuid tid (t["id"].toString());
            if (tid.isNull() || findTrack (tid) != nullptr) continue;
            const int ch = t["inputs"].isArray() ? t["inputs"].size() : 1;
            const auto nm = t["name"].toString();
            TrackDef* same = nullptr;
            for (auto& mine : tracks) if (mine.name.equalsIgnoreCase (nm) && mine.channelCount() == ch) { same = &mine; break; }
            if (same != nullptr) subs.push_back ({ tid.toString(), same->id.toString() });
            else toRestore.push_back ({ tid, nm, ch });
        }
    std::vector<String> renew;
    if (isEdit)
    {
        if (findEdit (juce::Uuid (win["id"].toString())) != nullptr)
        {
            renew.push_back (win["id"].toString());
            collectIds (win, renew, "regions"); collectIds (win, renew, "overdubs"); collectIds (win, renew, "autoLanes"); collectIds (win, renew, "immersiveLanes");
            if (auto* ls = win["autoLanes"].getArray()) for (auto& l : *ls) collectIds (l, renew, "points");
            if (auto* ls = win["immersiveLanes"].getArray()) for (auto& l : *ls) collectIds (l, renew, "points");
            if (isRealObject (fv["mixer"])) renew.push_back (fv["mixer"]["id"].toString());
        }
    }
    else if (findTakeWindow (juce::Uuid (win["id"].toString())) != nullptr)
    {
        renew.push_back (win["id"].toString());
        collectIds (win, renew, "groups");
    }
    for (auto& id : renew) if (id.isNotEmpty()) subs.push_back ({ id, juce::Uuid().toString() });
    if (! subs.empty())
    {
        auto text = juce::JSON::toString (fv, true);
        for (auto& s : subs) if (s.first.length() >= 8 && s.first != s.second) text = text.replace (s.first, s.second);      // (3.46.1: only real ids, as in importMixerFile)
        if (juce::JSON::parse (text, fv).failed() || ! isRealObject (fv)) { message = "Could not read that file."; return false; }
        win = fv[isEdit ? "edit" : "window"];
        if (! isRealObject (win)) { message = "Could not read that file."; return false; }      // (4.2.38: as in importMixerFile - it is written into below)
    }

    // a name that is not used yet
    {
        const auto wanted = win["name"].toString();
        auto taken = [&] (const String& n)
        {
            for (auto& e : edits) if (isEdit && e->name == n) return true;
            for (auto& w : takeWindows) if (! isEdit && w->name == n) return true;
            return false;
        };
        String n = wanted.isEmpty() ? String (isEdit ? "Edit" : "Take window") : wanted;
        for (int i = 2; taken (n); ++i) n = wanted + " (" + String (i) + ")";
        put (win, "name", n);
        if (isEdit && isRealObject (fv["mixer"])) { var mx = fv["mixer"]; put (mx, "name", n); }
    }

    // read it with a private project, then take the window over
    Project tmp;
    tmp.restoreSampleRate = restoreSampleRate; tmp.restoreBlock = restoreBlock;
    tmp.readingFrom = loadBase();
    var root = obj();
    put (root, "format", "Fermata project"); put (root, "version", 1); put (root, "name", "import");
    put (root, "tracks", fv["tracks"].isArray() ? fv["tracks"] : var (juce::Array<var>()));
    juce::Array<var> tws, eds, mxs;
    if (isEdit) { eds.add (win); if (isRealObject (fv["mixer"])) mxs.add (fv["mixer"]); } else tws.add (win);
    put (root, "takeWindows", tws); put (root, "edits", eds); put (root, "mixers", mxs);
    if (! tmp.fromVar (root)) { message = "Could not read that file."; return false; }
    // 4.2.38: the tracks the window needs and this project has not got are added only once the file has been read and has a window in it.
    // They used to be added first: a file that then could not be read was refused - "Could not read that file" - and its tracks stayed.
    auto bringTracks = [&] { for (auto& r : toRestore) restoreTrack (std::get<0> (r), std::get<1> (r), std::get<2> (r)); };

    // the audio files the imported window uses that are not there (each once)
    int missing = 0; std::set<String> seen;
    auto count = [&] (const juce::File& f) { if (f != juce::File() && seen.insert (f.getFullPathName()).second && ! f.existsAsFile()) ++missing; };
    if (isTake)
    {
        if (tmp.takeWindows.empty()) { message = "That file has no take window in it."; return false; }
        bringTracks();
        takeWindows.push_back (std::move (tmp.takeWindows.front()));
        if (newId != nullptr) *newId = takeWindows.back()->id;
        for (auto& g : takeWindows.back()->groups)
        {
            g.verified = false;                            // (found whole in the OTHER project: this one looks for itself at its next open)
            for (auto& tf : g.files) count (tf.file);
            for (auto& wp : g.waiting) for (auto& wf : wp.files) count (wf);
        }
    }
    else
    {
        if (tmp.edits.empty()) { message = "That file has no edit in it."; return false; }
        bringTracks();
        edits.push_back (std::move (tmp.edits.front()));
        const auto eid = edits.back()->id;
        if (newId != nullptr) *newId = eid;
        syncEditMixers();                                  // the edit gets its mixer ...
        if (auto* mine = mixerOfEdit (eid))                // ... and the levels it was saved with
            if (auto* theirs = tmp.mixerOfEdit (eid))
                applyMix (*mine, tmp.mixSnapshot (*theirs, false), restoreSampleRate, restoreBlock);
        mastering.sync (edits);
        auto doRegion = [&] (const EditRegion& r) { for (auto& rf : r.files) count (rf.file); for (auto& wf : r.waiting.files) count (wf); };
        for (auto& r : edits.back()->regions) doRegion (r);
        for (auto& r : edits.back()->overdubs) doRegion (r);
    }
    structureChanged();
    message = String (isEdit ? "Edit" : "Take window") + " \"" + win["name"].toString() + "\" added.";
    if (missing > 0) message << "  " << missing << " of its audio files could not be found.";
    if (missingFiles != nullptr) *missingFiles = missing;
    return true;
}
} // namespace td
