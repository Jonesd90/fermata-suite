#pragma once
#include "Common.h"
#include <array>
#include <memory>
#include <vector>

namespace td
{
/** The pitch pipe's sound: a soft free reed, like a real pitch pipe (a harmonica reed blown gently). Every note is a band-limited wavetable read at
    its exact frequency (the pitch must be true: no vibrato, no drift), softened by a low-pass that follows the note's own pitch (the Tone setting),
    with a gentle 70 ms swell, a whisper of breath and a small "chiff" as the reed speaks, and a 150 ms release. Up to kSlots notes at once (a chord);
    the message thread turns slots on and off, the audio thread renders.

    THE PITCH NEVER MOVES BY ITSELF. A note takes its frequency when it starts and keeps it through the swell, the hold and the whole fade-out: letting
    go of a key (or of the chord's Play) cannot change it, whatever frequency the caller passes with the "off". Only a deliberate retune of a note that
    is still held (another tuning, a changed chord) moves it, and then in a smooth 50 ms glide that ends exactly on the new pitch.

    Never recorded: the engine adds it to the outputs chosen for it, after the mixers.

    THE KEYBOARD SOUND (setKeyboard, the window's tick box) plays the same notes as a piano instead. 4.2.13 (asked for on 8 December 2026: "improve
    the sound of the piano sound ... I'd like to keep it so that it sustains as long as I hold it down but to sound a bit more authentic but not to add
    much data in the exe file") - still no samples, nothing to load; what a piano note does, worked out:
      - the strike is the whole spectrum of a struck string (a hammer an eighth of the way along it), and it mellows as it rings: the partials are in
        three groups - the top ones (7th up) gone in a fifth of a second, the middle ones (3rd to 6th) in under a second down to a trace, the
        fundamental and octave falling in two stages (quickly at first, then slowly) to the level the note is HELD at - it never fades out while the
        key is down, because it is a reference;
      - three strings: beside the note's own, one a third of a hertz under and one a little more over, quieter, which drift apart after the strike
        (a piano's shimmer, and its two-stage fall) and die away altogether in a few seconds;
      - the top partials are a little sharp (stiff strings), while they last;
      - a felt hammer: a short soft noise and a low thud of the case, instead of a click; a damper's quick fade (0.3 s) when the key is let go;
      - high notes die away sooner than low ones.
    WHAT IS HELD IS EXACT: after the first seconds only the note's own string is left, its partials whole multiples of the pitch. A piano's lasting
    shimmer and sharp partials would make a pure fifth beat like a tempered one (a fifth's 3rd partial 2 cents sharp IS the difference), and this is
    a tuning reference - so they belong to the strike only. The pitch is just as true as the reed's. */
class PitchPipeVoices
{
public:
    static constexpr int kSlots = 48;
    static constexpr int kBands = 10;                       // wavetables per octave of fundamental, from C1 up
    static constexpr int kTableSize = 4096;

    /** Builds the wavetables for this sample rate (allocates: not while the audio thread renders). */
    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 48000.0;
        tables.assign ((size_t) kBands, std::vector<float> ((size_t) kTableSize + 1, 0.0f));
        for (int b = 0; b < kBands; ++b)
        {
            const double fTop = 32.703 * std::pow (2.0, (double) b + 1.0);            // the highest fundamental this table is used for
            const double fMid = fTop / std::sqrt (2.0);
            const int harmonics = juce::jlimit (1, 96, (int) std::floor (0.45 * sr / fTop));
            auto& t = tables[(size_t) b];
            std::vector<double> acc ((size_t) kTableSize, 0.0);
            for (int h = 1; h <= harmonics; ++h)
            {
                const double f = fMid * h;
                double a = std::pow ((double) h, -1.05) * (h % 2 == 1 ? 1.0 : 0.82);   // a free reed: every harmonic, the odd ones a little stronger
                a /= std::sqrt (1.0 + std::pow (f / 3800.0, 4.0));                    // soft above ~4 kHz: a gentle pipe, not a buzz
                const double ph = 0.71 * (double) (h * h);                              // spread phases (a lower peak for the same loudness)
                for (int i = 0; i < kTableSize; ++i)
                    acc[(size_t) i] += a * std::sin (juce::MathConstants<double>::twoPi * (double) h * (double) i / (double) kTableSize + ph);
            }
            double peak = 1.0e-9;
            for (double v : acc) peak = juce::jmax (peak, std::abs (v));
            for (int i = 0; i < kTableSize; ++i) t[(size_t) i] = (float) (acc[(size_t) i] / peak);
            t[(size_t) kTableSize] = t[0];                                               // (the guard point for the interpolation)
        }
        // the keyboard sound (4.2.13): per band the struck string's partials in three tables - low (1st, 2nd), mid (3rd - 6th), high (7th up) - so that
        // each group can die away at its own rate, and 'body' (low + mid) for the two other strings. All sine phases (the strike starts from nothing);
        // one scale for the four, so that the strike - everything at once - has a peak of 1.
        for (auto* k : { &kbLow, &kbMid, &kbHigh, &kbBody }) k->assign ((size_t) kBands, std::vector<float> ((size_t) kTableSize + 1, 0.0f));
        for (int b = 0; b < kBands; ++b)
        {
            const double fTop = 32.703 * std::pow (2.0, (double) b + 1.0), fMid = fTop / std::sqrt (2.0);
            const int harmonics = juce::jlimit (1, 40, (int) std::floor (0.45 * sr / (fTop * kKbHighRatio)));
            std::array<std::vector<double>, 3> acc;
            for (auto& a : acc) a.assign ((size_t) kTableSize, 0.0);
            for (int h = 1; h <= harmonics; ++h)
            {
                const double a = keyboardPartial (h, fMid);
                auto& to = acc[h <= 2 ? 0u : h <= 6 ? 1u : 2u];
                for (int i = 0; i < kTableSize; ++i)
                    to[(size_t) i] += a * std::sin (juce::MathConstants<double>::twoPi * (double) h * (double) i / (double) kTableSize);
            }
            double peak = 1.0e-9;
            for (int i = 0; i < kTableSize; ++i)
                peak = juce::jmax (peak, std::abs ((1.0 + kKbString1 + kKbString2) * (acc[0][(size_t) i] + acc[1][(size_t) i]) + acc[2][(size_t) i]));
            for (int i = 0; i <= kTableSize; ++i)
            {
                const auto k = (size_t) (i % kTableSize);                                 // (the last is the guard point for the interpolation)
                kbLow[(size_t) b][(size_t) i]  = (float) (acc[0][k] / peak);
                kbMid[(size_t) b][(size_t) i]  = (float) (acc[1][k] / peak);
                kbHigh[(size_t) b][(size_t) i] = (float) (acc[2][k] / peak);
                kbBody[(size_t) b][(size_t) i] = (float) ((acc[0][k] + acc[1][k]) / peak);
            }
        }
        kbAttackStep = 1.0 / (0.003 * sr);
        kbReleaseMul = std::exp (std::log (1.0e-4) / (0.30 * sr));    // let go: -80 dB in 0.3 s
        kbHammerMul = std::exp (-1.0 / (0.007 * sr));                 // the felt's noise
        kbKnockMul = std::exp (-1.0 / (0.018 * sr));                  // the thud of the case
        kbKnockInc = kKbKnockHz / sr;
        attackStep = 1.0 / (0.070 * sr);
        releaseStep = 1.0 / (0.150 * sr);
        glideSamples = 0.050 * sr;
        chiffDecay = std::exp (-1.0 / (0.025 * sr));
        hpA = std::exp (-juce::MathConstants<double>::twoPi * 700.0 / sr);
        lpA = std::exp (-juce::MathConstants<double>::twoPi * 3500.0 / sr);
        for (auto& v : voices) v = Voice();
        prepared.store (true);
    }

