#pragma once
/** Re-HarmoniSer core engine (plain C++17, no JUCE, no file or UI code).

    It works on float buffers in memory: one buffer per channel, all the same length and sample rate. Times are in seconds from the start of the
    buffers you give it. Every correction is applied to ALL channels in the same way (so channels never end up with different pitches).
    The functions are thread-safe (no shared state) and may run on a background thread; the long ones take Hooks for progress and cancelling. */
#include "Dsp.h"

namespace rehar
{
/** The settings of one note correction (the defaults are the prototype's). */
struct Params
{
    double strength = 1.0, smooth = 0.25, ease = 0.10, hold = 0.25, fadeOut = 0.35, bw = 45.0;
    double sepWindow = 0.20;                  // seconds: the window of the fit that keeps the note apart from the voices beside it
    // a voice on its own (no other voice found beside it): the band round each overtone is flat and as wide as the note's own wobble, so the room's
    // ring-out (spread round the OLD pitch) moves with the note instead of being left behind as a ghost; and the correction follows the ring-out after the note
    bool   lone = true;                       // off = the old narrow Gaussian bands (as 2.56), for comparison
    double loneMargin = 20.0;                 // cents added either side of the wobble the band must cover
    double loneMaxHalf = 75.0;                // cents: the band never reaches further than this from the line (a neighbouring semitone is 100 c away)
    double tailMax = 1.5;                     // seconds: how long after the box the room's ring-out is still corrected (it stops early when the ring-out has died, or when a new sound starts there)
    double loneTopHz = 8000.0;                // a voice on its own: its overtones are moved up to this frequency (not only the first nharm), so none is left at the old pitch
    // "One voice only" (the user says only one singer / instrument is on this note): nothing is looked for beside it and nothing found there is kept apart,
    // the band is never narrowed for a sound close by, and the whole note moves as a voice on its own
    bool   oneVoice = false;
    int nharm = 10;
    bool match = true;
    bool trendFit = true;                     // the note's pitch (what the wobble is measured from) as a fitted trend; false = the prototype's plain smoothing
    double a4 = 440.0, move = 0.0, snap = 0.0, keep = 0.0;
};

/** Planar float audio: block[channel][frame]. */
using Block = std::vector<std::vector<float>>;
inline std::vector<Span> spansOf (const Block& b) { std::vector<Span> s; for (auto& c : b) s.push_back ({ c.data(), c.size() }); return s; }

// ---------------------------------------------------------------------------------------------------- measuring a note
/** Is this channel a timecode (LTC) signal rather than music? It is a loud, very steady, buzzing signal (its level hardly moves and its peaks are
    barely above its average), which music never is. Such a channel must not be measured, and must not be changed by a correction. */
bool looksLikeTimecode (const Span& channel, int sampleRate);
/** The channels to measure a note with (the loudest few in the note's pitch range after weighting) and their weights. visGainDb: the "see" gain per channel (empty = all 0 dB). */
struct Tracking { std::vector<int> channels; Vec weights; };
Tracking trackingInputs (const std::vector<Span>& seg, int sr, double fLo, double fHi, const Vec& visGainDb = {}, int kmax = 6);

struct Track { Vec ts, f0; };
/** Harmonic-comb f0 track inside [t0, t1] for a fundamental in [fLo, fHi]. chans: the chosen channels (full rate), ws: their weights. tSeg0: time of sample 0 of chans. Throws std::runtime_error with a message for the user. */
Track trackNote (const std::vector<Span>& chans, const Vec& ws, int sr, double tSeg0, double t0, double t1, double fLo, double fHi, double hopS = 0.02);
/** Keeps the demodulated partials centred (refines the f0 track). */
Vec refineTrack (const std::vector<Span>& chans, const Vec& ws, int sr, double tSeg0, const Vec& ts, const Vec& f0, double bw = 30, int nh = 4, int iters = 4, double smoothS = 0.12);
/** Like trackNote, but it follows the voice in the MIDDLE of the box (a prior centred on the box, and a continuous path through time instead of picking the
    loudest comb frame by frame), so a quieter / flatter voice that is boxed is not swapped for a louder neighbour. The returned track is a coarse first guess. */
Track trackNoteLocked (const std::vector<Span>& chans, const Vec& ws, int sr, double tSeg0, double t0, double t1, double fLo, double fHi, double hopS = 0.02, double prior = 20.0);
/** The refined line of ONE voice among others: coarse to fine, every overtone seen through a window that is the same width in pitch (so a neighbouring voice a
    few Hz away is shut out at every overtone) and the overtones that disagree with the rest (a neighbour beating in them) count for less. wide: the first windows are twice as
    wide, so a voice swinging far from the line (a big vibrato) is still caught; only for a voice with no other near it (or with the others taken out first). */
Vec refineTrackLocked (const std::vector<Span>& chans, const Vec& ws, int sr, double tSeg0, const Vec& ts, const Vec& f0, double b0 = 20.0, bool wide = false);
/** refineTrackLocked with the other voices taken out first: nb[i] are the lines (Hz) of the neighbouring voices on the same time grid as ts. */
Vec refineTrackPeeled (const std::vector<Span>& chans, const Vec& ws, int sr, double tSeg0, const Vec& ts, const Vec& f0, const std::vector<Vec>& nb, double b0 = 20.0, bool wide = false,
                       const std::vector<Vec>* nbActive = nullptr);
/** The other voices singing within +-span cents of the boxed one (on the same time grid as ts): the boxed voice is taken out, then the strongest steady line left near
    it is followed, refined and taken out too, up to maxVoices times; a line is only kept when it clearly stands above its surroundings. A voice has to be there all through
    the note. With 'active' given, a sound that is there for a part of it only (a piano note struck, or dying away, inside the box; a singer who comes in) is kept too: its line is
    held flat outside that part, and active gets for every line returned either an empty Vec (there all through the note) or when it sounds (0..1 on the grid ts). */
std::vector<Vec> findNeighbours (const std::vector<Span>& chans, const Vec& ws, int sr, double tSeg0, const Vec& ts, const Vec& f0, double span = 110.0, int maxVoices = 2,
                                 std::vector<Vec>* active = nullptr);
/** Everything the editor measures about a boxed note: its line (Hz) on the grid ts, and the lines of the voices beside it (empty when it is alone). */
struct NoteMeasure
{
    Vec ts, f0; std::vector<Vec> nb;
    std::vector<Vec> nbActive;                 // per line of nb: empty = that voice is there all through the note; else 0..1 on the grid ts = when it sounds (a piano note struck inside the box, say)
};
/** lookForOthers = false ("One voice only"): no voices are looked for beside the note (nb stays empty). */
/** 3.80.0: what the rate is divided by for measuring a note whose box tops out at fHi (1, 2, 4 or 8: see measureNote). */
int measuringDivisor (int sr, double fHi);
NoteMeasure measureNote (const std::vector<Span>& chans, const Vec& ws, int sr, double tSeg0, double t0, double t1, double fLo, double fHi, const Hooks& hooks = {}, double prior = 20.0,
                         bool lookForOthers = true);
/** Does the measured line look like an overtone? Returns k (2..4) when it probably is the k-th partial, else 1. */
int detectPartial (const std::vector<Span>& chans, const Vec& ws, int sr, double tSeg0, const Vec& ts, const Vec& f0);

// ---------------------------------------------------------------------------------------------------- the correction
struct Plan
{
    int refMidi = 0; double refHz = 0; std::string refLabel;
    Vec c, wob, off, planned;                 // cents: as sung, its wobble, the correction, as planned
    std::string warning;
};
/** Works out the correction for one note. pull: cents per time step added by hand (empty or the size of ts). */
Plan planCurve (const Vec& ts, const Vec& f0, const Params& p, int midi, const Vec& pull = {});

/** Retunes the note in 'seg' (all channels alike). f0 in Hz and off in cents on the grid ts (seconds, from the start of seg + tSeg0). Returns the corrected copy.
    nb: the lines (Hz, on the grid ts) of other voices found beside the note: they are taken out of what the note is measured in and the band is kept narrow, so
    they are left as they were. Empty (or none found) = the band is p.bw * sqrt (overtone number), as it always was.
    nbActive: for the lines of nb that sound for a part of the note only (a piano note struck inside the box), when they do (0..1 on the grid ts; an empty entry, or none
    given, = all through the note). */
Block retuneSegment (const Block& seg, int sr, double tSeg0, const Vec& ts, const Vec& f0, const Vec& off, const Params& p, const Hooks& hooks = {}, const std::vector<Vec>& nb = {},
                     const std::vector<Vec>& nbActive = {});
/** Keeps only the picked note (fundamental and overtones, following fPts) between tA and tB; everything else there is removed (for the Isolate audition). */
Block soloSegment (const Block& seg, int sr, double tSeg0, const Vec& ts, const Vec& fPts, const Params& p, double tA, double tB, double fade = 0.06);

struct LevelReport { double rise = 0, riseT = 0, dip = 0, dipT = 0, stdev = 0; };
LevelReport levelReport (const Block& before, const Block& after, int sr, double tSeg0, double tA, double tB, double bandLo, double bandHi);

// ---------------------------------------------------------------------------------------------------- Erase ReBrush
struct Brush
{
    std::vector<std::pair<double, double>> pts;     // (time s, pitch Hz) along the stroke
    double rt = 0.2, rc = 60.0, amount = 1.0;       // radius in time (s) and in cents; how much is taken out (0..1)
    bool harm = true;                               // also the overtones above
};
/** The stretch of time (seconds) a brush stroke touches. */
std::pair<double, double> brushRegion (const Brush&);
Block brushSegment (const Block& seg, int sr, double tSeg0, const Brush&, int nharm = 10, const Hooks& hooks = {});

// ---------------------------------------------------------------------------------------------------- Section ReFinement (several voices on one note)
struct VoicePeak { double cents, amp; int partial; };
struct VoiceScan { Vec ts; std::vector<std::vector<VoicePeak>> peaks; Vec grid, hist, centres; };
/** The channels (decimated to <= 24 kHz, as double) used to follow voices, with their weights and rate. */
struct VoiceInputs { std::vector<Vec> chans; Vec ws; int sr = 0; };
VoiceInputs voiceInputs (const std::vector<Span>& seg, int sr, double fT, const Vec& visGainDb = {});
VoiceScan findVoices (const VoiceInputs& in, double tSeg0, double t0, double t1, double fT, int H = 8, double span = 60.0, double win = 0.6, double hop = 0.15);
/** C[voice][time]: each voice's cents from the written note over the grid ts. */
std::vector<Vec> trackVoices (const Vec& ts, const std::vector<std::vector<VoicePeak>>& peaks, const Vec& centres, double minsep = 4.0);
/** 3.87.0: what a voice found on a note is, for the person deciding what to move (the user, 30 November 2026: "the windows specifies 'voices' so it's
    tricky to define it. Maybe when it finds the instruments or voices that have the spot mics where the tuning is most obvious (e.g. the flute spot
    for the flute tuning) it can write the name of the track"). Everything here is measured on the note; none of it changes what a move does. */
struct VoiceInfo
{
    int channel = -1;        // the channel (an index into the audio given to detectVoices) on which this voice stands out most; -1 = none could be told
    double share = 0.0;      // 0..1: how much of the voices' sound on that channel is this voice (1 = it has the channel to itself)
    bool named = false;      // that channel is a fair name for the voice: the voice is most of the sound there, and no other voice has the same channel
    double width = 0.0;      // cents: how wide the voice is on its own tracks (the middle 80 % of its sound round its slow line; a steady single line is a few cents)
    double wobble = 0.0;     // cents: how far the line a move follows swings round that slow line (a vibrato it follows). A width no bigger than this is one line moving
    double left = -1.0;      // 0..1: how much of its sound a move leaves at the old pitch, found by making the move on its own tracks (-1 = not measured)
    std::vector<int> own;    // 3.88.0: its own tracks - 'channel' first, then up to three more channels that hear it as clearly (it is judged there)
    bool followOwn = false;  // 3.88.0: followed on those tracks, a move takes more of it than followed on the loudest channels (so a move does follow it there)
    /** A move takes only part of this voice (a twelfth of it or more stays where it was): it cannot be moved whole - it is too close to the voice beside
        it to be told from it, or its vibrato is too wide to follow there. What stays sounds beside what moved: a hollow, doubled note.
        (As 3.87.0 moved voices - a 0.2 s window at every overtone - single lines measured under 0.06 and the violin section this was made for 0.13 to
        0.19. With 3.88.0's windows that section measures 0.03 and a single line under 0.02: what still comes out over the line is two voices under
        about 20 cents apart, which leave a fifth of each other behind.) */
    bool partly() const { return left >= 0.08; }
};
struct VoiceSet
{
    double t0 = 0, t1 = 0, a4 = 440.0, fT = 0; int midi = 0;
    Vec ts; std::vector<Vec> C; Vec strength;
    std::vector<VoiceInfo> info;               // 3.87.0: one per voice (empty in a set made before it, or when describe was false)
    Vec means() const;
};
/** What the Find voices button does. Throws std::runtime_error (words for the user) when nothing is found.
    describe (3.87.0): also fills VoiceSet::info - every channel is looked at for where each voice stands out, and each voice is moved on its own channel
    to see how much a move would leave behind. It takes about as long again as finding the voices. */
VoiceSet detectVoices (const std::vector<Span>& seg, int sr, double tSeg0, double t0, double t1, int midi, double a4, const Vec& visGainDb = {}, const Hooks& hooks = {},
                       bool describe = true);
// ---- 3.87.0: what the ticked voices are moved to. Plain rules, kept in the core so they can be tested without the window.
/** A thing voices can be moved to: where one of them is now (voice >= 0), or the written note counted from a4 (voice < 0). */
struct VoiceTarget { int voice = -1; double a4 = 440.0; };
/** Where the target is, in cents on the VoiceSet's own scale (0 = the written note at the A4 the voices were found with). */
double voiceTargetCents (const VoiceSet&, const VoiceTarget&);
/** How far each voice is from the target (cents; what the rows show). Its move, when ticked, is minus this. */
Vec voiceCentsFromTarget (const VoiceSet&, const VoiceTarget&);
/** The ticks a target starts with: every voice more than 6 cents from it. */
std::vector<bool> voiceDefaultTicks (const VoiceSet&, const VoiceTarget&);
/** The move of every voice for a target and a tick list (cents; 0 = it stays: not ticked, or it is where the target is).
    howFar (3.88.0): for each voice, the share of the way to the target it goes (1 = all the way, 0.85 = it stops 15 % short; empty = 1 for all). A voice
    put dead on the target every time is what no player does. */
Vec voiceOffsets (const VoiceSet&, const VoiceTarget&, const std::vector<bool>& ticks, const Vec& howFar = {});
/** Is a reference A4 that was measured from 'measuredSeconds' of music, for a note 'noteSeconds' long inside it, too thin to trust? It is when there
    is less music round the note than the note itself, or under 4 seconds of it: then the note - with whatever is out of tune on it - is most of
    what was measured, and the "reference" is a blend of the very voices it is meant to judge (the user's first note, 30 November 2026: a flute
    28 cents above the violins, the reference measured from 5 seconds came out 25 cents sharp, and the violins were moved up to it). */
bool referenceIsWeak (double measuredSeconds, double noteSeconds);
/** The A4 the written note is counted from when voices are first shown: the one they were found with - unless that was measured from too little
    music (weak) and a voice sits closer to the written note at A = 440, which is then the better guess of what "in tune" means there. */
double voiceStartA4 (const VoiceSet&, bool weak);
/** The steer: when a voice that is about to be moved cannot be moved whole (VoiceInfo::partly) while another voice can, the wide voice the others
    could be moved to instead (the strongest such voice). -1 = no such advice. */
int voiceSteer (const VoiceSet&, const VoiceTarget&, const std::vector<bool>& ticks);
/** A share (0..1) in words: "hardly any", "about a tenth", "about a fifth" ... "most". */
std::string fractionWords (double share);

/** 3.88.0: how long the window of a voice move's fit is at each overtone (seconds; [h - 1], h = 1..nh). A voice's loudness can only change as fast as
    the window lets it (its amplitude is a straight line across each one), so the 0.2 s that every overtone had smoothed a vibrato in the loudness away:
    about 60 % of a 5.5 Hz one arrived (the user, of a flute moved to the violins, 30 November 2026: "It still sounds a tiny bit robotic"). The window
    is now as short as keeping the voices apart allows: two waves of the smallest distance between two voices at that overtone (in Hz it grows with
    the overtone, so the higher ones get short windows), never shorter than 0.05 s or than what keeps a voice with nothing found beside it within
    50 cents of its line, never longer than the 0.2 s it was. A wide voice gains too: more of it lies inside a shorter window's reach. */
Vec voiceMoveWindows (double fT, const std::vector<Vec>& C, int nh);

/** 3.88.0: how voices are moved, beyond how far. */
struct VoiceMoveOptions
{
    /** For each voice: how much of its own pitch wobble (what its followed line does round its slow line: a vibrato) the moved voice keeps. 1 = as
        played, 0 = a straight line, 2 = twice as wide. Empty = 1 for all. A voice whose wobble is not 1 is "moved" even when its offset is 0. Its
        loudness wobble is not touched: that always arrives as played. */
    Vec wobble;
    /** For each voice: the channels of the audio given to retuneVoices that are its own tracks (see voiceOwnTracks); empty = none. A voice with tracks
        of its own is followed THERE, where the other voices are faint, in bands twice the distance to the nearest voice wide - on the loudest
        channels it can only be followed in bands 0.6 of that distance wide, which are too narrow to see a quick dip in its pitch (a flute's
        vibrato is such dips: 15 cents down for under a tenth of a second, five times a second). What the line misses the move cannot carry:
        the flute's first two overtones came out with their dips up to 5 dB too deep. */
    std::vector<std::vector<int>> own;
};
/** The tracks each voice is followed on when it is moved (VoiceMoveOptions::own, as channels of the audio the voices were found on): VoiceInfo::own for a
    voice whose trial said that serves it better (VoiceInfo::followOwn); none otherwise. Only a voice that is nine tenths or more of the voices' sound on
    its own channel, with another voice found beside it, is tried that way at all; and of those a single line gains (its quick dips are seen), while a
    section loses (in a wide band its "line" chases the beating of its players), which is why the trial decides. */
std::vector<std::vector<int>> voiceOwnTracks (const VoiceSet&);

/** Moves each voice j by offs[j] cents (0 = leave alone), in every channel the same way. how (3.88.0): see VoiceMoveOptions; null = as before. */
Block retuneVoices (const Block& seg, int sr, double tSeg0, double fT, const Vec& ts, const std::vector<Vec>& C, const Vec& offs, double tA, double tB, const VoiceInputs& trk,
                    const Hooks& hooks = {}, int H = 12, double bwMax = 45.0, double fade = 0.15, double bwLow = 0.8, bool jointFit = true, const VoiceMoveOptions* how = nullptr);

// ---------------------------------------------------------------------------------------------------- Ensemble ReCentre (the choir's own A4)
struct RefPoints { Vec T, D, W; };
/** Steady spectral peaks of the loudest channels: time, cents from the nearest A=440 semitone (-50..50) and weight. segStart = time of sample 0. Throws when under 2 s. */
RefPoints refPoints (const std::vector<Span>& seg, int sr, double segStart, const Vec& visGainDb = {}, int kmax = 4, const Hooks& hooks = {});
struct RefStats { bool ok = false; double cents = 0, a4 = 440.0, spread = 0; int n = 0; };
RefStats refStats (const Vec& D, const Vec& W, int minN = 20);
struct RefSeriesPoint { double t, cents, spread; int n; };
std::vector<RefSeriesPoint> refSeries (const RefPoints&);
} // namespace rehar
