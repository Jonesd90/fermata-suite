#pragma once
#include "Common.h"
#include <map>
#include "Automation.h"
#include "Markers.h"
#include "BarMarks.h"
#include "Feedback.h"

namespace td
{
/** The shapes of a crossfade. The out-fade is always the mirror image of the in-fade. */
enum class FadeCurve { EqualPower = 0, Linear = 1, Cosine = 2, SCurve = 3, Logarithmic = 4, Exponential = 5, Fast = 6, Slow = 7, Count };

inline const char* fadeCurveName (FadeCurve c) noexcept
{
    switch (c)
    {
        case FadeCurve::EqualPower:  return "Equal power (sine)";
        case FadeCurve::Linear:      return "Linear";
        case FadeCurve::Cosine:      return "Cosine (S-curve, equal gain)";
        case FadeCurve::SCurve:      return "Smooth S (cubic)";
        case FadeCurve::Logarithmic: return "Logarithmic (fast start)";
        case FadeCurve::Exponential: return "Exponential (slow start)";
        case FadeCurve::Fast:        return "Fast (cubic, quick rise)";
        case FadeCurve::Slow:        return "Slow (cubic, late rise)";
        default:                     return "Equal power (sine)";
    }
}

/** The gain of a fade-IN at x = 0..1 through the fade (the fade-out uses 1 - x). */
inline float fadeInShape (FadeCurve c, float x) noexcept
{
    constexpr float halfPi = juce::MathConstants<float>::halfPi, pi = juce::MathConstants<float>::pi;
    switch (c)
    {
        case FadeCurve::Linear:      return x;
        case FadeCurve::Cosine:      return 0.5f - 0.5f * std::cos (pi * x);
        case FadeCurve::SCurve:      return x * x * (3.0f - 2.0f * x);
        case FadeCurve::Logarithmic: return std::log10 (1.0f + 9.0f * x);              // quick at first, then eases in
        case FadeCurve::Exponential: return (std::pow (10.0f, x) - 1.0f) / 9.0f;       // slow at first, then speeds up
        case FadeCurve::Fast:        return 1.0f - (1.0f - x) * (1.0f - x) * (1.0f - x);
        case FadeCurve::Slow:        return x * x * x;
        default:                     return std::sin (halfPi * x);
    }
}


/** One audio file of an edit region (one track's audio). Edits keep their own copy of the file list, so a take can be
    removed from its take window without touching the edit: both just point at the same files on disk. */
struct RegionFile
{
    juce::Uuid   trackId;
    juce::String trackName;
    juce::File   file;
    int          numChannels = 1;
    juce::int64  fileStart = 0;        // the take's sample that sits at sample 0 of this file (0 for a whole take; a repaired / pitch-corrected piece is a short file that starts later)
    juce::File   rxFrom {};            // 3.22.0: this file is a copy of a file saved in a linked program (RX, Melodyne ...); each later save of that file is brought in again (empty = not)
    /** 3.76.0: what this track of the piece played before each offline change swapped a new file in - a ReTouch / Noise-mode fix, a pitch
        correction, a gain box of the Spectrogram Editing window, audio that came back from another program - the oldest first. So the first is
        the ORIGINAL recording ("Revert to the original audio") and the last is what the newest change replaced (taking one change off again).
        Empty: nothing has been swapped in since 3.76.0 (an fx clip made before that has no memory: the take is asked - Project::originalFileOf).
        Saved as "before" (only when there is any); the pieces a piece is cut into each keep the list. */
    struct Before { juce::File file; juce::int64 fileStart = 0; juce::String name; };       // (name: what the piece was called then - "012", or "012 (pitch)")
    std::vector<Before> before;
    /** A new file takes this track's place; what played until now is remembered ('pieceName': the piece's name as it is, before the change renames it). */
    void swapIn (const juce::File& f, juce::int64 start, const juce::String& pieceName) { before.push_back ({ file, fileStart, pieceName }); file = f; fileStart = start; }
};

/** 3.43.0: the most a volume change raises a track - the right-click "Change volume" boxes and the trim window's Level go up to this (was +12 dB in the
    boxes, +24 dB for a piece's level). A project file keeps up to +60 dB (Project.cpp: dbFromVar), so older programs read these levels unchanged. */
inline constexpr float kVolumeChangeMaxDb = 36.0f;

/** A volume change inside a piece of an edit: from 'at' (samples after the piece's start) each file moves to its own level 'db[i]'
    (aligned with the piece's files), instantly if 'ramp' is 0, otherwise gliding over 'ramp' seconds. */
struct GainChange
{
    juce::int64        at = 0;
    double             ramp = 0.0;
    std::vector<float> db;
    bool               autoNorm = false;   // made by "normalise volume over next take" (kept up to date by Fermata; do not edit by hand)
    // 3.18.5: the points of one "Change volume between the 1/2 marks" share a group, so the change can be opened again and altered as one:
    // role 1 = where the area starts (its ramp is the fade in), 2 = the area carries on into this piece from its start, 3 = the glide back
    // at the end (its ramp is the fade out). Empty group: a change on its own.
    juce::String       group;
    int                role = 0;
};
inline float dbToLinear (float db) noexcept { return db <= -99.0f ? 0.0f : std::pow (10.0f, db / 20.0f); }

/** A piece of one take (all of the take's tracks together) placed on the edit timeline.

    Audio at timeline sample t comes from file sample  t + (srcIn - startSample).
    Each region has its own fade-in and fade-out, completely independent of its neighbours:
      fade-in : from  start + inStart   to  start + inEnd     (seconds relative to the region's START)
      fade-out: from  end   + outStart  to  end   + outEnd    (seconds relative to the region's END)
    A fade may begin before the region start / finish after its end: the audio comes from the 'handles'
    (the parts of the take outside srcIn..srcOut). A fade with start == end is a hard cut at that position. */
/** A part that was sent out of Fermata to be processed in other software ("Export for Processing"). The audio stays as it was until the corrected files come back. */
struct WaitingPiece
{
    juce::String name;                 // what the user called it ("bar 4", "click removal")
    juce::int64  from = 0, to = 0;     // the part, in samples of the take (or of the piece's files): [from, to)
    std::vector<juce::File> files;     // the exported files, in the order of the piece's / take's files; the other program overwrites them
    std::vector<juce::Uuid> tracks;    // the track of each exported file (empty = all the files of the piece / take, in order)
    // 3.22.0 "Edit in RX" (3.24.0: any linked program - RX, Melodyne ...): the files went to a program with up to 2 s of handle each side of the part, and
    // each one comes back by itself when that program saves it. (Export for Processing's "Create files to edit" leaves this false: re-linked by hand.)
    bool rx = false;
    juce::String program;              // (rx) the linked program it went to, by the name it has in the list ("iZotope RX", "Melodyne")
    juce::int64 fileFrom = 0, fileLen = 0;   // (rx) the take range the files hold: [fileFrom, fileFrom + fileLen), the part [from, to) inside it; 0 length = exactly the part
    bool active() const noexcept { return ! files.empty() && to > from; }
    juce::int64 filesFrom() const noexcept   { return fileLen > 0 ? fileFrom : from; }
    juce::int64 filesLength() const noexcept { return fileLen > 0 ? fileLen : to - from; }
};

struct EditRegion
{
    WaitingPiece waiting;              // set while the piece waits for corrected audio (from/to = srcIn/srcOut at the time of the export)
    juce::Uuid   id;
    juce::Uuid   windowId = juce::Uuid::null(), takeId = juce::Uuid::null();     // where it came from (informational only: the edit does not depend on them; null = not known)
    juce::String takeName;             // display name, e.g. "002 - Take"
    std::vector<RegionFile> files;
    juce::int64  sourceLength = 0;     // length of the take's files in samples (limits the handles); 0 = unknown
    juce::int64  srcIn = 0, srcOut = 0;           // sample range used inside the files (srcOut is exclusive)
    double       sampleRate = 48000.0;
    juce::int64  startSample = 0;      // position of srcIn on the edit timeline
    int          barIn = 0, barOut = 0;   // the bars of the take this piece came from (copied from the take; 0 = none entered)

    double       inStart = 0.0,  inEnd = 0.0;      // fade-in,  seconds relative to the region start
    double       outStart = 0.0, outEnd = 0.0;     // fade-out, seconds relative to the region end
    FadeCurve    curve = FadeCurve::EqualPower;    // the curve of the fade-in (and, unless outCurveOwn, of the fade-out as well)
    FadeCurve    outCurve = FadeCurve::EqualPower; bool outCurveOwn = false;   // a fade-out with a curve of its own (a processing join next to a real edit point)
    FadeCurve outCurveValue() const noexcept { return outCurveOwn ? outCurve : curve; }
    void setOutCurve (FadeCurve c) noexcept { if (c == curve) outCurveOwn = false; else { outCurve = c; outCurveOwn = true; } }
    void setInCurve (FadeCurve c) noexcept { const auto o = outCurveValue(); curve = c; setOutCurve (o); }      // (changes the fade-in only: the fade-out keeps its curve)
    bool         fixIn = false, fixOut = false;    // the join at its start / end was made by an offline fix (pitch, repair, de-click, export for processing), not by an edit: it is not counted as an edit point
    bool         snipIn = false, snipOut = false;  // the join at its start / end is a snip (F1 in the edit window: a cut inside one take, to roll a moment out). Not an edit point either,
                                                   // but a real join (both sides are needed: the offline fixes treat it as one, with its two streams). A snip needs both flags (EditDef::isSnipJoin)
    std::vector<GainChange> gains;     // volume changes inside this piece, sorted by 'at'
    bool         normaliseIn = false;  // trim window: the level given to this piece at its start glides back to 0 dB by the next crossfade (see EditDef::refreshNormalised)

    juce::int64 length()    const noexcept { return srcOut - srcIn; }

    // ---- volume changes ----
    /** The level (linear gain) of file 'fileIndex' at 'rel' samples after the start of the piece, using only the first 'count' changes. */
    float levelAfter (size_t fileIndex, size_t count, juce::int64 rel) const noexcept
    {
        if (count == 0) return 1.0f;
        const auto& g = gains[count - 1];
        if (rel < g.at) return levelAfter (fileIndex, count - 1, rel);
        const float to = fileIndex < g.db.size() ? dbToLinear (g.db[fileIndex]) : 1.0f;
        const auto rl = (juce::int64) std::llround (g.ramp * sampleRate);
        if (rl > 0 && rel < g.at + rl)
        {
            const float from = levelAfter (fileIndex, count - 1, g.at);
            return from + (to - from) * (float) (rel - g.at) / (float) rl;
        }
        return to;
    }
    float levelAt (size_t fileIndex, juce::int64 rel) const noexcept { return levelAfter (fileIndex, gains.size(), rel); }
    float levelDbAt (size_t fileIndex, juce::int64 rel) const noexcept { return juce::Decibels::gainToDecibels (levelAt (fileIndex, rel), -100.0f); }

    /** The level this piece is given as a whole, in dB: the average of the change that sits at its very start (0 when there is none). This is what the faders of
        the trim window show; the same change is what the volume dialogs ("between fades") show and edit. */
    float pieceLevelDb() const noexcept
    {
        const auto tol = (juce::int64) (0.001 * sampleRate);
        for (auto& g : gains)
            if (! g.autoNorm && g.at <= tol && ! g.db.empty())
            {
                double sum = 0.0;
                for (float d : g.db) sum += juce::jmax (-100.0f, d);
                return (float) (sum / (double) g.db.size());
            }
        return 0.0f;
    }
    /** Moves the level of the whole piece to 'target' dB, keeping the balance between its files (every file moves by the same amount). */
    void setPieceLevelDb (float target)
    {
        const auto tol = (juce::int64) (0.001 * sampleRate);
        const float d = target - pieceLevelDb();
        std::vector<float> db (files.size(), 0.0f);
        double ramp = 0.0;
        for (auto& g : gains)
            if (! g.autoNorm && g.at <= tol && ! g.db.empty()) { for (size_t k = 0; k < db.size() && k < g.db.size(); ++k) db[k] = g.db[k]; ramp = g.ramp; break; }
        bool allZero = true;
        for (auto& x : db) { if (x > -99.0f) x = juce::jlimit (-99.0f, kVolumeChangeMaxDb, x + d); allZero = allZero && std::abs (x) < 0.0005f; }
        if (allZero) { for (size_t i = 0; i < gains.size(); ++i) if (! gains[i].autoNorm && gains[i].at <= tol) { gains.erase (gains.begin() + (long) i); break; } return; }
        setGainChange (0, ramp, db);
    }
    /** Adds a change (or replaces the one at the same place, within 1 ms) and returns it. */
    GainChange& setGainChange (juce::int64 at, double ramp, std::vector<float> db)
    {
        db.resize (files.size(), 0.0f);
        const auto tol = (juce::int64) (0.001 * sampleRate);
        for (auto& g : gains)
            if (std::abs (g.at - at) <= tol) { g.at = at; g.ramp = ramp; g.db = db; return g; }
        GainChange c; c.at = at; c.ramp = ramp; c.db = db;
        return *gains.insert (std::upper_bound (gains.begin(), gains.end(), c, [] (const GainChange& a, const GainChange& b) { return a.at < b.at; }), c);
    }
    /** Removes the change at that place (within 1 ms). Returns true if there was one. */
    bool removeGainChangeAt (juce::int64 at)
    {
        const auto tol = (juce::int64) (0.001 * sampleRate);
        for (size_t i = 0; i < gains.size(); ++i)
            if (std::abs (gains[i].at - at) <= tol) { gains.erase (gains.begin() + (long) i); return true; }
        return false;
    }
    /** This piece's start moved later by d samples (earlier if negative; its audio did not move): the volume changes, which are counted from the start of the piece, follow.
        'old' is the piece as it was. The level the old start had been given (and what had happened before the new start) is kept for what is now the start. */
    void rebaseGains (const EditRegion& old, juce::int64 d)
    {
        if (d == 0 || old.gains.empty()) return;
        EditRegion& b = *this; const EditRegion& oldB = old; const juce::int64 dB = d;
        const auto tol = (juce::int64) (0.001 * b.sampleRate);
        b.gains.clear();
        if (dB > 0)
        {
            GainChange c0; c0.at = 0; c0.ramp = 0.0;
            for (size_t f = 0; f < oldB.files.size(); ++f) c0.db.push_back (oldB.levelDbAt (f, dB));
            b.gains.push_back (c0);
            for (auto g : oldB.gains)
            {
                const auto rl = (juce::int64) std::llround (g.ramp * b.sampleRate);
                if (g.at >= dB) { g.at -= dB; b.gains.push_back (g); }
                else if (g.at + rl > dB) { g.ramp = (double) (g.at + rl - dB) / b.sampleRate; g.at = 0; b.gains.push_back (g); }
            }
        }
        else for (auto g : oldB.gains) { g.at = g.at <= tol ? 0 : g.at - dB; b.gains.push_back (g); }
    }
    juce::int64 endSample() const noexcept { return startSample + length(); }
    juce::int64 samples (double seconds) const noexcept { return (juce::int64) std::llround (seconds * sampleRate); }

    // fades on the edit timeline (samples)
    juce::int64 fadeInBegin()  const noexcept { return startSample + samples (inStart); }
    juce::int64 fadeInFinish() const noexcept { return startSample + samples (inEnd); }
    juce::int64 fadeOutBegin() const noexcept { return endSample() + samples (outStart); }
    juce::int64 fadeOutFinish()const noexcept { return endSample() + samples (outEnd); }