    // ---- message thread
    /** Turns a slot on at this frequency (a sounding slot glides to the new pitch), or off (it fades out on the pitch it has: the frequency is only
        looked at while the slot is on). */
    void setSlot (int slot, double hz, bool on) noexcept
    {
        if (! juce::isPositiveAndBelow (slot, kSlots)) return;
        const bool go = on && hz > 0.0;
        if (go) slotHz[(size_t) slot].store ((float) hz, std::memory_order_relaxed);
        slotOn[(size_t) slot].store (go, std::memory_order_release);
    }
    void allOff() noexcept { for (auto& s : slotOn) s.store (false, std::memory_order_release); }
    void setLevelDb (float db) noexcept { level.store (db <= -60.0f ? 0.0f : juce::Decibels::decibelsToGain (db), std::memory_order_relaxed); }
    /** The tone, 0 (soft: little above the note's first few harmonics) to 1 (bright: the reed as it comes). */
    void setTone (float t) noexcept { tone.store (juce::jlimit (0.0f, 1.0f, t), std::memory_order_relaxed); }
    /** The keyboard sound instead of the reed (see the class comment). Notes already sounding take the new sound at once. */
    void setKeyboard (bool on) noexcept { keyboard.store (on, std::memory_order_relaxed); }
    bool isKeyboard() const noexcept { return keyboard.load (std::memory_order_relaxed); }
    static constexpr double kKeyboardHeld = 0.42;            // the level a held keyboard note's fundamental and octave settle at (of their strike)
    static constexpr double kKeyboardHeldMid = 0.12;         // and its 3rd to 6th partials (the 7th up die away altogether)
    static constexpr double kKbString1 = 0.20, kKbString2 = 0.16;      // the other two strings' strength
    /** How far under the note the first of them is, as a ratio: 0.32 Hz, as a tuner leaves a unison (by its beat, not by cents) - but at most
        1.6 cents (low notes). The second is 1.25 times as far over it: 0.20 x 1 = 0.16 x 1.25, so the strike's pitch is the note's. */
    static double keyboardStringOffset (double hz) noexcept { return juce::jmin (0.32 / juce::jmax (20.0, hz), 0.000925); }
    static constexpr double kKbHighRatio = 1.005793;         // the 7th partial up: 10 cents sharp while they last
    static constexpr double kKbKnockHz = 95.0, kKbKnock = 0.07;
    /** The strength of a struck string's partial 'h' when partial 1 is at 'hz' (the keyboard sound's spectrum; also for the tests). */
    static double keyboardPartial (int h, double hz) noexcept
    {
        const double a = h == 1 ? 1.0 : 0.75 * std::pow ((double) h, -1.15) * (0.6 + 0.4 * std::abs (std::sin (juce::MathConstants<double>::pi * (double) h / 8.0)));
        return a / std::sqrt (1.0 + std::pow (hz * (double) h / 5000.0, 4.0));          // (soft above about 5 kHz: felt, not a harpsichord)
    }
    /** How long the keyboard sound's parts take to die away at this pitch, against middle C: high notes sooner, low ones later. */
    static double keyboardTimeScale (double hz) noexcept { return juce::jlimit (0.45, 1.8, std::pow (261.626 / juce::jmax (20.0, hz), 0.35)); }
    /** True while any note is sounding (including a release that is still dying away). */
    bool sounding() const noexcept { return soundingFlag.load (std::memory_order_relaxed); }
    /** The frequency a slot is sounding at now (for the tests; read it only when the audio thread is not rendering). */
    double debugHz (int slot) const noexcept { return juce::isPositiveAndBelow (slot, kSlots) ? voices[(size_t) slot].inc * sr : 0.0; }

    /** How much of a reed's loudness the tone filter keeps when its corner is 'k' times the note's pitch (so that a softer tone is not a quieter one):
        the harmonic series 1/h^1.05 (the odd ones a little stronger) through two equal one-pole low-passes, RMS with and without. */
    static double toneKeep (double k) noexcept
    {
        double num = 0.0, den = 0.0;
        for (int h = 1; h <= 60; ++h)
        {
            const double a = std::pow ((double) h, -1.05) * (h % 2 == 1 ? 1.0 : 0.82);
            const double x = (double) h * 0.644 / k;
            const double g = 1.0 / (1.0 + x * x);                                 // |H|^2 of two equal poles = 1 / (1 + x^2)^2 ; amplitude 1 / (1 + x^2)
            num += a * a * g * g; den += a * a;
        }
        return std::sqrt (num / den);
    }
    /** The filter corner, in multiples of a note's pitch, for a tone setting. */
    static double toneCorner (double t) noexcept { return std::pow (2.0, 1.0 + 3.5 * juce::jlimit (0.0, 1.0, t)); }

