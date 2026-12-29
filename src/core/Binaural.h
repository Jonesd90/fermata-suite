#pragma once
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace td
{
/** 4.4.0 (the immersive mix, build 2: docs/IMMERSIVE.md): fermata's OWN headphone render of an immersive mix - what the encoder bus's
    "Heard as: Headphones (binaural)" plays. Asked for on 29 December 2026: "We should also be able to switch between speaker sets, including
    headphones, binaural, stereo".

    What it is: the ROOM heard on headphones. Every speaker of the room is a virtual speaker round the listener's head, and each is heard
    through a small model of a head (Brown and Duda's "structural" model, 1998): the far ear hears it later (the path round a sphere the size
    of a head) and duller (the head's shadow: a one-pole shelf that depends on the angle to that ear), a speaker behind is a little duller in
    both ears and one overhead a little brighter round 7.5 kHz (the ear's own cues, roughly). Three DISTANCES - Dolby's binaural render modes
    Near, Mid and Far - differ in the room that is heard with the speaker: its first echoes and a short tail, more of both the farther away.
    Off is no model at all: plain left and right.

    What it is NOT: Dolby's binaural renderer, or Apple's. Those are their makers' own (measured ears, their own rooms) and cannot be had or
    copied. This is a guide to where things are and how the distances differ, not a preview of the sound of either. (Apple's Spatial Audio
    does not use the Near / Mid / Far settings at all.)

    Pure: no JUCE, no project, no engine. prepare() allocates; process() and reset() allocate nothing and may be called on the audio thread.
    It adds NO latency: the nearer ear always hears a speaker at once. */
namespace binaural
{
/** Dolby's binaural render modes. Saved by key, never by number. */
enum Mode : int { Off = 0, Near = 1, Mid = 2, Far = 3 };
constexpr int kModes = 4;
constexpr int kDefaultMode = Mid;                     // (Dolby's default for every bed channel and object)
constexpr int kDistances = 3;                         // Near, Mid, Far: the modes that are rendered through the head

inline const char* modeKey (int m) noexcept   { return m == Off ? "off" : m == Near ? "near" : m == Far ? "far" : "mid"; }
inline const char* modeName (int m) noexcept  { return m == Off ? "Off" : m == Near ? "Near" : m == Far ? "Far" : "Mid"; }
inline int parseMode (const std::string& k) noexcept
{
    return k == "off" ? Off : k == "near" ? Near : k == "far" ? Far : Mid;
}
inline int cleanMode (int m) noexcept { return m >= Off && m <= Far ? m : kDefaultMode; }

/** One virtual speaker: where it is (degrees; positive azimuth = to the LEFT, as surround::info; elevation up), or an LFE (heard in both
    ears alike, with no head and no room). */
struct Speaker
{
    float azimuth = 0.0f, elevation = 0.0f;
    bool lfe = false;
};

namespace detail
{
    constexpr float kPi = 3.14159265358979323846f;
    constexpr float kHeadRadius = 0.0875f;            // metres (Brown and Duda)
    constexpr float kSpeedOfSound = 343.0f;           // metres a second
    constexpr float kLevel = 0.70710678f;             // a speaker straight ahead: each ear gets it 3 dB down, so the two ears together carry its power
    constexpr float kLfeLevel = 0.70710678f;          // an LFE: both ears, 3 dB down each
    constexpr int kChunk = 128;

    inline int pow2Above (int n) noexcept { int p = 1; while (p < n) p <<= 1; return p; }

    /** y = (b0 x + b1 x1) - a1 y1 */
    struct OnePoleZero
    {
        float b0 = 1.0f, b1 = 0.0f, a1 = 0.0f, x1 = 0.0f, y1 = 0.0f;
        inline float run (float x) noexcept { const float y = b0 * x + b1 * x1 - a1 * y1; x1 = x; y1 = y; return y; }
        void clear() noexcept { x1 = y1 = 0.0f; }
    };
    struct Biquad
    {
        float b0 = 1.0f, b1 = 0.0f, b2 = 0.0f, a1 = 0.0f, a2 = 0.0f, z1 = 0.0f, z2 = 0.0f;
        bool flat = true;
        inline float run (float x) noexcept
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void clear() noexcept { z1 = z2 = 0.0f; }
        /** RBJ's high shelf (slope 1) and peak; a gain of 0 dB leaves it flat (and skipped). */
        void highShelf (double fs, double hz, double dB) noexcept
        {
            flat = std::abs (dB) < 0.01; if (flat) { b0 = 1.0f; b1 = b2 = a1 = a2 = 0.0f; return; }
            const double A = std::pow (10.0, dB / 40.0), w = 2.0 * kPi * std::min (hz, fs * 0.45) / fs, cs = std::cos (w), sn = std::sin (w);
            const double al = sn / 2.0 * std::sqrt (2.0), sq = 2.0 * std::sqrt (A) * al;
            const double a0 = (A + 1.0) - (A - 1.0) * cs + sq;
            b0 = (float) (A * ((A + 1.0) + (A - 1.0) * cs + sq) / a0);
            b1 = (float) (-2.0 * A * ((A - 1.0) + (A + 1.0) * cs) / a0);
            b2 = (float) (A * ((A + 1.0) + (A - 1.0) * cs - sq) / a0);
            a1 = (float) (2.0 * ((A - 1.0) - (A + 1.0) * cs) / a0);
            a2 = (float) (((A + 1.0) - (A - 1.0) * cs - sq) / a0);
        }
        void peak (double fs, double hz, double q, double dB) noexcept
        {
            flat = std::abs (dB) < 0.01 || hz >= fs * 0.45; if (flat) { b0 = 1.0f; b1 = b2 = a1 = a2 = 0.0f; return; }
            const double A = std::pow (10.0, dB / 40.0), w = 2.0 * kPi * hz / fs, cs = std::cos (w), al = std::sin (w) / (2.0 * q);
            const double a0 = 1.0 + al / A;
            b0 = (float) ((1.0 + al * A) / a0); b1 = (float) (-2.0 * cs / a0); b2 = (float) ((1.0 - al * A) / a0);
            a1 = b1; a2 = (float) ((1.0 - al / A) / a0);
        }
    };

    /** The head's shadow at one ear (Brown and Duda): H(s) = (alpha s + beta) / (s + beta), beta = 2 c / a; alpha from the angle between
        the speaker and that ear's own direction: 2 (6 dB brighter) straight into the ear, 0.1 (20 dB duller) at 150 degrees round. */
    inline void headShadow (OnePoleZero& f, double fs, double angleDegrees) noexcept
    {
        const double alphaMin = 0.1, thetaMin = 150.0;
        const double alpha = (1.0 + alphaMin / 2.0) + (1.0 - alphaMin / 2.0) * std::cos (angleDegrees / thetaMin * kPi);
        const double beta = 2.0 * kSpeedOfSound / kHeadRadius;
        const double a0 = beta + 2.0 * fs;
        f.b0 = (float) ((beta + 2.0 * alpha * fs) / a0);
        f.b1 = (float) ((beta - 2.0 * alpha * fs) / a0);
        f.a1 = (float) ((beta - 2.0 * fs) / a0);
    }

    /** What each distance adds: how loud the speaker itself is, and its room (first echoes, tail). fermata's own numbers. */
    struct Distance { float direct, early, late, size, seconds; };
    inline Distance distance (int mode) noexcept
    {
        switch (mode)
        {
            case Near: return { 1.00f, 0.080f, 0.032f, 0.60f, 0.18f };       // -22 dB, -30 dB
            case Far:  return { 0.84f, 0.280f, 0.160f, 1.60f, 0.45f };       // -11 dB, -16 dB
            default:   return { 0.94f, 0.160f, 0.080f, 1.00f, 0.30f };       // -16 dB, -22 dB
        }
    }

    /** A delay line of a power-of-two length. */
    struct Line
    {
        std::vector<float> buf; int mask = 0, w = 0;
        void size (int samples) { buf.assign ((size_t) pow2Above (std::max (4, samples + 2)), 0.0f); mask = (int) buf.size() - 1; w = 0; }
        void clear() noexcept { std::fill (buf.begin(), buf.end(), 0.0f); w = 0; }
        inline void push (float x) noexcept { buf[(size_t) w] = x; w = (w + 1) & mask; }
        inline float tap (int back) const noexcept { return buf[(size_t) ((w - 1 - back) & mask)]; }      // back = 0: the sample just pushed
    };

    /** One speaker heard at one distance. */
    struct Path
    {
        bool lfe = false;
        Line line; int delayL = 0, delayR = 0;
        Biquad behind, above;
        OnePoleZero earL, earR;
        float roomL = 0.70710678f, roomR = 0.70710678f;       // how much of it each side of the room gets
        float direct = 1.0f;
        int quiet = 0, flushed = 0;                            // samples of silence in a row; the count after which nothing is left in it
        bool asleep = true;
        void clear() noexcept { line.clear(); behind.clear(); above.clear(); earL.clear(); earR.clear(); quiet = 0; asleep = true; }
    };

    /** The room of one distance: six first echoes a side and a four-line tail. */
    struct Room
    {
        static constexpr int kTaps = 6, kLines = 4;
        Line inL, inR, fdn[kLines];
        int tapL[kTaps] {}, tapR[kTaps] {}; float tapGain[kTaps] {};
        int len[kLines] {}; float fb[kLines] {}, lp[kLines] {};
        float early = 0.0f, late = 0.0f, damp = 0.5f, wall = 0.5f, wallL = 0.0f, wallR = 0.0f;
        void clear() noexcept
        {
            inL.clear(); inR.clear(); for (auto& l : fdn) l.clear();
            for (auto& v : lp) v = 0.0f;
            wallL = wallR = 0.0f;
        }
        void prepare (double fs, const Distance& d)
        {
            static const float ms[kTaps]   = { 5.3f, 8.9f, 13.7f, 19.1f, 26.3f, 33.7f };
            static const float gain[kTaps] = { 0.50f, 0.42f, 0.36f, 0.30f, 0.24f, 0.20f };
            static const float lineMs[kLines] = { 29.3f, 37.1f, 41.9f, 47.9f };
            int longest = 0;
            for (int k = 0; k < kTaps; ++k)
            {
                tapL[k] = std::max (1, (int) std::lround (ms[k] * d.size * 0.001 * fs));
                tapR[k] = std::max (1, (int) std::lround (ms[k] * d.size * 1.07 * 0.001 * fs));          // (the two ears' echoes never line up)
                tapGain[k] = gain[k];
                longest = std::max (longest, std::max (tapL[k], tapR[k]));
            }
            inL.size (longest + kChunk); inR.size (longest + kChunk);
            for (int i = 0; i < kLines; ++i)
            {
                len[i] = std::max (2, (int) std::lround (lineMs[i] * (0.7 + 0.3 * d.size) * 0.001 * fs));
                fdn[i].size (len[i] + kChunk);
                fb[i] = (float) std::pow (10.0, -3.0 * ((double) len[i] / fs) / (double) d.seconds);
            }
            early = d.early; late = d.late;
            damp = (float) (1.0 - std::exp (-2.0 * kPi * 5000.0 / fs));          // the tail loses its top
            wall = (float) (1.0 - std::exp (-2.0 * kPi * 7000.0 / fs));          // ... and the echoes a little of theirs
            clear();
        }
        /** rl / rr: what the speakers of this distance send the room's two sides; its sound is ADDED to dl / dr. */
        inline void run (const float* rl, const float* rr, float* dl, float* dr, int n) noexcept
        {
            for (int i = 0; i < n; ++i)
            {
                inL.push (rl[i]); inR.push (rr[i]);
                float el = 0.0f, er = 0.0f;
                for (int k = 0; k < kTaps; ++k)
                {
                    const bool across = (k & 1) != 0;                                                    // every other echo comes from the far wall
                    el += tapGain[k] * (across ? inR.tap (tapL[k]) : inL.tap (tapL[k]));
                    er += tapGain[k] * (across ? inL.tap (tapR[k]) : inR.tap (tapR[k]));
                }
                wallL += (el - wallL) * wall; wallR += (er - wallR) * wall;
                float y[kLines], sum = 0.0f;
                for (int j = 0; j < kLines; ++j) { const float v = fdn[j].tap (len[j] - 1); lp[j] += (v - lp[j]) * damp; y[j] = lp[j]; sum += y[j]; }
                sum *= 0.5f;                                                                             // (Householder: y - (2 / 4) * sum of y)
                const float in[kLines] = { wallL, wallR, 0.5f * (wallL - wallR), 0.5f * (wallL + wallR) };
                for (int j = 0; j < kLines; ++j) fdn[j].push (in[j] + (y[j] - sum) * fb[j] + 1.0e-20f);
                dl[i] += early * wallL + late * (y[0] + y[2]);
                dr[i] += early * wallR + late * (y[1] - y[3]);
            }
        }
    };
}

class Renderer
{
public:
    /** Message thread (or wherever the engine builds its plan): the room's speakers, in the order of the channels given to process(). */
    void prepare (double sampleRate, const std::vector<Speaker>& speakers)
    {
        using namespace detail;
        fs = sampleRate > 1000.0 ? sampleRate : 48000.0;
        count = (int) speakers.size();
        paths.assign ((size_t) (kDistances * count), Path());
        const int maxItd = (int) std::ceil (kHeadRadius / kSpeedOfSound * (kPi / 2.0f + 1.0f) * fs) + 2;
        for (int m = 0; m < kDistances; ++m)
        {
            const auto d = distance (m + 1);
            for (int s = 0; s < count; ++s)
            {
                auto& p = paths[(size_t) (m * count + s)];
                const auto& sp = speakers[(size_t) s];
                p.lfe = sp.lfe; p.direct = d.direct;
                if (p.lfe) continue;
                const double az = sp.azimuth * kPi / 180.0, el = sp.elevation * kPi / 180.0;
                const double x = -std::sin (az) * std::cos (el);                              // + right, - left
                const double side = std::asin (std::min (1.0, std::abs (x)));                 // the angle off the middle plane
                const double itd = kHeadRadius / kSpeedOfSound * (side + std::sin (side));    // Woodworth: the longer way round the head
                const int later = (int) std::lround (itd * fs);
                p.delayL = x > 0.0 ? later : 0; p.delayR = x < 0.0 ? later : 0;                   // (the ear turned away hears it later)
                p.line.size (maxItd);
                headShadow (p.earL, fs, std::acos (std::max (-1.0, std::min (1.0, -x))) * 180.0 / kPi);
                headShadow (p.earR, fs, std::acos (std::max (-1.0, std::min (1.0, x))) * 180.0 / kPi);
                const double back = std::max (0.0, std::abs ((double) sp.azimuth) - 90.0) / 90.0;      // 0 at the side .. 1 straight behind
                p.behind.highShelf (fs, 4000.0, -6.0 * back);
                p.above.peak (fs, 7500.0, 1.2, 3.5 * std::max (0.0, std::min (1.0, (double) sp.elevation / 45.0)));
                p.roomL = (float) std::sqrt (0.5 * (1.0 - x)); p.roomR = (float) std::sqrt (0.5 * (1.0 + x));
                p.flushed = maxItd + (int) (0.05 * fs);
            }
        }
        for (int m = 0; m < kDistances; ++m) rooms[m].prepare (fs, distance (m + 1));
        reset();
    }

    /** Everything that is still sounding is dropped (a stop, a jump). Allocates nothing. */
    void reset() noexcept
    {
        for (auto& p : paths) p.clear();
        for (auto& r : rooms) r.clear();
    }

    int numSpeakers() const noexcept { return count; }
    double sampleRate() const noexcept { return fs; }

    /** in[(mode - 1) * numSpeakers() + s]: speaker s's signal of everything heard at that distance (Near, Mid, Far), numSamples each, never
        null. offL / offR: what is heard with no model (binaural mode Off), or null. outL / outR are overwritten (and may not be any input). */
    void process (const float* const* in, const float* offL, const float* offR, float* outL, float* outR, int numSamples) noexcept
    {
        using namespace detail;
        for (int pos = 0; pos < numSamples; pos += kChunk)
        {
            const int n = std::min (kChunk, numSamples - pos);
            float dl[kChunk], dr[kChunk];
            std::memset (dl, 0, sizeof (float) * (size_t) n); std::memset (dr, 0, sizeof (float) * (size_t) n);
            for (int m = 0; m < kDistances; ++m)
            {
                float rl[kChunk], rr[kChunk];
                std::memset (rl, 0, sizeof (float) * (size_t) n); std::memset (rr, 0, sizeof (float) * (size_t) n);
                for (int s = 0; s < count; ++s)
                {
                    auto& p = paths[(size_t) (m * count + s)];
                    const float* x = in[m * count + s] + pos;
                    bool silent = true;
                    for (int i = 0; i < n; ++i) if (x[i] != 0.0f) { silent = false; break; }
                    if (silent)
                    {
                        if (p.asleep) continue;
                        p.quiet += n;
                        if (p.quiet > p.flushed) { p.clear(); continue; }             // nothing of it is left: it sleeps until there is sound again
                    }
                    else { p.quiet = 0; p.asleep = false; }
                    if (p.lfe)
                    {
                        for (int i = 0; i < n; ++i) { const float v = x[i] * kLfeLevel; dl[i] += v; dr[i] += v; }
                        continue;
                    }
                    const bool shaped = ! (p.behind.flat && p.above.flat);
                    for (int i = 0; i < n; ++i)
                    {
                        float v = x[i];
                        if (shaped) { if (! p.behind.flat) v = p.behind.run (v); if (! p.above.flat) v = p.above.run (v); }
                        p.line.push (v);
                        dl[i] += p.earL.run (p.line.tap (p.delayL)) * p.direct;
                        dr[i] += p.earR.run (p.line.tap (p.delayR)) * p.direct;
                        rl[i] += x[i] * p.roomL; rr[i] += x[i] * p.roomR;
                    }
                }
                rooms[m].run (rl, rr, dl, dr, n);
            }
            for (int i = 0; i < n; ++i)
            {
                outL[pos + i] = dl[i] * kLevel + (offL != nullptr ? offL[pos + i] : 0.0f);
                outR[pos + i] = dr[i] * kLevel + (offR != nullptr ? offR[pos + i] : 0.0f);
            }
        }
    }

private:
    double fs = 48000.0;
    int count = 0;
    std::vector<detail::Path> paths;
    detail::Room rooms[kDistances];
};
} // namespace binaural
} // namespace td