    /** The gain this region's fades give at timeline sample t (0 outside the audible span). */
    float gainAt (juce::int64 t) const noexcept
    {
        const auto ib = fadeInBegin(), ie = fadeInFinish(), ob = fadeOutBegin(), oe = fadeOutFinish();
        float g = 1.0f;
        if (ie > ib) g *= t < ib ? 0.0f : t >= ie ? 1.0f : fadeGainFor (curve, (float) (t - ib) / (float) (ie - ib), true);
        else         g *= t < ib ? 0.0f : 1.0f;
        if (oe > ob) g *= t < ob ? 1.0f : t >= oe ? 0.0f : fadeGainFor (outCurveValue(), (float) (t - ob) / (float) (oe - ob), false);
        else         g *= t < ob ? 1.0f : 0.0f;
        return g;
    }
    static float fadeGainFor (FadeCurve c, float x, bool fadeIn) noexcept
    {
        x = juce::jlimit (0.0f, 1.0f, x);
        return fadeInShape (c, fadeIn ? x : 1.0f - x);
    }
};

/** The edit window's visual guide (2.102): one track's clip of a take - or the part of it between the take window's 1 and 2 - shown in a lane of
    its own above the edit's tracks, so the timing of a reference (typically the run-through recorded at the start of the session) can be seen
    against the edit: how long the gaps between the phrases were. It is only a picture: it never plays with the edit and is never bounced or
    mastered, and it never makes the edit longer. Its S button plays it on its own instead of the edit (AppContext::playEditGuide). It can be slid
    anywhere along the timeline, also to start before 0:00 (that part is simply not shown). */
struct EditGuide
{
    juce::Uuid   windowId = juce::Uuid::null(), takeId = juce::Uuid::null(), trackId = juce::Uuid::null();  // where it came from: the take window, the take, the track whose clip it is
    juce::String takeName, trackName;        // for its label ("Take 3", "ORTF")
    juce::File   file;                       // the clip's audio file (mono, or a stereo pair)
    int          numChannels = 1;
    double       sampleRate = 0.0;
    juce::int64  srcIn = 0, srcOut = 0;      // the part of the file it shows (samples)
    juce::int64  start = 0;                  // where srcIn stands on the edit's timeline (samples at sampleRate; may be negative)
    bool active() const noexcept           { return file != juce::File() && srcOut > srcIn && sampleRate > 0.0; }
    juce::int64 length() const noexcept    { return srcOut - srcIn; }
    juce::int64 end() const noexcept       { return start + length(); }
};

/** 3.68.0 (asked for on 24 and 25 November 2026: "having the video in the project playing alongside, synced up with the audio may help steer
    the mix ... I'd just need one video playing at a time (so 1 video track, as it were)"; the videographer sends .mp4 H.264 files): a video
    clip in the edit's video lane. The lane holds any number of clips along the edit's timeline (a camera splits a long concert into several
    files), one picture at a time - where clips overlap, the one that starts later is shown. The picture is decoded by the computer's own
    video system (fermata ships no codecs: src/ui/VideoSource.h). fermata only shows it; fermata:Live reads and writes it with the edit.

    When a clip is added it is lined up by itself (src/core/VideoSync.h): by the timecode in the video file or on the camera's sound, compared
    with the timecode recorded with the takes the edit's pieces came from; else by the camera's sound, compared with the edit's own sound; else
    it goes at 0:00:00. It is then LOCKED: it cannot be dragged until it is unlocked ("Unlock the sync"). Part of undo, except whether the
    camera's sound is heard and its level (a listening choice, like a mixer's solo: kept in "videoSound", a view key). */
struct EditVideo
{
    juce::Uuid   id;                                    // (a new random id for each clip)
    juce::File   file;                                  // the video file, where it is (never copied into the project)
    double       start = 0.0;                           // seconds on the edit's timeline where its first frame is shown (may be below 0)
    double       length = 0.0;                          // seconds, as the file said when it was added
    double       fps = 0.0;                             // frames a second (0: not known)
    int          width = 0, height = 0;                 // pixels (0: not known)
    bool         locked = true;                         // the sync: locked, the clip cannot be dragged or nudged
    enum Synced : int { byHand = 0, byFileTimecode = 1, bySoundTimecode = 2, bySound = 3, atZero = 4, afterPrevious = 5 };
    int          synced = atZero;                       // how it was placed (said in its menu); byHand once it has been moved by hand
    juce::File   sound;                                 // the camera's own sound, read out of the video file into the project (none: it has none)
    int          soundChannels = 0;
    double       soundRate = 0.0;
    int          soundLtc = -1;                         // the channel (0-based) of that sound that carries timecode (LTC), -1: none. It is never heard and never compared
    bool         soundOn = false;                       // heard while the edit plays (a listening choice: not undone)
    float        soundDb = 0.0f;                        // its level when heard
    double end() const noexcept    { return start + length; }
    bool active() const noexcept   { return file != juce::File() && length > 0.0 && std::isfinite (start); }
    bool hasSound() const noexcept { return sound != juce::File() && soundChannels > 0 && soundRate > 0.0; }
    /** One frame's length in seconds (1/25 when the rate is not known). */
    double frameSeconds() const noexcept { return fps > 1.0 ? 1.0 / fps : 0.04; }
};

/** The edit: regions placed on a timeline. Normally butted end to end; slipping can open gaps / overlaps. */
struct EditDef;

/** 3.50.0: what one volume area gives one track along the timeline, ready for a player (no ids to look up on the audio thread): 1 outside
    [from, to), 'gain' inside, a straight line in gain over each fade (as a volume change's glide is). */
struct AreaGain
{
    juce::int64 from = 0, to = 0, in = 0, out = 0;      // timeline samples; 'in' and 'out' are the lengths of the fades
    float gain = 1.0f;
    int fade = 0;                                       // 4.2.17: a LONG FADE of the edit (VolumeArea::fade) over a piece - kFadeOut: full level before 'from', down to
    FadeCurve curve = FadeCurve::EqualPower;            // silence at 'to' along 'curve', silent after; kFadeIn: silent before 'from', up to full level at 'to'
    std::vector<std::pair<juce::int64, float>> pts;     // 4.2.25: a change DRAWN BY HAND on this track (VolumeArea::shapes) - its points, time and gain; then nothing above counts but from / to
    /** 4.2.25: the same, 'by' samples later (a stretch that counts from its own start: FixToolsCommon). */
    void shift (juce::int64 by) noexcept { from += by; to += by; for (auto& p : pts) p.first += by; }
    float at (juce::int64 t) const noexcept
    {
        if (! pts.empty())                              // a straight line in gain from point to point (as a plain change's glides are), 1 outside them
        {
            if (t < pts.front().first || t >= pts.back().first) return 1.0f;
            size_t lo = 0, hi = pts.size() - 1;         // pts[lo] is at or before t, pts[hi] after it (asked for every sample played: halving, not a walk along them)
            while (hi - lo > 1) { const size_t mid = (lo + hi) / 2; if (pts[mid].first <= t) lo = mid; else hi = mid; }
            return pts[lo].second + (pts[hi].second - pts[lo].second) * (float) ((double) (t - pts[lo].first) / (double) (pts[hi].first - pts[lo].first));
        }
        if (fade == 1) return t < from ? 1.0f : t >= to ? 0.0f : EditRegion::fadeGainFor (curve, (float) (t - from) / (float) (to - from), false);
        if (fade == 2) return t < from ? 0.0f : t >= to ? 1.0f : EditRegion::fadeGainFor (curve, (float) (t - from) / (float) (to - from), true);
        if (t < from || t >= to) return 1.0f;
        if (in > 0 && t < from + in)  return 1.0f + (gain - 1.0f) * (float) (t - from) / (float) in;
        if (out > 0 && t >= to - out) return 1.0f + (gain - 1.0f) * (float) (to - t) / (float) out;
        return gain;
    }
};

/** 3.50.0 (asked for on 10 November 2026): a volume change of an edit, as an AREA of the edit's timeline - so many dB for each track it is on, from
    'from' to 'to', gliding in over 'fadeIn' and back over 'fadeOut'. It belongs to the edit, not to a piece: it crosses joins by itself, and it is
    ADDED ON TOP of whatever level each piece has of its own (EditRegion::gains: the Trim window's level and its "normalise" glide, and the volume
    changes made before 3.50.0, which stay as they are). The two never overwrite each other: what plays is the piece's level times the areas over it
    (segmentsForEdit, Playback.cpp). Until 3.50.0 every change was a level written into a piece, absolute, for every file - a raise, the Trim
    window's level and the normalise glide overwrote one another, and a change ended at the join unless a copy of it was put into the next piece.
    Part of undo; saved with the edit ("volumeAreas": an older fermata does not read it, plays without it, and drops it when it saves).
    Like the markers, an area keeps its place over the music when the music moves along (EditDef::rippleAfter, editversions::Riders). */
struct VolumeArea
{
    juce::Uuid id;
    juce::int64 from = 0, to = 0;                       // samples on the edit's timeline: the fade in begins at 'from', the fade out ends at 'to'
    double fadeIn = 0.0, fadeOut = 0.0;                 // seconds
    std::vector<std::pair<juce::Uuid, float>> db;       // track -> dB (kOff and below: silent). A track that is not listed is left alone.
    static constexpr float kOff = -100.0f;
    /** 4.2.17 (asked for on 14 December 2026: "the final 'fade out' can exist across the fx fades? But also take fades (or any fades for that
        matter). So ... if I want to make the fade out start at 04:27 I can just drag it to that position"): a LONG FADE of the edit - the fade
        at its end (kFadeOut) or at its start (kFadeIn) made longer than the last / first piece, across whatever joins lie under it. Until now
        a fade belonged to one piece and stopped at that piece's other end. A long fade is kept as one of these: from 'from' to 'to' of the
        timeline, on every track (no 'db', no glides of its own), lying ON TOP of the pieces and of their crossfades, which stay as they are.
        Being an area it rides with the music through every change, is part of undo and is saved with the others. What it does not keep is
        its curve and exactly where it ends: both are read from the piece it ends at (EditDef::longFadeSpan) - a fade-out ends where that
        piece ends and has that piece's fade-out curve, so trimming the end of the piece or choosing another curve for its fade carries the
        long fade along. The piece itself keeps the short fade every end has (kDefaultEdgeFade). An older fermata reads an area without
        'db' as empty: it plays without the long fade, with that short fade, and drops it when it saves. */
    int fade = 0;
    static constexpr int kFadeOut = 1, kFadeIn = 2;

    float dbOf (const juce::Uuid& track) const noexcept { for (auto& d : db) if (d.first == track) return d.second; return 0.0f; }
    bool touches (const juce::Uuid& track) const noexcept { return drawn() ? shapeOf (track) != nullptr : std::abs (dbOf (track)) >= 0.005f; }

    // ------------------------------------------------------------------------------------------------ 4.2.25: the change drawn by hand
    /** Asked for on 18 December 2026, with a picture of a -12 dB change across two tracks: "the ability to draw automation onto areas where
        I've changed the volume ... I want these to be automation points written in that I can change and add more points to" - and: "Normal
        click and drag to move one track's volume around. Alt+drag to move all that are in that batch together and by the same amount."

        A plain change is four corners on each of its tracks: 0 dB where it begins, its level when the glide in is over, the same level until
        the glide back begins, 0 dB where it ends. The first time one of them is taken hold of in the edit window (or a point is added), EVERY
        track of the change gets its corners as points of its own ('shapes'), and from then on each track is what its points say: 0 dB
        outside them, a straight line in gain from one to the next - exactly what the plain shape played, so making it drawn changes no
        sound. Each track's points are its own; the first and the last stay at 0 dB (the change begins and ends at the level round it), a
        point never passes its neighbours.

        A drawn change still has 'from' and 'to' - now the span of all its tracks' points, kept so by fit() - and a 'db' for each track: the
        level of its points furthest from 0 (what the box in the edit window and the Volume adjustment box show). 'fadeIn' / 'fadeOut' stay
        as they last were: nothing reads them while it is drawn, but an older fermata, which does not know 'shapes', plays the plain shape
        they describe - and drops the points when it saves. Part of undo; rides with the music point by point (rippleAfter, Riders, Retime). */
    struct Point
    {
        juce::int64 at = 0; float db = 0.0f;                                 // 'at': samples on the edit's timeline
        int key = 0;                                                         // WHICH point it is: the same number on every track for a point the tracks got together (a
    };                                                                       // corner; a point added on all of them) - what Alt + drag moves on all the tracks at once
    std::vector<std::pair<juce::Uuid, std::vector<Point>>> shapes;           // track -> its points, in time order (empty: a plain change)
    bool drawn() const noexcept { return fade == 0 && ! shapes.empty(); }
    const std::vector<Point>* shapeOf (const juce::Uuid& track) const noexcept { for (auto& sh : shapes) if (sh.first == track) return &sh.second; return nullptr; }
    std::vector<Point>* shapeOf (const juce::Uuid& track) noexcept { for (auto& sh : shapes) if (sh.first == track) return &sh.second; return nullptr; }
    static float linOf (float d) noexcept { return d <= kOff ? 0.0f : dbToLinear (d); }
    static float dbFromLin (float g) noexcept { return g <= 1.0e-5f ? kOff : juce::jmax (kOff, 20.0f * std::log10 (g)); }
    /** The four corners of the plain shape on a track. */
    std::vector<Point> plainPoints (const juce::Uuid& track, double rate) const
    {
        juce::int64 in = 0, out = 0; fades (rate, in, out);
        const float d = dbOf (track);
        return { { from, 0.0f, 1 }, { from + in, d, 2 }, { to - out, d, 3 }, { to, 0.0f, 4 } };
    }
    /** A track's points as they are now: its own when the change is drawn, else the plain shape's corners. Empty: the change is not on it. */
    std::vector<Point> pointsOf (const juce::Uuid& track, double rate) const
    {
        if (fade != 0 || to <= from) return {};
        if (const auto* sh = shapeOf (track)) return *sh;
        if (drawn() || std::abs (dbOf (track)) < 0.005f) return {};
        return plainPoints (track, rate);
    }
    /** The gain a list of points gives at t: 1 outside it, a straight line in gain between two of them. */
    static float gainOf (const std::vector<Point>& p, juce::int64 t) noexcept
    {
        if (p.size() < 2 || t < p.front().at || t >= p.back().at) return 1.0f;
        for (size_t i = 1; i < p.size(); ++i)
            if (t < p[i].at)
            {
                const float a = linOf (p[i - 1].db), b = linOf (p[i].db);
                return a + (b - a) * (float) ((double) (t - p[i - 1].at) / (double) (p[i].at - p[i - 1].at));
            }
        return 1.0f;
    }
    /** Every track of the change gets its corners as points of its own (nothing happens to one that is drawn already, or to a long fade). */
    void makeDrawn (double rate)
    {
        if (fade != 0 || drawn() || to <= from) return;
        for (auto& d : db) if (std::abs (d.second) >= 0.005f) shapes.push_back ({ d.first, plainPoints (d.first, rate) });
        fit();
    }
    /** After the points were moved: each track's in time order with its ends at 0 dB and its levels within what a change may be; 'from' / 'to'
        the span of them all; each track's 'db' the level of its points furthest from 0. Nothing is taken away (tidy does that). */
    void fit()
    {
        if (! drawn()) return;
        juce::int64 a = std::numeric_limits<juce::int64>::max(), b = std::numeric_limits<juce::int64>::min();
        db.clear();
        for (auto& sh : shapes)
        {
            auto& p = sh.second;
            float most = 0.0f;                                                 // (not "far": a Windows macro)
            for (size_t i = 0; i < p.size(); ++i)
            {
                if (i > 0) p[i].at = juce::jmax (p[i].at, p[i - 1].at);
                p[i].at = juce::jmax ((juce::int64) 0, p[i].at);
                p[i].db = (i == 0 || i + 1 == p.size()) ? 0.0f : (p[i].db <= kOff ? kOff : juce::jlimit (kOff, kVolumeChangeMaxDb, p[i].db));
                if (std::abs (p[i].db) > std::abs (most)) most = p[i].db;
            }
            if (! p.empty()) { a = juce::jmin (a, p.front().at); b = juce::jmax (b, p.back().at); }
            db.push_back ({ sh.first, most });
            for (size_t i = 0; i < p.size(); ++i)                              // (every point of a track has a number of its own)
            {
                bool taken = p[i].key <= 0;
                for (size_t j = 0; j < i && ! taken; ++j) taken = p[j].key == p[i].key;
                if (taken) p[i].key = newKey();
            }
        }
        if (b >= a) { from = a; to = b; }
    }
    /** A number no point of the change has yet. */
    int newKey() const noexcept { int k = 0; for (auto& sh : shapes) for (auto& p : sh.second) k = juce::jmax (k, p.key); return k + 1; }
    /** Where the point numbered 'key' is in a track's points (-1: that track has no such point). */
    int indexOfKey (const juce::Uuid& track, int key) const noexcept
    {
        if (const auto* sh = shapeOf (track)) for (size_t i = 0; i < sh->size(); ++i) if ((*sh)[i].key == key) return (int) i;
        return -1;
    }
    /** When a drag or a removal is over: a track left with nothing but 0 dB (or with fewer than three points, or no length) is no longer part
        of the change. A change left with no track is empty (isEmpty: whoever holds it takes it out of the edit). */
    void tidy()
    {
        if (! drawn()) return;
        fit();
        shapes.erase (std::remove_if (shapes.begin(), shapes.end(), [] (const std::pair<juce::Uuid, std::vector<Point>>& sh)
        {
            bool flat = true;
            for (auto& p : sh.second) flat = flat && std::abs (p.db) < 0.005f;
            return flat || sh.second.size() < 3 || sh.second.back().at <= sh.second.front().at;
        }), shapes.end());
        if (shapes.empty()) { db.clear(); return; }
        fit();
    }
    /** A new point on a track's line at 'at', at the level the line has there (so nothing is heard of it until it is moved). The change is
        made drawn first. Its place in the track's points; -1: the change is not on that track, or 'at' is not inside its points. ('key': the
        number it gets - 0: one no point has yet.) */
    int addPoint (const juce::Uuid& track, juce::int64 at, double rate, int key = 0)
    {
        makeDrawn (rate);
        auto* sh = shapeOf (track);
        if (sh == nullptr || sh->size() < 2 || at <= sh->front().at || at >= sh->back().at) return -1;
        size_t i = 1;
        while (i + 1 < sh->size() && (*sh)[i].at <= at) ++i;
        sh->insert (sh->begin() + (long) i, Point { at, dbFromLin (gainOf (*sh, at)), key > 0 && indexOfKey (track, key) < 0 ? key : newKey() });
        fit();
        return (int) i;
    }
    /** The same on EVERY track of the change whose line is there: one point each, all with the same number (so Alt + drag moves them
        together). That number; 0 when no track's line is at 'at'. */
    int addPointAll (juce::int64 at, double rate)
    {
        makeDrawn (rate);
        const int key = newKey(); bool any = false;
        std::vector<juce::Uuid> ids; for (auto& sh : shapes) ids.push_back (sh.first);
        for (auto& id : ids) any = (addPoint (id, at, rate, key) >= 0) || any;
        return any ? key : 0;
    }
    /** Point 'index' of a track moved to ('at', 'dbNew'): never past the point before or after it; the first and the last only in time. */
    void movePoint (const juce::Uuid& track, int index, juce::int64 at, float dbNew)
    {
        auto* sh = shapeOf (track);
        if (sh == nullptr || ! juce::isPositiveAndBelow (index, (int) sh->size())) return;
        const auto i = (size_t) index;
        const juce::int64 lo = i > 0 ? (*sh)[i - 1].at : 0, hi = i + 1 < sh->size() ? (*sh)[i + 1].at : std::numeric_limits<juce::int64>::max();
        (*sh)[i].at = juce::jlimit (lo, juce::jmax (lo, hi), at);
        (*sh)[i].db = dbNew;
        fit();
    }
    /** A point taken away (not the first or the last: those are where the change begins and ends). */
    bool removePoint (const juce::Uuid& track, int index)
    {
        auto* sh = shapeOf (track);
        if (sh == nullptr || index <= 0 || index + 1 >= (int) sh->size()) return false;
        sh->erase (sh->begin() + index);
        fit();
        return true;
    }
    /** Every point's place put through 'f' (the music moved: rippleAfter, Riders, the Retimer). Points that changed order are sorted; tracks
        left with nothing are dropped (tidy). Nothing happens to a plain change - its two ends are moved by whoever calls. */
    template <typename Fn> void mapPoints (Fn&& f)
    {
        if (! drawn()) return;
        for (auto& sh : shapes)
        {
            for (auto& p : sh.second) p.at = f (p.at);
            std::stable_sort (sh.second.begin(), sh.second.end(), [] (const Point& x, const Point& y) { return x.at < y.at; });
        }
        tidy();
    }
    /** Back to the plain shape: the points go; it begins and ends where they did, each track at the level its points reached, with the
        glides it last had as a plain change (as long as there is room for). */
    void makePlain() { if (drawn()) { fit(); shapes.clear(); db.erase (std::remove_if (db.begin(), db.end(), [] (const std::pair<juce::Uuid, float>& d) { return std::abs (d.second) < 0.005f; }), db.end()); } }