    // ---- audio thread
    /** Renders n samples into dst (overwrites it). False (and dst untouched) when nothing is sounding. */
    bool render (float* dst, int n) noexcept
    {
        if (! prepared.load (std::memory_order_acquire) || tables.empty()) return false;
        const double kCorner = toneCorner (tone.load (std::memory_order_relaxed));
        const double comp = juce::jmin (3.0, 1.0 / juce::jmax (0.3, toneKeep (kCorner)));
        const bool kb = keyboard.load (std::memory_order_relaxed) && ! kbLow.empty();
        int active = 0;
        for (int s = 0; s < kSlots; ++s)
        {
            auto& v = voices[(size_t) s];
            const bool on = slotOn[(size_t) s].load (std::memory_order_acquire);
            const double hz = slotHz[(size_t) s].load (std::memory_order_relaxed);
            if (on && ! v.gate)
            {
                if (! v.active) { v.phase = v.phHigh = v.phS1 = v.phS2 = 0.0; v.env = 0.0; v.chiff = 1.0; v.hp = v.lp = v.lastNoise = 0.0; v.f1 = v.f2 = 0.0; v.targetHz = 0.0; v.glideLeft = 0; }
                else if (kb)                                                  // a keyboard key struck again while it dies away: a new strike, from the level it is at
                {
                    v.env = kbLevel (v); v.chiff = 1.0;
                    if (v.kStr < 1.0e-3) v.phS1 = v.phS2 = v.phase;           // (what had died away starts with the note's own string again, as at a first strike:
                    if (v.kHigh < 1.0e-3) v.phHigh = v.phase;                 //  it is silent now, so nothing jumps)
                }
                v.kDecay = v.kSlow = v.kMid = v.kHigh = v.kStr = v.kRel = 1.0;
                v.knock = 1.0; v.knockPh = 0.0;
                if (hz > 0.0)                                                 // (how fast this note's parts die away: once a strike)
                {
                    const double k = keyboardTimeScale (hz) * sr;
                    v.mDecay = std::exp (-1.0 / (0.35 * k)); v.mSlow = std::exp (-1.0 / (1.8 * k)); v.mMid = std::exp (-1.0 / (0.8 * k));
                    v.mHigh = std::exp (-1.0 / (0.16 * k)); v.mStr = std::exp (-1.0 / (1.3 * k));
                    const double off = keyboardStringOffset (hz);
                    v.rS1 = 1.0 - off; v.rS2 = 1.0 + 1.25 * off;
                }
                v.gate = true; v.active = true;
            }
            else if (! on && v.gate) v.gate = false;
            // the pitch is taken only while the key is held: a note let go of keeps the pitch it had for its whole fade-out
            if (v.active && v.gate && hz > 0.0)
            {
                if (v.targetHz <= 0.0) { v.inc = v.incTo = hz / sr; v.glideLeft = 0; v.targetHz = hz; v.band = bandFor (hz); v.table = tables[(size_t) v.band].data(); }          // a new note: at once
                else if (std::abs (hz - v.targetHz) > 1.0e-9 * hz)                                                                       // a held note retuned: a smooth glide
                {
                    v.incFrom = v.inc; v.incTo = hz / sr; v.glideLeft = juce::jmax (1, (int) glideSamples); v.glideLen = v.glideLeft; v.targetHz = hz;
                    v.band = bandFor (hz); v.table = tables[(size_t) v.band].data();
                }
            }
            if (v.active)
            {
                ++active;
                // (what has died away is nothing: a note held for minutes must not come to numbers too small to reckon with quickly)
                for (double* k : { &v.kDecay, &v.kSlow, &v.kMid, &v.kHigh, &v.kStr, &v.chiff, &v.knock }) if (*k < 1.0e-9) *k = 0.0;
                const double fc = juce::jlimit (500.0, 0.45 * sr, v.inc * sr * kCorner) / 0.644;      // (two equal poles are 3 dB down at 0.644 of each one's frequency)
                v.pole = std::exp (-juce::MathConstants<double>::twoPi * fc / sr);
            }
        }
        soundingFlag.store (active > 0, std::memory_order_relaxed);
        if (active == 0) return false;
        juce::FloatVectorOperations::clear (dst, n);
        const double gain = level.load (std::memory_order_relaxed) / std::sqrt ((double) juce::jmax (1, active));
        smoothGain = smoothGain <= 0.0 ? gain : smoothGain;
        const double gStep = (gain - smoothGain) / (double) juce::jmax (1, n);
        for (int s = 0; s < kSlots; ++s)
        {
            auto& v = voices[(size_t) s];
            if (! v.active || v.table == nullptr) continue;
            const float* t = v.table;
            const float* tl = kb ? kbLow[(size_t) v.band].data() : nullptr;
            const float* tm = kb ? kbMid[(size_t) v.band].data() : nullptr;
            const float* th = kb ? kbHigh[(size_t) v.band].data() : nullptr;
            const float* ts = kb ? kbBody[(size_t) v.band].data() : nullptr;
            double g = smoothGain;
            for (int i = 0; i < n; ++i)
            {
                double shaped;
                if (kb)
                {
                    // the keyboard: a 3 ms strike; its parts die away, each at its own rate, to what is held; the damper's quick fade once it is let go
                    if (v.gate) v.env = juce::jmin (1.0, v.env + kbAttackStep);
                    else        { v.kRel *= kbReleaseMul; if (v.kRel < 1.0e-4) { v.kRel = 0.0; v.env = 0.0; v.active = false; break; } }
                    v.kDecay *= v.mDecay; v.kSlow *= v.mSlow; v.kMid *= v.mMid; v.kHigh *= v.mHigh; v.kStr *= v.mStr;
                    shaped = v.env * v.kRel;
                }
                else
                {
                    // the envelope: a raised-cosine swell while the gate is open, the same curve back down after it closes (a release that starts
                    // half way through the swell carries on from where it was: no step)
                    if (v.gate) { v.env = juce::jmin (1.0, v.env + attackStep); }
                    else        { v.env -= releaseStep; if (v.env <= 0.0) { v.env = 0.0; v.active = false; break; } }
                    shaped = 0.5 - 0.5 * std::cos (juce::MathConstants<double>::pi * v.env);
                }
                // a retune glides (smoothstep, 50 ms) and ends exactly on the new pitch
                if (v.glideLeft > 0)
                {
                    --v.glideLeft;
                    const double u = 1.0 - (double) v.glideLeft / (double) juce::jmax (1, v.glideLen);
                    v.inc = v.glideLeft == 0 ? v.incTo : v.incFrom + (v.incTo - v.incFrom) * (u * u * (3.0 - 2.0 * u));
                }
                // the reed (or the keyboard's two tables, crossfaded from the strike to the ringing note)
                const double pos = v.phase * (double) kTableSize;
                const int i0 = (int) pos;
                const double fr = pos - (double) i0;
                double reed;
                if (kb)
                {
                    auto at = [] (const float* tab, double ph) noexcept
                    {
                        const double q = ph * (double) kTableSize; const int k = (int) q;
                        return (double) tab[k] + (q - (double) k) * ((double) tab[k + 1] - (double) tab[k]);
                    };
                    reed = ((double) tl[i0] + fr * ((double) tl[i0 + 1] - (double) tl[i0])) * kbLowGain (v)
                         + ((double) tm[i0] + fr * ((double) tm[i0 + 1] - (double) tm[i0])) * (kKeyboardHeldMid + (1.0 - kKeyboardHeldMid) * v.kMid);
                    if (v.kHigh > 1.0e-3) reed += at (th, v.phHigh) * v.kHigh;                              // the top partials: a little sharp, soon gone
                    if (v.kStr > 1.0e-3)  reed += (at (ts, v.phS1) * kKbString1 + at (ts, v.phS2) * kKbString2) * v.kStr;      // the other two strings, drifting apart
                    v.phHigh += v.inc * kKbHighRatio; if (v.phHigh >= 1.0) v.phHigh -= 1.0;
                    v.phS1 += v.inc * v.rS1;          if (v.phS1 >= 1.0) v.phS1 -= 1.0;
                    v.phS2 += v.inc * v.rS2;          if (v.phS2 >= 1.0) v.phS2 -= 1.0;
                }
                else reed = (double) t[i0] + fr * ((double) t[i0 + 1] - (double) t[i0]);
                v.phase += v.inc; if (v.phase >= 1.0) v.phase -= 1.0;
                // the tone: two poles that follow the note's own pitch (the same softness at every pitch)
                v.f1 = v.pole * v.f1 + (1.0 - v.pole) * reed;
                v.f2 = v.pole * v.f2 + (1.0 - v.pole) * v.f1;
                // breath: band-passed noise, a little stronger for a moment as the reed speaks
                rng = rng * 1664525u + 1013904223u;
                const double white = (double) (int) (rng >> 8) / 8388608.0 - 1.0;
                v.hp = hpA * (v.hp + white - v.lastNoise); v.lastNoise = white;
                v.lp = (1.0 - lpA) * v.hp + lpA * v.lp;
                double breath = kb ? v.lp * 0.04 * v.chiff : v.lp * (0.014 + 0.09 * v.chiff);            // (the keyboard: only the felt of the hammer ...)
                v.chiff *= kb ? kbHammerMul : chiffDecay;
                if (kb && v.knock > 1.0e-4)                                                              // (... and the low thud of the case)
                {
                    breath += kKbKnock * v.knock * std::sin (juce::MathConstants<double>::twoPi * v.knockPh);
                    v.knockPh += kbKnockInc; if (v.knockPh >= 1.0) v.knockPh -= 1.0;
                    v.knock *= kbKnockMul;
                }
                dst[i] += (float) ((v.f2 * comp + breath) * shaped * g);
                g += gStep;
            }
        }
        smoothGain = gain;
        for (int i = 0; i < n; ++i)                                      // a soft ceiling: a big chord at a high level never clips
        {
            const float x = dst[i];
            if (std::abs (x) > 0.8f) dst[i] = (x > 0.0f ? 1.0f : -1.0f) * (0.8f + 0.2f * std::tanh ((std::abs (x) - 0.8f) / 0.2f));
        }
        return true;
    }

private:
    struct Voice
    {
        bool active = false, gate = false;
        double phase = 0.0, inc = 0.0, env = 0.0, chiff = 0.0, hp = 0.0, lp = 0.0, lastNoise = 0.0;
        double f1 = 0.0, f2 = 0.0, pole = 0.5;                          // the tone filter
        double targetHz = 0.0, incFrom = 0.0, incTo = 0.0;              // the pitch it holds / is gliding to
        int glideLeft = 0, glideLen = 1;
        const float* table = nullptr;
        int band = 0;                                                    // the wavetable band of its pitch
        // the keyboard: what is left of the strike - the low partials' quick and slow stages, the middle ones, the top ones, the other two strings -
        // the release, how fast each dies away at this note's pitch, and the thud
        double kDecay = 1.0, kSlow = 1.0, kMid = 1.0, kHigh = 1.0, kStr = 1.0, kRel = 1.0;
        double mDecay = 0.9999, mSlow = 0.9999, mMid = 0.9999, mHigh = 0.999, mStr = 0.9999;
        double phHigh = 0.0, phS1 = 0.0, phS2 = 0.0, rS1 = 1.0, rS2 = 1.0, knock = 0.0, knockPh = 0.0;
    };
    int bandFor (double hz) const noexcept
    {
        int b = (int) std::ceil (std::log2 (juce::jmax (1.0, hz) / 32.703)) - 1;
        b = juce::jlimit (0, kBands - 1, b);
        while (b < kBands - 1 && hz > 32.703 * std::pow (2.0, (double) b + 1.0)) ++b;
        return b;
    }
    static double kbLowGain (const Voice& v) noexcept { return kKeyboardHeld + (1.0 - kKeyboardHeld) * (0.55 * v.kDecay + 0.45 * v.kSlow); }
    static double kbLevel (const Voice& v) noexcept { return v.env * kbLowGain (v) * v.kRel; }

