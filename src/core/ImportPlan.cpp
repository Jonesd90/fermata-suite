#include "ImportPlan.h"
#include "Dither.h"
#include <map>
#include <set>
#include <regex>
#include "TextBytes.h"

namespace td
{
static bool isSeparator (juce::juce_wchar c) { return c == ' ' || c == '_' || c == '-' || c == '.' || c == '(' || c == ')' || c == '[' || c == ']' || c == '+' || c == ','; }

static juce::StringArray tokensOf (const juce::String& stem)
{
    juce::StringArray t; juce::String cur;
    for (auto c : stem) { if (isSeparator (c)) { if (cur.isNotEmpty()) t.add (cur); cur.clear(); } else cur << c; }
    if (cur.isNotEmpty()) t.add (cur);
    return t;
}
static bool hasDigit (const juce::String& s) { for (auto c : s) if (juce::CharacterFunctions::isDigit (c)) return true; return false; }
static int numberIn (const juce::String& s)
{
    juce::String d; bool started = false;
    for (auto c : s) { if (juce::CharacterFunctions::isDigit (c)) { d << c; started = true; } else if (started) break; }
    return d.isEmpty() ? 0 : d.substring (0, 6).getIntValue();
}

juce::StringArray readIXmlTrackNames (const juce::File& f, int channels)
{
    juce::StringArray names;
    std::unique_ptr<juce::FileInputStream> in (f.createInputStream());
    if (in == nullptr || in->getTotalLength() < 44) return names;
    char hdr[12]; if (in->read (hdr, 12) != 12 || (std::memcmp (hdr, "RIFF", 4) != 0 && std::memcmp (hdr, "RF64", 4) != 0) || std::memcmp (hdr + 8, "WAVE", 4) != 0) return names;
    while (! in->isExhausted())
    {
        char id[4]; if (in->read (id, 4) != 4) break;
        const auto size = (juce::uint32) in->readInt();
        if (std::memcmp (id, "iXML", 4) == 0 && size < 4u * 1024u * 1024u)
        {
            juce::MemoryBlock mb; in->readIntoMemoryBlock (mb, (juce::int64) size);
            // (textFromBytes: bytes that are not valid UTF-8 are read as the Windows code page instead of being taken as UTF-8 anyway, which made
            // the XML reader read past the end of the text - 3.0.0 fuzz test)
            auto xml = juce::XmlDocument::parse (textFromBytes (mb.getData(), mb.getSize()));
            if (xml != nullptr)
                if (auto* tl = xml->getChildByName ("TRACK_LIST"))
                {
                    for (int c = 0; c < channels; ++c) names.add ({});
                    for (auto* t : tl->getChildWithTagNameIterator ("TRACK"))
                    {
                        const int number = t->getChildElementAllSubText ("INTERLEAVE_INDEX", "0").getIntValue();
                        const int idx = number > 0 ? number - 1 : -1;        // (1-based; "-2147483648" minus one overflowed: 3.0.0 fuzz test)
                        const auto nm = t->getChildElementAllSubText ("NAME", {}).trim();
                        if (juce::isPositiveAndBelow (idx, channels) && nm.isNotEmpty()) names.set (idx, nm);
                    }
                }
            return names;
        }
        const juce::int64 next = in->getPosition() + (juce::int64) size + (size & 1u);
        if (next <= in->getPosition() || next > in->getTotalLength()) break;
        in->setPosition (next);
    }
    return names;
}

std::vector<ImportSource> inspectFiles (juce::AudioFormatManager& fm, const juce::Array<juce::File>& files, juce::StringArray& problems,
                                        const std::function<bool (int, int)>& progress)
{
    std::vector<ImportSource> out;
    int done = 0;
    for (auto& f : files)
    {
        if (progress && ! progress (done, files.size())) break;
        ++done;
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
        if (r == nullptr || r->numChannels < 1 || r->lengthInSamples < 1) { problems.add (f.getFileName() + " could not be read"); continue; }
        ImportSource s; s.file = f; s.channels = (int) r->numChannels; s.length = r->lengthInSamples; s.sampleRate = r->sampleRate;
        s.floatData = r->usesFloatingPointData; s.modified = f.getLastModificationTime();
        // 4.7.0: a Broadcast Wave file says when its recording began ("2026-11-03" and "19:42:07", the separators as the recorder wrote them)
        {
            auto numbers = [] (const juce::String& text) { juce::StringArray n; n.addTokens (text.retainCharacters ("0123456789-:./ "), "-:./ ", ""); n.removeEmptyStrings(); return n; };
            const auto d = numbers (r->metadataValues.getValue (juce::WavAudioFormat::bwavOriginationDate, {}));
            const auto t = numbers (r->metadataValues.getValue (juce::WavAudioFormat::bwavOriginationTime, {}));
            if (d.size() == 3 && t.size() == 3)
            {
                const int y = d[0].getIntValue(), mo = d[1].getIntValue(), day = d[2].getIntValue();
                const int hh = t[0].getIntValue(), mi = t[1].getIntValue(), ss = t[2].getIntValue();
                if (y >= 1990 && y < 2200 && mo >= 1 && mo <= 12 && day >= 1 && day <= 31 && hh >= 0 && hh < 24 && mi >= 0 && mi < 60 && ss >= 0 && ss < 62)
                    s.recorded = juce::Time (y, mo - 1, day, hh, mi, ss, 0, true);
            }
        }
        if (s.channels > 2 && f.hasFileExtension ("wav;wave;bwf")) s.channelNames = readIXmlTrackNames (f, s.channels);
        out.push_back (std::move (s));
    }
    return out;
}

ImportPlan buildImportPlan (std::vector<ImportSource> sources, ImportNaming naming)
{
    const bool tryAll = naming == ImportNaming::Auto;
    ImportPlan plan; plan.sources = std::move (sources);
    auto& S = plan.sources;
    struct Item { int src; juce::StringArray tok; juce::String stem; };
    std::vector<Item> flat;                                            // mono / stereo files
    // ---- polyphonic files: each is a take on its own
    for (int i = 0; i < (int) S.size(); ++i)
    {
        if (S[(size_t) i].channels > 2)
        {
            ImportTake t; t.length = S[(size_t) i].length; t.sampleRate = S[(size_t) i].sampleRate; t.modified = S[(size_t) i].modified;
            t.number = numberIn (S[(size_t) i].file.getFileNameWithoutExtension());
            for (int c = 0; c < S[(size_t) i].channels; ++c)
            {
                ImportPart p; p.source = i; p.channel = c;
                const auto nm = c < S[(size_t) i].channelNames.size() ? S[(size_t) i].channelNames[c] : juce::String();
                p.trackName = nm.isNotEmpty() ? nm : "Ch " + juce::String (c + 1);
                p.trackKey = p.trackName.toLowerCase(); p.trackChannels = 1;
                t.parts.push_back (p);
            }
            plan.takes.push_back (std::move (t));
        }
        else flat.push_back ({ i, tokensOf (S[(size_t) i].file.getFileNameWithoutExtension()), S[(size_t) i].file.getFileNameWithoutExtension() });
    }

    // ---- SADiE: "<piece>-<mic><take>.wav", the take number (two digits) stuck to the end of the mic's name: "Beata es Virgo Maria-Omni07" = mic Omni,
    //      take 7; "...-VO107" = mic VO1, take 7; "...-2007" = mic 20 (a track SADiE was not given a name for), take 7. Every file of a take is exactly
    //      the same length (SADiE records them together), which is how this reading is confirmed; each piece's takes share its mics.
    {
        struct SHit { int idx; juce::String piece, mic; int take; };
        auto parse = [] (const juce::String& stem, int d, SHit& h)
        {
            const int dash = stem.lastIndexOfChar ('-');
            if (dash <= 0) return false;
            const auto piece = stem.substring (0, dash).trim(), rest = stem.substring (dash + 1).trim();
            if (piece.isEmpty() || rest.length() <= d) return false;
            const auto digits = rest.getLastCharacters (d), mic = rest.dropLastCharacters (d).trim();
            if (! digits.containsOnly ("0123456789") || mic.isEmpty() || mic.containsAnyOf ("._ ") || ! juce::CharacterFunctions::isLetterOrDigit (mic[0])) return false;
            h.piece = piece; h.mic = mic; h.take = digits.getIntValue();
            return true;
        };
        std::vector<SHit> best; double bestScore = -1.0;
        for (int d : { 2, 3 })
        {
            std::vector<SHit> hits;
            for (int k = 0; k < (int) flat.size(); ++k) { SHit h; if (parse (flat[(size_t) k].stem, d, h)) { h.idx = k; hits.push_back (h); } }
            const bool forced = naming == ImportNaming::Sadie;                                // (chosen in the import window: half the files will do)
            if (! (tryAll || forced) || hits.size() < 2 || (forced ? hits.size() * 2 < flat.size() : (hits.size() < 4 || hits.size() * 5 < flat.size() * 4))) continue;   // at least 80 % of the files
            std::map<std::pair<juce::String, int>, std::vector<const SHit*>> groups;
            for (auto& h : hits) groups[{ h.piece.toLowerCase(), h.take }].push_back (&h);
            if (groups.size() < 2) continue;
            bool ok = true; int sameLen = 0;
            std::map<juce::String, std::pair<std::set<juce::String>, size_t>> perPiece;       // piece -> (all its mics, its biggest take)
            for (auto& kv : groups)
            {
                std::set<juce::String> mics;
                for (auto* h : kv.second) if (! mics.insert (h->mic.toLowerCase()).second) ok = false;     // the same mic twice in a take
                auto& pp = perPiece[kv.first.first];
                for (auto& m : mics) pp.first.insert (m);
                pp.second = juce::jmax (pp.second, kv.second.size());
                bool same = true;
                for (auto* h : kv.second) if (std::abs (S[(size_t) flat[(size_t) h->idx].src].length - S[(size_t) flat[(size_t) kv.second.front()->idx].src].length) > 64) same = false;
                if (same) ++sameLen;
            }
            for (auto& kv : perPiece) if (kv.second.second < 2 || (double) kv.second.first.size() > 1.5 * (double) kv.second.second) ok = false;   // the takes share their mics
            const double lenShare = (double) sameLen / (double) groups.size();
            if (! ok || lenShare < (forced ? 0.0 : 0.8)) continue;                             // (SADiE's takes are exactly the same length on every mic)
            const double score = lenShare + (d == 2 ? 0.001 : 0.0);
            if (score > bestScore) { bestScore = score; best = std::move (hits); }
        }
        if (! best.empty())
        {
            std::map<std::pair<juce::String, int>, std::vector<const SHit*>> groups;
            for (auto& h : best) groups[{ h.piece.toLowerCase(), h.take }].push_back (&h);
            for (auto& kv : groups)
            {
                ImportTake t; const auto& first = S[(size_t) flat[(size_t) kv.second.front()->idx].src];
                t.length = first.length; t.sampleRate = first.sampleRate; t.modified = first.modified; t.number = kv.first.second;
                t.piece = kv.second.front()->piece;
                for (auto* h : kv.second)
                {
                    const auto& src = S[(size_t) flat[(size_t) h->idx].src];
                    ImportPart p; p.source = flat[(size_t) h->idx].src; p.channel = -1;
                    p.trackName = h->mic; p.trackKey = p.trackName.toLowerCase();
                    p.trackChannels = src.channels >= 2 ? 2 : 1;
                    t.length = juce::jmax (t.length, src.length);
                    if (src.modified < t.modified) t.modified = src.modified;
                    t.parts.push_back (p);
                }
                plan.takes.push_back (std::move (t));
            }
            plan.notes.add ("The file names were read as SADiE's (piece-mic + take number): every take of a piece is on the same tracks, one per mic.");
            plan.readAs = "SADiE";
            std::set<int> taken; for (auto& h : best) taken.insert (h.idx);
            std::vector<Item> rest; for (int k = 0; k < (int) flat.size(); ++k) if (! taken.count (k)) rest.push_back (flat[(size_t) k]);
            flat = std::move (rest);
        }
    }

    // ---- names like "A Winter Ride 015_piano-L.wav": <piece> <take number>_<instrument or mic>[-L|-R|-C] (Pyramix). The piece may be missing
    //      ("001_1-C.wav", "0_OMNI-L.wav") and several pieces may be in one import ("CT TEST 002_1-C" beside "104_1-C"). Every file that follows
    //      this pattern is placed by what its name says: every take shares the same tracks (one per instrument / mic name).
    {
        static const std::regex pat (R"(^(?:(.*?)[ ]+)?(\d{1,4})_(.+)$)");
        static const std::regex patNoNumber (R"(^(.*?)_(.+)$)");          // "LV1 - Gravity_Omni-L": Pyramix leaves the number off the first take
        struct Hit { int idx; juce::String piece, inst; int num; bool strict = true; };    // strict: a piece name and 2 - 4 digits (what this pattern was before 2.78)
        // the same piece may be spelt a little differently ("LV01 - Gravity" / "LV1 - Gravity"): numbers are compared without their leading zeros
        auto pieceKey = [] (const juce::String& piece)
        {
            juce::String k; bool inNum = false, lead = false;
            for (auto c : piece.toLowerCase().trim())
            {
                if (juce::CharacterFunctions::isDigit (c)) { if (! inNum) { inNum = true; lead = true; } if (lead && c == '0') continue; lead = false; k << c; }
                else { if (inNum && lead) k << '0'; inNum = false; lead = false; k << c; }
            }
            if (inNum && lead) k << '0';
            return k;
        };
        // "AB 01_01.L": what follows the '_' is a second number, not an instrument or mic (Pro Tools-style names, handled further down)
        auto instIsNumber = [] (const juce::String& inst)
        {
            auto t = tokensOf (inst);
            if (t.size() >= 2 && (t[t.size() - 1].equalsIgnoreCase ("L") || t[t.size() - 1].equalsIgnoreCase ("R"))) t.remove (t.size() - 1);
            return t.size() > 0 && t.joinIntoString ("").containsOnly ("0123456789");
        };
        std::vector<Hit> hits;
        std::set<juce::String> numberedPieces;
        for (int k = 0; k < (int) flat.size(); ++k)
        {
            std::smatch m; const std::string stem = flat[(size_t) k].stem.toStdString();
            if (std::regex_match (stem, m, pat) && ! instIsNumber (juce::String (m[3].str())))
            {
                hits.push_back ({ k, juce::String (m[1].str()).trim(), juce::String (m[3].str()).trim(), juce::String (m[2].str()).getIntValue(),
                                  m[1].length() > 0 && m[2].length() >= 2 });
                numberedPieces.insert (pieceKey (hits.back().piece));
            }
        }
        if (! hits.empty())
            for (int k = 0; k < (int) flat.size(); ++k)
            {
                bool already = false; for (auto& h : hits) if (h.idx == k) { already = true; break; }
                if (already) continue;
                std::smatch m; const std::string stem = flat[(size_t) k].stem.toStdString();
                if (std::regex_match (stem, m, patNoNumber) && m[1].length() > 0 && numberedPieces.count (pieceKey (juce::String (m[1].str()).trim())) != 0)
                    hits.push_back ({ k, juce::String (m[1].str()).trim(), juce::String (m[2].str()).trim(), 0 });       // the take without a number comes first
            }
        bool shared = false;                                               // the takes must share their tracks ("01_Kick", "02_Snare" are one take's tracks, not takes)
        {
            std::map<std::pair<juce::String, int>, std::set<juce::String>> g; std::set<juce::String> all;
            auto instKey = [] (juce::String inst) { if (inst.endsWithIgnoreCase ("-C") || inst.endsWithIgnoreCase ("_C")) inst = inst.dropLastCharacters (2).trim(); return inst.toLowerCase(); };
            for (auto& h : hits) { g[{ pieceKey (h.piece), h.num }].insert (instKey (h.inst)); all.insert (instKey (h.inst)); }
            size_t biggest = 0; for (auto& kv : g) biggest = juce::jmax (biggest, kv.second.size());
            shared = g.size() >= 2 && biggest >= 2 && (double) all.size() <= 1.5 * (double) biggest;
            if (g.size() == 1)                                             // one take ("Song 001_gtr-L", "Song 001_gtr-R"): only in the strict form
            {
                shared = true;
                for (auto& h : hits) if (! h.strict) shared = false;
            }
        }
        const bool forcedPy = naming == ImportNaming::Pyramix;
        if ((tryAll || forcedPy) && (shared || forcedPy) && hits.size() >= 2 && (forcedPy ? hits.size() * 2 >= flat.size() : hits.size() * 5 >= flat.size() * 4))   // at least 80 % of the files follow the pattern
        {
            std::map<juce::String, std::map<juce::String, int>> spellings;      // piece key -> spelling -> how often
            for (auto& h : hits) spellings[pieceKey (h.piece)][h.piece]++;
            std::map<juce::String, juce::String> pieceName;
            for (auto& kv : spellings) { int best = -1; for (auto& sp : kv.second) if (sp.second > best) { best = sp.second; pieceName[kv.first] = sp.first; } }
            std::map<std::pair<juce::String, int>, std::vector<Hit>> groups;
            for (auto& h : hits) groups[{ pieceKey (h.piece), h.num }].push_back (h);
            for (auto& kv : groups)
            {
                ImportTake t; const auto& first = S[(size_t) flat[(size_t) kv.second.front().idx].src];
                t.length = first.length; t.sampleRate = first.sampleRate; t.modified = first.modified; t.number = kv.first.second;
                t.piece = pieceName[kv.first.first];
                std::set<juce::String> used;
                for (auto& h : kv.second)
                {
                    const auto& src = S[(size_t) flat[(size_t) h.idx].src];
                    ImportPart p; p.source = flat[(size_t) h.idx].src; p.channel = -1;
                    juce::String inst = h.inst;
                    if (inst.endsWithIgnoreCase ("-C") || inst.endsWithIgnoreCase ("_C")) inst = inst.dropLastCharacters (2).trim();   // "C" = a mono track
                    if (inst.isEmpty()) inst = h.inst;
                    p.trackName = inst;                                    // every piece shares the same tracks (the same instrument / mic names)
                    p.trackKey = p.trackName.toLowerCase();
                    if (used.count (p.trackKey))
                    {   // (3.46.1: said - the file used to be left out of the import without a word)
                        plan.notes.add (src.file.getFileName() + " was left out: take " + juce::String (kv.first.second) + (t.piece.isNotEmpty() ? " of " + t.piece : juce::String())
                                        + " already has a file for " + inst + ". Rename one of the two and import it again if both are wanted.");
                        continue;
                    }
                    used.insert (p.trackKey);
                    p.trackChannels = src.channels >= 2 ? 2 : 1;
                    t.length = juce::jmax (t.length, src.length);
                    if (src.modified < t.modified) t.modified = src.modified;
                    t.parts.push_back (p);
                }
                plan.takes.push_back (std::move (t));
            }
            plan.notes.add ("The file names (piece, take number, instrument) were used to put every take of a piece on the same tracks.");
            plan.readAs = "Pyramix";
            std::set<int> taken; for (auto& h : hits) taken.insert (h.idx);
            std::vector<Item> rest; for (int k = 0; k < (int) flat.size(); ++k) if (! taken.count (k)) rest.push_back (flat[(size_t) k]);
            flat = std::move(rest);
        }
    }

    // ---- names that carry the take number in a word, whatever the lengths ("Ave Maria 8 AB 01.L", "Ave Maria 8 SPOT1 01", "Ave Maria 8 ROOM 414 01.R",
    //      "12 Ave Maria 8 AB 12.L": Pro Tools and others). A word with a number in it at a fixed place - the k-th word from the start, or from the
    //      end with a last L / R not counted - is the same in every file of a take and different from take to take: grouping by it does not need
    //      the files of a take to have the same length (in Pro Tools they often do not). A second number that also goes with the take (a clip
    //      number at the end when the take number is at the start) comes off the track names too. Used below when the grouping by length
    //      leaves every take with tracks of its own.
    struct NumGroup { int value; std::vector<std::pair<Item, juce::String>> items; };      // the item and its track name (the take words taken out)
    std::vector<NumGroup> numGroups;
    if (flat.size() >= 4 && (tryAll || naming == ImportNaming::ProTools))
    {
        auto isSideWord = [] (const juce::String& w) { return w.equalsIgnoreCase ("L") || w.equalsIgnoreCase ("R") || w.equalsIgnoreCase ("C") || w.equalsIgnoreCase ("Left") || w.equalsIgnoreCase ("Right"); };   // (C: Pyramix's mono "-C")
        auto isNumWord = [] (const juce::String& w) { return w.isNotEmpty() && w.length() <= 6 && w.containsOnly ("0123456789"); };
        auto coreEnd = [&] (const juce::StringArray& t) { return t.size() - (t.size() >= 2 && isSideWord (t[t.size() - 1]) ? 1 : 0); };   // (exclusive)
        auto groupKey = [] (const juce::String& w) { return w.toLowerCase().removeCharacters ("0123456789") + "#" + juce::String (numberIn (w)); };   // "01" = "1"
        double bestScore = -1.0;
        for (int fromStart = 0; fromStart <= 1; ++fromStart)
            for (int k = 1; k <= 6; ++k)
            {
                struct G { int value = 0; std::vector<std::pair<Item, juce::StringArray>> items; };
                std::map<juce::String, G> groups; bool ok = true;
                for (auto& it : flat)
                {
                    juce::StringArray t = it.tok;
                    const int end = coreEnd (t), idx = fromStart ? k - 1 : end - k;
                    if (idx < 0 || idx >= end || end < 2 || ! hasDigit (t[idx])) { ok = false; break; }
                    auto& g = groups[groupKey (t[idx])]; g.value = numberIn (t[idx]);
                    t.remove (idx); g.items.push_back ({ it, t });
                }
                if (! ok || groups.size() < 2) continue;
                // a second number that goes with the take: the j-th whole number from the end (before an L / R), the same in every file of a
                // take, not the same in every take ("12 Ave Maria 8 AB 12.L": the 12 at the end; the 8 is in every name and stays)
                for (int j = 1; j <= 2; ++j)
                {
                    auto numIdx = [&] (const juce::StringArray& t) { int seen = 0; for (int i = coreEnd (t) - 1; i >= 0; --i) if (isNumWord (t[i]) && ++seen == j) return i; return -1; };
                    bool constant = true; std::set<int> values;
                    for (auto& kv : groups)
                    {
                        int v0 = -1;
                        for (auto& x : kv.second.items)
                        {
                            const int i = numIdx (x.second); if (i < 0) { constant = false; break; }
                            const int v = x.second[i].getIntValue();
                            if (v0 < 0) v0 = v; else if (v != v0) { constant = false; break; }
                        }
                        if (! constant) break;
                        values.insert (v0);
                    }
                    if (! constant || values.size() < 2) continue;
                    for (auto& kv : groups) for (auto& x : kv.second.items) x.second.remove (numIdx (x.second));
                    break;
                }
                std::set<juce::String> all; size_t biggest = 0; int sameLength = 0;
                for (auto& kv : groups)
                {
                    std::set<juce::String> keys;
                    for (auto& x : kv.second.items) if (! keys.insert (x.second.joinIntoString (" ").trim().toLowerCase()).second) ok = false;     // the same track twice in a take
                    for (auto& x : keys) all.insert (x);
                    biggest = juce::jmax (biggest, kv.second.items.size());
                    bool same = true; for (auto& x : kv.second.items) if (std::abs (S[(size_t) x.first.src].length - S[(size_t) kv.second.items.front().first.src].length) > 64) same = false;
                    if (same) ++sameLength;
                }
                if (! ok || biggest < 2 || (double) all.size() > 1.5 * (double) biggest) continue;   // the takes must share their tracks
                // takes that each hold (nearly) all the tracks - a word that mixes take numbers and mic numbers ("001_1-C", "001_OMNI-L") does not;
                // then takes whose files are the same length (a grouping by track number would make 'takes' of different lengths); then more
                // takes; then the last word
                double coverage = 0.0; for (auto& kv : groups) coverage += (double) kv.second.items.size() / (double) all.size();
                coverage /= (double) groups.size();
                const double score = 100.0 * std::round (20.0 * coverage) + 10.0 * std::round (10.0 * (double) sameLength / (double) groups.size())
                                   + 0.001 * (double) groups.size() + (! fromStart && k == 1 ? 0.0001 : 0.0);
                if (score > bestScore)
                {
                    bestScore = score; numGroups.clear();
                    for (auto& kv : groups)
                    {
                        NumGroup ng; ng.value = kv.second.value;
                        for (auto& x : kv.second.items)
                        {
                            auto w = x.second;                                     // "1 C" -> "1": the C only says the file is mono (Pyramix)
                            if (w.size() >= 2 && w[w.size() - 1].equalsIgnoreCase ("C")) w.remove (w.size() - 1);
                            ng.items.push_back ({ x.first, w.joinIntoString (" ").trim() });
                        }
                        numGroups.push_back (std::move (ng));
                    }
                }
            }
    }

    // ---- mono / stereo files: the ones with the same length (and rate) are one take
    std::sort (flat.begin(), flat.end(), [&] (const Item& a, const Item& b)
    {
        const auto &x = S[(size_t) a.src], &y = S[(size_t) b.src];
        if (x.sampleRate != y.sampleRate) return x.sampleRate < y.sampleRate;
        if (x.length != y.length) return x.length < y.length;
        return a.stem.compareNatural (b.stem) < 0;
    });
    std::vector<std::vector<Item>> clusters;
    for (auto& it : flat)
    {
        const auto& s = S[(size_t) it.src];
        if (! clusters.empty())
        {
            const auto& last = S[(size_t) clusters.back().back().src];
            if (last.sampleRate == s.sampleRate && std::abs (last.length - s.length) <= 64) { clusters.back().push_back (it); continue; }
        }
        clusters.push_back ({ it });
    }

    // ---- which word in the file names is the take number? (the same in every file of a take, different from take to take)
    int tokPos = 0; bool haveTok = false;                              // >0: from the left (1-based), <0: from the right
    std::vector<int> takeWords;                                        // EVERY word position that is a take number (names like "tk.01_01" carry it twice)
    if (clusters.size() > 1)
    {
        double bestScore = 0.0;
        for (int sign : { 1, -1 })
            for (int pos = 1; pos <= 8; ++pos)
            {
                std::set<juce::String> values; int agree = 0, usable = 0; bool anyDigit = false;
                for (auto& c : clusters)
                {
                    juce::String v; bool same = true, have = true;
                    for (auto& it : c)
                    {
                        const int n = it.tok.size(), idx = sign > 0 ? pos - 1 : n - pos;
                        if (idx < 0 || idx >= n) { have = false; break; }
                        if (v.isEmpty()) v = it.tok[idx]; else if (v != it.tok[idx]) same = false;
                    }
                    if (! have) continue;
                    ++usable; if (same) { ++agree; values.insert (v); anyDigit = anyDigit || hasDigit (v); }
                }
                if (usable < (int) clusters.size() || agree < (int) clusters.size()) continue;
                if ((int) values.size() < (int) clusters.size()) continue;      // must differ from take to take
                const double score = (anyDigit ? 2.0 : 1.0) + (sign > 0 ? 0.01 : 0.0) - 0.001 * pos;
                if (anyDigit) takeWords.push_back (sign * pos);
                if (score > bestScore) { bestScore = score; tokPos = sign * pos; haveTok = true; }
            }
    }
    // one single cluster (every file the same length): maybe it is several takes of identical length. A word that splits it into
    // equal groups with the same set of track names is the take number.
    if (! haveTok && clusters.size() == 1 && clusters[0].size() >= 2)
    {
        double bestScore = 0.0;
        for (int sign : { 1, -1 })
            for (int pos = 1; pos <= 8; ++pos)
            {
                std::map<juce::String, std::set<juce::String>> groups; bool ok = true, anyDigit = false;
                for (auto& it : clusters[0])
                {
                    const int n = it.tok.size(), idx = sign > 0 ? pos - 1 : n - pos;
                    if (idx < 0 || idx >= n) { ok = false; break; }
                    juce::StringArray t = it.tok; const auto v = t[idx]; t.remove (idx);
                    if (! groups[v].insert (t.joinIntoString (" ").trim().toLowerCase()).second) { ok = false; break; }   // same track twice in a group
                    anyDigit = anyDigit || hasDigit (v);
                }
                if (! ok || ! anyDigit || groups.size() < 2) continue;
                for (auto& kv : groups) if (kv.second != groups.begin()->second || kv.second.size() < 2) ok = false;   // 'Mic 1', 'Mic 2' alone stay one take
                if (! ok) continue;
                const double score = (anyDigit ? 2.0 : 1.0) + (sign > 0 ? 0.01 : 0.0) - 0.001 * pos;
                if (score > bestScore) { bestScore = score; tokPos = sign * pos; haveTok = true; }
            }
    }
    auto tokenOf = [&] (const Item& it) -> juce::String
    {
        if (! haveTok) return {};
        const int n = it.tok.size(), idx = tokPos > 0 ? tokPos - 1 : n + tokPos;
        return (idx >= 0 && idx < n) ? it.tok[idx] : juce::String();
    };
    if (haveTok && std::find (takeWords.begin(), takeWords.end(), tokPos) == takeWords.end()) takeWords.push_back (tokPos);
    auto keyOf = [&] (const Item& it) -> juce::String
    {
        juce::StringArray t = it.tok;
        if (haveTok)
        {
            std::set<int> drop;                                                     // all the take-number words of this name (a word position from the left or from the right)
            const int n = t.size();
            for (int pos : takeWords) { const int idx = pos > 0 ? pos - 1 : n + pos; if (idx >= 0 && idx < n) drop.insert (idx); }
            for (auto i = drop.rbegin(); i != drop.rend(); ++i) t.remove (*i);
        }
        return t.joinIntoString (" ").trim();
    };

    // ---- clusters that hold the same track twice are really several takes of the same length: split them by the take word
    std::vector<std::vector<Item>> takesFlat;
    for (auto& c : clusters)
    {
        std::set<juce::String> seen; bool dup = false;
        for (auto& it : c) { const auto k = keyOf (it).toLowerCase(); if (seen.count (k)) dup = true; seen.insert (k); }
        if (! dup || ! haveTok) { takesFlat.push_back (c); continue; }
        std::map<juce::String, std::vector<Item>> byTok;
        for (auto& it : c) byTok[tokenOf (it)].push_back (it);
        for (auto& kv : byTok) takesFlat.push_back (kv.second);
        plan.notes.add ("Several takes have exactly the same length; they were told apart by the number in the file names.");
    }

    // ---- did the grouping by length give takes that share their tracks? If every take ended up with tracks of its own (860 tracks for 44 takes)
    //      and the take number in the names groups them properly, that grouping is used instead.
    bool useNumbers = false;
    if (! numGroups.empty())
    {
        std::set<juce::String> keys; size_t biggest = 0;
        for (auto& c : takesFlat) { biggest = juce::jmax (biggest, c.size()); for (auto& it : c) keys.insert (keyOf (it).toLowerCase()); }
        useNumbers = takesFlat.size() < 2 || (double) keys.size() > 1.5 * (double) juce::jmax<size_t> (1, biggest);
        if (naming == ImportNaming::ProTools) useNumbers = true;              // (chosen in the import window)
    }
    if (useNumbers)
    {
        takesFlat.clear();
        // a run of words every track name starts with ("Ave Maria 8") is the piece, not the track: it comes off the names when what is left
        // still tells every track apart (and there are enough tracks for that to mean something)
        std::vector<juce::StringArray> words; std::set<juce::String> distinct;
        for (auto& g : numGroups) for (auto& x : g.items) { words.push_back (tokensOf (x.second)); distinct.insert (x.second.toLowerCase()); }
        int common = 0;
        if (distinct.size() >= 4)
            for (;; ++common)
            {
                bool same = true;
                for (auto& w : words) if (w.size() <= common + 1 || ! w[common].equalsIgnoreCase (words.front()[common])) { same = false; break; }
                if (! same) break;
            }
        // and a last word every name has before its L / R ("AB 01-01": the "-01" Pro Tools adds when a clip is cut) comes off too
        bool dropLast = distinct.size() >= 4;
        auto lastWordIdx = [] (const juce::StringArray& w) { const bool side = w.size() >= 2 && (w[w.size() - 1].equalsIgnoreCase ("L") || w[w.size() - 1].equalsIgnoreCase ("R")); return w.size() - 1 - (side ? 1 : 0); };
        for (auto& w : words) { const int i = lastWordIdx (w); if (i <= common || ! w[i].equalsIgnoreCase (words.front()[lastWordIdx (words.front())])) { dropLast = false; break; } }
        auto tidy = [&] (juce::StringArray w) { if (dropLast) w.remove (lastWordIdx (w)); if (common > 0) w.removeRange (0, common); return w; };
        if (dropLast || common > 0)
        {
            std::set<juce::String> after;
            for (auto& g : numGroups) for (auto& x : g.items) after.insert (tidy (tokensOf (x.second)).joinIntoString (" ").toLowerCase());
            if (after.size() != distinct.size()) { dropLast = false; common = 0; }
        }
        for (auto& g : numGroups)
        {
            ImportTake t; const auto& first = S[(size_t) g.items.front().first.src];
            t.length = first.length; t.sampleRate = first.sampleRate; t.modified = first.modified; t.number = g.value;
            for (auto& x : g.items)
            {
                const auto& src = S[(size_t) x.first.src];
                ImportPart p; p.source = x.first.src; p.channel = -1;
                auto w = tidy (tokensOf (x.second));
                p.trackName = w.joinIntoString (" ").trim(); if (p.trackName.isEmpty()) p.trackName = x.second;
                p.trackKey = p.trackName.toLowerCase();
                p.trackChannels = src.channels >= 2 ? 2 : 1;
                t.length = juce::jmax (t.length, src.length);
                if (src.modified < t.modified) t.modified = src.modified;
                t.parts.push_back (p);
            }
            plan.takes.push_back (std::move (t));
        }
        plan.notes.add ("The take number in the file names was used to put every take on the same tracks (the files of a take need not be the same length).");
        plan.readAs = "Pro Tools";
    }

    if (! takesFlat.empty() && plan.readAs.isEmpty()) plan.readAs = "file lengths";
    for (auto& c : takesFlat)
    {
        ImportTake t; const auto& first = S[(size_t) c.front().src];
        t.length = first.length; t.sampleRate = first.sampleRate; t.modified = first.modified;
        t.number = haveTok ? numberIn (tokenOf (c.front())) : 0;
        for (auto& it : c)
        {
            ImportPart p; p.source = it.src; p.channel = -1;
            p.trackName = keyOf (it); if (p.trackName.isEmpty()) p.trackName = it.stem;
            p.trackKey = p.trackName.toLowerCase();
            p.trackChannels = S[(size_t) it.src].channels >= 2 ? 2 : 1;
            t.parts.push_back (p);
            if (S[(size_t) it.src].modified < t.modified) t.modified = S[(size_t) it.src].modified;
        }
        plan.takes.push_back (std::move (t));
    }

    // ---- order: by the take numbers if every take has its own, else by the time the files were made, else by name
    bool numbersOk = ! plan.takes.empty();
    { std::set<std::pair<juce::String, int>> nums; for (auto& t : plan.takes) { if (t.number < 0 || nums.count ({ t.piece.toLowerCase(), t.number })) numbersOk = false; nums.insert ({ t.piece.toLowerCase(), t.number }); } }
    std::stable_sort (plan.takes.begin(), plan.takes.end(), [&] (const ImportTake& a, const ImportTake& b)
    {
        if (numbersOk) { const int c = a.piece.compareNatural (b.piece); return c != 0 ? c < 0 : a.number < b.number; }
        if (a.modified != b.modified) return a.modified < b.modified;
        return S[(size_t) a.parts.front().source].file.getFileName().compareNatural (S[(size_t) b.parts.front().source].file.getFileName()) < 0;
    });
    if (! numbersOk && plan.takes.size() > 1) plan.notes.add ("No take numbers were found in the names, so the takes are in the order the files were made.");

    // ---- tidy the track names: "0105 L tk" -> "L" (a leading track number that every name has, and a last word "tk" / "take" that every name has)
    {
        std::vector<ImportPart*> all; for (auto& t : plan.takes) for (auto& p : t.parts) all.push_back (&p);
        auto tryTidy = [&] (const std::function<juce::String (const juce::StringArray&)>& fn)
        {
            if (all.empty()) return;
            std::map<juce::String, juce::String> keyToNew, newToKey;                  // old key -> new name; a tidy that would make two tracks the same is not done
            for (auto* p : all)
            {
                const auto nn = fn (tokensOf (p->trackName));
                if (nn.isEmpty()) return;
                const auto ok = p->trackKey, nk = nn.toLowerCase();
                if (keyToNew.count (ok) && keyToNew[ok] != nn) return;
                if (newToKey.count (nk) && newToKey[nk] != ok) return;
                keyToNew[ok] = nn; newToKey[nk] = ok;
            }
            for (auto* p : all) { p->trackName = keyToNew[p->trackKey]; p->trackKey = p->trackName.toLowerCase(); }
        };
        auto allNames = [&] (const std::function<bool (const juce::StringArray&)>& test) { for (auto* p : all) if (! test (tokensOf (p->trackName))) return false; return ! all.empty(); };
        auto isNumberWord = [] (const juce::String& w) { return w.length() >= 2 && w.containsOnly ("0123456789"); };
        auto isTakeWord = [] (const juce::String& w) { return w.equalsIgnoreCase ("tk") || w.equalsIgnoreCase ("take") || w.equalsIgnoreCase ("tke"); };
        if (allNames ([&] (const juce::StringArray& t) { return t.size() >= 2 && isNumberWord (t[0]); }))
            tryTidy ([] (const juce::StringArray& t) { juce::StringArray r = t; r.remove (0); return r.joinIntoString (" "); });
        if (allNames ([&] (const juce::StringArray& t) { return t.size() >= 2 && isTakeWord (t[t.size() - 1]); }))
            tryTidy ([] (const juce::StringArray& t) { juce::StringArray r = t; r.remove (r.size() - 1); return r.joinIntoString (" "); });
        // Pyramix's "-C" (a mono file) at the end of a name: "1 C" -> "1" ("OMNI L" / "OMNI R" keep their side for the stereo pairs)
        {
            bool anyC = false;
            const bool allSided = allNames ([&] (const juce::StringArray& t)
            {
                const auto w = t[t.size() - 1]; anyC = anyC || (t.size() >= 2 && w.equalsIgnoreCase ("C"));
                return t.size() >= 2 && (w.equalsIgnoreCase ("C") || w.equalsIgnoreCase ("L") || w.equalsIgnoreCase ("R"));
            });
            if (allSided && anyC)
                tryTidy ([] (const juce::StringArray& t) { juce::StringArray r = t; if (r[r.size() - 1].equalsIgnoreCase ("C")) r.remove (r.size() - 1); return r.joinIntoString (" "); });
        }
        // the words every track name starts with ("Ave Maria 8 AB", "Ave Maria 8 SPOT1" ...: the piece), when there are enough tracks for that to say something
        {
            std::set<juce::String> distinct; for (auto* p : all) distinct.insert (p->trackKey);
            if (distinct.size() >= 4)
            {
                const auto first = tokensOf (all.front()->trackName);
                int common = 0;
                for (;; ++common)
                {
                    bool same = true;
                    for (auto* p : all) { const auto t = tokensOf (p->trackName); if (t.size() <= common + 1 || ! t[common].equalsIgnoreCase (first[common])) { same = false; break; } }
                    if (! same) break;
                }
                if (common >= 2)          // (two words at least: "Ch 1", "Ch 2" ... keep their "Ch"; and no name may end up a bare number)
                    tryTidy ([common] (const juce::StringArray& t)
                    {
                        juce::StringArray r = t; r.removeRange (0, common); const auto n = r.joinIntoString (" ");
                        return n.removeCharacters (" ").containsOnly ("0123456789") ? juce::String() : n;
                    });
            }
        }
    }

    // ---- tracks: the same key in different takes is the same track
    std::set<juce::String> seenKeys;
    for (auto& t : plan.takes)
    {
        std::stable_sort (t.parts.begin(), t.parts.end(), [&] (const ImportPart& a, const ImportPart& b)
        {
            if (a.channel >= 0 && b.channel >= 0 && a.source == b.source) return a.channel < b.channel;
            return S[(size_t) a.source].file.getFileName().compareNatural (S[(size_t) b.source].file.getFileName()) < 0;
        });
        for (auto& p : t.parts)
            if (! seenKeys.count (p.trackKey)) { seenKeys.insert (p.trackKey); plan.tracks.push_back ({ p.trackKey, p.trackName, p.trackChannels }); }
    }
    std::set<double> rates; for (auto& t : plan.takes) rates.insert (t.sampleRate);
    if (rates.size() > 1) plan.notes.add ("The files have different sample rates; they are imported as they are.");
    if (plan.readAs.isEmpty() && ! plan.takes.empty()) plan.readAs = "multichannel files";
    // a take that lacks tracks the others have
    for (auto& t : plan.takes)
        if (t.parts.size() < plan.tracks.size() && plan.takes.size() > 1) { plan.notes.add ("Some takes have fewer tracks than others."); break; }
    return plan;
}

/** 'piano-L' -> base 'piano', side L (0).  Understands: a last word L, R, Left, Right after '-', '_' or a space ("piano-L", "Piano R"); the letter stuck to the
    name ("Piano4099L", "PianoR"); and a name that is only L or R (base empty). With 'numbers' also a last 1 / 2 ("Mic 1", "Mic2": 1 = left, 2 = right). */
static bool splitSide (const juce::String& name, juce::String& base, int& side, bool numbers)
{
    const auto n = name.trim();
    auto word = [&] (const juce::String& w, int& sd)
    {
        const auto l = w.trim().toLowerCase();
        if (l == "l" || l == "left") { sd = 0; return true; }
        if (l == "r" || l == "right") { sd = 1; return true; }
        if (numbers && l == "1") { sd = 0; return true; }
        if (numbers && l == "2") { sd = 1; return true; }
        return false;
    };
    for (auto sep : { '-', '_', ' ' })
    {
        const int i = n.lastIndexOfChar ((juce::juce_wchar) sep);
        if (i <= 0) continue;
        if (! word (n.substring (i + 1), side)) continue;
        base = n.substring (0, i).trim();
        return base.isNotEmpty();
    }
    if (word (n, side) && ! n.containsOnly ("12")) { base = {}; return true; }               // just "L" or "R" (a bare 1 / 2 is not a pair)
    if (n.length() >= 2)
    {
        const auto c = n[n.length() - 1], prev = n[n.length() - 2];
        const bool prevOk = juce::CharacterFunctions::isDigit (prev) || juce::CharacterFunctions::isLowerCase (prev);
        if ((c == 'L' || c == 'R') && prevOk) { side = c == 'L' ? 0 : 1; base = n.dropLastCharacters (1).trim(); return base.isNotEmpty(); }
        if (numbers && (c == '1' || c == '2') && juce::CharacterFunctions::isLetter (prev)) { side = c == '1' ? 0 : 1; base = n.dropLastCharacters (1).trim(); return base.isNotEmpty(); }
    }
    return false;
}

/** 3.57.0: the name a joined pair gets - its base name, or, when a file of its own already has that name, the base with " L-R" after it (a
    Decca tree: "Tree-L", "Tree-C", "Tree-R" - Pyramix's -C file is the track "Tree", and the pair used to be "Tree" as well: both on one track). */
static std::set<juce::String> plainKeysOf (const ImportPlan& plan, bool numbers)
{
    std::set<juce::String> keys;
    for (auto& t : plan.takes)
        for (auto& p : t.parts)
        {
            juce::String base; int side = 0;
            const bool half = p.channel < 0 && p.trackChannels == 1 && p.source2 < 0 && plan.sources[(size_t) p.source].channels == 1 && splitSide (p.trackName, base, side, numbers);
            if (! half) keys.insert (p.trackKey);
        }
    return keys;
}
static juce::String pairName (const juce::String& base, const std::set<juce::String>& plainKeys)
{
    const juce::String n = base.isEmpty() ? juce::String ("L-R") : base;
    return plainKeys.count (n.toLowerCase()) != 0 ? n + " L-R" : n;
}

bool hasStereoPairs (const ImportPlan& plan, bool numbers)
{
    for (auto& t : plan.takes)
    {
        std::map<juce::String, int> seen;
        for (auto& p : t.parts)
        {
            juce::String base; int side = 0;
            if (p.channel < 0 && p.trackChannels == 1 && p.source2 < 0 && plan.sources[(size_t) p.source].channels == 1 && splitSide (p.trackName, base, side, numbers))
                if ((seen[base.toLowerCase()] |= (1 << side)) == 3) return true;
        }
    }
    return false;
}

std::vector<StereoPairCandidate> stereoPairCandidates (const ImportPlan& plan, bool numbers)
{
    std::vector<StereoPairCandidate> out; std::set<juce::String> done;
    const auto plainKeys = plainKeysOf (plan, numbers);
    for (auto& t : plan.takes)
    {
        struct Seen { int mask = 0; juce::String base, l, r; };
        std::map<juce::String, Seen> seen; std::vector<juce::String> order;
        for (auto& p : t.parts)
        {
            juce::String base; int side = 0;
            if (p.channel < 0 && p.trackChannels == 1 && p.source2 < 0 && plan.sources[(size_t) p.source].channels == 1 && splitSide (p.trackName, base, side, numbers))
            {
                const auto k = base.toLowerCase();
                if (seen.find (k) == seen.end()) { order.push_back (k); seen[k].base = base; }
                auto& sn = seen[k]; sn.mask |= 1 << side; (side == 0 ? sn.l : sn.r) = p.trackName;
            }
        }
        for (auto& k : order)
            if (seen[k].mask == 3 && ! done.count (k)) { done.insert (k); out.push_back ({ k, pairName (seen[k].base, plainKeys), seen[k].l, seen[k].r }); }
    }
    return out;
}

ImportPlan joinStereoPairs (const ImportPlan& in, bool numbers, const std::set<juce::String>* joinOnly)
{
    ImportPlan plan = in;
    const auto plainKeys = plainKeysOf (in, numbers);
    for (auto& t : plan.takes)
    {
        std::map<juce::String, std::pair<int, int>> halves;                   // base -> (left part index, right part index)
        for (int i = 0; i < (int) t.parts.size(); ++i)
        {
            const auto& p = t.parts[(size_t) i];
            juce::String base; int side = 0;
            if (p.channel < 0 && p.trackChannels == 1 && p.source2 < 0 && plan.sources[(size_t) p.source].channels == 1 && splitSide (p.trackName, base, side, numbers))
            {
                auto it = halves.emplace (base.toLowerCase(), std::make_pair (-1, -1)).first;
                (side == 0 ? it->second.first : it->second.second) = i;
            }
        }
        std::vector<ImportPart> out; std::set<int> used;
        for (int i = 0; i < (int) t.parts.size(); ++i)
        {
            if (used.count (i)) continue;
            const auto& p = t.parts[(size_t) i];
            juce::String base; int side = 0;
            if (p.channel < 0 && p.trackChannels == 1 && p.source2 < 0 && plan.sources[(size_t) p.source].channels == 1 && splitSide (p.trackName, base, side, numbers))
            {
                auto h = halves[base.toLowerCase()];
                if (h.first >= 0 && h.second >= 0 && (joinOnly == nullptr || joinOnly->count (base.toLowerCase()) != 0))
                {
                    if (used.count (h.first) || used.count (h.second)) continue;
                    used.insert (h.first); used.insert (h.second);
                    ImportPart j = t.parts[(size_t) h.first];
                    j.source2 = t.parts[(size_t) h.second].source;
                    j.trackName = pairName (base, plainKeys); j.trackKey = j.trackName.toLowerCase(); j.trackChannels = 2;
                    out.push_back (j);
                    continue;
                }
            }
            out.push_back (p);
        }
        t.parts = std::move (out);
    }
    plan.tracks.clear(); std::set<juce::String> seenKeys;
    for (auto& t : plan.takes)
        for (auto& p : t.parts)
            if (! seenKeys.count (p.trackKey)) { seenKeys.insert (p.trackKey); plan.tracks.push_back ({ p.trackKey, p.trackName, p.trackChannels }); }
    if (joinOnly == nullptr || ! joinOnly->empty()) plan.notes.add ("Left / right pairs were joined into stereo tracks.");
    return plan;
}

juce::String copyImportFiles (juce::AudioFormatManager& fm, const ImportPlan& plan, const juce::File& folder, const juce::String& label,
                              const std::vector<int>& takeNumbers, std::vector<std::vector<juce::File>>& files, AudioJob* job, bool linkOriginals)
{
    files.assign (plan.takes.size(), {});
    folder.createDirectory();
    juce::int64 totalSamples = 0, doneSamples = 0;
    for (auto& t : plan.takes) totalSamples += t.length * (juce::int64) t.parts.size();
    totalSamples = juce::jmax ((juce::int64) 1, totalSamples);
    std::vector<juce::File> made;
    // (3.27.1: the writers still open are closed before their files are deleted - Windows refuses to delete a file that is open for writing, so a
    // cancelled or failed import used to leave half-written take files behind)
    std::unique_ptr<juce::AudioFormatWriter>* openOne = nullptr;
    std::vector<std::unique_ptr<juce::AudioFormatWriter>>* openMany = nullptr;
    auto fail = [&] (const juce::String& m)
    {
        if (openOne != nullptr) openOne->reset();
        if (openMany != nullptr) openMany->clear();
        for (auto& f : made) f.deleteFile();
        files.clear(); return m;
    };
    for (size_t ti = 0; ti < plan.takes.size(); ++ti)
    {
        const auto& take = plan.takes[ti];
        files[ti].assign (take.parts.size(), juce::File());
        // a stereo track made from a left and a right mono file: one new stereo file (3.57.0: or from one of the two, silence on the other side)
        for (size_t pi = 0; pi < take.parts.size(); ++pi)
        {
            const auto& part = take.parts[pi];
            if (! part.joined()) continue;
            const bool oneSide = part.source2 == ImportPart::kOneSide;
            const ImportSource* sideSrc[2] = { nullptr, nullptr };              // [left, right]; null = silence
            if (oneSide) sideSrc[part.sourceRight ? 1 : 0] = &plan.sources[(size_t) part.source];
            else { sideSrc[0] = &plan.sources[(size_t) part.source]; sideSrc[1] = &plan.sources[(size_t) part.source2]; }
            std::unique_ptr<juce::AudioFormatReader> rd[2];
            for (int sd = 0; sd < 2; ++sd)
                if (sideSrc[sd] != nullptr)
                {
                    rd[sd].reset (fm.createReaderFor (sideSrc[sd]->file));
                    if (rd[sd] == nullptr) return fail ("Cannot read " + sideSrc[sd]->file.getFileName());
                }
            const auto& sl = plan.sources[(size_t) part.source];                // (the rate and the format: of the file there is, or of the left one)
            const auto dest = audioops::uniqueFile (folder.getChildFile (TakeWindowDef::fileNameFor (takeNumbers[ti], label, part.trackName)));
            bool anyFloat = false, reduces = false; juce::int64 total = 0;
            for (int sd = 0; sd < 2; ++sd)
                if (sideSrc[sd] != nullptr)
                {
                    anyFloat = anyFloat || sideSrc[sd]->floatData;
                    reduces = reduces || (! sideSrc[sd]->floatData && rd[sd]->bitsPerSample > 24);
                    total = juce::jmax (total, sideSrc[sd]->length);
                }
            auto w = audioops::makeWavWriter (dest, sl.sampleRate, 2, anyFloat);
            if (w == nullptr) return fail ("Cannot create " + dest.getFileName());
            openOne = &w;
            DitherOut dout (*w, reduces);
            made.push_back (dest); files[ti][pi] = dest;
            std::vector<std::vector<float>> got;
            constexpr juce::int64 block = 1 << 16;
            for (juce::int64 pos = 0; pos < total; pos += block)
            {
                if (job != nullptr) { if (job->cancelled()) return fail ("Cancelled."); job->setProgress ((float) ((double) doneSamples / (double) juce::jmax ((juce::int64) 1, totalSamples))); }
                const auto cnt = (int) juce::jmin (block, total - pos);
                std::vector<float> sides[2] = { std::vector<float> ((size_t) cnt, 0.0f), std::vector<float> ((size_t) cnt, 0.0f) };
                for (int sd = 0; sd < 2; ++sd)
                    if (sideSrc[sd] != nullptr && pos < sideSrc[sd]->length)
                    {
                        const auto c = juce::jmin ((juce::int64) cnt, sideSrc[sd]->length - pos);
                        if (! audioops::readRange (*rd[sd], pos, c, got)) return fail ("Cannot read " + sideSrc[sd]->file.getFileName());
                        std::copy (got[0].begin(), got[0].begin() + c, sides[sd].begin());
                    }
                const float* ptrs[2] = { sides[0].data(), sides[1].data() };
                if (! dout.write (ptrs, 2, cnt)) return fail ("Disk full or write error.");
                doneSamples += (juce::int64) cnt * 2;
            }
            w.reset(); openOne = nullptr;
            if (const auto e = audioops::checkWrittenLength (&fm, dest, total); e.isNotEmpty()) return fail (e);      // (read back: every sample is in the file, 3.1.3)
        }
        // parts that come from the same polyphonic file are read once, together
        std::map<int, std::vector<size_t>> bySource;
        for (size_t pi = 0; pi < take.parts.size(); ++pi)
        {
            const auto& part = take.parts[pi];
            if (part.joined()) continue;
            if (linkOriginals && part.channel < 0 && plan.sources[(size_t) part.source].channels == part.trackChannels)   // a whole mono / stereo file: used where it is, nothing is copied
            {
                files[ti][pi] = plan.sources[(size_t) part.source].file;
                continue;
            }
            bySource[part.source].push_back (pi);
        }
        for (auto& kv : bySource)
        {
            const auto& src = plan.sources[(size_t) kv.first];
            std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (src.file));
            if (reader == nullptr) return fail ("Cannot read " + src.file.getFileName());
            const int nc = (int) reader->numChannels;
            std::vector<std::unique_ptr<DitherOut>> douts; std::vector<std::unique_ptr<juce::AudioFormatWriter>> writers; std::vector<std::vector<int>> chans;   // (douts first: destroyed after the writers they point at)
            openMany = &writers;
            // 16 and 24 bit sources come across bit for bit; only a source wider than 24 bit (32-bit integer) loses word length and is dithered
            const bool reduces = ! src.floatData && reader->bitsPerSample > 24;
            for (auto pi : kv.second)
            {
                const auto& part = take.parts[pi];
                const auto dest = audioops::uniqueFile (folder.getChildFile (TakeWindowDef::fileNameFor (takeNumbers[ti], label, part.trackName)));
                std::vector<int> cs; if (part.channel >= 0) cs = { part.channel }; else for (int c = 0; c < part.trackChannels && c < nc; ++c) cs.push_back (c);
                for (int c : cs) if (c >= nc) return fail ("The file " + src.file.getFileName() + " has fewer channels than when it was looked at.");   // (3.27.1: the file changed between the look and the copy)
                auto w = audioops::makeWavWriter (dest, src.sampleRate, (int) cs.size(), src.floatData);
                if (w == nullptr) return fail ("Cannot create " + dest.getFileName());
                writers.push_back (std::move (w)); douts.push_back (std::make_unique<DitherOut> (*writers.back(), reduces)); chans.push_back (cs); files[ti][pi] = dest; made.push_back (dest);
            }
            std::vector<std::vector<float>> blk;
            constexpr juce::int64 block = 1 << 16;
            for (juce::int64 pos = 0; pos < src.length; pos += block)
            {
                if (job != nullptr) { if (job->cancelled()) return fail ("Cancelled."); job->setProgress ((float) ((double) doneSamples / (double) juce::jmax ((juce::int64) 1, totalSamples))); }
                const auto cnt = juce::jmin (block, src.length - pos);
                if (! audioops::readRange (*reader, pos, cnt, blk)) return fail ("Cannot read " + src.file.getFileName());
                for (size_t w = 0; w < writers.size(); ++w)
                {
                    std::vector<const float*> ptrs; for (int c : chans[w]) ptrs.push_back (blk[(size_t) c].data());
                    if (! douts[w]->write (ptrs.data(), (int) ptrs.size(), (int) cnt)) return fail ("Disk full or write error.");
                }
                doneSamples += cnt * (juce::int64) writers.size();
            }
            douts.clear(); writers.clear(); openMany = nullptr;
            for (auto pi : kv.second) if (const auto e = audioops::checkWrittenLength (&fm, files[ti][pi], src.length); e.isNotEmpty()) return fail (e);     // (read back, 3.1.3)
        }
    }
    // 4.2.34: copied - but the copies only count once the import window has put them in their takes. With the window closed, or Cancel pressed,
    // during the last file they used to stay in the take folder, in no take. Only the copies made here: a file used where it is (linked) is
    // somebody's original and is never in 'made'.
    if (job != nullptr) job->addTidy ([made] { for (auto& f : made) f.deleteFile(); });
    return {};
}
// ======================================================================================================= 4.7.0: the takes sorted into pieces
PieceGuess guessPieces (const ImportPlan& plan, double breakMinutes)
{
    PieceGuess g;
    const int n = (int) plan.takes.size();
    if (n == 0) return g;
    // when each take began and how long it is (seconds)
    std::vector<double> began ((size_t) n, 0.0), len ((size_t) n, 0.0);
    for (int i = 0; i < n; ++i)
    {
        const auto& t = plan.takes[(size_t) i];
        len[(size_t) i] = t.sampleRate > 0.0 ? (double) t.length / t.sampleRate : 0.0;
        double first = 0.0; bool any = false;
        auto look = [&] (int src)
        {
            if (! juce::isPositiveAndBelow (src, (int) plan.sources.size())) return;
            const auto& s = plan.sources[(size_t) src];
            const double secs = s.sampleRate > 0.0 ? (double) s.length / s.sampleRate : 0.0;
            const double at = s.recorded.toMilliseconds() != 0 ? (double) s.recorded.toMilliseconds() * 0.001 : (double) s.modified.toMilliseconds() * 0.001 - secs;
            if (! any || at < first) { first = at; any = true; }
        };
        for (auto& p : t.parts) { look (p.source); if (p.source2 >= 0) look (p.source2); }
        began[(size_t) i] = any ? first : 0.0;
    }
    g.order.resize ((size_t) n);
    for (int i = 0; i < n; ++i) g.order[(size_t) i] = i;
    // the times make sense as a session when, put in their order, most takes begin after the one before them ended (half of it, at least: a clock
    // that is a little out, a file closed late)
    {
        auto byTime = g.order;
        std::stable_sort (byTime.begin(), byTime.end(), [&] (int a, int b) { return began[(size_t) a] < began[(size_t) b]; });
        int good = 0;
        for (int k = 1; k < n; ++k)
            if (began[(size_t) byTime[(size_t) k]] >= began[(size_t) byTime[(size_t) k - 1]] + 0.5 * len[(size_t) byTime[(size_t) k - 1]]) ++good;
        g.timesUsable = n >= 2 && good * 5 >= (n - 1) * 4;
        if (g.timesUsable) g.order = byTime;
    }
    auto keysOf = [&] (int take) { std::set<juce::String> k; for (auto& p : plan.takes[(size_t) take].parts) k.insert (p.trackKey); return k; };
    auto clock = [] (double secs) { const int s = (int) std::llround (secs); return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2); };
    g.pieceOf.assign ((size_t) n, 0);
    g.reasons.add ({});
    double longest = len[(size_t) g.order[0]];
    auto firstKeys = keysOf (g.order[0]);
    int piece = 0;
    for (int k = 1; k < n; ++k)
    {
        const int i = g.order[(size_t) k], before = g.order[(size_t) k - 1];
        juce::String why;
        const double gap = began[(size_t) i] - (began[(size_t) before] + len[(size_t) before]);
        if (g.timesUsable && breakMinutes > 0.0 && gap >= breakMinutes * 60.0)
            why = "after a break of " + (gap >= 5400.0 ? juce::String (gap / 3600.0, 1) + " hours" : juce::String ((int) std::llround (gap / 60.0)) + " minutes");
        else if (longest >= 20.0 && len[(size_t) i] >= 60.0 && len[(size_t) i] > 1.5 * longest)
            why = "its first take (" + clock (len[(size_t) i]) + ") is much longer than any take before it (" + clock (longest) + " at the most)";
        else
        {
            const auto keys = keysOf (i);
            int shared = 0; for (auto& key : keys) if (firstKeys.count (key)) ++shared;
            if (! keys.empty() && ! firstKeys.empty() && (shared * 2 < (int) keys.size() || shared * 2 < (int) firstKeys.size())) why = "it has other tracks than the takes before it";
        }
        if (why.isNotEmpty()) { ++piece; g.reasons.add (why); longest = len[(size_t) i]; firstKeys = keysOf (i); }
        else longest = juce::jmax (longest, len[(size_t) i]);
        g.pieceOf[(size_t) k] = piece;
    }
    return g;
}

void applyPieceGuess (ImportPlan& plan, const PieceGuess& g, const juce::String& stem)
{
    if (g.order.size() != plan.takes.size() || g.pieceOf.size() != plan.takes.size()) return;
    std::vector<ImportTake> takes;
    takes.reserve (plan.takes.size());
    for (size_t k = 0; k < g.order.size(); ++k)
    {
        auto t = plan.takes[(size_t) g.order[k]];
        t.piece = stem + " " + juce::String (g.pieceOf[k] + 1);
        takes.push_back (std::move (t));
    }
    plan.takes = std::move (takes);
}
} // namespace td