    /** Sets a track's amount; 0 takes the track off the list. (4.2.25, a drawn change: the track's points between its ends all move by what
        the amount changed - the whole shape up or down; 0 takes the track's points away with it; a track new to the change gets the first
        track's points in time, at that level between its ends.) */
    void setDb (const juce::Uuid& track, float v)
    {
        v = v <= kOff ? kOff : juce::jlimit (kOff, kVolumeChangeMaxDb, v);
        if (drawn())
        {
            if (std::abs (v) < 0.005f) { shapes.erase (std::remove_if (shapes.begin(), shapes.end(), [&] (const std::pair<juce::Uuid, std::vector<Point>>& sh) { return sh.first == track; }), shapes.end()); if (shapes.empty()) db.clear(); else fit(); return; }
            if (auto* sh = shapeOf (track))
            {
                const float was = dbOf (track);
                if (std::abs (v - was) < 0.005f) return;
                for (size_t i = 1; i + 1 < sh->size(); ++i)
                    (*sh)[i].db = v <= kOff ? kOff : ((*sh)[i].db <= kOff ? v : juce::jlimit (kOff + 1.0f, kVolumeChangeMaxDb, (*sh)[i].db + (v - was)));
            }
            else                                                             // (a track new to it: the first track's points in time, at this level between its ends)
            {
                auto f = shapes.front().second;
                if (f.size() < 3) return;
                for (size_t i = 0; i < f.size(); ++i) f[i].db = (i == 0 || i + 1 == f.size()) ? 0.0f : v;
                shapes.push_back ({ track, std::move (f) });
            }
            fit();
            return;
        }
        for (size_t i = 0; i < db.size(); ++i)
            if (db[i].first == track) { if (std::abs (v) < 0.005f) db.erase (db.begin() + (long) i); else db[i].second = v; return; }
        if (std::abs (v) >= 0.005f) db.push_back ({ track, v });
    }
    bool isEmpty() const noexcept { return to <= from || (fade == 0 && db.empty() && shapes.empty()); }
    /** The two fades in samples. When they are longer than the area between them they share it in proportion. */
    void fades (double rate, juce::int64& in, juce::int64& out) const noexcept
    {
        const juce::int64 len = juce::jmax ((juce::int64) 0, to - from);
        in  = juce::jmax ((juce::int64) 0, (juce::int64) std::llround (fadeIn * rate));
        out = juce::jmax ((juce::int64) 0, (juce::int64) std::llround (fadeOut * rate));
        if (in + out > len)
        {
            in = in + out > 0 ? (juce::int64) ((double) len * (double) in / (double) (in + out)) : 0;
            out = len - in;
        }
    }
    /** 4.2.17 (asked for on 14 December 2026: "the time chosen by the user to fade in and out ... should be faded fully by the time it gets to
        the 1/2 marker. E.g. if the user selects 5 seconds of audio with 1 second fade in and out, the total change results in 7 seconds of
        changed audio: 5 seconds at the volume specified and 1 second either side getting to the volume amount"): the area made from its
        FULL-LEVEL part [flatFrom, flatTo) - what the user marked - with its two glides OUTSIDE it: it begins 'in' seconds before flatFrom and
        ends 'out' seconds after flatTo. (Until now the marks were the area's own ends and the glides lay inside them, so the level was only
        reached after mark 1 and left again before mark 2.) A glide is as long as there is room for: not before 0:00, and not past 'limit'
        (the end of the edit; 0 or less: no limit) - 'fadeIn' and 'fadeOut' say what they came to. What is kept is as before - the area's
        ends and the lengths of its glides - so an area made by an older fermata plays as it did, and reads here as its full-level part. */
    void setAround (juce::int64 flatFrom, juce::int64 flatTo, double in, double out, double rate) { setAround (flatFrom, flatTo, in, out, rate, 0); }
    void setAround (juce::int64 flatFrom, juce::int64 flatTo, double in, double out, double rate, juce::int64 limit)
    {
        rate = juce::jmax (1.0, rate);
        flatFrom = juce::jmax ((juce::int64) 0, flatFrom); flatTo = juce::jmax (flatFrom, flatTo);
        from = juce::jmax ((juce::int64) 0, flatFrom - (juce::int64) std::llround (juce::jmax (0.0, in) * rate));
        to = flatTo + (juce::int64) std::llround (juce::jmax (0.0, out) * rate);
        if (limit > 0) to = juce::jmax (flatTo, juce::jmin (to, limit));
        fadeIn = (double) (flatFrom - from) / rate; fadeOut = (double) (to - flatTo) / rate;
    }
    /** The part of it at its full level: after the fade in, before the fade out (setAround's flatFrom and flatTo). */
    void flatPart (double rate, juce::int64& a, juce::int64& b) const noexcept
    {
        juce::int64 in = 0, out = 0; fades (rate, in, out);
        a = from + in; b = juce::jmax (a, to - out);
    }
    /** What it gives 'track' along the timeline; false when it does not touch the track. */
    bool gainFor (const juce::Uuid& track, double rate, AreaGain& g) const noexcept
    {
        if (fade != 0 || to <= from || ! touches (track)) return false;      // (a long fade is given to the pieces it lies over: EditDef::gainsOver)
        if (drawn())                                                          // 4.2.25: this track's own points
        {
            const auto* sh = shapeOf (track);
            if (sh == nullptr || sh->size() < 2 || sh->back().at <= sh->front().at) return false;
            g.from = sh->front().at; g.to = sh->back().at; g.in = g.out = 0; g.gain = 1.0f;
            g.pts.clear(); g.pts.reserve (sh->size());
            for (auto& p : *sh) g.pts.push_back ({ p.at, linOf (p.db) });
            return true;
        }
        g.from = from; g.to = to; fades (rate, g.in, g.out); g.gain = dbToLinear (dbOf (track));
        return true;
    }
};

/** 3.42.0: an earlier version of an edit - "Edit 1", "Edit 2" ... - frozen when its listening copy went out (Mastering asks) or with the Freeze
    button in the edit window. It holds the whole edit as it was then (pieces, overdubs, fades, levels, automation, markers and the listeners'
    comments on THAT version) and its mixer's settings (Project::mixSnapshot with the plug-ins' states). The live edit is always the newest
    version: with two frozen ones it is Edit 3. Frozen versions are never changed by editing; only their comments move (imported, ticked, deleted).
    Not part of undo (like the comments): an undo never takes a freeze away, and nothing frozen is put back by one. */
struct EditVersion
{
    int          number = 1;            // Edit N
    juce::String subheading;            // "More reverb" in "The Lion - Edit 2 - More reverb" (may be empty)
    juce::Time   frozenAt;
    std::shared_ptr<EditDef> edit;      // the edit as it was (its own 'versions' list is empty; its 'subheading' is 'subheading' above)
    juce::var    mixer;                 // its mixer's settings at the freeze (void when the edit had no mixer of its own)
    bool         laneShown = true;      // its comments' lane is open above the live edit's timeline (a view; saved)
};

struct EditDef
{
    juce::Uuid   id;
    juce::String name { "Edit" };
    // ---- 3.42.0: versions ----
    std::vector<EditVersion> versions;  // the frozen earlier versions, Edit 1 first; this edit is Edit versions.size() + 1
    juce::String subheading;            // this version's subheading (goes with it when it is frozen)
    int          compareWith = 0;       // the frozen version the changes lane compares this edit with (0 = the lane is closed); a view, saved
    int versionNumber() const noexcept { return (int) versions.size() + 1; }
    /** "The Lion - Edit 2 - More reverb": the name of version n (n = versionNumber() for the live edit; any n without a subheading says just "- Edit n"). */
    juce::String versionTitle (int n) const { return name + versionTail (n); }
    /** " - Edit 2 - More reverb": what versionTitle adds to the name. */
    juce::String versionTail (int n) const
    {
        juce::String sub = n == versionNumber() ? subheading : juce::String();
        for (auto& v : versions) if (v.number == n) sub = v.subheading;
        auto t = " - Edit " + juce::String (n);
        if (sub.trim().isNotEmpty()) t += " - " + sub.trim();
        return t;
    }
    const EditVersion* version (int n) const { for (auto& v : versions) if (v.number == n) return &v; return nullptr; }
    EditVersion* version (int n) { for (auto& v : versions) if (v.number == n) return &v; return nullptr; }
    /** The edit as version n reads: the frozen one, or this edit itself for the live number. Null for a number that is not there. */
    const EditDef* versionEdit (int n) const { if (n == versionNumber()) return this; auto* v = version (n); return v != nullptr ? v->edit.get() : nullptr; }
    EditDef* versionEdit (int n) { if (n == versionNumber()) return this; auto* v = version (n); return v != nullptr ? v->edit.get() : nullptr; }
    /** Does something to this edit and to every frozen version's edit (for anything that walks an edit's files: relinks, renames, missing-file checks). */
    template <typename F> friend void withVersions (EditDef& e, F&& f) { f (e); for (auto& v : e.versions) if (v.edit != nullptr) f (*v.edit); }
    juce::Uuid   windowId;                 // the take window this edit was first made from (informational)
    double       sampleRate = 0.0;         // set by the first region
    std::vector<EditRegion> regions;
    std::vector<EditRegion> overdubs;      // pieces laid OVER the edit (they play at the same time as whatever is under them); free to move, never ripple
    std::vector<juce::Uuid> trackIds;      // this edit's own track rows, top to bottom. Empty = every project track in the project's order (the default)
    double       playheadSeconds = 0.0;    // the edit window's playhead (where key 4 in a take window places a piece)
    int          insertIndex = -1;         // where the next region goes: -1 = at the end, else before regions[insertIndex]
    // 4.1.0 (6 December 2026: the INSERT flag "should be able to [be placed] anywhere they like", snapping to a join when it comes near one): a free
    // place for the next region, in samples on the timeline - inside a piece (which is then cut in two there) or in a gap. -1: at insertIndex.
    // It moves with the music (rippleAfter), and at or past the end of the edit it means the end.
    juce::int64  insertSample = -1;
    /** Where the next region will be put, on the timeline. */
    juce::int64 insertPoint() const
    {
        const juce::int64 len = regions.empty() ? 0 : regions.back().endSample();
        if (insertSample >= 0) return juce::jmin (insertSample, len);
        return insertIndex < 0 || insertIndex >= (int) regions.size() ? len : regions[(size_t) insertIndex].startSample;
    }
    /** The next region goes at the end. */
    void insertAtEnd() { insertIndex = -1; insertSample = -1; }
    double       fixIn = -1.0, fixOut = -1.0;     // keys 1 / 2: the part to pitch-correct or repair (seconds on the edit timeline, -1 = not set)
    std::vector<juce::Uuid> fixTracks;            // Alt + drag: only these tracks are marked (empty = every track)

    // ---- 3.76.0: the gain boxes made in the Spectrogram Editing window, oldest first: its list of changes. Each is a ReTouch-style fix - new piece
    //      files in this edit - and this is the note of it: what was asked for, and which files it made (so it can be found again in the
    //      pieces, taken off on its own, or made again differently). One whose files no piece plays any more (undone some other way) is dead.
    struct SpecGain
    {
        juce::Uuid id;
        juce::int64 when = 0;                      // made (ms since 1970)
        double gainDb = 0.0;
        struct Box { double t0 = 0.0, t1 = 0.0, f0 = 0.0, f1 = 0.0; };
        std::vector<Box> boxes;                    // seconds on this edit's timeline as it was then, and Hz
        juce::int64 at = 0;                        // where its first piece began then (timeline samples): the pieces may have moved since, with the edit
        bool shaped = false;                       // brushed, or feathered: 'boxes' is only its outline
        std::vector<juce::Uuid> tracks;            // the tracks it went into (empty: every track)
        std::vector<juce::File> files;             // the piece files it made
        bool made (const juce::File& f) const noexcept { return std::find (files.begin(), files.end(), f) != files.end(); }
    };
    std::vector<SpecGain> specGains;
    /** The pieces (of the main track) that still play one of this change's files; 'firstStart': where the first of them begins now. */
    int piecesOf (const SpecGain& g, juce::int64* firstStart = nullptr) const
    {
        int n = 0;
        for (auto& r : regions)
        {
            bool plays = false;
            for (auto& f : r.files) plays = plays || g.made (f.file);
            if (! plays) continue;
            if (n == 0 && firstStart != nullptr) *firstStart = r.startSample;
            ++n;
        }
        return n;
    }

    // ---- 3.50.0: volume areas (see VolumeArea) ----
    std::vector<VolumeArea> areas;
    VolumeArea* findArea (const juce::Uuid& areaId) noexcept { for (auto& a : areas) if (a.id == areaId) return &a; return nullptr; }
    const VolumeArea* findArea (const juce::Uuid& areaId) const noexcept { for (auto& a : areas) if (a.id == areaId) return &a; return nullptr; }
    /** What the areas give 'track' between 'begin' and 'end' of the timeline, for a player (empty: nothing touches it there). */
    std::vector<AreaGain> areaGainsFor (const juce::Uuid& track, juce::int64 begin, juce::int64 end) const
    {
        std::vector<AreaGain> v;
        for (auto& a : areas)
            if (a.to > begin && a.from < end) { AreaGain g; if (a.gainFor (track, sampleRate, g)) v.push_back (g); }
        return v;
    }
    /** All the areas together for 'track' at timeline sample t (1: none there). */
    float areaGainAt (const juce::Uuid& track, juce::int64 t) const noexcept
    {
        float g = 1.0f;
        for (auto& a : areas)
            if (t >= a.from && t < a.to)
            {
                if (a.drawn()) { if (const auto* sh = a.shapeOf (track)) g *= VolumeArea::gainOf (*sh, t); continue; }      // (4.2.25: nothing is made for it - the waveforms ask for every column)
                AreaGain x; if (a.gainFor (track, sampleRate, x)) g *= x.at (t);
            }
        return g;
    }
    // ---- 4.2.17: long fades (see VolumeArea::fade) ----
    /** Where a long fade lies NOW, and the piece it belongs to. A fade-out belongs to the last piece that begins before its end: it ends where
        that piece ends, whatever has been done to the piece's end since, and is as long as it was made. A fade-in belongs to the first piece
        that ends after its start, and begins where that piece begins. Neither reaches past the other end of the edit. False: no such piece. */
    bool longFadeSpan (const VolumeArea& a, juce::int64& from, juce::int64& to, int* owner = nullptr) const noexcept
    {
        if (a.fade == 0 || a.to <= a.from || regions.empty()) return false;
        const juce::int64 len = a.to - a.from;
        int k = -1;
        if (a.fade == VolumeArea::kFadeOut)
        {
            for (int i = 0; i < (int) regions.size(); ++i) if (regions[(size_t) i].startSample < a.to) k = i;
            if (k < 0) return false;
            to = regions[(size_t) k].endSample(); from = juce::jmax (to - len, regions.front().startSample);
        }
        else
        {
            for (int i = 0; i < (int) regions.size() && k < 0; ++i) if (regions[(size_t) i].endSample() > a.from) k = i;
            if (k < 0) return false;
            from = regions[(size_t) k].startSample; to = juce::jmin (from + len, regions.back().endSample());
        }
        if (owner != nullptr) *owner = k;
        return to > from;
    }
    /** What the edit lays over 'piece' (one of the pieces or an overdub) on 'track' between 'begin' and 'end' of the timeline, for a player:
        the volume areas (areaGainsFor) and the long fades. A long fade-out is over every piece that begins before its end - not over a take
        put in after it, which plays as it is - and a long fade-in over every piece that ends after its start. */
    std::vector<AreaGain> gainsOver (const juce::Uuid& track, juce::int64 begin, juce::int64 end, const EditRegion& piece) const
    {
        auto v = areaGainsFor (track, begin, end);
        for (auto& a : areas)
        {
            if (a.fade == 0) continue;
            AreaGain g; int k = -1;
            if (! longFadeSpan (a, g.from, g.to, &k)) continue;
            const bool out = a.fade == VolumeArea::kFadeOut;
            if (out ? (piece.startSample >= g.to || end <= g.from) : (piece.endSample() <= g.from || begin >= g.to)) continue;
            g.fade = a.fade; g.curve = out ? regions[(size_t) k].outCurveValue() : regions[(size_t) k].curve;
            v.push_back (g);
        }
        return v;
    }
    /** The long fade at the end (out) or at the start of the edit, if it has one: -1 or its place in 'areas'. */
    int edgeLongFade (bool out) const noexcept
    {
        for (int i = 0; i < (int) areas.size(); ++i)
        {
            juce::int64 f = 0, t = 0; int k = -1;
            if (areas[(size_t) i].fade == (out ? VolumeArea::kFadeOut : VolumeArea::kFadeIn) && longFadeSpan (areas[(size_t) i], f, t, &k)
                && k == (out ? (int) regions.size() - 1 : 0)) return i;
        }
        return -1;
    }
    /** How long the fade at the end (out) / the start of the edit is, in seconds: the long fade when there is one, otherwise the piece's own. */
    double edgeFadeLength (bool out) const noexcept
    {
        if (regions.empty() || sampleRate <= 0.0) return 0.0;
        if (const int i = edgeLongFade (out); i >= 0) { juce::int64 f = 0, t = 0; longFadeSpan (areas[(size_t) i], f, t); return (double) (t - f) / sampleRate; }
        const auto& r = out ? regions.back() : regions.front();
        return out ? r.outEnd - r.outStart : r.inEnd - r.inStart;
    }
    /** Gives the fade at the end (out) / the start of the edit the length 'seconds' - the corner dragged in the edit window, or a length typed in
        the trim editor. While it fits in the last / first piece beside that piece's other fade it is the piece's own fade, as it always was.
        Longer than that it is a long fade (VolumeArea::fade) as far as the other end of the edit, and the piece keeps the short fade every
        end has. Returns the length it has now. */
    double setEdgeFadeLength (bool out, double seconds)
    {
        if (regions.empty() || sampleRate <= 0.0 || ! std::isfinite (seconds)) return 0.0;
        const int n = (int) regions.size(), i = out ? n - 1 : 0;
        clampFades (i);
        auto& r = regions[(size_t) i];
        const double rate = juce::jmax (1.0, r.sampleRate), len = (double) r.length() / rate;
        const double room = out ? len - juce::jmax (0.0, r.inEnd) : len + juce::jmin (0.0, r.outStart);                  // (beside the piece's other fade)
        const double whole = (double) (regions.back().endSample() - regions.front().startSample) / sampleRate;
        seconds = juce::jlimit (0.0, juce::jmax (0.0, whole), seconds);
        const int had = edgeLongFade (out);
        if (seconds <= juce::jmax (0.0, room))
        {
            if (had >= 0) areas.erase (areas.begin() + had);
            if (out) { r.outStart = -seconds; r.outEnd = 0.0; } else { r.inStart = 0.0; r.inEnd = seconds; }
            clampFades (i);
            return out ? r.outEnd - r.outStart : r.inEnd - r.inStart;
        }
        if (out) { r.outStart = -kDefaultEdgeFade; r.outEnd = 0.0; } else { r.inStart = 0.0; r.inEnd = kDefaultEdgeFade; }
        clampFades (i);
        if (had < 0) { VolumeArea a; a.id = juce::Uuid(); a.fade = out ? VolumeArea::kFadeOut : VolumeArea::kFadeIn; areas.push_back (a); }
        auto& a = areas[(size_t) (had >= 0 ? had : (int) areas.size() - 1)];
        const juce::int64 l = juce::jmax ((juce::int64) 1, (juce::int64) std::llround (seconds * sampleRate));
        if (out) { a.to = r.endSample(); a.from = a.to - l; } else { a.from = r.startSample; a.to = a.from + l; }
        return (double) l / sampleRate;
    }
    /** Each long fade's ends are written where it lies now (longFadeSpan); one that has no piece left to belong to is gone. (clampAll) */
    void settleLongFades()
    {
        for (auto& a : areas) { juce::int64 f = 0, t = 0; if (a.fade != 0) { if (longFadeSpan (a, f, t)) { a.from = f; a.to = t; } else a.to = a.from; } }
        areas.erase (std::remove_if (areas.begin(), areas.end(), [] (const VolumeArea& a) { return a.fade != 0 && a.to <= a.from; }), areas.end());
    }
    bool fixUses (const juce::Uuid& track) const { return fixTracks.empty() || std::find (fixTracks.begin(), fixTracks.end(), track) != fixTracks.end(); }