    double sr = 48000.0, attackStep = 0.001, releaseStep = 0.001, glideSamples = 2400.0, chiffDecay = 0.99, hpA = 0.9, lpA = 0.5, smoothGain = 0.0;
    double kbAttackStep = 0.01, kbReleaseMul = 0.999, kbHammerMul = 0.99, kbKnockMul = 0.99, kbKnockInc = 0.002;
    std::vector<std::vector<float>> tables, kbLow, kbMid, kbHigh, kbBody;
    std::array<Voice, kSlots> voices {};
    std::array<std::atomic<float>, kSlots> slotHz {};
    std::array<std::atomic<bool>, kSlots> slotOn {};
    std::atomic<float> level { 0.2f }, tone { 0.35f };
    std::atomic<bool> prepared { false }, soundingFlag { false }, keyboard { false };
    juce::uint32 rng = 22222u;
};

/** The click: a steady beat at a tempo, the first beat of every bar accented (if wanted), in one of five sounds, with an optional very quiet hi-hat on
    every quaver. It runs when switched on and stops when switched off (it is not tied to Play or Record). The hits are rendered once for the sample
    rate and mixed in sample-exactly.

    Nothing it plays has a pitch to follow (a click for singers must never fight their tuning), except the Click, Woodblock and Low pulse accents,
    which are the sounds they have always been. */
class ClickTrack
{
public:
    enum Sound : int { Click = 0, Woodblock, Soft, LowPulse, DrumKit, NumSounds };
    enum Drum : int { Kick = 0, Snare, Hat, NumDrums };
    static const char* soundName (int s)
    {
        static const char* n[] = { "Click", "Woodblock", "Soft", "Low pulse", "Drum kit" };
        return juce::isPositiveAndBelow (s, (int) NumSounds) ? n[s] : "";
    }
    static const char* soundInfo (int s)
    {
        static const char* n[] = { "A short, sharp tick: the usual metronome.",
                                   "A wooden knock: clear without being hard.",
                                   "A soft, rounded \"fum\" with a slight swell into it and no note to follow: easy to play with, and it never fights the tuning.",
                                   "A low thud, felt as much as heard.",
                                   "A little kit with no pitched notes: kick on the first beat, snare in the middle of the bar, hi-hat on the others." };
        return juce::isPositiveAndBelow (s, (int) NumSounds) ? n[s] : "";
    }
    /** The drum kit's part for a beat of the bar (0-based): the kick on the first beat; the snare in the middle of a bar with an even number of
        four or more beats (beat 3 of 4, beat 4 of 6, beat 5 of 8); the hi-hat on all the others. */
    static int drumFor (int beat, int perBar) noexcept
    {
        if (beat == 0) return Kick;
        if (perBar >= 4 && perBar % 2 == 0 && beat == perBar / 2) return Snare;
        return Hat;
    }
    /** How many quaver ticks fall in a beat of this note value (beat unit 4 = a quarter note: 2; 2 = a half note: 4; 8 = an eighth: 1). A beat shorter
        than a quaver (16) has a tick on every second beat. */
    static int quaversPerBeat (int beatUnit) noexcept { return beatUnit <= 8 ? juce::jmax (1, 8 / juce::jmax (1, beatUnit)) : 1; }

    /** Renders the hits for this sample rate (allocates: not while the audio thread renders). */
    void prepare (double sampleRate)
    {
        sr = sampleRate > 0.0 ? sampleRate : 48000.0;
        for (int s = 0; s < NumSounds; ++s)
            for (int a = 0; a < 2; ++a) hits[(size_t) s][(size_t) a] = s == DrumKit ? std::vector<float>() : makeHit (s, a == 1, sr);
        for (int d = 0; d < NumDrums; ++d) drums[(size_t) d] = makeDrum (d, sr);
        tickHit = makeTick (sr);
        for (auto& v : playing) v = Playing();
        toNext = 0.0; beat = 0; subIdx = 1; subInBeat = 1;
        prepared.store (true);
    }

    // ---- message thread
    void setRunning (bool on) noexcept
    {
        if (on && ! runFlag.load()) restart.store (true, std::memory_order_relaxed);
        runFlag.store (on, std::memory_order_release);
    }
    bool running() const noexcept { return runFlag.load (std::memory_order_relaxed); }
    void setTempo (double bpm) noexcept { tempo.store (juce::jlimit (20.0, 400.0, bpm), std::memory_order_relaxed); }
    void setBeatsPerBar (int b) noexcept { beats.store (juce::jlimit (1, 32, b), std::memory_order_relaxed); }
    void setBeatUnit (int u) noexcept { unit.store (juce::jlimit (1, 32, u), std::memory_order_relaxed); }
    void setAccent (bool on) noexcept { accent.store (on, std::memory_order_relaxed); }
    void setSound (int s) noexcept { sound.store (juce::jlimit (0, (int) NumSounds - 1, s), std::memory_order_relaxed); }
    void setLevelDb (float db) noexcept { level.store (db <= -60.0f ? 0.0f : juce::Decibels::decibelsToGain (db), std::memory_order_relaxed); }
    /** The hi-hat on every quaver (any sound): on or off, and how far below - or, since 4.2.13, above (asked for on 8 December 2026: "the
        'Hi-hat' volume option to go from -40db to +20dB") - the beat it sits. Its own level never goes over full scale: at +20 dB with the click's
        level above -20 dB it is as loud as it can be, and no louder. */
    static constexpr float kTickMaxDb = 20.0f;
    static float tickGainFor (float tick, float clickLevel) noexcept { return clickLevel > 0.0f ? juce::jmin (tick, 1.0f / clickLevel) : tick; }
    void setQuaverTicks (bool on) noexcept { ticks.store (on, std::memory_order_relaxed); }
    void setTickDb (float db) noexcept { tickGain.store (juce::Decibels::decibelsToGain (juce::jlimit (-60.0f, kTickMaxDb, db)), std::memory_order_relaxed); }
    /** Goes up by one at every beat (for a flashing light); beatInBar() is the beat it was (0 = the first of the bar). */
    int beatCount() const noexcept { return beatCounter.load (std::memory_order_relaxed); }
    int beatInBar() const noexcept { return lastBeat.load (std::memory_order_relaxed); }

