#include "MasterDef.h"
#include <cmath>
#include <set>

namespace td
{
using juce::var;

namespace
{
var newObj() { return var (new juce::DynamicObject()); }
void put (var& o, const char* k, const var& v) { o.getDynamicObject()->setProperty (k, v); }

var tagsToVar (const MasterTags& t)
{
    var o = newObj();
    put (o, "title", t.title); put (o, "artist", t.artist); put (o, "album", t.album); put (o, "albumArtist", t.albumArtist); put (o, "composer", t.composer);
    put (o, "genre", t.genre); put (o, "year", t.year); put (o, "comment", t.comment); put (o, "copyright", t.copyright); put (o, "isrc", t.isrc);
    return o;
}
MasterTags tagsFromVar (const var& v)
{
    MasterTags t;
    t.title = v["title"].toString(); t.artist = v["artist"].toString(); t.album = v["album"].toString(); t.albumArtist = v["albumArtist"].toString();
    t.composer = v["composer"].toString(); t.genre = v["genre"].toString(); t.year = v["year"].toString(); t.comment = v["comment"].toString();
    t.copyright = v["copyright"].toString(); t.isrc = v["isrc"].toString();
    return t;
}
juce::Uuid idOf (const var& v) { const auto s = v.toString(); return s.isEmpty() ? juce::Uuid::null() : juce::Uuid (s); }
juce::String idStr (const juce::Uuid& u) { return u.isNull() ? juce::String() : u.toString(); }
} // namespace

void MasteringDef::sync (const std::vector<std::unique_ptr<EditDef>>& edits)
{
    std::set<juce::Uuid> have;
    for (auto& e : edits) if (e != nullptr) have.insert (e->id);
    items.erase (std::remove_if (items.begin(), items.end(), [&] (const MasterItem& i) { return have.count (i.editId) == 0; }), items.end());
    ddp.clips.erase (std::remove_if (ddp.clips.begin(), ddp.clips.end(), [&] (const DdpClip& c) { return have.count (c.editId) == 0; }), ddp.clips.end());
    for (auto& e : edits)
    {
        if (e == nullptr) continue;
        if (findItem (e->id) == nullptr) { MasterItem i; i.editId = e->id; i.include = ! e->isEmpty(); items.push_back (i); }
        if (findClip (e->id) == nullptr) { DdpClip c; c.editId = e->id; c.include = ! e->isEmpty(); c.title = e->name; ddp.clips.push_back (c); }
    }
    if (findItem (selectedItem) == nullptr) selectedItem = items.empty() ? juce::Uuid::null() : items.front().editId;
    if (findClip (selectedClip) == nullptr) selectedClip = ddp.clips.empty() ? juce::Uuid::null() : ddp.clips.front().editId;
}

var MasteringDef::toVar() const
{
    var root = newObj();
    put (root, "mixer", idStr (mixerId)); put (root, "source", idStr (sourceId)); put (root, "tail", tailSeconds); put (root, "view", view);
    if (prepareOn) put (root, "prepare", true);                                                                                   // (3.83.0; absent = off, and 5 s)
    if (prepareSeconds != 5) put (root, "prepareSeconds", prepareSeconds);
    if (! stemIds.empty()) { juce::Array<var> st; for (auto& id : stemIds) st.add (id.toString()); put (root, "stems", st); }      // (3.26.0; absent = none)
    {
        var s = newObj();
        put (s, "format", (int) vm.format); put (s, "rate", vm.sampleRate); put (s, "bits", vm.bitDepth); put (s, "dither", (int) vm.dither);
        put (s, "mp3Kbps", vm.mp3Kbps); put (s, "mp3Vbr", vm.mp3Vbr); put (s, "oggQuality", vm.oggQuality); put (s, "flacLevel", vm.flacLevel); put (s, "extraFormats", vm.extraFormats); put (s, "normalise", vm.normalise);
        put (s, "peak", (double) vm.peakDb); put (s, "together", vm.peakTogether); put (s, "number", vm.numberFiles); put (s, "form", vm.feedbackForm); put (s, "formAudio", vm.formAudio); put (s, "folder", vm.folder);
        put (s, "formRate", vm.formRate); put (s, "formBits", vm.formBits); put (s, "formFolder", vm.formFolder); put (s, "formSingle", vm.formSingle);
        if (vm.formName.isNotEmpty()) put (s, "formName", vm.formName);      // (4.2.24; only when there is one: a project without it reads, and hashes, as before)
        put (s, "loudnessMode", vm.loudnessMode); put (s, "targetLufs", (double) vm.targetLufs); put (s, "ceilingDbTp", (double) vm.ceilingDbTp);
        put (s, "formNormalise", vm.formNormalise); put (s, "formLoudnessMode", vm.formLoudnessMode); put (s, "formPeak", (double) vm.formPeakDb);
        put (s, "formTargetLufs", (double) vm.formTargetLufs); put (s, "formCeilingDbTp", (double) vm.formCeilingDbTp); put (s, "formTogether", vm.formTogether);
        put (s, "album", tagsToVar (vm.album));
        put (root, "vm", s);
    }
    juce::Array<var> its;
    for (auto& i : items)
    {
        var o = newObj();
        put (o, "edit", i.editId.toString()); put (o, "include", i.include); put (o, "fileName", i.fileName); put (o, "tags", tagsToVar (i.tags));
        if (i.formVersion > 0) put (o, "formVersion", i.formVersion);       // (3.52.0: written only when an older version is chosen)
        if (i.padBeforeSeconds > 0.0) put (o, "padBefore", i.padBeforeSeconds);        // 4.5.0 (only when set)
        if (i.padAfterSeconds > 0.0)  put (o, "padAfter", i.padAfterSeconds);
        if (i.atmosGainDb != 0.0f)    put (o, "atmosGainDb", (double) i.atmosGainDb);
        if (i.levelDb != 0.0f)        put (o, "levelDb", (double) i.levelDb);          // 4.8.0 (only when set: a project without one reads, and hashes, as before)
        its.add (o);
    }
    put (root, "items", its);
    if (! atmos.busIds.empty() || ! atmos.lfeLowPass || atmos.lfeHz != 120.0f || ! atmos.dither || atmos.folder.isNotEmpty()
        || atmos.source != AtmosExportSettings::kFromMix || ! atmos.writeDolby || atmos.limit || atmos.ceilingDbTp != -1.0f || atmos.stereoPreview)      // 3.40.0 (only once it differs from the defaults)
    {
        var a = newObj();
        juce::Array<var> bs; for (auto& id : atmos.busIds) bs.add (id.toString());
        put (a, "buses", bs); put (a, "lfeLowPass", atmos.lfeLowPass); put (a, "lfeHz", (double) atmos.lfeHz); put (a, "dither", atmos.dither); put (a, "folder", atmos.folder);
        // 4.5.0 ("source" always, so that a file with buses ticked and no "source" is known to be 3.40.0's)
        put (a, "source", juce::String (atmos.source == AtmosExportSettings::kFromBuses ? "buses" : "mix"));
        if (! atmos.writeDolby) put (a, "writeDolby", false);
        if (atmos.limit) put (a, "limit", true);
        if (atmos.ceilingDbTp != -1.0f) put (a, "ceilingDbTp", (double) atmos.ceilingDbTp);
        if (atmos.stereoPreview) put (a, "stereoPreview", true);
        put (root, "atmos", a);
    }
    {
        var d = newObj();
        put (d, "upc", ddp.upc); put (d, "title", ddp.title); put (d, "performer", ddp.performer); put (d, "songwriter", ddp.songwriter);
        put (d, "composer", ddp.composer); put (d, "arranger", ddp.arranger); put (d, "language", ddp.languageCode);
        put (d, "normalise", ddp.normalise); put (d, "peak", (double) ddp.peakDb); put (d, "together", ddp.peakTogether);
        put (d, "zip", ddp.makeZip); put (d, "cue", ddp.makeCue); put (d, "folder", ddp.folder); put (d, "endPad", ddp.endPadSectors);
        juce::Array<var> cs;
        for (auto& c : ddp.clips)
        {
            var o = newObj();
            put (o, "edit", c.editId.toString()); put (o, "include", c.include); put (o, "gap", c.gapSectors); put (o, "i01", c.index01Shift); if (c.index00Shift != kIndexAuto) put (o, "i00s", c.index00Shift);
            put (o, "title", c.title); put (o, "performer", c.performer); put (o, "songwriter", c.songwriter); put (o, "composer", c.composer);
            put (o, "arranger", c.arranger); put (o, "isrc", c.isrc); put (o, "pre", c.preEmphasis); put (o, "copy", c.copyPermitted);
            cs.add (o);
        }
        put (d, "clips", cs);
        put (root, "ddp", d);
    }
    return root;
}

// 3.27.1: a number read from the file that is not a usable sample rate (garbled, absurd, infinite) means "the project's rate" (0)
static double saneRate (double r) { return std::isfinite (r) && r >= 8000.0 && r <= 384000.0 ? r : 0.0; }

void MasteringDef::fromVar (const var& root)
{
    *this = MasteringDef();
    if (! root.isObject()) return;
    mixerId = idOf (root["mixer"]); sourceId = idOf (root["source"]); tailSeconds = juce::jlimit (0.0, 30.0, (double) root["tail"]); view = juce::jlimit (0, 3, (int) root["view"]);
    prepareOn = (bool) root["prepare"];
    prepareSeconds = root.hasProperty ("prepareSeconds") ? juce::jlimit (1, 60, (int) root["prepareSeconds"]) : 5;
    if (auto* st = root["stems"].getArray())
        for (auto& v : *st) if (const auto id = idOf (v); ! id.isNull() && std::find (stemIds.begin(), stemIds.end(), id) == stemIds.end()) stemIds.push_back (id);
    const auto s = root["vm"];
    if (s.isObject())
    {
        vm.format = (MasterFormat) juce::jlimit (0, 4, (int) s["format"]); vm.sampleRate = saneRate ((double) s["rate"]); vm.bitDepth = (int) s["bits"];
        if (vm.bitDepth != 16 && vm.bitDepth != 24 && vm.bitDepth != 32) vm.bitDepth = 24;
        vm.dither = (DitherMode) juce::jlimit (0, 1, (int) s["dither"]);
        vm.mp3Kbps = juce::jlimit (0, 320, (int) s["mp3Kbps"]); vm.mp3Vbr = juce::jlimit (0, 9, (int) s["mp3Vbr"]); vm.oggQuality = juce::jlimit (0, 10, (int) s["oggQuality"]);
        vm.flacLevel = s["flacLevel"].isVoid() ? 5 : juce::jlimit (0, 8, (int) s["flacLevel"]); vm.extraFormats = juce::jlimit (0, 31, (int) s["extraFormats"]);
        vm.normalise = s["normalise"].isVoid() ? true : (bool) s["normalise"]; vm.peakDb = s["peak"].isVoid() ? -1.0f : juce::jlimit (-60.0f, 0.0f, (float) (double) s["peak"]);
        vm.peakTogether = (bool) s["together"]; vm.numberFiles = s["number"].isVoid() ? true : (bool) s["number"]; vm.feedbackForm = (bool) s["form"]; vm.formAudio = juce::jlimit (0, 2, (int) s["formAudio"]); vm.folder = s["folder"].toString();
        vm.formRate = s["formRate"].isVoid() ? 0.0 : saneRate ((double) s["formRate"]); vm.formBits = (int) s["formBits"] == 16 ? 16 : 24; vm.formFolder = s["formFolder"].toString(); vm.formName = s["formName"].toString(); vm.formSingle = (bool) s["formSingle"];
        vm.loudnessMode = juce::jlimit (0, 2, (int) s["loudnessMode"]);
        vm.targetLufs = s["targetLufs"].isVoid() ? -16.0f : juce::jlimit (-40.0f, 0.0f, (float) (double) s["targetLufs"]);
        vm.ceilingDbTp = s["ceilingDbTp"].isVoid() ? -1.0f : juce::jlimit (-20.0f, 0.0f, (float) (double) s["ceilingDbTp"]);
        vm.formNormalise = s["formNormalise"].isVoid() ? true : (bool) s["formNormalise"]; vm.formLoudnessMode = juce::jlimit (0, 2, (int) s["formLoudnessMode"]);
        vm.formPeakDb = s["formPeak"].isVoid() ? -1.0f : juce::jlimit (-60.0f, 0.0f, (float) (double) s["formPeak"]);
        vm.formTargetLufs = s["formTargetLufs"].isVoid() ? -16.0f : juce::jlimit (-40.0f, 0.0f, (float) (double) s["formTargetLufs"]);
        vm.formCeilingDbTp = s["formCeilingDbTp"].isVoid() ? -1.0f : juce::jlimit (-20.0f, 0.0f, (float) (double) s["formCeilingDbTp"]);
        vm.formTogether = (bool) s["formTogether"];
        vm.album = tagsFromVar (s["album"]);
    }
    if (auto* a = root["items"].getArray())
        for (auto& v : *a)
        {
            MasterItem i; i.editId = idOf (v["edit"]); i.include = v["include"].isVoid() ? true : (bool) v["include"];
            i.fileName = v["fileName"].toString(); i.tags = tagsFromVar (v["tags"]);
            i.formVersion = juce::jlimit (0, 100000, (int) v["formVersion"]);
            auto secs = [&v] (const char* k) { const double x = v.hasProperty (k) ? (double) v[k] : 0.0; return std::isfinite (x) ? juce::jlimit (0.0, MasterItem::kMaxPadSeconds, x) : 0.0; };
            i.padBeforeSeconds = secs ("padBefore"); i.padAfterSeconds = secs ("padAfter");                      // 4.5.0
            { const double g = v.hasProperty ("atmosGainDb") ? (double) v["atmosGainDb"] : 0.0;
              i.atmosGainDb = std::isfinite (g) ? juce::jlimit (AtmosExportSettings::kMinGainDb, AtmosExportSettings::kMaxGainDb, (float) g) : 0.0f; }
            { const double g = v.hasProperty ("levelDb") ? (double) v["levelDb"] : 0.0;                           // 4.8.0
              i.levelDb = std::isfinite (g) ? juce::jlimit (MasterItem::kMinLevelDb, MasterItem::kMaxLevelDb, (float) g) : 0.0f; }
            if (! i.editId.isNull()) items.push_back (i);
        }
    if (const auto a = root["atmos"]; a.isObject())                             // 3.40.0
    {
        if (auto* bs = a["buses"].getArray())
            for (auto& v : *bs) if (const auto id = idOf (v); ! id.isNull() && std::find (atmos.busIds.begin(), atmos.busIds.end(), id) == atmos.busIds.end()) atmos.busIds.push_back (id);
        atmos.lfeLowPass = a["lfeLowPass"].isVoid() ? true : (bool) a["lfeLowPass"];
        atmos.lfeHz = a["lfeHz"].isVoid() ? 120.0f : juce::jlimit (AtmosExportSettings::kMinLfeHz, AtmosExportSettings::kMaxLfeHz, (float) (double) a["lfeHz"]);
        atmos.dither = a["dither"].isVoid() ? true : (bool) a["dither"];
        atmos.folder = a["folder"].toString();
        // 4.5.0 (a file from 3.40.0 .. 4.4.0 has no "source": with buses ticked it goes on writing those buses)
        atmos.source = a.hasProperty ("source") ? (a["source"].toString() == "buses" ? AtmosExportSettings::kFromBuses : AtmosExportSettings::kFromMix)
                                                : (atmos.busIds.empty() ? AtmosExportSettings::kFromMix : AtmosExportSettings::kFromBuses);
        atmos.writeDolby = a["writeDolby"].isVoid() ? true : (bool) a["writeDolby"];
        atmos.limit = (bool) a.getProperty ("limit", false);
        { const double c = a.hasProperty ("ceilingDbTp") ? (double) a["ceilingDbTp"] : -1.0;
          atmos.ceilingDbTp = std::isfinite (c) ? juce::jlimit (AtmosExportSettings::kMinCeiling, AtmosExportSettings::kMaxCeiling, (float) c) : -1.0f; }
        atmos.stereoPreview = (bool) a.getProperty ("stereoPreview", false);
    }
    const auto d = root["ddp"];
    if (d.isObject())
    {
        ddp.upc = d["upc"].toString(); ddp.title = d["title"].toString(); ddp.performer = d["performer"].toString(); ddp.songwriter = d["songwriter"].toString();
        ddp.composer = d["composer"].toString(); ddp.arranger = d["arranger"].toString(); ddp.languageCode = d["language"].isVoid() ? 9 : juce::jlimit (0, 255, (int) d["language"]);
        ddp.normalise = (bool) d["normalise"]; ddp.peakDb = d["peak"].isVoid() ? -0.3f : juce::jlimit (-60.0f, 0.0f, (float) (double) d["peak"]); ddp.peakTogether = d["together"].isVoid() ? true : (bool) d["together"];
        ddp.makeZip = d["zip"].isVoid() ? true : (bool) d["zip"]; ddp.makeCue = d["cue"].isVoid() ? true : (bool) d["cue"]; ddp.folder = d["folder"].toString(); ddp.endPadSectors = juce::jlimit (0, 75 * 600, (int) d["endPad"]);
        if (auto* a = d["clips"].getArray())
            for (auto& v : *a)
            {
                DdpClip c; c.editId = idOf (v["edit"]); c.include = v["include"].isVoid() ? true : (bool) v["include"];
                c.gapSectors = juce::jlimit (-kMaxOverlapSectors, 75 * 3600, v["gap"].isVoid() ? 150 : (int) v["gap"]);
                c.title = v["title"].toString(); c.performer = v["performer"].toString(); c.songwriter = v["songwriter"].toString();
                c.composer = v["composer"].toString(); c.arranger = v["arranger"].toString(); c.isrc = v["isrc"].toString();
                c.preEmphasis = (bool) v["pre"]; c.copyPermitted = (bool) v["copy"];
                c.index01Shift = juce::jlimit (-75 * 3600, 75 * 3600, (int) v["i01"]);
                c.index00Shift = v["i00s"].isVoid() || (int) v["i00s"] == kIndexAuto ? kIndexAuto : juce::jlimit (-75 * 3600, 75 * 3600, (int) v["i00s"]);
                if (! c.editId.isNull()) ddp.clips.push_back (c);
            }
    }
}

// ----------------------------------------------------------------------------- lengths
juce::int64 masterLengthSamples (const EditDef& e, double tailSeconds)
{
    if (e.isEmpty() || e.sampleRate <= 0.0) return 0;
    const juce::int64 n = e.audibleEnd() - e.audibleStart();          // (the span a render covers: see MasterRenderBatch)
    return juce::jmax ((juce::int64) 0, n) + (juce::int64) std::llround (tailSeconds * e.sampleRate);
}

juce::int64 convertedLength (juce::int64 samples, double fromRate, double toRate)
{
    if (std::abs (fromRate - toRate) < 0.5 || fromRate <= 0.0 || toRate <= 0.0) return samples;
    return (juce::int64) std::floor ((double) samples * toRate / fromRate + 0.5);       // the same rounding as SincResampler::outputLength
}

// ----------------------------------------------------------------------------- Auto PQ
PqLayout computePq (const DdpDisc& disc, const std::vector<juce::int64>& frames)
{
    PqLayout L;
    int pos = 0, number = 0, prevIndex01 = 0, prevAudioStart = 0;
    for (size_t i = 0; i < disc.clips.size(); ++i)
    {
        const auto& c = disc.clips[i];
        if (! c.include) continue;
        const juce::int64 fr = i < frames.size() ? frames[i] : 0;
        if (fr <= 0) { L.warnings.add (c.title.isNotEmpty() ? "'" + c.title + "' is empty and is left out." : "An empty edit is left out."); continue; }
        ++number;
        PqTrack t;
        t.clipIndex = (int) i; t.editId = c.editId; t.number = number; t.frames = fr;
        // a track after the first may overlap the one before it (a negative pause): never by more than 20 s, and never starting before the one before it does
        t.gapSectors = number == 1 ? juce::jmax (150, c.gapSectors) : juce::jmax (-kMaxOverlapSectors, c.gapSectors);
        t.audioStart = pos + t.gapSectors;
        if (number > 1 && t.audioStart <= prevAudioStart) { t.audioStart = prevAudioStart + 1; t.gapSectors = t.audioStart - pos; }
        t.lengthSectors = (int) ((fr + kSamplesPerSector - 1) / kSamplesPerSector);
        t.endSector = t.audioStart + t.lengthSectors;
        // INDEX 01 normally sits where the audio starts; it can be moved (earlier = the player starts in the pause, later = it skips the first bit)
        const int lo01 = number == 1 ? 150 : prevIndex01 + 1;
        t.index01 = juce::jlimit (lo01, juce::jmax (lo01, t.endSector - 1), t.audioStart + c.index01Shift);
        // INDEX 00 is the end of the previous track (the countdown to this one starts there). It is placed independently of INDEX 01 but never after it;
        // when they are together there is no countdown and the tracks run on seamlessly.
        if (number == 1) t.index00 = 0;
        else if (c.index00Shift == kIndexAuto) t.index00 = (t.gapSectors > 0 && pos < t.index01) ? pos : -1;
        else
        {
            const int i0 = juce::jlimit (prevIndex01 + 1, juce::jmax (prevIndex01 + 1, t.index01), t.audioStart + c.index00Shift);
            t.index00 = i0 < t.index01 ? i0 : -1;
        }
        prevIndex01 = t.index01; prevAudioStart = t.audioStart;
        pos = juce::jmax (pos, t.endSector);
        L.tracks.push_back (t);
    }
    L.leadOut = L.tracks.empty() ? 150 : pos + juce::jmax (0, disc.endPadSectors);

    if (L.tracks.size() > 99) L.warnings.add ("A CD holds 99 tracks at most (there are " + juce::String ((int) L.tracks.size()) + ").");
    if (L.leadOut > kMaxCdSectors) L.warnings.add ("The disc is " + sectorsToMsf (L.leadOut) + " long: more than the 79:57 an 80 minute CD holds.");
    for (auto& t : L.tracks)
    {
        const auto& c = disc.clips[(size_t) t.clipIndex];
        const auto nm = "Track " + juce::String (t.number) + (c.title.isNotEmpty() ? " (" + c.title + ")" : juce::String());
        if (t.number > 1 && t.gapSectors < 0) L.warnings.add (nm + " overlaps the track before it by " + juce::String ((double) -t.gapSectors / 75.0, 2) + " s: the two are mixed together on the disc.");
        if (t.lengthSectors < 300) L.warnings.add (nm + " is shorter than 4 seconds (the Red Book minimum).");
        if (! isValidIsrc (c.isrc)) L.warnings.add (nm + ": the ISRC is not in the form CC-XXX-YY-NNNNN.");
    }
    if (! isValidUpc (disc.upc)) L.warnings.add ("The UPC/EAN must be 13 digits with a correct check digit.");
    return L;
}

bool isValidUpc (const juce::String& upc)
{
    if (upc.isEmpty()) return true;
    if (upc.length() != 13) return false;
    int sum = 0;
    for (int i = 0; i < 13; ++i)
    {
        if (! juce::CharacterFunctions::isDigit (upc[i])) return false;
        const int d = upc[i] - '0';
        if (i < 12) sum += (i % 2 == 0) ? d : 3 * d;
        else return d == (10 - sum % 10) % 10;
    }
    return false;
}

juce::String compactIsrc (const juce::String& isrc) { return isrc.removeCharacters ("- ").toUpperCase(); }

bool isValidIsrc (const juce::String& isrc)
{
    const auto s = compactIsrc (isrc);
    if (s.isEmpty()) return true;
    if (s.length() != 12) return false;
    for (int i = 0; i < 12; ++i)
    {
        const auto c = s[i];
        const bool letter = c >= 'A' && c <= 'Z', digit = c >= '0' && c <= '9';
        if (i < 2 && ! letter) return false;
        if (i >= 2 && i < 5 && ! (letter || digit)) return false;
        if (i >= 5 && ! digit) return false;
    }
    return true;
}

juce::String toLatin1Text (const juce::String& s)
{
    juce::String out;
    for (auto c : s)
    {
        if (c < 32) out << ' ';
        else if (c > 255) out << '?';
        else out << c;
    }
    return out;
}
} // namespace td