    // ---- where the edit begins (3.16.0) ----
    /** The edit's sound always begins at 0:00 - the opening fade's first sample - or, with 'leadIn' ticked ("Leave space before the first edit"), that many
        seconds later (to a hundredth of a second). anchorStart() moves the whole edit there whenever it has drifted (an opening fade dragged earlier,
        the first piece slid, deleted or replaced): every piece, the overdubs, markers, flags, automation, the marks and the playhead together (not the
        visual guide: 3.41.0, it only moves when it is moved).
        Saved with the edit; part of undo. */
    bool   leadIn = false;
    double leadInSeconds = 0.0;
    juce::int64 startTarget() const noexcept
    {
        return leadIn && sampleRate > 0.0 ? (juce::int64) std::llround (juce::jlimit (0.0, 3600.0, leadInSeconds) * sampleRate) : 0;
    }
    /** Moves the whole edit so its sound begins at startTarget(). Returns true when anything moved. */
    bool anchorStart();

    // ---- automation (drawn in the edit window; only plays from the edit) ----
    bool                 showLtc = false;       // the LTC track's row is shown in this edit window (the triangle button)
    std::vector<Marker>  markers;               // quick markers along the top of this edit window (not part of undo)
    std::vector<BarMark> barMarks;              // 4.2.11: the bar marks on this edit's timeline (BarMarks.h; seconds on it) - its bars lane. Part of undo.
    std::vector<FeedbackNote> feedback;         // listeners' comments (Include Feedback Form / imported marker lists), drawn as flags on this edit window (not part of undo)
    bool                 showFeedback = true;
    /** 3.51.0 (asked for on 10 November 2026: "attach scores to each Edit window. It just needs to be one"): the score that goes with this edit -
        the NAME of a PDF in the project's PDFs folder (Project::pdfsFolder; the file is copied there when it is chosen, so it travels with the
        project), and where its window was last looking. A view, like the markers: saved, not part of undo, the same for every version. */
    juce::String         score;
    double               scoreTop = 0.0;        // the page at the top of the score window, and how far down it (2.25 = a quarter of the way down the third page)
    double               scoreZoom = 0.0;       // 0 = the page fits the window's width; otherwise the width of a page in pixels for each point (1/72 inch) of it
    /** 3.66.0 (asked for on 24 November 2026: "the PDF I have contains four movements in one single document but the four movements are split over
        4 separate take and edit windows ... tell fermata which pages of the PDF that edit and take window is referring to"): this edit's pages of
        its score, counted from 1, both included (0 = from the first page / to the last). The score window shows only these, and the edit's bars
        are counted from the first bar of scoreFirstPage (unless a bar is marked "This edit's music begins at this bar"). A view, like the two above. */
    int                  scoreFirstPage = 0, scoreLastPage = 0;
    bool                 showMarkers = true;          // the Markers tick box in the edit window
    /** 3.84.0 (asked for on 29 November 2026: "a show/hide fx crossfades ... we end up with lots of fx crossfades. That tick box will make the
        vertical line disappear and the fx box at the top be hidden from view so it looks like just one clip of audio. The actual take
        crossfades etc would always be visible"): the "fx" key of the edit window. Off: the joins an offline fix made (isHiddenJoin) are
        not drawn and cannot be clicked - the pieces either side look like one clip. Snips and the numbered edits always show. A view, like
        the one above: saved with the edit ("showFxJoins", only when off), never part of undo; nothing of the sound or of the edit changes. */
    bool                 showFxJoins = true;
    EditGuide            guide;                       // the visual guide above the tracks (see EditGuide); part of undo
    bool                 showGuide = true;            // the Guide button at the top of the edit window: the guide's lane is shown (a view: not part of undo)
    std::vector<EditVideo> videos;                    // 3.68.0: the clips of the video lane (see EditVideo), in the order they were added; part of undo
    bool                 showVideo = true;            // 3.68.0: the video lane is shown (a view: not part of undo)
    /** 3.68.0: the video clip whose picture is shown at 't' seconds on the timeline (of the clips there, the one that starts latest), or nullptr. */
    const EditVideo* videoAt (double t) const noexcept
    {
        const EditVideo* best = nullptr;
        for (auto& v : videos) if (v.active() && t >= v.start && t < v.end() && (best == nullptr || v.start >= best->start)) best = &v;
        return best;
    }
    EditVideo* findVideo (const juce::Uuid& id) noexcept { for (auto& v : videos) if (v.id == id) return &v; return nullptr; }
    bool                 automationOn = false;       // the lane view: the automation rows are shown (the buses and VCAs are listed under the tracks). The automation itself plays whether they are shown or not.
    std::vector<AutoLane> lanes;
    /** 4.3.0 (the immersive mix: docs/IMMERSIVE.md): an edit with an immersive mix has two sets of automation, one for each mix, so that nothing
        done to the immersive mix can change the stereo one. 'lanes' are the set of the mix that is loaded in the edit's mixer; restingLanes the
        other's; lanesImmersive says which 'lanes' are (it follows MixerState::immersive: Project::matchLanesToMixes). Neither restingLanes nor
        lanesImmersive is in the undo hash: swapping is not a change to the edit. */
    std::vector<AutoLane> restingLanes;
    bool lanesImmersive = false;
    std::map<juce::String, float> restingAutoBefore;          // (autoBefore of the resting set: swapped with it)

    /** What one row of automation in the edit window shows. A view only: the lanes above keep playing, and are written, whatever the rows show; a row taken away loses nothing. */
    struct LaneShown { juce::String param { autoparam::fader }; juce::Uuid mixer = juce::Uuid::null(); };
    /** The rows of every track / bus / VCA, by its id (text). The first is the node's own row (for a track the one with its audio), the rest are extra rows under it. No entry = one
        row showing the fader. Saved with the project; not part of undo (it is a view). */
    std::map<juce::String, std::vector<LaneShown>> laneRows;
    /** 3.27.0: the value each control driven by a lane of this edit had before the lane got its first point (laneKey -> value: dB, pan, 0..1), so that when the lane has no
        points any more - deleted, or taken away by Ctrl+Z - the control goes back to it (holdAutomatedControls). Saved with the project; not part of undo (an undo must not
        forget where a control was). */
    std::map<juce::String, float> autoBefore;
    static juce::String laneKey (const AutoLane& l) { return l.trackId.toString() + "|" + l.param + "|" + l.mixerId.toString(); }
    std::vector<LaneShown>& laneRowsOf (const juce::Uuid& node) { auto& v = laneRows[node.toString()]; if (v.empty()) v.push_back (LaneShown()); return v; }
    int laneRowCount (const juce::Uuid& node) const { auto it = laneRows.find (node.toString()); return it == laneRows.end() || it->second.empty() ? 1 : (int) it->second.size(); }
    /** True for the rows every node has when nothing was chosen: one row showing the fader (such an entry is not kept or saved). */
    static bool isDefaultRows (const std::vector<LaneShown>& v) { return v.empty() || (v.size() == 1 && v[0].param == autoparam::fader && v[0].mixer.isNull()); }
    /** What row 'k' of a node shows (the default - the fader - when nothing was chosen). Read only: looking never adds an entry. */
    LaneShown laneShown (const juce::Uuid& node, int k) const
    {
        auto it = laneRows.find (node.toString());
        return it == laneRows.end() || k < 0 || k >= (int) it->second.size() ? LaneShown() : it->second[(size_t) k];
    }
    /** Chooses what row 'k' of a node shows. */
    void setLaneShown (const juce::Uuid& node, int k, const LaneShown& s)
    {
        if (k < 0 || k >= kMaxLaneRows) return;
        auto& v = laneRowsOf (node);
        if ((int) v.size() <= k) v.resize ((size_t) k + 1);
        v[(size_t) k] = s;
        if (isDefaultRows (v)) laneRows.erase (node.toString());
    }
    static constexpr int kMaxLaneRows = 12;                                       // (per track: a row each is plenty, and the window stays usable)
    /** The parameter a new row should show: the first of Fader, Pan, Gain that no row of the node shows yet; the fader again when all of them are shown. */
    static juce::String freeLaneParam (const std::vector<LaneShown>& shown, bool hasPan, bool hasGain)
    {
        auto used = [&] (const juce::String& p) { for (auto& s : shown) if (s.param == p && s.mixer.isNull()) return true; return false; };
        if (! used (autoparam::fader)) return autoparam::fader;
        if (hasPan && ! used (autoparam::pan)) return autoparam::pan;
        if (hasGain && ! used (autoparam::gain)) return autoparam::gain;
        return autoparam::fader;
    }
    /** Adds an extra row under a node's rows (true if there was room). 'hasPan' / 'hasGain': what the node offers. */
    bool addLaneRow (const juce::Uuid& node, bool hasPan, bool hasGain)
    {
        auto& v = laneRowsOf (node);
        if ((int) v.size() >= kMaxLaneRows) return false;
        LaneShown s; s.param = freeLaneParam (v, hasPan, hasGain);
        v.push_back (s);
        return true;
    }
    /** Takes row 'row' (1 = the first extra row) away. The node's own row (0) cannot go; the lane behind a row that goes keeps its points and keeps playing. */
    bool removeLaneRow (const juce::Uuid& node, int row)
    {
        auto it = laneRows.find (node.toString());
        if (it == laneRows.end() || row < 1 || row >= (int) it->second.size()) return false;
        it->second.erase (it->second.begin() + row);
        if (isDefaultRows (it->second)) laneRows.erase (it);
        return true;
    }
    /** True when any lane has points: the edit has automation to play and to bounce, whether the rows are shown or not. */
    bool hasAutomation() const { for (auto& l : lanes) if (! l.pts.empty()) return true; return false; }

    AutoLane* findLane (const juce::Uuid& laneId) { for (auto& l : lanes) if (l.id == laneId) return &l; return nullptr; }
    AutoLane* findLane (const juce::Uuid& trackId, const juce::String& param, const juce::Uuid& mixerId)
    {
        for (auto& l : lanes) if (l.trackId == trackId && l.param == param && l.mixerId == mixerId) return &l;
        return nullptr;
    }
    AutoLane& addLane (const juce::Uuid& trackId, const juce::String& param, const juce::Uuid& mixerId)
    {
        if (auto* l = findLane (trackId, param, mixerId)) return *l;
        AutoLane l; l.trackId = trackId; l.param = param; l.mixerId = mixerId;
        lanes.push_back (std::move (l));
        return lanes.back();
    }

    /** Which piece of audio is at timeline sample t (the last one that starts at or before t and still covers it); -1 = none (a gap or past the end). */
    int regionAt (juce::int64 t) const
    {
        int found = -1;
        for (int i = 0; i < (int) regions.size(); ++i)
            if (t >= regions[(size_t) i].startSample && t < regions[(size_t) i].endSample()) found = i;
        return found;
    }

    /** Pins a point to the audio under timeline sample t (or to the plain time when there is no audio there). */
    void anchorPoint (AutoPoint& p, juce::int64 t) const
    {
        p.time = t; p.floating = false;
        const int i = regionAt (t);
        if (i < 0) { p.region = juce::Uuid::null(); p.take = juce::Uuid::null(); p.srcPos = 0; return; }
        const auto& r = regions[(size_t) i];
        p.region = r.id; p.take = r.takeId; p.srcPos = r.srcIn + (t - r.startSample);
    }

    /** Adds a point at timeline sample t (or moves a lane's point if 'replaceIndex' >= 0). Returns the point's index after sorting. */
    int addPoint (AutoLane& lane, juce::int64 t, float value)
    {
        AutoPoint p; p.id = juce::Uuid(); p.value = lane.clampValue (value);
        anchorPoint (p, juce::jmax ((juce::int64) 0, t));
        const auto pid = p.id;
        lane.pts.push_back (p); lane.sortPoints();
        for (int i = 0; i < (int) lane.pts.size(); ++i) if (lane.pts[(size_t) i].id == pid) return i;
        return (int) lane.pts.size() - 1;
    }

    /** The user moved a point: it attaches to whatever audio is now under it. Returns its new index. */
    int movePoint (AutoLane& lane, int index, juce::int64 t, float value)
    {
        if (! juce::isPositiveAndBelow (index, (int) lane.pts.size())) return index;
        auto p = lane.pts[(size_t) index];
        p.value = lane.clampValue (value);
        anchorPoint (p, juce::jmax ((juce::int64) 0, t));
        lane.pts[(size_t) index] = p; lane.sortPoints();
        for (int i = 0; i < (int) lane.pts.size(); ++i) if (lane.pts[(size_t) i].id == p.id) return i;
        return index;
    }

    /** Called after ANY change to the edit's pieces. Every point goes to where its audio is now. A point whose audio has gone is put where the
        edit's change suggests (it moves like its nearest surviving neighbours, in proportion) and marked 'floating' so it can be checked. */
    /** "Normalise volume over next take": a piece whose level was raised or lowered at its start (to make the edit into it work) and that has this ticked glides
        back to 0 dB, in a straight line, from the end of its crossfade until the start of the next crossfade. The glide is a volume change made and removed here,
        so it follows the crossfades whenever they are moved. */
    void refreshNormalised()
    {
        for (auto& r : regions)
        {
            r.gains.erase (std::remove_if (r.gains.begin(), r.gains.end(), [] (const GainChange& g) { return g.autoNorm; }), r.gains.end());
            if (! r.normaliseIn) continue;
            const auto tol = (juce::int64) (0.001 * r.sampleRate);
            bool raised = false;
            for (auto& g : r.gains) if (g.at <= tol) for (float d : g.db) raised = raised || std::abs (d) > 0.0005f;
            if (! raised) continue;
            const juce::int64 from = juce::jmax (r.samples (r.inEnd), 3 * tol);                 // the end of the crossfade into this piece
            const juce::int64 to = r.length() + r.samples (r.outStart);                         // where the crossfade out of it begins (the end of the piece when it has none)
            if (to <= from + tol) continue;
            GainChange c; c.at = from; c.ramp = (double) (to - from) / r.sampleRate; c.db.assign (r.files.size(), 0.0f); c.autoNorm = true;
            r.gains.insert (std::upper_bound (r.gains.begin(), r.gains.end(), c, [] (const GainChange& a, const GainChange& b) { return a.at < b.at; }), c);
        }
    }
    void resolveAutomation()
    {
        // (4.2.39: the pieces by their ids, sorted once - each point's piece was looked for by walking through every piece, for every point of
        // every lane, after every change: 14,400 points on two edits of 400 pieces cost 8 to 14 ms of each change. The first piece with the id,
        // as the walk found it.)
        std::vector<std::pair<juce::Uuid, int>> byId;
        bool byIdMade = false;
        auto indexOfPiece = [&] (const juce::Uuid& id)
        {
            if (! byIdMade)
            {
                byIdMade = true; byId.reserve (regions.size());
                for (int i = 0; i < (int) regions.size(); ++i) byId.emplace_back (regions[(size_t) i].id, i);
                std::sort (byId.begin(), byId.end(), [] (const std::pair<juce::Uuid, int>& a, const std::pair<juce::Uuid, int>& b) { return a.first < b.first || (! (b.first < a.first) && a.second < b.second); });
            }
            const auto it = std::lower_bound (byId.begin(), byId.end(), id, [] (const std::pair<juce::Uuid, int>& a, const juce::Uuid& b) { return a.first < b; });
            return it != byId.end() && it->first == id ? it->second : -1;
        };
        for (auto& lane : lanes)
        {
            const size_t n = lane.pts.size();
            std::vector<juce::int64> newTime (n, 0);
            std::vector<char> lost (n, 0);
            for (size_t k = 0; k < n; ++k)
            {
                auto& p = lane.pts[k];
                newTime[k] = p.time;
                if (p.region.isNull()) continue;                                  // fixed in time
                const int ri = indexOfPiece (p.region);
                if (ri >= 0 && p.srcPos >= regions[(size_t) ri].srcIn && p.srcPos <= regions[(size_t) ri].srcOut)
                {
                    newTime[k] = regions[(size_t) ri].startSample + (p.srcPos - regions[(size_t) ri].srcIn);
                    continue;
                }
                // its piece was split, trimmed or replaced: is the same audio of the same take in another piece? (the nearest one to where it was)
                int best = -1; juce::int64 bestDist = 0, bestTime = 0;
                if (! p.take.isNull())
                    for (int i = 0; i < (int) regions.size(); ++i)
                    {
                        const auto& r = regions[(size_t) i];
                        if (r.takeId != p.take || p.srcPos < r.srcIn || p.srcPos > r.srcOut) continue;
                        const auto t = r.startSample + (p.srcPos - r.srcIn);
                        const auto d = t > p.time ? t - p.time : p.time - t;
                        if (best < 0 || d < bestDist) { best = i; bestDist = d; bestTime = t; }
                    }
                if (best >= 0) { newTime[k] = bestTime; p.region = regions[(size_t) best].id; }
                else lost[k] = 1;
            }
            for (size_t k = 0; k < n; ++k)
            {
                if (! lost[k]) continue;
                const auto t0 = lane.pts[k].time;
                int prev = -1, next = -1;
                for (int j = (int) k - 1; j >= 0; --j) if (! lost[(size_t) j]) { prev = j; break; }
                for (size_t j = k + 1; j < n; ++j) if (! lost[j]) { next = (int) j; break; }
                double shift = 0.0;
                const double sp = prev >= 0 ? (double) (newTime[(size_t) prev] - lane.pts[(size_t) prev].time) : 0.0;
                const double sn = next >= 0 ? (double) (newTime[(size_t) next] - lane.pts[(size_t) next].time) : 0.0;
                if (prev >= 0 && next >= 0)
                {
                    const double span = (double) (lane.pts[(size_t) next].time - lane.pts[(size_t) prev].time);
                    const double f = span > 0.0 ? (double) (t0 - lane.pts[(size_t) prev].time) / span : 0.5;
                    shift = sp + (sn - sp) * juce::jlimit (0.0, 1.0, f);
                }
                else if (prev >= 0) shift = sp;
                else if (next >= 0) shift = sn;
                newTime[k] = juce::jmax ((juce::int64) 0, t0 + (juce::int64) std::llround (shift));
            }
            for (size_t k = 0; k < n; ++k) { lane.pts[k].time = newTime[k]; lane.pts[k].floating = lost[k] != 0; }
            lane.sortPoints();
        }
    }