    // ---- audio thread
    /** Renders n samples into dst (overwrites it). False (dst untouched) when nothing sounds. */
    bool render (float* dst, int n) noexcept
    {
        if (! prepared.load (std::memory_order_acquire)) return false;
        const bool on = runFlag.load (std::memory_order_acquire);
        if (restart.exchange (false, std::memory_order_relaxed)) { toNext = 0.0; beat = 0; subIdx = 1; subInBeat = 1; }
        bool any = false;
        for (auto& p : playing) any = any || p.data != nullptr;
        if (! on && ! any) return false;
        juce::FloatVectorOperations::clear (dst, n);
        const double interval = sr * 60.0 / tempo.load (std::memory_order_relaxed);
        const int perBar = beats.load (std::memory_order_relaxed);
        const int beatUnit = unit.load (std::memory_order_relaxed);
        const bool acc = accent.load (std::memory_order_relaxed);
        const bool quavers = ticks.load (std::memory_order_relaxed);
        const int snd = sound.load (std::memory_order_relaxed);
        const float g = level.load (std::memory_order_relaxed);
        const float tg = tickGainFor (tickGain.load (std::memory_order_relaxed), g);
        if (on) toNext = juce::jmin (toNext, interval / (double) juce::jmax (1, subInBeat));        // (a faster tempo takes effect at the next click)
        int start = 0;
        while (start < n)
        {
            int until = n;
            if (on && toNext < (double) (n - start)) until = start + juce::jmax (0, (int) std::ceil (toNext));
            mix (dst, start, until - start, g);
            if (on) toNext -= (double) (until - start);
            start = until;
            if (on && start < n && toNext <= 0.0)
            {
                if (subIdx >= subInBeat)                                                           // a beat
                {
                    subInBeat = quavers ? quaversPerBeat (beatUnit) : 1;
                    if (beat >= perBar) beat = 0;
                    if (snd == DrumKit)
                    {
                        const int d = drumFor (beat, perBar);
                        trigger (drums[(size_t) d], d == Kick ? (acc ? 1.0f : 0.8f) : d == Snare ? 0.8f : 0.5f);
                    }
                    else trigger (hits[(size_t) snd][acc && beat == 0 && perBar > 1 ? 1u : 0u], 1.0f);
                    if (quavers && (beatUnit <= 8 || beat % 2 == 0)) trigger (tickHit, tg);        // (the quaver that falls on the beat)
                    lastBeat.store (beat, std::memory_order_relaxed); beatCounter.fetch_add (1, std::memory_order_relaxed);
                    beat = (beat + 1) % juce::jmax (1, perBar);
                    subIdx = 1;
                }
                else { trigger (tickHit, tg); ++subIdx; }                                           // a quaver between the beats
                toNext += interval / (double) juce::jmax (1, subInBeat);
            }
        }
        return true;
    }

    /** One hit (exposed for the tests): the sound, plain or accented, at this rate. For the drum kit: the kick (accented) or the hi-hat (plain). */
    static std::vector<float> makeHit (int s, bool accented, double rate)
    {
        const double twoPi = juce::MathConstants<double>::twoPi, pi = juce::MathConstants<double>::pi;
        if (s == DrumKit) return finish (makeDrumRaw (accented ? Kick : Hat, rate), rate, accented ? 1.0 : 0.72);
        const double len = s == Click ? 0.05 : s == Woodblock ? 0.18 : 0.42;
        const int n = juce::jmax (8, (int) std::lround (len * rate));
        std::vector<double> x ((size_t) n, 0.0);
        juce::uint32 rng = 12345u + (juce::uint32) s * 77u + (accented ? 5u : 0u);
        auto noise = [&rng] { rng = rng * 1664525u + 1013904223u; return (double) (int) (rng >> 8) / 8388608.0 - 1.0; };
        switch (s)
        {
            case Click:
            {
                const double f = accented ? 2600.0 : 1800.0, tau = accented ? 0.005 : 0.004;
                for (int i = 0; i < n; ++i) { const double t = i / rate; x[(size_t) i] = std::sin (twoPi * f * t) * std::exp (-t / tau) + (t < 0.0006 ? 0.5 * noise() : 0.0); }
                break;
            }
            case Woodblock:
            {
                const double k = accented ? 1.26 : 1.0;                                   // the accent a major third higher
                const double fr[] = { 820.0 * k, 2160.0 * k, 3400.0 * k }, tau[] = { 0.030, 0.012, 0.006 }, amp[] = { 1.0, 0.5, 0.25 };
                double lp = 0.0;
                for (int i = 0; i < n; ++i)
                {
                    const double t = i / rate;
                    double v = 0.0;
                    for (int m = 0; m < 3; ++m) v += amp[m] * std::sin (twoPi * fr[m] * t) * std::exp (-t / tau[m]);
                    if (t < 0.0008) { lp += 0.35 * (noise() - lp); v += 0.6 * lp; }       // the knock of the stick
                    x[(size_t) i] = v;
                }
                break;
            }
            case Soft:
            {
                // "fum": a soft thump with no note in it. The body slides down from ~150 Hz to ~60 Hz in a few tens of ms and rides on dark noise, so the ear
                // hears a beat and not a pitch (a click for singers must not fight their tuning); a short swell (22 ms) before it blooms and fades, and a
                // breath of dark air at the front. The accent is the same sound, fuller and longer - never higher.
                const double f0 = 150.0, f1 = 60.0, tauF = 0.040, tauD = accented ? 0.135 : 0.11;
                double ph = 0.0, lpBody = 0.0, lpAir = 0.0;
                for (int i = 0; i < n; ++i)
                {
                    const double t = i / rate;
                    ph += twoPi * (f1 + (f0 - f1) * std::exp (-t / tauF)) / rate;
                    const double rise = t < 0.022 ? 0.5 - 0.5 * std::cos (pi * t / 0.022) : 1.0;
                    const double dec = std::exp (-juce::jmax (0.0, t - 0.022) / tauD);
                    lpBody += 0.05 * (noise() - lpBody);
                    const double body = std::sin (ph) + (accented ? 7.0 : 5.0) * lpBody;
                    lpAir += 0.12 * (noise() - lpAir);
                    const double air = t < 0.03 ? std::sin (pi * t / 0.03) : 0.0;
                    x[(size_t) i] = body * rise * dec + 0.5 * air * lpAir;
                }
                break;
            }
            default:     // LowPulse
            {
                const double f = accented ? 90.0 : 70.0;
                for (int i = 0; i < n; ++i)
                {
                    const double t = i / rate;
                    const double env = (t < 0.006 ? t / 0.006 : 1.0) * std::exp (-juce::jmax (0.0, t - 0.006) / 0.13);
                    x[(size_t) i] = env * (std::sin (twoPi * f * t) + 0.35 * std::sin (twoPi * 2.0 * f * t) + 0.12 * std::sin (twoPi * 3.0 * f * t));
                }
                break;
            }
        }
        return finish (std::move (x), rate, accented ? 1.0 : 0.72);
    }

