#pragma once
#include "Loudness.h"
#include "MasterExport.h"

namespace td
{
/** fermata 4.8.0 (asked for on 29 December 2026: "I basically need a way of being able to see all the tracks at once with their relative
    levels and being able to play them with no gaps between so I can hear the loudness and A/B the differences to make the clear decisions
    about loudness"): what the Mastering window's LEVELS page knows of the pieces, and what their files will come to.

    PieceLevels is one piece's preview render measured once: its highest sample, its true peak, its loudness, and the weighted mean square
    of every 100 ms of it (LoudnessMeter::hopPowers) - from which the loudness of any stretch, of the loudest three seconds, and of the
    whole album with any levels on the pieces, follow without reading the audio again. It is kept beside the render ("<render>.levels",
    stamped with the render's size and time, so a newer render is measured afresh).

    planLevels says what every file gets and comes to under a level setting (MasterExportSettings: the Virtual Master's, the listening
    copies' or the DDP's) with each piece's own level (MasterItem::levelDb) - by the same rules MasterExportJob follows. The export
    measures the files it is about to write (after any change of sample rate), this the previews: a peak can differ by a few hundredths
    of a dB after a conversion, and the album's loudness by about as much (the export's 400 ms blocks run across the joins). */
struct PieceLevels
{
    double rate = 0.0;
    juce::int64 frames = 0;
    double peakDb = -100.0;                  // the highest sample, dBFS
    double truePeakDb = -100.0;              // dBTP
    double lufs = -100.0;                    // integrated
    std::vector<float> hops;                 // every 100 ms: the K-weighted mean square of both channels
    bool valid() const noexcept { return rate > 0.0; }
    static constexpr int kShortHops = 30;    // the short-term loudness: 3 s
    static constexpr double kHopSeconds = 0.1;
};

/** Measures a stereo render (a mono one counts on both sides, as the export reads it). Not valid when it was cancelled. */
inline PieceLevels measurePieceLevels (juce::AudioFormatReader& r, const std::atomic<bool>* cancel = nullptr, std::atomic<float>* progress = nullptr)
{
    PieceLevels L;
    LoudnessMeter meter; meter.prepare (r.sampleRate, 2);
    juce::AudioBuffer<float> buf (2, 32768);
    float peak = 0.0f;
    for (juce::int64 pos = 0; pos < r.lengthInSamples; pos += 32768)
    {
        if (cancel != nullptr && cancel->load()) return {};
        const int m = (int) juce::jmin ((juce::int64) 32768, r.lengthInSamples - pos);
        if (! r.read (&buf, 0, m, pos, true, true)) return {};
        for (int c = 0; c < 2; ++c) { const auto mm = buf.findMinMax (c, 0, m); peak = juce::jmax (peak, std::abs (mm.getStart()), std::abs (mm.getEnd())); }
        juce::AudioBuffer<float> v (buf.getArrayOfWritePointers(), 2, m);
        meter.process (v);
        if (progress != nullptr) progress->store ((float) ((double) (pos + m) / (double) juce::jmax ((juce::int64) 1, r.lengthInSamples)));
    }
    L.rate = r.sampleRate; L.frames = r.lengthInSamples;
    L.peakDb = peak > 1.0e-9f ? 20.0 * std::log10 ((double) peak) : -100.0;
    L.truePeakDb = meter.truePeakDb(); L.lufs = meter.integratedLufs();
    L.hops.reserve (meter.hopPowers().size());
    for (double p : meter.hopPowers()) L.hops.push_back ((float) p);
    return L;
}

/** The loudest three seconds of a piece (LUFS, as rendered; -100 for silence) and where they begin (seconds into it). A piece
    shorter than that is taken whole. */
inline double shortTermMaxLufs (const PieceLevels& L, double* atSeconds = nullptr)
{
    if (atSeconds != nullptr) *atSeconds = 0.0;
    const int n = (int) L.hops.size();
    if (n <= 0) return -100.0;
    const int win = juce::jmin (n, PieceLevels::kShortHops);
    double sum = 0.0; for (int i = 0; i < win; ++i) sum += (double) L.hops[(size_t) i];
    double best = sum; int at = 0;
    for (int i = win; i < n; ++i)
    {
        sum += (double) L.hops[(size_t) i] - (double) L.hops[(size_t) (i - win)];
        if (sum > best) { best = sum; at = i - win + 1; }
    }
    const double p = best / (double) win;
    if (p <= 1.0e-12) return -100.0;
    if (atSeconds != nullptr) *atSeconds = (double) at * PieceLevels::kHopSeconds;
    return LoudnessMeter::toLufs (p);
}

/** The 400 ms blocks of a piece (each the mean of four hops in a row, one every 100 ms), each times 'factor' (a gain squared). */
inline void appendBlockPowers (const PieceLevels& L, double factor, std::vector<double>& out)
{
    for (size_t i = 0; i + 4 <= L.hops.size(); ++i)
        out.push_back (factor * 0.25 * ((double) L.hops[i] + (double) L.hops[i + 1] + (double) L.hops[i + 2] + (double) L.hops[i + 3]));
}

/** The loudness of the pieces as ONE programme, each with gainDb[i] on it (LUFS; -100 for silence). A piece that is not measured
    (null, or not valid) is left out. */
inline double albumLufsOf (const std::vector<const PieceLevels*>& pieces, const std::vector<double>& gainDb)
{
    std::vector<double> blocks;
    for (size_t i = 0; i < pieces.size(); ++i)
        if (pieces[i] != nullptr && pieces[i]->valid())
            appendBlockPowers (*pieces[i], std::pow (10.0, (i < gainDb.size() ? gainDb[i] : 0.0) / 10.0), blocks);
    return LoudnessMeter::integratedOf (blocks);
}

// ---- kept beside the render
inline juce::File levelsFileFor (const juce::File& render) { return render.withFileExtension ("levels"); }

inline bool writePieceLevels (const juce::File& render, const PieceLevels& L)
{
    if (! L.valid() || ! render.existsAsFile()) return false;
    juce::MemoryOutputStream o;
    o.writeInt (0x314c5646);                                  // "FVL1"
    o.writeInt64 (render.getSize()); o.writeInt64 (render.getLastModificationTime().toMilliseconds());
    o.writeDouble (L.rate); o.writeInt64 (L.frames); o.writeDouble (L.peakDb); o.writeDouble (L.truePeakDb); o.writeDouble (L.lufs);
    o.writeInt ((int) L.hops.size());
    for (float h : L.hops) o.writeFloat (h);
    return levelsFileFor (render).replaceWithData (o.getData(), o.getDataSize());
}

/** The figures kept for this render - only when they are of the file as it is now (its size and time). */
inline bool readPieceLevels (const juce::File& render, PieceLevels& L)
{
    const auto f = levelsFileFor (render);
    if (! f.existsAsFile() || ! render.existsAsFile() || f.getSize() < 64 || f.getSize() > (juce::int64) 64 * 1024 * 1024) return false;
    juce::MemoryBlock mb;
    if (! f.loadFileAsData (mb)) return false;
    juce::MemoryInputStream in (mb, false);
    if (in.readInt() != 0x314c5646) return false;
    if (in.readInt64() != render.getSize() || in.readInt64() != render.getLastModificationTime().toMilliseconds()) return false;
    PieceLevels r;
    r.rate = in.readDouble(); r.frames = in.readInt64(); r.peakDb = in.readDouble(); r.truePeakDb = in.readDouble(); r.lufs = in.readDouble();
    const int n = in.readInt();
    if (n < 0 || (juce::int64) n * 4 != in.getNumBytesRemaining()) return false;
    if (! (r.rate > 0.0) || r.frames < 0 || ! std::isfinite (r.peakDb) || ! std::isfinite (r.truePeakDb) || ! std::isfinite (r.lufs)) return false;
    r.hops.resize ((size_t) n);
    for (int i = 0; i < n; ++i) { const float h = in.readFloat(); r.hops[(size_t) i] = std::isfinite (h) && h >= 0.0f ? h : 0.0f; }
    L = std::move (r);
    return true;
}

// ---- what the files come to
struct LevelPlan
{
    bool complete = false;                   // every piece was measured (else nothing below is filled in)
    std::vector<double> gainDb;              // what each piece's file gets in all: the level setting's gain and its own level
    std::vector<double> lufs, truePeakDb, shortMaxLufs;      // each file as it will be (-100: silence)
    std::vector<bool> over;                  // a loudness target: it cannot reach it under the ceiling (the export asks what to do)
    std::vector<bool> clips;                 // its highest sample would pass full scale
    double albumLufs = -100.0, albumTruePeakDb = -100.0;     // the files as one programme; the highest true peak among them
};

/** pieces[i] measured as rendered, levelDb[i] its own level; 's' the level setting (normalise, loudnessMode, peakDb, peakTogether, the
    loudness target and ceiling). */
inline LevelPlan planLevels (const MasterExportSettings& s, const std::vector<const PieceLevels*>& pieces, const std::vector<double>& levelDb)
{
    LevelPlan P;
    const size_t n = pieces.size();
    for (auto* p : pieces) if (p == nullptr || ! p->valid()) return P;
    auto own = [&] (size_t i) { return i < levelDb.size() && std::isfinite (levelDb[i]) ? juce::jlimit ((double) MasterItem::kMinLevelDb, (double) MasterItem::kMaxLevelDb, levelDb[i]) : 0.0; };
    P.gainDb.assign (n, 0.0); P.over.assign (n, false);
    if (! s.normalise)
        for (size_t i = 0; i < n; ++i) P.gainDb[i] = own (i);
    else if (s.loudnessMode == 0)
    {
        // the peak at a figure: per track each file's highest sample goes there, then its own level; together the loudest file - its
        // level on it - goes there, and the others keep their place under it (MasterExportJob: "3. levels")
        double loudest = -100.0;
        for (size_t i = 0; i < n; ++i) if (pieces[i]->peakDb > -99.0) loudest = juce::jmax (loudest, pieces[i]->peakDb + own (i));
        for (size_t i = 0; i < n; ++i)
        {
            const double ref = s.peakTogether ? loudest : pieces[i]->peakDb;
            P.gainDb[i] = (ref > -99.0 ? (double) s.peakDb - ref : 0.0) + own (i);
        }
    }
    else
    {
        std::vector<double> lufs, tps, levels; std::vector<juce::String> names;
        for (size_t i = 0; i < n; ++i) { lufs.push_back (pieces[i]->lufs); tps.push_back (pieces[i]->truePeakDb); levels.push_back (own (i)); names.push_back ({}); }
        const double album = s.peakTogether ? albumLufsOf (pieces, levels) : -100.0;
        const auto check = planLoudness (names, lufs, tps, album, (double) s.wantedLufs(), (double) s.wantedCeiling(), s.peakTogether, &levels);
        for (size_t i = 0; i < n; ++i) { P.gainDb[i] = check.pieces[i].gainDb; P.over[i] = check.pieces[i].excessDb > 0.0; }
    }
    for (size_t i = 0; i < n; ++i)
    {
        const auto& L = *pieces[i];
        const double sm = shortTermMaxLufs (L);
        P.lufs.push_back (L.lufs > -99.0 ? L.lufs + P.gainDb[i] : -100.0);
        P.truePeakDb.push_back (L.truePeakDb > -99.0 ? L.truePeakDb + P.gainDb[i] : -100.0);
        P.shortMaxLufs.push_back (sm > -99.0 ? sm + P.gainDb[i] : -100.0);
        P.clips.push_back (L.peakDb > -99.0 && L.peakDb + P.gainDb[i] > 0.005);
        P.albumTruePeakDb = juce::jmax (P.albumTruePeakDb, P.truePeakDb.back());
    }
    P.albumLufs = albumLufsOf (pieces, P.gainDb);
    P.complete = true;
    return P;
}

/** The level setting of each kind of file as a MasterExportSettings planLevels can read: 0 the Virtual Master's, 1 the DDP's, 2 the
    listening copies' (as makeFormsSpec and makeDiscSpec set them), 3 none (the renders with only the pieces' own levels). */
inline MasterExportSettings levelSettingOf (const MasteringDef& def, int which)
{
    MasterExportSettings s = def.vm;
    if (which == 1) { s = MasterExportSettings(); s.normalise = def.ddp.normalise; s.peakDb = def.ddp.peakDb; s.peakTogether = def.ddp.peakTogether; s.loudnessMode = 0; }
    else if (which == 2)
    {
        s.normalise = def.vm.formNormalise; s.loudnessMode = def.vm.formLoudnessMode; s.peakDb = def.vm.formPeakDb;
        s.targetLufs = def.vm.formTargetLufs; s.ceilingDbTp = def.vm.formCeilingDbTp; s.peakTogether = def.vm.formTogether;
    }
    else if (which == 3) s.normalise = false;
    return s;
}

/** That setting in words ("Peak at -1.0 dBFS, each file on its own"). */
inline juce::String levelSettingText (const MasterExportSettings& s, bool disc)
{
    auto db = [] (double v) { return (v > 0.0 ? "+" : "") + juce::String (v, 1); };
    if (! s.normalise) return "No level is set: each file is its render with its own level.";
    const juce::String whole = disc ? "one gain for the whole disc" : "one gain for the album";
    if (s.loudnessMode == 0)
        return "Peak at " + db (s.peakDb) + " dBFS, " + (s.peakTogether ? whole + " (the loudest file, its own level on it, reaches the peak)"
                                                                         : juce::String ("each file on its own, and then its own level"));
    return juce::String (s.loudnessMode == 1 ? "EBU R 128: " : "Loudness: ") + db (s.wantedLufs()) + " LUFS, true peak no higher than " + db (s.wantedCeiling()) + " dBTP, "
         + (s.peakTogether ? whole + " (measured with the pieces' own levels on them)" : juce::String ("each file on its own, and then its own level"));
}
} // namespace td