    static constexpr double kDefaultHalfFade = 0.015;     // default crossfade: 30 ms centred on the join

    juce::int64 lengthSamples() const
    {
        juce::int64 e = 0;
        for (auto& r : regions) e = juce::jmax (e, r.endSample());
        for (auto& r : overdubs) e = juce::jmax (e, r.endSample());
        return e;
    }
    juce::int64 firstSample() const
    {
        juce::int64 f = std::numeric_limits<juce::int64>::max();
        for (auto& r : regions) f = juce::jmin (f, r.startSample);
        for (auto& r : overdubs) f = juce::jmin (f, r.startSample);
        return f == std::numeric_limits<juce::int64>::max() ? 0 : f;
    }
    bool isEmpty() const { return regions.empty() && overdubs.empty(); }
    double lengthSeconds() const { return sampleRate > 0 ? (double) lengthSamples() / sampleRate : 0.0; }
    /** Where the edit's sound begins and ends on its timeline: the earliest fade-in begin and the latest fade-out finish. A fade may reach outside
        its piece (the first piece's fade-in can start before the piece does, the last one's fade-out can run on after it), so this is what a bounce
        or a mastering render of the whole edit covers - what playing it plays. */
    juce::int64 audibleStart() const
    {
        juce::int64 f = std::numeric_limits<juce::int64>::max();
        for (auto& r : regions) f = juce::jmin (f, r.fadeInBegin(), r.startSample);
        for (auto& r : overdubs) f = juce::jmin (f, r.fadeInBegin(), r.startSample);
        return f == std::numeric_limits<juce::int64>::max() ? 0 : f;
    }
    juce::int64 audibleEnd() const
    {
        juce::int64 e = 0;
        for (auto& r : regions) e = juce::jmax (e, r.fadeOutFinish(), r.endSample());
        for (auto& r : overdubs) e = juce::jmax (e, r.fadeOutFinish(), r.endSample());
        return e;
    }

    /** Keep one region's fades legal: inside the audio that exists, in order, and not crossing each other. */
    void clampFades (int i)
    {
        if (! juce::isPositiveAndBelow (i, (int) regions.size())) return;
        auto& r = regions[(size_t) i];
        const double rate = juce::jmax (1.0, r.sampleRate);
        const double len = (double) r.length() / rate;
        r.inStart = juce::jmax (r.inStart, -(double) r.srcIn / rate);
        r.inEnd   = juce::jmax (r.inEnd, r.inStart);
        if (r.sourceLength > 0) r.outEnd = juce::jmin (r.outEnd, (double) (r.sourceLength - r.srcOut) / rate);
        r.outStart = juce::jmin (r.outStart, r.outEnd);
        r.outStart = juce::jmax (r.outStart, r.inEnd - len);        // the fade-out may not begin before the fade-in has finished
        r.outEnd   = juce::jmax (r.outEnd, r.outStart);
    }

    /** 4.2.14 (asked for on 9 December 2026: in the trim editor "double click in a box to define how many ms I want the fade in or out to be"):
        gives a fade the length 'seconds' - the fade-out of the piece before join k ('outFade') or the fade-in of the piece after it. k as in the
        trim editor: 0 = the start of the edit, regions.size() = its end. At a join between two pieces the fade stays centred where it is and
        grows or shrinks equally both sides; at the start of the edit the fade-in keeps its start, at the end the fade-out keeps its end. Where
        that would take it past the take's own audio, or into the piece's other fade, it is moved along just enough; where there is no room for
        the whole length it is as long as there is room for. Returns the length it has now (seconds); -1 when there is no such fade.
        4.2.17: the fade-in at the start of the edit and the fade-out at its end can be longer than their piece (setEdgeFadeLength). */
    double setFadeLength (int k, bool outFade, double seconds)
    {
        const int n = (int) regions.size(), i = outFade ? k - 1 : k;
        if (k < 0 || k > n || ! juce::isPositiveAndBelow (i, n) || ! std::isfinite (seconds)) return -1.0;
        clampFades (i);
        auto& r = regions[(size_t) i];
        const double rate = juce::jmax (1.0, r.sampleRate), len = (double) r.length() / rate;
        const bool join = k >= 1 && k < n;
        seconds = juce::jmax (0.0, seconds);
        if (outFade ? k == n : k == 0)                                                        // 4.2.17: the two ends of the edit - as long as wanted
        {
            const double room = outFade ? r.outEnd - (r.inEnd - len) : (len + r.outStart) - r.inStart;      // (what the piece has for it, as below)
            if (seconds > room + 0.5 / rate) return setEdgeFadeLength (outFade, seconds);     // more than that: a long fade, across the joins
            if (const int had = edgeLongFade (outFade); had >= 0) areas.erase (areas.begin() + had);
        }
        if (outFade)
        {
            const double lo = r.inEnd - len;                                                  // not before the fade-in has finished
            const double hi = r.sourceLength > 0 ? (double) (r.sourceLength - r.srcOut) / rate : std::numeric_limits<double>::max();      // not past the take's audio
            double e = juce::jmin (hi, join ? 0.5 * (r.outStart + r.outEnd + seconds) : r.outEnd), s = e - seconds;
            if (s < lo) { s = lo; e = juce::jmin (hi, s + seconds); }
            r.outStart = s; r.outEnd = e;
        }
        else
        {
            const double lo = -(double) r.srcIn / rate, hi = len + r.outStart;                // not before the take's audio; not into the fade-out
            double s = juce::jmax (lo, join ? 0.5 * (r.inStart + r.inEnd - seconds) : r.inStart), e = s + seconds;
            if (e > hi) { e = hi; s = juce::jmax (lo, e - seconds); }
            r.inStart = s; r.inEnd = e;
        }
        clampFades (i);
        return outFade ? r.outEnd - r.outStart : r.inEnd - r.inStart;
    }

    void clampAll()
    {
        for (int i = 0; i < (int) regions.size(); ++i) clampFades (i);
        settleLongFades();                                                                                                // (4.2.17)
        if (insertIndex > (int) regions.size()) insertIndex = -1;
        if (insertSample >= 0 && (regions.empty() || insertSample >= regions.back().endSample())) insertSample = -1;      // (4.1.0: past the end is the end)
    }

    /** Shuffle (like swapping two cards in a deck): piece i trades places with its neighbour, dir = +1 (the one after it) or -1 (the one before it). The two take each
        other's room, so everything after them stays where it was; the joins around them get the default crossfade again. Returns the new index of piece i, or -1 if it cannot be done
        (no neighbour, or the two were cut apart by an offline fix). */
    int shuffleRegion (int i, int dir)
    {
        const int n = (int) regions.size(), j = i + dir;
        if (! juce::isPositiveAndBelow (i, n) || ! juce::isPositiveAndBelow (j, n) || (dir != 1 && dir != -1)) return -1;
        const int lo = juce::jmin (i, j);
        if (regions[(size_t) lo].fixOut || regions[(size_t) lo + 1].fixIn) return -1;
        const auto gap = regions[(size_t) lo + 1].startSample - regions[(size_t) lo].endSample();
        const auto start = regions[(size_t) lo].startSample;
        std::swap (regions[(size_t) lo], regions[(size_t) lo + 1]);
        regions[(size_t) lo].startSample = start;
        regions[(size_t) lo + 1].startSample = start + regions[(size_t) lo].length() + gap;
        regions[(size_t) lo].fixOut = false; regions[(size_t) lo + 1].fixIn = false;
        if (lo > 0) regions[(size_t) lo - 1].fixOut = false;
        regions[(size_t) lo].fixIn = false;
        if (lo + 2 < n) regions[(size_t) lo + 2].fixIn = false;
        regions[(size_t) lo + 1].fixOut = false;
        for (int k = juce::jmax (0, lo - 1); k <= juce::jmin (n - 1, lo + 2); ++k) regions[(size_t) k].snipIn = regions[(size_t) k].snipOut = false;     // (the joins round them are new)
        for (int k = lo; k <= lo + 2; ++k) setDefaultJoinFades (k);
        hardenEnds();
        clampAll();
        return j;
    }

    /** After pieces were moved apart: where two neighbouring pieces now have silence between them, each of the two sides gets a short fade at its own edge instead of a crossfade
        that would reach into the gap (a hard stop and start, without a click). Touching or overlapping pieces are left as they are. */
    void settleGapFades()
    {
        for (size_t k = 1; k < regions.size(); ++k)
        {
            auto& a = regions[k - 1]; auto& b = regions[k];
            if (b.startSample <= a.endSample()) continue;
            if (a.outEnd > 0.0)    { a.outStart = -kDefaultEdgeFade; a.outEnd = 0.0; }
            if (b.inStart < 0.0)   { b.inStart = 0.0; b.inEnd = kDefaultEdgeFade; }
            clampFades ((int) k - 1); clampFades ((int) k);
        }
    }

    /** Both sides of the join before region k - the fade-out of the piece before it and the fade-in of region k - are equal-power fades, whatever
        curves the two had; each piece's OTHER fade keeps its curve. Nothing at the start or the end of the edit (there is no join there).
        4.2.16: the two joins of a version put in from Find other versions. 4.2.20 (15 December 2026: "To edit and to head should both default to
        Equal power curves"): and of a take put into the edit - at the INSERT flag, at the playhead, or inserted there. Before, only the new
        take's own side was equal power, and the piece it joined kept whatever its fade had been. */
    void equalPowerJoin (int k)
    {
        if (k < 1 || k >= (int) regions.size()) return;
        regions[(size_t) k - 1].setOutCurve (FadeCurve::EqualPower);
        regions[(size_t) k].setInCurve (FadeCurve::EqualPower);
    }
    /** Default 30 ms centred crossfade for the join before region i. */
    void setDefaultJoinFades (int i)
    {
        if (i <= 0 || i >= (int) regions.size()) return;
        auto& a = regions[(size_t) i - 1]; auto& b = regions[(size_t) i];
        a.outStart = -kDefaultHalfFade; a.outEnd = kDefaultHalfFade;
        b.inStart  = -kDefaultHalfFade; b.inEnd  = kDefaultHalfFade;
        clampFades (i - 1); clampFades (i);
    }

    /** The two ends of the edit get a short fade (25 ms by default: no click, and the file is untouched). A fade the user already made
        there (starting at the piece's own start / end) is kept; a hard cut, or the crossfade left over from when the piece was in the middle, is replaced.
        4.2.36: also at the end of commitAllJoins, so after every change (see there). "A hard cut" is a fade under 1.1 ms. */
    void hardenEnds()
    {
        if (regions.empty()) return;
        auto& f = regions.front(); auto& b = regions.back();
        if (f.inStart != 0.0 || f.inEnd <= f.inStart || f.inEnd < 0.0011) { f.inStart = 0.0; f.inEnd = kDefaultEdgeFade; }
        if (b.outEnd != 0.0 || b.outEnd <= b.outStart || b.outStart > -0.0011) { b.outStart = -kDefaultEdgeFade; b.outEnd = 0.0; }
    }

    /** Insert a region at the insert point (default: after the last one), rippling later regions. Returns its index.
        4.1.0: the insert point is then at the END of the region just put in (it was put back to the end of the edit), so that takes sent one after
        another follow each other in order wherever the first went ("if the user puts in 10 in a row they automatically stack up end to end in the
        correct order"). A free insert point inside a piece (insertSample) cuts that piece in two to make room. */
    int insertRegion (EditRegion r)
    {
        if (isEmpty()) sampleRate = r.sampleRate;
        int at;
        if (insertSample >= 0 && ! regions.empty() && insertSample < regions.back().endSample())
            at = insertRegionAt (std::move (r), insertSample);
        else
        {
            const int n = (int) regions.size();
            if (insertSample >= 0) insertIndex = -1;                 // (a free place at or past the end: the end)
            at = insertIndex < 0 || insertIndex > n ? n : insertIndex;
            r.startSample = at >= n ? (n == 0 ? 0 : regions.back().endSample()) : regions[(size_t) at].startSample;
            r.inStart = r.inEnd = r.outStart = r.outEnd = 0.0;
            const auto len = r.length();
            for (int j = at; j < n; ++j) regions[(size_t) j].startSample += len;
            rippleAfter (r.startSample, len);
            regions.insert (regions.begin() + at, std::move (r));
            setDefaultJoinFades (at);
            setDefaultJoinFades (at + 1);
            equalPowerJoin (at); equalPowerJoin (at + 1);              // (4.2.20: both sides of both new joins)
            hardenEnds();
            clampAll();
        }
        insertSample = -1;
        insertIndex = at + 1 < (int) regions.size() ? at + 1 : -1;    // the next one follows this one
        return at;
    }

    /** Remove a region; later regions move up to close the gap when 'ripple' is true. */
    void removeRegion (int i, bool ripple = true)
    {
        if (! juce::isPositiveAndBelow (i, (int) regions.size())) return;
        const auto len = regions[(size_t) i].length(), end = regions[(size_t) i].endSample();
        regions.erase (regions.begin() + i);
        if (ripple) for (int j = i; j < (int) regions.size(); ++j) regions[(size_t) j].startSample -= len;
        // 3.47.0 (decided on 9 November 2026: "it all needs to stay with the content, rather than the timeline"): what lies over the music after the
        // piece moves up with it - the overdubs, markers, comment flags, marks 1 / 2, the playhead, automation points fixed in time (rippleAfter), as
        // when a piece is put in. They used to stay where they were, so each was the piece's length late against its music afterwards.
        if (ripple) rippleAfter (end, -len);
        if (isEmpty()) sampleRate = 0.0;
        setDefaultJoinFades (i);
        hardenEnds();
        clampAll();
    }

    /** Re-order: moves a region to a new place in the list and re-packs the regions end to end. */
    void moveRegion (int from, int to)
    {
        const int n = (int) regions.size();
        if (! juce::isPositiveAndBelow (from, n) || ! juce::isPositiveAndBelow (to, n) || from == to) return;
        juce::int64 pos = regions.front().startSample;
        auto r = std::move (regions[(size_t) from]);
        regions.erase (regions.begin() + from);
        regions.insert (regions.begin() + to, std::move (r));
        for (auto& x : regions) { x.startSample = pos; pos += x.length(); }
        for (int j = juce::jmax (1, juce::jmin (from, to) - 1); j <= juce::jmin (n - 1, juce::jmax (from, to) + 1); ++j) setDefaultJoinFades (j);
        hardenEnds();
        clampAll();
    }

    /** True if edit point k (k = the join before regions[k]) was made by an offline fix: such joins are not counted or numbered, and "next / previous fade" skips them. */
    /** The number shown for edit point k (0 = start of the first piece, n = end of the last): joins made by an offline fix are not edits and have no number (0). */
    int editNumberAt (int k) const noexcept
    {
        if (k < 0 || k > (int) regions.size() || isUnnumberedJoin (k)) return 0;
        int n = 0;
        for (int i = 0; i <= k; ++i) if (! isUnnumberedJoin (i)) ++n;
        return n;
    }
    /** 4.2.32: BOTH pieces carry the mark, as a snip's do - a fix marks both sides of the joins it makes, so a mark on one side only is left
        over from a neighbour that has gone (it used to count: either side was enough). See settleFixJoins. */
    bool isFixJoin (int k) const noexcept { return k > 0 && k < (int) regions.size() && regions[(size_t) k].fixIn && regions[(size_t) k - 1].fixOut; }
    /** A take's name without what fermata adds in brackets for what was done to it ("004 - Kyrie (repair)", "... (retimed 104.0%)"). */
    static juce::String takeFamilyName (juce::String name)
    {
        for (;;)
        {
            name = name.trimEnd();
            if (! name.endsWithChar (')')) break;
            if (const int at = name.lastIndexOf (" ("); at >= 0) { name = name.substring (0, at); continue; }
            if (name.trimStart().startsWithChar ('(')) name = {};          // (nothing but what was added: a piece with no name of its own - " (repair)")
            break;
        }
        return name.trim();
    }
    /** True when two pieces are the same take's music: the same take (a corrected piece keeps its take), or - for a piece made anew from a take
        (retimed, tuned: it has an id of its own) and pieces whose take is not known - the same name once what was done to it is left off. */
    static bool sameTakeFamily (const EditRegion& a, const EditRegion& b)
    {
        if (! a.takeId.isNull() && a.takeId == b.takeId) return true;
        return takeFamilyName (a.takeName) == takeFamilyName (b.takeName);
    }
    /** fermata 4.2.32 (asked for on 21 December 2026: "if there is an fx join (which doesn't count as a proper 'edit' in the edit numbers,
        suddenly has a different take applied to one side of the edit, it SHOULD then become a numbered edit, because we are adding another edit
        between two different takes"). A fix's join lies inside one take's music: the corrected piece and what is left of the take either side
        of it. When the piece on one side goes and another take stands there - a version put in its place, a piece inserted, pieces between
        taken out - the mark of the old join was left on the piece that stayed, and the new join was still called a fix join: not numbered, not
        counted, skipped by next / previous in the Trim window, hidden with the fx joins, and not committed to its crossfade. Here every join is
        looked at: a fix mark on one side only, or on both sides of two different takes, is taken off, and the join is an edit point like any
        other. Called with commitAllJoins (after every change, in the Trim window's copy, and when a project is read). Returns how many joins
        became edit points. */
    int settleFixJoins()
    {
        int made = 0;
        for (int k = 1; k < (int) regions.size(); ++k)
        {
            auto& a = regions[(size_t) k - 1]; auto& b = regions[(size_t) k];
            // 4.2.35 (the whole-program check, edit operations): the same for a SNIP. A snip is a cut inside one take; its mark is on both
            // pieces. Two halves of two DIFFERENT snips can come to stand next to each other - pieces put in another order, or the pieces
            // between them taken out - and each still has its mark on the side that now meets the other: that join was called a snip ("sn",
            // not numbered, not counted) though it is an edit between two takes. Marks of two different takes are taken off; a mark on one
            // side only is left, as ever (it counts for nothing, and the snip is a snip again if its other half comes back beside it).
            if (a.snipOut && b.snipIn && ! sameTakeFamily (a, b) && ! a.waiting.active() && ! b.waiting.active()) { a.snipOut = false; b.snipIn = false; ++made; }
            if (! a.fixOut && ! b.fixIn) continue;
            if (a.fixOut && b.fixIn && sameTakeFamily (a, b)) continue;      // a fix join, as it was made
            if (a.waiting.active() || b.waiting.active()) continue;         // (a piece waiting for its corrected audio: left until it is back)
            a.fixOut = false; b.fixIn = false;
            ++made;
        }
        return made;
    }
    /** Join k is a snip (F1): made inside one take to roll a moment out. Both sides carry the mark (a piece moved away from its snip partner makes a plain edit). */
    bool isSnipJoin (int k) const noexcept { return k > 0 && k < (int) regions.size() && regions[(size_t) k].snipIn && regions[(size_t) k - 1].snipOut; }
    /** Joins that are not edit points: no number, not counted, skipped by next / previous in the Trim window (offline fixes' joins and snips). */
    bool isUnnumberedJoin (int k) const noexcept { return isFixJoin (k) || isSnipJoin (k); }
    /** 3.84.0: a join the edit window does not show while showFxJoins is off - an offline fix's join that is not also a snip. */
    bool isHiddenJoin (int k) const noexcept { return ! showFxJoins && isFixJoin (k) && ! isSnipJoin (k); }
    EditRegion* find (const juce::Uuid& rid) { for (auto& r : regions) if (r.id == rid) return &r; return nullptr; }
    /** A piece of the main track OR an overdub. */
    EditRegion* findAny (const juce::Uuid& rid) { if (auto* r = find (rid)) return r; for (auto& o : overdubs) if (o.id == rid) return &o; return nullptr; }
    bool isOverdub (const juce::Uuid& rid) const { for (auto& o : overdubs) if (o.id == rid) return true; return false; }
    bool removeOverdub (const juce::Uuid& rid)
    {
        for (size_t i = 0; i < overdubs.size(); ++i) if (overdubs[i].id == rid) { overdubs.erase (overdubs.begin() + (long) i); if (isEmpty()) sampleRate = 0.0; return true; }
        return false;
    }