    /** One part of the drum kit (peak 1.0): a kick, a snare or a hi-hat, all made from sweeps and noise - no sample, no pitch to follow. */
    static std::vector<float> makeDrum (int voice, double rate) { return finish (makeDrumRaw (voice, rate), rate, 1.0); }

    /** The quiet hi-hat tick that sits on every quaver (peak 1.0 here; the engine plays it a few dB under the beat). */
    static std::vector<float> makeTick (double rate)
    {
        const int n = juce::jmax (8, (int) std::lround (0.045 * rate));
        std::vector<double> x ((size_t) n, 0.0);
        juce::uint32 rng = 9091u;
        double n1 = 0.0, n2 = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double t = i / rate;
            rng = rng * 1664525u + 1013904223u;
            const double w = (double) (int) (rng >> 8) / 8388608.0 - 1.0;
            x[(size_t) i] = (w - 2.0 * n1 + n2) * (std::exp (-t / 0.007) + 0.2 * std::exp (-t / 0.02));         // (a second difference: only the top of the band)
            n2 = n1; n1 = w;
        }
        return finish (std::move (x), rate, 1.0);
    }

private:
    /** The last 10 ms fade to nothing (no click at the end of the click) and the peak is set to 'target'. */
    static std::vector<float> finish (std::vector<double> x, double rate, double target)
    {
        const int n = (int) x.size();
        const int fadeN = juce::jmin (n / 4, (int) (0.01 * rate));
        for (int i = 0; i < fadeN; ++i) x[(size_t) (n - 1 - i)] *= (double) i / (double) fadeN;
        double peak = 1.0e-9; for (double v : x) peak = juce::jmax (peak, std::abs (v));
        std::vector<float> out ((size_t) n);
        for (int i = 0; i < n; ++i) out[(size_t) i] = (float) (x[(size_t) i] / peak * target);
        return out;
    }
    static std::vector<double> makeDrumRaw (int voice, double rate)
    {
        const double twoPi = juce::MathConstants<double>::twoPi;
        const double len = voice == Kick ? 0.28 : voice == Snare ? 0.2 : 0.09;
        const int n = juce::jmax (8, (int) std::lround (len * rate));
        std::vector<double> x ((size_t) n, 0.0);
        juce::uint32 rng = 4242u + (juce::uint32) voice * 31u;
        auto noise = [&rng] { rng = rng * 1664525u + 1013904223u; return (double) (int) (rng >> 8) / 8388608.0 - 1.0; };
        if (voice == Kick)
        {
            // a soft kick: the body falls from ~160 Hz to ~48 Hz in a few tens of ms (so it is a thump, not a note), with a tiny beater tap
            double ph = 0.0, lp = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const double t = i / rate;
                ph += twoPi * (48.0 + 112.0 * std::exp (-t / 0.018)) / rate;
                const double env = (t < 0.0015 ? t / 0.0015 : 1.0) * std::exp (-t / 0.10);
                lp += 0.25 * (noise() - lp);
                x[(size_t) i] = std::sin (ph) * env + (t < 0.004 ? 0.35 * lp * (1.0 - t / 0.004) : 0.0);
            }
        }
        else if (voice == Snare)
        {
            // a snare: a burst of mid-to-high noise with a quick, falling "body" under it (mostly noise, so it has no note either)
            double prev = 0.0, band = 0.0, ph = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const double t = i / rate;
                const double w = noise();
                band += 0.45 * ((w - prev) - band); prev = w;
                ph += twoPi * (150.0 + 70.0 * std::exp (-t / 0.012)) / rate;
                x[(size_t) i] = band * std::exp (-t / 0.065) * 0.9 + std::sin (ph) * std::exp (-t / 0.022) * 0.35;
            }
        }
        else
        {
            // a closed hi-hat: the top of the noise band with a short "tss" tail
            double n1 = 0.0, n2 = 0.0;
            for (int i = 0; i < n; ++i)
            {
                const double t = i / rate;
                const double w = noise();
                x[(size_t) i] = (w - 2.0 * n1 + n2) * (std::exp (-t / 0.018) + 0.25 * std::exp (-t / 0.05));
                n2 = n1; n1 = w;
            }
        }
        return x;
    }

    struct Playing { const float* data = nullptr; int len = 0, pos = 0; float gain = 1.0f; };
    void trigger (const std::vector<float>& h, float gain) noexcept
    {
        if (h.empty()) return;
        Playing* slot = &playing[0];
        for (auto& p : playing) if (p.data == nullptr) { slot = &p; break; }
        slot->data = h.data(); slot->len = (int) h.size(); slot->pos = 0; slot->gain = gain;
    }
    void mix (float* dst, int from, int count, float g) noexcept
    {
        if (count <= 0) return;
        for (auto& p : playing)
        {
            if (p.data == nullptr) continue;
            const int m = juce::jmin (count, p.len - p.pos);
            const float gg = g * p.gain;
            for (int i = 0; i < m; ++i) dst[from + i] += p.data[p.pos + i] * gg;
            p.pos += m;
            if (p.pos >= p.len) p = Playing();
        }
    }

    double sr = 48000.0, toNext = 0.0;
    int beat = 0, subIdx = 1, subInBeat = 1;
    std::array<std::array<std::vector<float>, 2>, NumSounds> hits;
    std::array<std::vector<float>, NumDrums> drums;
    std::vector<float> tickHit;
    std::array<Playing, 8> playing {};
    std::atomic<bool> runFlag { false }, restart { false }, accent { true }, ticks { false }, prepared { false };
    std::atomic<double> tempo { 120.0 };
    std::atomic<int> beats { 4 }, unit { 4 }, sound { (int) Soft }, beatCounter { 0 }, lastBeat { 0 };
    std::atomic<float> level { 0.25f }, tickGain { 0.1f };
};

/** fermata 4.0.0 - one click of a tempo map as the player below is given it (TempoMapDef::events makes the list): a beat, or a quaver between two
    beats, at its sample from the start. */
struct MapClickEvent
{
    juce::int64 at = 0;
    juce::uint8 kind = 0;                 // 0: a beat; 1: a quaver between beats (played only while the quaver ticks are on)
    juce::uint8 beat = 0, perBar = 4;     // the beat in its bar (from 0), and the bar's beats
    bool        tickToo = false;          // a beat a quaver tick falls on as well
    int         bar = 1;                  // for the display (a count-in's bars are 0 and below)
    float       bpm = 120.0f;
};

/** fermata 4.0.0 - the tempo map's click: plays a list of clicks made beforehand (a tempo map from one bar to another), each at its sample, in the
    Click's sounds. Started and stopped from the message thread; it stops by itself after the last beat. The sound, the accent, the level and the
    quaver ticks can be changed while it plays. Never recorded: the engine adds it to the outputs chosen for it, like the Click.

    The list is handed over under a lock the audio thread only ever TRIES (a start that finds it held is picked up a block later), and the audio
    thread never frees a list: the one it stops using is left for the next start() to free. */
class MapClick
{
public:
    using List = std::shared_ptr<const std::vector<MapClickEvent>>;

    void prepare (double sampleRate)
    {
        prepared.store (false);
        sr = sampleRate > 0.0 ? sampleRate : 48000.0;
        for (int s = 0; s < ClickTrack::NumSounds; ++s)
            for (int a = 0; a < 2; ++a) hits[(size_t) s][(size_t) a] = s == ClickTrack::DrumKit ? std::vector<float>() : ClickTrack::makeHit (s, a == 1, sr);
        for (int d = 0; d < ClickTrack::NumDrums; ++d) drums[(size_t) d] = ClickTrack::makeDrum (d, sr);
        tickHit = ClickTrack::makeTick (sr);
        for (auto& v : playing) v = Playing();
        current.reset(); idx = 0; pos = 0; active = false; runFlag.store (false);          // (a new rate: the list was made for the old one)
        prepared.store (true);
    }
    double sampleRate() const noexcept { return sr; }