    /** Cuts region i in two at 'offset' samples after its start (the audio carries on unbroken, with a short crossfade over the cut).
        The volume changes are shared out between the two halves. Returns the index of the right half. */
    int splitRegion (int i, juce::int64 offset)
    {
        if (! juce::isPositiveAndBelow (i, (int) regions.size())) return i;
        auto left = regions[(size_t) i];
        if (offset <= 0 || offset >= left.length()) return i;
        EditRegion right = left;
        // 3.27.1: both halves keep waiting for the files the piece sent out (to a linked program, or Export for Processing): each half still lies inside the
        // take range those files hold, which is all that bringing them back needs. (They used to stop waiting, without a word: a take placed with 4 over
        // a piece that was in RX meant its save never came back.)
        right.id = juce::Uuid();
        right.fixIn = false; left.fixOut = false;                            // (the new join is an edit; the caller of a fix marks it as a fix join)
        left.outCurveOwn = false; right.setInCurve (FadeCurve::EqualPower);  // (the new join gets the usual curves on both sides; the right half's own end keeps its curve)
        right.snipIn = false; left.snipOut = false;                          // (the right half keeps the piece's own end, and so its snipOut)
        right.srcIn += offset; right.startSample += offset;
        right.gains.clear();
        right.normaliseIn = false;
        for (auto& g : left.gains) if (g.at >= offset && ! g.autoNorm) { auto c = g; c.at -= offset; right.gains.push_back (c); }
        if (! left.gains.empty())                                             // the right half starts at the level the left half had reached
        {
            std::vector<float> start;
            for (size_t f = 0; f < left.files.size(); ++f) start.push_back (left.levelDbAt (f, offset));
            if (right.gains.empty() || right.gains.front().at > 0) { GainChange c; c.at = 0; c.ramp = 0.0; c.db = start; right.gains.insert (right.gains.begin(), c); }
        }
        left.gains.erase (std::remove_if (left.gains.begin(), left.gains.end(), [offset] (const GainChange& g) { return g.at >= offset; }), left.gains.end());
        left.srcOut = left.srcIn + offset;
        left.outStart = left.outEnd = 0.0;
        right.inStart = right.inEnd = 0.0;
        regions[(size_t) i] = std::move (left);
        regions.insert (regions.begin() + i + 1, std::move (right));
        setDefaultJoinFades (i + 1);
        clampAll();
        return i + 1;
    }

    /** F1 in the edit window: a SNIP at timeline sample 'at'. The piece playing there is cut in two with the usual short crossfade (30 ms, centred on the
        cut) in the normal curve (equal power), and the join is marked as a snip: not an edit point (no number), shown as "sn". Opened in the Trim window, the
        two sides are rolled into each other to take a moment out (one singer coming in a fraction early). Returns the index of the piece after the snip, or
        -1 with 'why' when there is no piece there, the piece waits for processed audio, or the cut is too close to a crossfade already there. */
    int snipAt (juce::int64 at, juce::String& why)
    {
        const int i = regionAt (at);
        if (i < 0) { why = "There is no audio at the playhead to snip (a snip goes into the pieces of the edit, not into an overdub)."; return -1; }
        const auto& r = regions[(size_t) i];
        if (r.waiting.active()) { why = "This piece is waiting for corrected audio (Export for Processing): re-link it first, then snip it."; return -1; }
        const auto half = (juce::int64) std::llround (kDefaultHalfFade * (r.sampleRate > 0 ? r.sampleRate : 48000.0));
        if (at - half < juce::jmax (r.startSample, r.fadeInFinish()) || at + half > juce::jmin (r.endSample(), r.fadeOutBegin()))
        {
            why = "Too close to a crossfade or the end of a piece: the snip's own crossfade (30 ms) would run into it. Move the playhead a little further in.";
            return -1;
        }
        const int k = splitRegion (i, at - r.startSample);
        if (k == i) { why = "The piece could not be cut there."; return -1; }
        auto& a = regions[(size_t) k - 1]; auto& b = regions[(size_t) k];
        a.snipOut = true; b.snipIn = true;
        a.setOutCurve (FadeCurve::EqualPower); b.setInCurve (FadeCurve::EqualPower);       // a normal fade (the joins of offline fixes are linear)
        clampAll();
        return k;
    }

    /** 3.35.0, GLUE (the edit window's glue tool, or "Remove snip"): the snip at join k is taken away as though it had never been made. Its two pieces become one
        again, playing the take straight on from the first one's start: a moment rolled out at the snip in the Trim window comes back (and one played twice
        goes). The piece keeps the first one's start, fade-in and volume changes, and the second one's end, fade-out and volume changes (from where the second
        one began in the take); every piece after it moves with the second one's end, so the next join stays exactly as it is. Automation points pinned to the
        second piece's audio go with it. Returns the index of the glued piece, or -1 with 'why' when join k is not a snip, its two sides no longer play the same
        files (an offline fix or Export for Processing changed one of them), or a piece waits for corrected audio. */
    int glueSnip (int k, juce::String& why)
    {
        if (! isSnipJoin (k)) { why = "That is not a snip: only an \"sn\" join (made with F1) can be glued."; return -1; }
        const auto& a = regions[(size_t) k - 1]; const auto& b = regions[(size_t) k];
        if (a.waiting.active() || b.waiting.active()) { why = "A piece of this snip is waiting for corrected audio (Export for Processing): re-link it first, then glue it."; return -1; }
        bool same = a.files.size() == b.files.size() && std::abs (a.sampleRate - b.sampleRate) < 0.5 && a.sourceLength == b.sourceLength;
        for (size_t i = 0; same && i < a.files.size(); ++i)
            same = a.files[i].file == b.files[i].file && a.files[i].trackId == b.files[i].trackId && a.files[i].fileStart == b.files[i].fileStart;
        if (! same) { why = "The two sides of this snip no longer play the same audio (an offline fix was made on one of them), so they cannot be glued: undo that fix first."; return -1; }
        if (b.srcOut <= a.srcIn + (juce::int64) (0.01 * a.sampleRate)) { why = "The two sides of this snip overlap too far in the take to be glued."; return -1; }
        return mergePieces (k);
    }

    /** The pieces k - 1 and k become one, playing the take straight on from the first one's start to the second one's end (the body of glueSnip; 3.76.0:
        also how a fix join is healed - healFixJoin). The caller has made sure they play the same files. Returns the index of the merged piece. */
    int mergePieces (int k)
    {
        const auto& a = regions[(size_t) k - 1]; const auto& b = regions[(size_t) k];
        EditRegion m = a;                                                                   // the glued piece: the first one's id, start and fade-in
        const auto cut = juce::jlimit ((juce::int64) 0, b.srcOut - a.srcIn, b.srcIn - a.srcIn);    // where the second one's audio began, in the glued piece
        m.srcOut = b.srcOut;
        m.outStart = b.outStart; m.outEnd = b.outEnd; m.setOutCurve (b.outCurveValue());
        m.snipOut = b.snipOut; m.fixOut = b.fixOut; m.barOut = b.barOut;
        // the volume changes: the first one's up to 'cut', then the second one's; the step to the same level that the snip itself put at the second one's start goes
        m.gains.clear();
        for (auto& g : a.gains) if (! g.autoNorm && g.at < cut) m.gains.push_back (g);
        for (size_t i = 0; i < b.gains.size(); ++i)
        {
            const auto& g = b.gains[i];
            if (g.autoNorm) continue;
            if (i == 0 && g.at == 0 && g.ramp <= 0.0 && g.group.isEmpty())
            {
                bool flat = true;
                for (size_t f = 0; f < m.files.size() && f < g.db.size(); ++f) flat = flat && std::abs (m.levelDbAt (f, cut) - g.db[f]) < 0.01f;
                if (flat) continue;
            }
            auto c = g; c.at += cut; m.gains.push_back (c);
        }
        std::stable_sort (m.gains.begin(), m.gains.end(), [] (const GainChange& x, const GainChange& y) { return x.at < y.at; });

        const juce::int64 shift = m.endSample() - b.endSample();                            // (not 0 when a moment had been rolled out, or in)
        const auto bid = b.id, mid = m.id; const auto oldEnd = b.endSample();
        regions[(size_t) k - 1] = std::move (m);
        regions.erase (regions.begin() + k);
        for (size_t j = (size_t) k; j < regions.size(); ++j) regions[j].startSample += shift;
        rippleAfter (oldEnd, shift);                                                         // (3.47.0: and what lies over them - see removeRegion)
        if (insertIndex > k) --insertIndex; else if (insertIndex == k) insertIndex = k + 1 <= (int) regions.size() ? k : -1;   // (the next take's place: at the glued piece's end)
        for (auto& lane : lanes) for (auto& p : lane.pts) if (p.region == bid) p.region = mid;   // (they find their audio in the glued piece: resolveAutomation)
        clampAll();
        return k - 1;
    }

    /** 3.76.0: the fix join k (an offline fix's cut: "fx") is healed - its two pieces become one again - when they play the same files and the second
        carries straight on where the first stops, in the take and on the timeline: that is, when nothing is left of the fix but its cut. Returns the
        index of the healed piece, or -1 when join k is not such a join (nothing is changed). */
    int healFixJoin (int k)
    {
        if (k <= 0 || k >= (int) regions.size() || ! isFixJoin (k) || isSnipJoin (k)) return -1;
        const auto& a = regions[(size_t) k - 1]; const auto& b = regions[(size_t) k];
        if (a.waiting.active() || b.waiting.active()) return -1;
        if (a.takeId != b.takeId || a.windowId != b.windowId || a.files.size() != b.files.size() || std::abs (a.sampleRate - b.sampleRate) >= 0.5 || a.sourceLength != b.sourceLength) return -1;
        if (b.srcIn != a.srcOut || b.startSample != a.endSample()) return -1;
        for (size_t i = 0; i < a.files.size(); ++i)
            if (a.files[i].file != b.files[i].file || a.files[i].trackId != b.files[i].trackId || a.files[i].fileStart != b.files[i].fileStart || a.files[i].rxFrom != b.files[i].rxFrom
                || a.files[i].before.size() != b.files[i].before.size()) return -1;          // (each side remembers the same number of changes: nothing remembered is lost by the merge)
        const auto name = b.takeName.length() < a.takeName.length() ? b.takeName : a.takeName;       // (the plainer of the two: one may still say "(pitch)" of a track that is whole again)
        const bool fixInWas = a.fixIn;
        const int m = mergePieces (k);
        regions[(size_t) m].takeName = name; regions[(size_t) m].fixIn = fixInWas;
        return m;
    }
    /** Heals the fix joins at both ends of piece i where that can be done (see healFixJoin). Returns the piece's index afterwards. */
    int healAround (int i)
    {
        if (! juce::isPositiveAndBelow (i, (int) regions.size())) return i;
        healFixJoin (i + 1);                                                                // (the one after it first: i stays i)
        if (const int m = healFixJoin (i); m >= 0) i = m;
        return i;
    }
    /** Has an offline change swapped a file into this piece that is remembered (RegionFile::before)? */
    static bool hasSwapped (const EditRegion& r) noexcept { for (auto& f : r.files) if (! f.before.empty()) return true; return false; }
    using OriginalLookup = std::function<bool (const EditRegion&, const RegionFile&, RegionFile::Before&)>;
    /** 3.76.0, "Revert to the original audio": every track of the piece 'rid' (of the main track or an overdub) plays the original recording again -
        the first file it remembers, or, for a track that remembers none (an fx clip from before 3.76.0), what 'lookup' finds (false: that track is
        left). Its name loses the fix's word, and its fix joins are healed where its neighbours are whole too. Returns how many tracks were put back
        (0: nothing was changed). The fix's own files stay on the disk. */
    int revertToOriginal (const juce::Uuid& rid, const OriginalLookup& lookup = {})
    {
        auto* r = findAny (rid);
        if (r == nullptr || r->waiting.active()) return 0;
        int n = 0; juce::String was;
        for (auto& f : r->files)
        {
            RegionFile::Before o;
            if (! f.before.empty()) { o = f.before.front(); if (was.isEmpty()) was = o.name; }
            else if (! lookup || ! lookup (*r, f, o) || (o.file == f.file && o.fileStart == f.fileStart)) continue;
            f.file = o.file; f.fileStart = o.fileStart; f.rxFrom = juce::File(); f.before.clear();
            ++n;
        }
        if (n == 0) return 0;
        r->takeName = was.isNotEmpty() ? was.upToFirstOccurrenceOf (" (", false, false) : r->takeName.upToFirstOccurrenceOf (" (", false, false);
        if (const int i = indexOf (rid); i >= 0) { healAround (i); clampAll(); }
        return n;
    }
    /** 3.76.0, one change taken off again: every track of every piece that plays one of 'files' goes back to what it played before that file was
        swapped in (the last it remembers; 'lookup' for one that remembers nothing). Returns how many tracks were put back. A piece none of whose
        tracks is changed any more loses the fix's word from its name, and joins are healed where they can be. */
    int takeOffFiles (const std::vector<juce::File>& files, const OriginalLookup& lookup = {})
    {
        auto isOne = [&files] (const juce::File& f) { return std::find (files.begin(), files.end(), f) != files.end(); };
        int n = 0; std::vector<juce::Uuid> touched;
        for (auto* list : { &regions, &overdubs })
            for (auto& r : *list)
            {
                if (r.waiting.active()) continue;
                bool any = false; juce::String was;
                for (auto& f : r.files)
                {
                    if (! isOne (f.file)) continue;
                    RegionFile::Before o;
                    if (! f.before.empty()) { o = f.before.back(); f.before.pop_back(); if (was.isEmpty()) was = o.name; }
                    else if (! lookup || ! lookup (r, f, o)) continue;
                    f.file = o.file; f.fileStart = o.fileStart; f.rxFrom = juce::File();
                    ++n; any = true;
                }
                if (! any) continue;
                if (! hasSwapped (r)) r.takeName = r.takeName.upToFirstOccurrenceOf (" (", false, false);     // (whole again: its plain name)
                else if (was.isNotEmpty()) r.takeName = was;                                                 // (an earlier change is still in it: the name it had under that)
                touched.push_back (r.id);
            }
        for (auto& id : touched) if (const int i = indexOf (id); i >= 0) healAround (i);       // (a piece healed into its neighbour is no longer found: nothing to do)
        if (n > 0) clampAll();
        return n;
    }

    /** The audio of piece i exists only for the take range [from,to) (a corrected file from an offline fix or an external program). A crossfade at one of its FIX joins must not
        start before there is audio to fade in, or end after it has run out: the whole crossfade is slid inside (same length), and the neighbouring piece's matching fade with it. */
    void keepFixFadesInside (int i, juce::int64 from, juce::int64 to)
    {
        if (! juce::isPositiveAndBelow (i, (int) regions.size())) return;
        auto& r = regions[(size_t) i];
        const double rate = r.sampleRate > 0 ? r.sampleRate : 48000.0;
        auto sm = [rate] (double s) { return (juce::int64) std::llround (s * rate); };
        if (r.fixIn && i > 0)
        {
            const auto begin = r.srcIn + sm (r.inStart);
            if (begin < from)
            {
                const double d = (double) (from - begin) / rate;
                r.inStart += d; r.inEnd += d;
                auto& p = regions[(size_t) i - 1];
                p.outStart = (double) (r.fadeInBegin() - p.endSample()) / rate; p.outEnd = (double) (r.fadeInFinish() - p.endSample()) / rate;
            }
        }
        if (r.fixOut && i + 1 < (int) regions.size())
        {
            const auto finish = r.srcOut + sm (r.outEnd);
            if (finish > to)
            {
                const double d = (double) (finish - to) / rate;
                r.outStart -= d; r.outEnd -= d;
                auto& n = regions[(size_t) i + 1];
                n.inStart = (double) (r.fadeOutBegin() - n.startSample) / rate; n.inEnd = (double) (r.fadeOutFinish() - n.startSample) / rate;
            }
        }
    }

    /** Export for Processing / Edit in RX: the stretch of piece 'rid' that the take range [a,b) covers becomes a piece of its own (cut out with fix joins: linear, not
        edit points) that waits for the processed files described by 'w' (its from / to are set to a / b here). The range may reach past the piece into its handle
        (an OUT / IN stream): the processed file then also gives the audio under the crossfade. False if the piece is not there or is already waiting. */
    bool markWaiting (const juce::Uuid& rid, juce::int64 a, juce::int64 b, WaitingPiece w)
    {
        int i = indexOf (rid);
        if (i < 0 || regions[(size_t) i].waiting.active()) return false;
        const auto pa = juce::jmax (a, regions[(size_t) i].srcIn), pb = juce::jmin (b, regions[(size_t) i].srcOut);
        if (pb <= pa) return false;
        const bool cutAfter = pb < regions[(size_t) i].srcOut, cutBefore = pa > regions[(size_t) i].srcIn;
        if (cutAfter)  splitRegion (i, pb - regions[(size_t) i].srcIn);
        if (cutBefore) i = splitRegion (i, pa - regions[(size_t) i].srcIn);
        auto& mid = regions[(size_t) i];
        w.from = a; w.to = b;
        mid.waiting = std::move (w);
        if (cutBefore) { mid.setInCurve (FadeCurve::Linear); if (i > 0) regions[(size_t) i - 1].setOutCurve (FadeCurve::Linear); }
        if (cutAfter)  { mid.setOutCurve (FadeCurve::Linear); if (i + 1 < (int) regions.size()) regions[(size_t) i + 1].setInCurve (FadeCurve::Linear); }
        if (cutBefore) { mid.fixIn = true; if (i > 0) regions[(size_t) i - 1].fixOut = true; }                 // not edit points
        if (cutAfter)  { mid.fixOut = true; if (i + 1 < (int) regions.size()) regions[(size_t) i + 1].fixIn = true; }
        return true;
    }

    /** Which file of piece i the waiting piece's file k belongs to (r.files.size() if none). */
    size_t waitingFileIndex (int i, size_t k) const
    {
        if (! juce::isPositiveAndBelow (i, (int) regions.size())) return 0;
        const auto& r = regions[(size_t) i];
        if (k >= r.waiting.files.size()) return r.files.size();
        if (r.waiting.tracks.empty()) return k < r.files.size() ? k : r.files.size();
        if (k >= r.waiting.tracks.size()) return r.files.size();           // (3.27.1: a damaged file's lists of different lengths - never read past the shorter)
        for (size_t q = 0; q < r.files.size(); ++q) if (r.files[q].trackId == r.waiting.tracks[k]) return q;
        return r.files.size();
    }

    /** 3.22.0 Edit in RX: file k of piece i's waiting part has come back (saved in RX, copied to 'copy'). That track of the piece plays the copy from now on, from the
        same place (the copy holds the handles too, so a crossfade can reach into them); the piece's other tracks go on waiting until theirs come back. 'from' is the
        file RX saves (a later save of it is brought in again: see useRxSave). False (nothing changed) if the piece no longer fits the files. */
    bool takeInWaitingFile (int i, size_t k, const juce::File& copy, const juce::File& from)
    {
        if (! juce::isPositiveAndBelow (i, (int) regions.size())) return false;
        auto& r = regions[(size_t) i];
        auto& w = r.waiting;
        if (! w.active() || k >= w.files.size()) return false;
        if (w.tracks.empty() && w.files.size() != r.files.size()) return false;
        const size_t fi = waitingFileIndex (i, k);
        if (fi >= r.files.size()) return false;
        const auto f0 = w.filesFrom(), f1 = f0 + w.filesLength();
        if (r.srcIn < f0 || r.srcOut > f1) return false;
        if (w.tracks.empty()) for (auto& f : r.files) w.tracks.push_back (f.trackId);            // (from now on the tracks are named: some have come back, some have not)
        r.files[fi].swapIn (copy, f0, r.takeName); r.files[fi].rxFrom = from;                               // (3.76.0: what it played is remembered - Revert to the original audio)
        w.files.erase (w.files.begin() + (long) k); w.tracks.erase (w.tracks.begin() + (long) k);
        const auto label = " (" + w.name + ")";
        if (! r.takeName.endsWith (label)) r.takeName = r.takeName.upToFirstOccurrenceOf (" (", false, false) + label;
        if (w.files.empty()) r.waiting = WaitingPiece();
        keepFixFadesInside (i, f0, f1);              // the crossfades stay where the RX file has audio
        return true;
    }

    /** 3.22.0 Edit in RX: RX saved 'from' again after it had come back: every track (of a piece or an overdub) that plays a copy of it plays 'copy' from now on.
        Returns how many were changed. */
    int useRxSave (const juce::File& from, const juce::File& copy)
    {
        int n = 0;
        for (auto* list : { &regions, &overdubs })
            for (auto& r : *list)
                for (auto& f : r.files)
                    if (f.rxFrom == from && f.file != copy) { f.file = copy; ++n; }
        return n;
    }

    /** Everything on the timeline from sample 'from' onwards moves by 'delta' samples (later for a positive delta): the overdubs, the markers, the listeners'
        flags, the marks 1 / 2 and the playhead, and automation points fixed in time (points pinned to audio follow their audio when the project settles).
        The main track's pieces are moved by the caller. (3.5.0: before, only the pieces moved, so markers and overdubs drifted.)
        Not the visual guide (3.41.0): it stays where it was put until it is dragged (or set to the start / the playhead from its menu). It rippled
        before, and a guide at the end of the edit - where every added piece goes - was pushed along by each piece added. */
    void rippleAfter (juce::int64 from, juce::int64 delta)
    {
        if (delta == 0 || sampleRate <= 0.0) return;
        const double dsec = (double) delta / sampleRate, fsec = (double) from / sampleRate;
        for (auto& o : overdubs) if (o.startSample >= from) o.startSample = juce::jmax ((juce::int64) 0, o.startSample + delta);
        for (auto& m : markers) if (m.seconds >= fsec) m.seconds = juce::jmax (0.0, m.seconds + dsec);
        for (auto& m : barMarks) if (m.seconds >= fsec) m.seconds = juce::jmax (0.0, m.seconds + dsec);      // (4.2.11: the bar marks stay over their music too)
        for (auto& f : feedback) if (f.seconds >= fsec) f.seconds = juce::jmax (0.0, f.seconds + dsec);
        if (fixIn >= fsec) fixIn = juce::jmax (0.0, fixIn + dsec);
        if (fixOut >= fsec) fixOut = juce::jmax (0.0, fixOut + dsec);
        if (playheadSeconds >= fsec) playheadSeconds = juce::jmax (0.0, playheadSeconds + dsec);
        if (insertSample >= 0 && insertSample >= from) insertSample = juce::jmax ((juce::int64) 0, insertSample + delta);      // (4.1.0)
        for (auto& lane : lanes)
        {
            for (auto& p : lane.pts) if (p.region.isNull() && p.time >= from) p.time = juce::jmax ((juce::int64) 0, p.time + delta);
            lane.sortPoints();
        }
        if (fixIn >= 0.0 && fixOut >= 0.0 && fixOut <= fixIn) fixIn = fixOut = -1.0;     // (3.47.0: music taken out from between the marks, mark 1 over it: nothing is marked any more)
        // 3.50.0: the volume areas go with the music too. An end of an area that lay over music taken out (delta < 0: the stretch from + delta .. from
        // is gone) comes to where that music was; an area left with nothing under it is gone with it.
        const juce::int64 gone = delta < 0 ? from + delta : from;
        auto moved = [&] (juce::int64 t) { return t >= from ? t + delta : (t > gone ? gone : t); };
        // (4.2.17: a long fade-out ends WITH its last sample of music - what is put in exactly at its end, a take added after it, does not carry its end along)
        for (auto& a : areas)
        {
            a.from = juce::jmax ((juce::int64) 0, moved (a.from));
            a.to = juce::jmax ((juce::int64) 0, a.fade == VolumeArea::kFadeOut ? moved (a.to - 1) + 1 : moved (a.to));
            a.mapPoints ([&] (juce::int64 t) { return juce::jmax ((juce::int64) 0, moved (t)); });      // (4.2.25: a drawn change - each of its points with its own music)
        }
        areas.erase (std::remove_if (areas.begin(), areas.end(), [] (const VolumeArea& a) { return a.isEmpty(); }), areas.end());
    }

    /** Takes the audio between 'from' and 'to' off the main track and puts 'r' in its place, moving everything after 'to' by the difference in length
        (rippleAfter): the music stays whole, so a version of a passage that is longer or shorter still fits. Pieces cut by the range are trimmed, pieces
        inside it go, and the two new joins get the default crossfade, equal power on both sides (4.2.16). Returns the index of the new piece. (3.5.0: "Use this one" in Find other versions.) */
    int replaceRangeRippled (EditRegion r, juce::int64 from, juce::int64 to)
    {
        if (isEmpty()) sampleRate = r.sampleRate;
        from = juce::jmax ((juce::int64) 0, from); to = juce::jmax (from, to);
        r.startSample = from;
        r.inStart = r.inEnd = r.outStart = r.outEnd = 0.0;
        for (auto cut : { to, from })
            for (int i = 0; i < (int) regions.size(); ++i)
            {
                auto& x = regions[(size_t) i];
                if (cut > x.startSample && cut < x.endSample()) { splitRegion (i, cut - x.startSample); break; }
            }
        for (int i = 0; i < (int) regions.size();)
        {
            const auto& x = regions[(size_t) i];
            if (x.startSample >= from && x.endSample() <= to) regions.erase (regions.begin() + i); else ++i;
        }
        const juce::int64 delta = r.length() - (to - from);
        for (auto& x : regions) if (x.startSample >= to) x.startSample += delta;
        rippleAfter (to, delta);
        int at = (int) regions.size();
        for (int i = 0; i < (int) regions.size(); ++i) if (regions[(size_t) i].startSample >= from) { at = i; break; }
        regions.insert (regions.begin() + at, std::move (r));
        insertIndex = -1; insertSample = -1;
        setDefaultJoinFades (at);
        setDefaultJoinFades (at + 1);
        // 4.2.16 (asked for on 14 December 2026: "The crossfades that using this method defaults to should be Equal Power (Sine) fades, at the
        // moment, original fades out as a liner and the new fades in as a sine. They should both be the latter"): both sides of both new joins
        // are equal-power fades, whatever curve the pieces round them had. (Only these two joins: the far ends of those pieces keep theirs.)
        equalPowerJoin (at); equalPowerJoin (at + 1);
        hardenEnds();
        settleGapFades();
        clampAll();
        return at;
    }

    /** Puts a piece on the main track AT 'sample': a piece that is playing there is cut in two to make room, and everything after moves later
        (everything: the overdubs, markers, flags and the rest go with the music - rippleAfter). */
    int insertRegionAt (EditRegion r, juce::int64 sample)
    {
        if (isEmpty()) sampleRate = r.sampleRate;
        sample = juce::jmax ((juce::int64) 0, sample);
        int at = (int) regions.size();
        for (int i = 0; i < (int) regions.size(); ++i)
        {
            auto& x = regions[(size_t) i];
            if (sample > x.startSample && sample < x.endSample()) { at = splitRegion (i, sample - x.startSample); break; }
            if (x.startSample >= sample) { at = i; break; }
        }
        const int n = (int) regions.size();
        r.startSample = sample;
        r.inStart = r.inEnd = r.outStart = r.outEnd = 0.0;
        const auto len = r.length();
        for (int j = at; j < n; ++j) regions[(size_t) j].startSample += len;
        rippleAfter (sample, len);
        regions.insert (regions.begin() + at, std::move (r));
        insertIndex = -1; insertSample = -1;
        setDefaultJoinFades (at);
        setDefaultJoinFades (at + 1);
        equalPowerJoin (at); equalPowerJoin (at + 1);                  // (4.2.20: both sides of both new joins)
        hardenEnds();
        clampAll();
        return at;
    }

    /** Puts a piece on the main track AT 'sample' and takes away the same length of what was playing there: nothing else moves, so everything after the piece
        stays in time. A piece that the new one only partly covers is trimmed (the part that stays is the same audio as before), a piece it covers whole goes, and the two
        new joins get the default crossfade. Past the end of the edit, or in a gap, it just lies there (a gap beside it gets short fades, not a crossfade into silence).
        Overdubs are left alone. 'replaced' (if given) gets the length of audio that was taken away (samples). Returns the index of the new piece. */
    int overwriteRegionAt (EditRegion r, juce::int64 sample, juce::int64* replaced = nullptr)
    {
        if (isEmpty()) sampleRate = r.sampleRate;
        sample = juce::jmax ((juce::int64) 0, sample);
        r.startSample = sample;
        r.inStart = r.inEnd = r.outStart = r.outEnd = 0.0;
        const auto end = sample + r.length();
        for (auto cut : { end, sample })                                   // cut at the new piece's end first, then at its start (the first cut does not move the second's index)
            for (int i = 0; i < (int) regions.size(); ++i)
            {
                auto& x = regions[(size_t) i];
                if (cut > x.startSample && cut < x.endSample()) { splitRegion (i, cut - x.startSample); break; }
            }
        juce::int64 removed = 0;
        for (int i = 0; i < (int) regions.size();)
        {
            const auto& x = regions[(size_t) i];
            if (x.startSample >= sample && x.endSample() <= end) { removed += x.length(); regions.erase (regions.begin() + i); }
            else ++i;
        }
        int at = (int) regions.size();
        for (int i = 0; i < (int) regions.size(); ++i) if (regions[(size_t) i].startSample >= sample) { at = i; break; }
        regions.insert (regions.begin() + at, std::move (r));
        insertIndex = -1; insertSample = -1;
        setDefaultJoinFades (at);
        setDefaultJoinFades (at + 1);
        equalPowerJoin (at); equalPowerJoin (at + 1);                  // (4.2.20: both sides of both new joins)
        hardenEnds();
        settleGapFades();
        clampAll();
        if (replaced != nullptr) *replaced = removed;
        return at;
    }

    /** Lays a piece OVER the edit at 'sample'. It plays together with everything else; short fades only stop clicks. */
    void addOverdub (EditRegion r, juce::int64 sample)
    {
        if (isEmpty()) sampleRate = r.sampleRate;
        r.startSample = juce::jmax ((juce::int64) 0, sample);
        r.inStart = 0.0; r.inEnd = 0.005; r.outStart = -0.005; r.outEnd = 0.0;      // an overdub: 5 ms
        overdubs.push_back (std::move (r));
    }
    int indexOf (const juce::Uuid& rid) const { for (size_t i = 0; i < regions.size(); ++i) if (regions[i].id == rid) return (int) i; return -1; }
    /** 4.2.19 (asked for on 15 December 2026: "The user should also be able to change the length of the overdub bit by dragging from the right
        and left sides and dragging inwards to shorten or outwards to lengthen the selection"): the start ('left') or the end of the overdub
        'rid' moves by d samples of the timeline - later for a positive d. Its AUDIO stays where it is: a start moved later plays less of the
        beginning, one moved earlier brings in what the take has before it; the same at the end. Nothing else in the edit moves. Kept within:
        the take's samples its files hold - the start not before 'floor' (nor before any file's own first sample), the end not past 'ceiling'
        (0 or less: the take's length, where it is known); not before 0:00 on the timeline; and at least 10 ms long. Its volume changes stay
        on their audio (rebaseGains) and its two fades keep their lengths, but are no longer than the piece is now. Returns the d it moved by
        (0: there is no such overdub, or no room that way). */
    juce::int64 trimOverdub (const juce::Uuid& rid, bool left, juce::int64 d, juce::int64 floor = 0, juce::int64 ceiling = 0)
    {
        EditRegion* r = nullptr;
        for (auto& o : overdubs) if (o.id == rid) r = &o;
        if (r == nullptr || d == 0) return 0;
        const double rate = juce::jmax (1.0, r->sampleRate);
        const juce::int64 keep = juce::jmax ((juce::int64) 1, (juce::int64) (0.01 * rate));
        const juce::int64 inward = juce::jmax ((juce::int64) 0, r->length() - keep);                // (the most it can lose)
        if (left)
        {
            floor = juce::jmax ((juce::int64) 0, floor);
            for (auto& f : r->files) floor = juce::jmax (floor, f.fileStart);
            const juce::int64 lo = juce::jmin ((juce::int64) 0, juce::jmax (floor - r->srcIn, -r->startSample));
            d = juce::jlimit (lo, inward, d);
            if (d == 0) return 0;
            const auto old = *r;
            r->srcIn += d; r->startSample += d;
            r->rebaseGains (old, d);
        }
        else
        {
            if (ceiling <= 0) ceiling = r->sourceLength;
            const juce::int64 hi = ceiling > 0 ? juce::jmax ((juce::int64) 0, ceiling - r->srcOut) : std::numeric_limits<juce::int64>::max() / 4;
            d = juce::jlimit (-inward, hi, d);
            if (d == 0) return 0;
            r->srcOut += d;
        }
        const double len = (double) r->length() / rate;
        r->inStart = juce::jmax (r->inStart, -(double) (r->srcIn - floorOf (*r)) / rate);            // (a fade that begins before the piece: only as far as there is audio)
        r->inEnd = juce::jlimit (r->inStart, juce::jmax (r->inStart, len), r->inEnd);
        r->outStart = juce::jmax (r->outStart, -len);
        r->outEnd = juce::jmax (r->outEnd, r->outStart);
        return d;
    }
    /** The first sample of its take that every file of the piece holds (0 for whole takes; later for a repaired or pitch-corrected piece, a short file). */
    static juce::int64 floorOf (const EditRegion& r) noexcept { juce::int64 f = 0; for (auto& x : r.files) f = juce::jmax (f, x.fileStart); return f; }

    // ------------------------------------------------------------------ moving things (edit window and trim window)

    /** Slide region i (just the region, nothing else changes about its audio) by d samples.
        slipLeft: every region before it moves with it.  slipRight: every region after it moves with it.
        Returns the distance actually moved (the move stops where regions would change order or pass the start). */
    juce::int64 slideRegion (int i, juce::int64 d, bool slipLeft, bool slipRight)
    {
        const int n = (int) regions.size();
        if (! juce::isPositiveAndBelow (i, n) || d == 0) return 0;
        auto moves = [&] (int j) { return j == i || (j < i && slipLeft) || (j > i && slipRight); };

        juce::int64 lo = std::numeric_limits<juce::int64>::min(), hi = std::numeric_limits<juce::int64>::max();
        for (int j = 0; j < n; ++j)
        {
            if (moves (j)) lo = juce::jmax (lo, -regions[(size_t) j].startSample);                     // never before time zero
            if (j + 1 < n)
            {
                const auto sj = regions[(size_t) j].startSample, sk = regions[(size_t) j + 1].startSample;
                if (moves (j) && ! moves (j + 1)) hi = juce::jmin (hi, sk - sj);                        // may not pass the next region's start
                if (! moves (j) && moves (j + 1)) lo = juce::jmax (lo, sj - sk);                        // may not pass the previous region's start
            }
        }
        d = juce::jlimit (lo, juce::jmax (lo, hi), d);
        for (int j = 0; j < n; ++j) if (moves (j)) regions[(size_t) j].startSample += d;
        return d;
    }