    // ---- message thread
    /** Plays this list from its start ('total' samples long: it stops itself there). */
    void start (List list, juce::int64 total)
    {
        if (list == nullptr || list->empty()) { stop(); return; }
        List freeOld, freeRetired;
        {
            const juce::SpinLock::ScopedLockType sl (handover);
            freeOld = std::move (pending); freeRetired = std::move (retired);              // (freed here, on this thread, once the lock is let go)
            pending = std::move (list); pendingTotal = total; hasPending = true;
        }
        stopFlag.store (false, std::memory_order_release);
        runFlag.store (true, std::memory_order_release);
    }
    void stop() noexcept { stopFlag.store (true, std::memory_order_release); runFlag.store (false, std::memory_order_release); }
    bool running() const noexcept { return runFlag.load (std::memory_order_relaxed); }
    void setAccent (bool on) noexcept { accent.store (on, std::memory_order_relaxed); }
    void setSound (int s) noexcept { sound.store (juce::jlimit (0, (int) ClickTrack::NumSounds - 1, s), std::memory_order_relaxed); }
    void setLevelDb (float db) noexcept { level.store (db <= -60.0f ? 0.0f : juce::Decibels::decibelsToGain (db), std::memory_order_relaxed); }
    void setQuaverTicks (bool on) noexcept { ticks.store (on, std::memory_order_relaxed); }
    void setTickDb (float db) noexcept { tickGain.store (juce::Decibels::decibelsToGain (juce::jlimit (-60.0f, ClickTrack::kTickMaxDb, db)), std::memory_order_relaxed); }
    /** For the display: goes up by one at every beat; the bar and beat it was, and its tempo; how far it has played (samples). */
    int beatCount() const noexcept { return beatCounter.load (std::memory_order_relaxed); }
    int barNow() const noexcept { return lastBar.load (std::memory_order_relaxed); }
    int beatNow() const noexcept { return lastBeat.load (std::memory_order_relaxed); }
    int perBarNow() const noexcept { return lastPerBar.load (std::memory_order_relaxed); }
    float bpmNow() const noexcept { return lastBpm.load (std::memory_order_relaxed); }
    juce::int64 position() const noexcept { return shownPos.load (std::memory_order_relaxed); }

    // ---- audio thread
    /** Renders n samples into dst (overwrites it). False (dst untouched) when nothing sounds. */
    bool render (float* dst, int n) noexcept
    {
        if (! prepared.load (std::memory_order_acquire)) return false;
        if (hasPending.load (std::memory_order_acquire))
        {
            const juce::SpinLock::ScopedTryLockType tl (handover);
            if (tl.isLocked() && hasPending.load (std::memory_order_relaxed))
            {
                if (retired == nullptr) retired = std::move (current); else std::swap (retired, current);     // (never freed here; a second one waiting is swapped, not dropped)
                current = std::move (pending); total = pendingTotal; hasPending.store (false, std::memory_order_release);
                idx = 0; pos = 0; active = true;
                for (auto& v : playing) v = Playing();
            }
        }
        if (stopFlag.exchange (false, std::memory_order_acquire)) active = false;       // (what is sounding rings out; no more clicks are started)
        bool any = false;
        for (auto& p : playing) any = any || p.data != nullptr;
        if (! active && ! any) return false;
        juce::FloatVectorOperations::clear (dst, n);
        const float g = level.load (std::memory_order_relaxed), tg = ClickTrack::tickGainFor (tickGain.load (std::memory_order_relaxed), g);
        const bool acc = accent.load (std::memory_order_relaxed), quavers = ticks.load (std::memory_order_relaxed);
        const int snd = sound.load (std::memory_order_relaxed);
        int start = 0;
        while (start < n)
        {
            const auto* list = active && current != nullptr ? current.get() : nullptr;
            const bool more = list != nullptr && idx < list->size();
            if (active && ! more && pos >= total) { active = false; runFlag.store (false, std::memory_order_release); }      // the end of the last beat: it stops itself
            int until = n;
            if (active)
            {
                const juce::int64 gap = (more ? (*list)[idx].at : total) - pos;
                if (gap < (juce::int64) (n - start)) until = start + (int) juce::jmax ((juce::int64) 0, gap);
            }
            mix (dst, start, until - start, g);
            if (active) pos += (juce::int64) (until - start);
            start = until;
            if (! (active && more) || (*list)[idx].at > pos || start >= n) continue;     // (a click that falls on the block's last sample is started in the next block)
            const auto& e = (*list)[idx++];
            if (e.kind == 0)
            {
                const int perBar = juce::jmax (1, (int) e.perBar), beat = (int) e.beat;
                if (snd == ClickTrack::DrumKit)
                {
                    const int d = ClickTrack::drumFor (beat, perBar);
                    trigger (drums[(size_t) d], d == ClickTrack::Kick ? (acc ? 1.0f : 0.8f) : d == ClickTrack::Snare ? 0.8f : 0.5f);
                }
                else trigger (hits[(size_t) snd][acc && beat == 0 && perBar > 1 ? 1u : 0u], 1.0f);
                if (quavers && e.tickToo) trigger (tickHit, tg);
                lastBar.store (e.bar, std::memory_order_relaxed); lastBeat.store (beat, std::memory_order_relaxed); lastPerBar.store (perBar, std::memory_order_relaxed);
                lastBpm.store (e.bpm, std::memory_order_relaxed); beatCounter.fetch_add (1, std::memory_order_relaxed);
            }
            else if (quavers) trigger (tickHit, tg);
        }
        shownPos.store (pos, std::memory_order_relaxed);
        return true;
    }

private:
    struct Playing { const float* data = nullptr; int len = 0, pos = 0; float gain = 1.0f; };
    void trigger (const std::vector<float>& h, float gain) noexcept
    {
        if (h.empty()) return;
        Playing* slot = &playing[0];
        for (auto& p : playing) if (p.data == nullptr) { slot = &p; break; }
        slot->data = h.data(); slot->len = (int) h.size(); slot->pos = 0; slot->gain = gain;
    }
    void mix (float* dst, int from, int count, float g) noexcept
    {
        if (count <= 0) return;
        for (auto& p : playing)
        {
            if (p.data == nullptr) continue;
            const int m = juce::jmin (count, p.len - p.pos);
            const float gg = g * p.gain;
            for (int i = 0; i < m; ++i) dst[from + i] += p.data[p.pos + i] * gg;
            p.pos += m;
            if (p.pos >= p.len) p = Playing();
        }
    }

    double sr = 48000.0;
    std::array<std::array<std::vector<float>, 2>, ClickTrack::NumSounds> hits;
    std::array<std::vector<float>, ClickTrack::NumDrums> drums;
    std::vector<float> tickHit;
    std::array<Playing, 8> playing {};
    juce::SpinLock handover;
    List pending, retired;                                   // under 'handover'
    juce::int64 pendingTotal = 0;
    std::atomic<bool> hasPending { false };
    List current; size_t idx = 0; juce::int64 pos = 0, total = 0; bool active = false;       // audio thread
    std::atomic<bool> runFlag { false }, stopFlag { false }, accent { true }, ticks { false }, prepared { false };
    std::atomic<int> sound { (int) ClickTrack::Soft }, beatCounter { 0 }, lastBar { 1 }, lastBeat { 0 }, lastPerBar { 4 };
    std::atomic<float> level { 0.25f }, tickGain { 0.1f }, lastBpm { 120.0f };
    std::atomic<juce::int64> shownPos { 0 };
};