    /** Trim window: slide the OUT audio (region k-1) under the join. The join does not move; the audio to its
        left moves later by d (earlier if d is negative). slipLeft: the regions before it move too, otherwise they stay put. */
    juce::int64 slipOut (int k, juce::int64 d, bool slipLeft)
    {
        const int n = (int) regions.size();
        if (k < 1 || k >= n || d == 0) return 0;
        auto& a = regions[(size_t) k - 1];
        const auto minLen = (juce::int64) (0.01 * a.sampleRate);
        juce::int64 lo = std::numeric_limits<juce::int64>::min() / 4, hi = std::numeric_limits<juce::int64>::max() / 4;
        hi = juce::jmin (hi, a.length() - minLen);                                      // the region must keep some length
        if (a.sourceLength > 0) lo = juce::jmax (lo, a.srcOut - a.sourceLength);        // srcOut - d <= sourceLength
        for (int j = 0; j <= k - 1; ++j)
        {
            const bool moved = j == k - 1 || slipLeft;
            if (moved) lo = juce::jmax (lo, -regions[(size_t) j].startSample);          // not before time zero
        }
        if (! slipLeft && k - 2 >= 0) lo = juce::jmax (lo, regions[(size_t) k - 2].startSample - a.startSample);   // keep order
        d = juce::jlimit (lo, juce::jmax (lo, hi), d);
        a.startSample += d; a.srcOut -= d;
        if (slipLeft) for (int j = 0; j < k - 1; ++j) regions[(size_t) j].startSample += d;
        clampFades (k - 1);
        return d;
    }

    /** Trim window: slide the IN audio (region k) under the join. The join does not move; the audio to its right
        moves later by d. slipRight: the regions after it move too (by the amount the region grew), otherwise they stay put. */
    juce::int64 slipIn (int k, juce::int64 d, bool slipRight)
    {
        const int n = (int) regions.size();
        if (k < 1 || k >= n || d == 0) return 0;
        auto& b = regions[(size_t) k];
        const auto minLen = (juce::int64) (0.01 * b.sampleRate);
        const juce::int64 lo = minLen - b.length();     // the region keeps some length
        const juce::int64 hi = b.srcIn;                 // srcIn - d >= 0
        d = juce::jlimit (lo, juce::jmax (lo, hi), d);
        b.srcIn -= d;
        if (slipRight) for (int j = k + 1; j < n; ++j) regions[(size_t) j].startSample += d;
        clampFades (k);
        return d;
    }

    /** Trim window, at the very START (k = 0) or END (k = number of pieces) of the edit: when the fade has been moved inward, the audio the fade now leaves out (before a fade-in, after a fade-out)
        is cut off the piece, so it does not sit there as silence. At the start the piece begins where the fade begins; with 'slipRight' everything after it moves earlier by the same amount
        (the first piece stays at its place), otherwise it stays where it is and a gap is left before it. The fade keeps its shape. Returns how many samples were removed (0 = nothing to do).
        A fade moved OUTWARD makes the piece grow to it, as far as its take has sound: at the end the piece ends later; at the start it begins
        earlier in its take and the whole edit moves later (4.12.0), so the edit still begins with its fade. Then it returns how much it grew. */
    juce::int64 trimEdgeToFade (int k, bool slipRight)
    {
        const int n = (int) regions.size();
        if (n == 0 || (k != 0 && k != n)) return 0;
        if (k == 0)
        {
            auto& b = regions.front();
            if (b.waiting.active()) return 0;
            // The fade-in was dragged EARLIER than the piece: the piece grows to cover it, taking in the sound before it from its take.
            // 4.12.0 (asked for on 31 December 2026, with a video: "once I drag the fade to the right, it updates the fade to the new position but
            // then it WILL NOT let me move the fade to the left ... What should happen if I drag the fade left, is it moves all the audio to the
            // right. The fade still starts at 00:00:00.000"): how far it grew was limited by how much TIMELINE lay before the piece - none, for a
            // piece at 0:00, which the first piece of an edit always is. So nothing grew, the fade was left beginning before its piece, and the
            // rule for the ends of an edit (hardenEnds) then took it for a left-over and put a 25 ms fade there: the fade "snapped back", and a
            // take slid to the right under the start (4.6.0) went back as well. Now it grows as far as the TAKE has sound before it, and where
            // that puts the sound before the edit's beginning the whole edit moves later, so that it still begins where it must (anchorStart:
            // every piece, and all that lies over them).
            if (b.fadeInBegin() < b.startSample)
            {
                juce::int64 floor = 0;
                for (auto& f : b.files) floor = juce::jmax (floor, f.fileStart);
                const auto ext = juce::jmin (b.startSample - b.fadeInBegin(), juce::jmax ((juce::int64) 0, b.srcIn - floor));
                if (ext > 0)
                {
                    const auto ib = b.fadeInBegin(), ie = b.fadeInFinish(); const auto old = b;
                    b.srcIn -= ext; b.startSample -= ext;
                    b.rebaseGains (old, -ext);             // (3.47.0: the volume changes stay on their music; the level the piece starts with stays at its start - it
                                                           //  was moved with the others, so the piece no longer had a level of its own and the Trim window's fader read 0)
                    b.inStart = (double) (ib - b.startSample) / juce::jmax (1.0, b.sampleRate); b.inEnd = (double) (ie - b.startSample) / juce::jmax (1.0, b.sampleRate);
                }
                if (b.inStart < 0.0)                       // (the take had no more: the fade begins with the piece, and ends where it was put)
                {
                    b.inStart = 0.0;
                    if (b.inEnd < 0.0011) b.inEnd = kDefaultEdgeFade;
                }
                clampFades (0);
                if (audibleStart() < startTarget()) anchorStart();      // (an edit that begins where it must: the sound may not begin before that)
                return ext;
            }
            const auto d = b.fadeInBegin() - b.startSample;
            if (d <= 0 || b.waiting.active() || b.length() - d < (juce::int64) (0.01 * b.sampleRate)) return 0;
            const auto ib = b.fadeInBegin(), ie = b.fadeInFinish(); const auto old = b;
            b.srcIn += d;
            if (slipRight) { for (int j = 1; j < n; ++j) regions[(size_t) j].startSample -= d; }
            else b.startSample += d;
            b.inStart = 0.0; b.inEnd = (double) (ie - ib) / juce::jmax (1.0, b.sampleRate);
            b.rebaseGains (old, d);
            clampFades (0);
            return d;
        }
        auto& a = regions.back();
        if (a.waiting.active()) return 0;
        if (const auto ext = a.fadeOutFinish() - a.endSample(); ext > 0)       // the fade-out was dragged LATER than the piece: the piece grows to cover it
        {
            const auto ob = a.fadeOutBegin();
            a.srcOut += ext;
            a.outEnd = 0.0; a.outStart = (double) (ob - a.endSample()) / juce::jmax (1.0, a.sampleRate);
            clampFades ((int) regions.size() - 1);
            return ext;
        }
        const auto d = a.endSample() - a.fadeOutFinish();
        if (d <= 0 || a.waiting.active() || a.length() - d < (juce::int64) (0.01 * a.sampleRate)) return 0;
        const auto ob = a.fadeOutBegin();
        a.srcOut -= d;
        a.outEnd = 0.0; a.outStart = (double) (ob - a.endSample()) / juce::jmax (1.0, a.sampleRate);
        clampFades (n - 1);
        return d;
    }

    /** Where edit point k stands on the timeline (k = 0 start of the first piece, k = n end of the last): the middle of the crossfade (or of the gap). */
    juce::int64 editPointSample (int k) const
    {
        const int n = (int) regions.size();
        if (n == 0) return 0;
        if (k <= 0) return (regions.front().fadeInBegin() + regions.front().fadeInFinish()) / 2;           // the middle of the fade, wherever it has been moved to
        if (k >= n) return (regions.back().fadeOutBegin() + regions.back().fadeOutFinish()) / 2;
        return (regions[(size_t) k - 1].fadeOutFinish() + regions[(size_t) k].fadeInBegin()) / 2;
    }

    /** Puts the boundary between the two pieces of join k (the point where the audio is "handed over") exactly in the middle of the crossfade, which is where the edit point flag is.
        The fades keep their ABSOLUTE times and each piece keeps reading the same file samples at the same timeline times, so the sound is sample-for-sample the same; only the pieces' edges
        (and so the piece names, the click line of the spectrogram, which take an offline fix opens, ...) move to where the edit really is.
        Does nothing for pieces waiting for processed audio, joins with silence between them, pieces that overlap by more than
        their crossfade (4.2.2: the fade-in reaching back before the piece before begins, or the fade-out running on past the piece after ends), or when a
        piece would become too short / run out of audio.
        A JOIN MADE BY AN OFFLINE FIX ("fx") used to be left alone altogether. 4.2.31 (asked for on 21 December 2026, with a video of a fix join whose
        crossfade had been moved half a second after its mark in the Trim window: "this 'join' line in the trim window, and the place where the two
        audio regions seem to change, is wrong ... it comes a little before where the actual crossfade is" - "I want the join mark to also be where
        the middle of the crossfade is, always please!"): it is committed like any other once its crossfade has been moved AWAY from its mark - the
        mark no longer lies within the crossfade. A fix join as the fix made it is still left: there the crossfade lies against the mark on purpose
        (inside the corrected audio, which may start exactly at the piece: keepFixFadesInside), at most half a crossfade off its middle, and moving
        the mark would take that much off the fixed stretch every time the same stretch was fixed again.
        Returns the number of samples the boundary moved (0 = nothing changed). */
    juce::int64 commitJoin (int k)
    {
        const int n = (int) regions.size();
        if (k < 1 || k >= n) return 0;
        auto& a = regions[(size_t) k - 1]; auto& b = regions[(size_t) k];
        if (a.waiting.active() || b.waiting.active()) return 0;
        if (isFixJoin (k))
        {
            const auto lo = juce::jmin (a.fadeOutBegin(), b.fadeInBegin()), hi = juce::jmax (a.fadeOutFinish(), b.fadeInFinish());
            if (b.startSample >= lo && b.startSample <= hi && a.endSample() >= lo && a.endSample() <= hi) return 0;      // (as the fix made it)
        }
        // Silence between them: not a handover. 4.2.20 (asked on 15 December 2026, with a video: "in the edit window it shows a big gap at
        // crossfade No.7. However, when I load it in the trim editor it shows it's covered (AND sounds like it is shown in the trim editor)"):
        // silence is when the SOUND of the two does not meet - the piece before has faded out before the piece after begins to fade in. It was
        // "the piece after begins after the piece before ends", which is also true of a join whose fade-in was drawn back across the space in
        // the trim editor to meet the fade-out: there the audio is handed over in a crossfade like any other, but the join was never committed,
        // so the edit window went on drawing the piece after from its old start - 92 ms of nothing, with music playing through it. (And the
        // next piece slid in the edit window would have had settleGapFades take that fade-in off again, and made the space real.)
        if (b.startSample > a.endSample() && ! soundMeets (k)) return 0;
        // 4.2.2: nor two pieces that overlap by more than their crossfade - a layer (an AAF from Pyramix had a take on spare tracks under the next
        // takes: its edges were moved some 27 s, so each piece was drawn far from where it plays). A crossfade lies within both pieces.
        if (b.fadeInBegin() < a.startSample || a.fadeOutFinish() > b.endSample()) return 0;
        const auto J = editPointSample (k);
        const auto dA = J - a.endSample(), dB = J - b.startSample;
        if (dA == 0 && dB == 0) return 0;
        const auto minA = (juce::int64) (0.01 * a.sampleRate), minB = (juce::int64) (0.01 * b.sampleRate);
        if (a.length() + dA < minA || b.length() - dB < minB) return 0;
        if (a.sourceLength > 0 && a.srcOut + dA > a.sourceLength) return 0;
        if (b.srcIn + dB < 0 || a.srcOut + dA <= a.srcIn) return 0;

        const auto ob = a.fadeOutBegin(), oe = a.fadeOutFinish(), ib = b.fadeInBegin(), ie = b.fadeInFinish();
        const auto oldB = b;                                                           // (for the volume changes)
        const auto A0 = a.endSample(), B0 = b.startSample;
        a.srcOut += dA;
        b.srcIn += dB; b.startSample += dB;
        const double rA = juce::jmax (1.0, a.sampleRate), rB = juce::jmax (1.0, b.sampleRate);
        a.outStart = (double) (ob - a.endSample()) / rA; a.outEnd = (double) (oe - a.endSample()) / rA;
        b.inStart  = (double) (ib - b.startSample) / rB; b.inEnd  = (double) (ie - b.startSample) / rB;

        // volume changes of B are counted from its start: shift them (the level the old start had been given is kept for what is now the start)
        b.rebaseGains (oldB, dB);
        clampFades (k - 1); clampFades (k);

        // automation points that were pinned to the audio of these two pieces are pinned again, to whichever piece now owns that moment
        for (auto& lane : lanes)
            for (auto& p : lane.pts)
                if (! p.floating && (p.region == a.id || p.region == b.id)) anchorPoint (p, p.time);
        juce::ignoreUnused (A0, B0);
        return dB != 0 ? dB : dA;
    }

    /** Commits every join (see commitJoin). Returns how many joins moved. */
    int commitAllJoins()
    {
        settleFixJoins();                                                    // (4.2.32: a fix join that has become an edit between two takes is one from here on)
        // 4.2.35: until nothing moves any more. Committing a join moves the edges of its two pieces, and that can be what the join BEFORE it
        // was waiting for (a piece that was too short to give anything up, and is longer now): one pass left that join as it was, and the next
        // change anywhere in the project - every change settles every edit - moved it then, as part of somebody else's undo step. The sound is
        // the same either way (commitJoin). A join that has been committed stays where it is, so this ends; four passes are more than was ever
        // needed in two hundred thousand random operations (two).
        int moved = 0;
        for (int pass = 0; pass < 4; ++pass)
        {
            int now = 0;
            for (int k = 1; k < (int) regions.size(); ++k) if (commitJoin (k) != 0) ++now;
            moved += now;
            if (now == 0) break;
        }
        // 4.2.36 (decided on 23 December 2026: "The beginning should be a fade as having no face [fade] can introduce a click in the sound"): the rule
        // for the two ends of the edit (hardenEnds: never a hard cut) holds after every change, not only when a piece is put in or taken out
        // and when the project is read. A fade typed as 0 ms in the Trim window, or dragged to nothing in the edit window, played as a hard
        // cut until one of those came along and then went back to 25 ms by itself; so did the end of a last piece shorter than its own
        // fade-in (its fade-out pushed past its end and squeezed to nothing). Last of all here: committing the last join tidies that piece's
        // fades once more.
        hardenEnds();
        return moved;
    }

    /** 'A' key: copy the fade-out of the region before the join onto the fade-in of the region after it. */
    void copyOutToIn (int k)
    {
        if (k < 1 || k >= (int) regions.size()) return;
        auto& a = regions[(size_t) k - 1]; auto& b = regions[(size_t) k];
        const double gap = joinGapSeconds (k);                      // the fade is copied to the same place IN TIME, not to the same distance from the piece's own edge
        b.inStart = a.outStart - gap; b.inEnd = a.outEnd - gap; b.setInCurve (a.outCurveValue());
        clampFades (k);
    }
    /** 'Z' key: the other way round. */
    void copyInToOut (int k)
    {
        if (k < 1 || k >= (int) regions.size()) return;
        auto& a = regions[(size_t) k - 1]; auto& b = regions[(size_t) k];
        const double gap = joinGapSeconds (k);
        a.outStart = b.inStart + gap; a.outEnd = b.inEnd + gap; a.setOutCurve (b.curve);
        clampFades (k - 1);
    }

    /** How far the start of piece k is after the end of the piece before it, in seconds: 0 when they butt together, positive for silence between them, negative when they overlap. */
    /** 4.2.20: the sound of the two pieces at join k meets - the piece after begins to fade in before the piece before has finished fading out
        (a crossfade, wherever the two pieces' own edges are). False: there is silence between them, or no such join. */
    bool soundMeets (int k) const noexcept
    {
        if (k < 1 || k >= (int) regions.size()) return false;
        return regions[(size_t) k].fadeInBegin() < regions[(size_t) k - 1].fadeOutFinish();
    }
    double joinGapSeconds (int k) const
    {
        if (k < 1 || k >= (int) regions.size()) return 0.0;
        const auto& a = regions[(size_t) k - 1]; const auto& b = regions[(size_t) k];
        return (double) (b.startSample - a.endSample()) / juce::jmax (1.0, b.sampleRate);
    }

    /** Make piece k start exactly where the piece before it ends: it, and every piece after it, move by the same amount (so the rest of the edit keeps its shape).
        The join gets the default crossfade again. Returns how many samples they moved (negative = earlier). */
    juce::int64 closeGap (int k)
    {
        if (k < 1 || k >= (int) regions.size()) return 0;
        const juce::int64 d = regions[(size_t) k - 1].endSample() - regions[(size_t) k].startSample;
        if (d == 0) return 0;
        const auto from = regions[(size_t) k].startSample;
        for (size_t j = (size_t) k; j < regions.size(); ++j) regions[j].startSample += d;
        rippleAfter (from, d);                                      // (3.47.0: what lies over those pieces goes with them - see removeRegion)
        setDefaultJoinFades (k);
        return d;
    }
};

inline bool EditDef::anchorStart()
{
    if (sampleRate <= 0.0 || (regions.empty() && overdubs.empty())) return false;
    bool moved = false;
    // 3.17.1: an opening fade dragged to begin before the first piece makes the piece itself begin there - it takes in the audio before it from its
    // take (the talking, the conductor's word before the first note), so its box starts with its fade and shows all it plays. As far as the take has
    // audio (not while the piece waits for corrected audio: its files must still fit)
    if (! regions.empty())
    {
        auto& r = regions.front();
        if (r.inStart < 0.0 && r.sampleRate > 0.0 && ! r.waiting.active())
        {
            juce::int64 floor = 0;
            for (auto& f : r.files) floor = juce::jmax (floor, f.fileStart);
            const juce::int64 want = (juce::int64) std::llround (-r.inStart * r.sampleRate);
            const juce::int64 d = juce::jlimit ((juce::int64) 0, juce::jmax ((juce::int64) 0, r.srcIn - floor), want);
            if (d > 0)
            {
                const auto old = r;
                r.srcIn -= d; r.startSample -= d;
                r.rebaseGains (old, -d);                   // 3.47.0: its volume changes are counted from its start, which has just moved d earlier: they stay on their
                                                           // music (they were left as they were, so each one happened d earlier in the music than it had been set)
                const double ds = (double) d / r.sampleRate;
                r.inStart += ds; r.inEnd += ds;
                if (std::abs (r.inStart) < 0.5 / r.sampleRate) r.inStart = 0.0;
                moved = true;
            }
        }
    }
    const juce::int64 delta = startTarget() - audibleStart();
    if (delta == 0) return moved;
    for (auto& r : regions) r.startSample += delta;
    rippleAfter (std::numeric_limits<juce::int64>::min() / 4, delta);      // everything else on the timeline goes with it (the overdubs included)
    return true;
}

inline float fadeGain (FadeCurve c, float x, bool fadeIn) noexcept   // x = 0..1 through the fade
{
    x = juce::jlimit (0.0f, 1.0f, x);
    return fadeInShape (c, fadeIn ? x : 1.0f - x);
}
} // namespace td