/** The two sources together, as the engine adds them to the driver outputs: each to the outputs ticked for it, after everything else (they are
    heard, never recorded, and never reach a bounce). */
class AuxSounds
{
public:
    PitchPipeVoices pipe;
    ClickTrack click;
    MapClick mapClick;                 // 4.0.0: a take window's tempo map (its own outputs; in the talkback pair at the Click box's level)

    void prepare (double sampleRate, int maxBlock)
    {
        pipe.prepare (sampleRate); click.prepare (sampleRate); mapClick.prepare (sampleRate);
        bufMap.assign ((size_t) juce::jmax (1, maxBlock), 0.0f);
        bufPipe.assign ((size_t) juce::jmax (1, maxBlock), 0.0f); bufClick.assign ((size_t) juce::jmax (1, maxBlock), 0.0f); bufTb.assign ((size_t) juce::jmax (1, maxBlock), 0.0f);
    }
    /** The outputs (0-based driver output channels) each source goes to. */
    void setPipeOutputs (const std::vector<int>& outs) noexcept  { setMask (pipeTo, outs); }
    void setClickOutputs (const std::vector<int>& outs) noexcept { setMask (clickTo, outs); }
    void setMapClickOutputs (const std::vector<int>& outs) noexcept { setMask (mapTo, outs); }
    void setMapClickToTalkback (bool on) noexcept { mapTb.store (on, std::memory_order_relaxed); }
    bool pipeGoesTo (int ch) const noexcept  { return juce::isPositiveAndBelow (ch, kMaxInputs) && pipeTo[(size_t) ch].load (std::memory_order_relaxed); }
    bool clickGoesTo (int ch) const noexcept { return juce::isPositiveAndBelow (ch, kMaxInputs) && clickTo[(size_t) ch].load (std::memory_order_relaxed); }

    /** Each source's To talkback button (its window): it also goes to the talkback pair - whatever Plays to says (3.1.0) - at its own level there, the
        stage speaker mixer's Click and Pitch pipe boxes (3.1.1: two boxes, not one). Message thread. */
    void setPipeToTalkback (bool on) noexcept  { pipeTb.store (on, std::memory_order_relaxed); }
    void setClickToTalkback (bool on) noexcept { clickTb.store (on, std::memory_order_relaxed); }
    /** The two levels in the talkback pair (linear gains: the Pitch pipe box and the Click box). Message thread. */
    void setTalkbackLevels (float pipeGain, float clickGain) noexcept { pipeTbGain.store (pipeGain, std::memory_order_relaxed); clickTbGain.store (clickGain, std::memory_order_relaxed); }

    /** Audio thread, once a block, before the outputs are filled: makes this block of both sources (talkbackMix and addToOutputs then use it). */
    void render (int n) noexcept
    {
        made = n > 0 && n <= (int) bufPipe.size() ? n : 0;                  // (a block longer than prepared for: silence, as always)
        pipeMade  = made > 0 && pipe.render (bufPipe.data(), n);
        clickMade = made > 0 && click.render (bufClick.data(), n);
        mapMade   = made > 0 && mapClick.render (bufMap.data(), n);
    }
    /** Audio thread, after render(): what the talkback pair gets this block - the sources whose To talkback button is on, each at its own level, mixed
        (mono) - or nullptr when that is silence. A button switched on or off, or a level moved, glides over the block, so it never clicks. */
    const float* talkbackMix (int n) noexcept
    {
        const float pT = pipeTb.load (std::memory_order_relaxed) ? pipeTbGain.load (std::memory_order_relaxed) : 0.0f;
        const float cT = clickTb.load (std::memory_order_relaxed) ? clickTbGain.load (std::memory_order_relaxed) : 0.0f;
        const float mT = mapTb.load (std::memory_order_relaxed) ? clickTbGain.load (std::memory_order_relaxed) : 0.0f;       // (the tempo map's click: at the Click box's level)
        const bool usePipe = pipeMade && (pT > 0.0f || tbPrevPipe > 0.0f), useClick = clickMade && (cT > 0.0f || tbPrevClick > 0.0f), useMap = mapMade && (mT > 0.0f || tbPrevMap > 0.0f);
        const float p0 = tbPrevPipe, c0 = tbPrevClick, m0 = tbPrevMap;
        tbPrevPipe = pT; tbPrevClick = cT; tbPrevMap = mT;
        if ((! usePipe && ! useClick && ! useMap) || made != n) return nullptr;
        juce::FloatVectorOperations::clear (bufTb.data(), n);
        auto addRamp = [this, n] (const float* src, float a0, float a1)
        {
            if (a0 == a1) { juce::FloatVectorOperations::addWithMultiply (bufTb.data(), src, a0, n); return; }
            const float st = (a1 - a0) / (float) n;
            for (int i = 0; i < n; ++i) bufTb[(size_t) i] += src[i] * (a0 + st * (float) (i + 1));
        };
        if (usePipe)  addRamp (bufPipe.data(), p0, pT);
        if (useClick) addRamp (bufClick.data(), c0, cT);
        if (useMap)   addRamp (bufMap.data(), m0, mT);
        return bufTb.data();
    }
    /** Audio thread, after everything else: adds the block render() made to the outputs chosen for each source (Plays to). */
    void addToOutputs (float* const* out, int numOut, int n) noexcept
    {
        if (made != n) return;
        if (pipeMade)
            for (int c = 0; c < numOut && c < kMaxInputs; ++c)
                if (out[c] != nullptr && pipeTo[(size_t) c].load (std::memory_order_relaxed)) juce::FloatVectorOperations::add (out[c], bufPipe.data(), n);
        if (clickMade)
            for (int c = 0; c < numOut && c < kMaxInputs; ++c)
                if (out[c] != nullptr && clickTo[(size_t) c].load (std::memory_order_relaxed)) juce::FloatVectorOperations::add (out[c], bufClick.data(), n);
        if (mapMade)
            for (int c = 0; c < numOut && c < kMaxInputs; ++c)
                if (out[c] != nullptr && mapTo[(size_t) c].load (std::memory_order_relaxed)) juce::FloatVectorOperations::add (out[c], bufMap.data(), n);
    }
    /** Audio thread: both sources onto their outputs in one go (render, then addToOutputs) - for anything that has no talkback pair to feed. */
    void process (float* const* out, int numOut, int n) noexcept { render (n); addToOutputs (out, numOut, n); }

private:
    static void setMask (std::array<std::atomic<bool>, kMaxInputs>& m, const std::vector<int>& outs) noexcept
    {
        bool want[kMaxInputs] = {};
        for (int o : outs) if (juce::isPositiveAndBelow (o, kMaxInputs)) want[o] = true;
        for (int c = 0; c < kMaxInputs; ++c) m[(size_t) c].store (want[c], std::memory_order_relaxed);
    }
    std::array<std::atomic<bool>, kMaxInputs> pipeTo {}, clickTo {}, mapTo {};
    std::atomic<bool> pipeTb { false }, clickTb { false }, mapTb { false };
    std::atomic<float> pipeTbGain { 1.0f }, clickTbGain { 1.0f };
    std::vector<float> bufPipe, bufClick, bufMap, bufTb;
    int made = 0; bool pipeMade = false, clickMade = false, mapMade = false;          // audio thread: what render() made this block
    float tbPrevPipe = 0.0f, tbPrevClick = 0.0f, tbPrevMap = 0.0f;                      // audio thread: last block's talkback gains (button x level: a change glides over a block)
};
} // namespace td
