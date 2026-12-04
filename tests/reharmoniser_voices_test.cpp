// Re-HarmoniSer: tests that need no files. Synthetic voices stand in for a choir.
//   - the timecode detector: finds an LTC-like channel, and does not take singing for it
//   - measuring a boxed note beside a louder voice: the line is the boxed voice's, and the neighbour is found
//   - retuning it (30 cents down, away from the voice beside it, so the levels can be told apart): the note lands where it was told to, the old pitch is gone, and the voice beside it keeps its sound
//   - 3.87.0, Section ReFinement: the voices found on a note are named by the channel each stands out on, a trial move says what a move leaves behind (and
//     the real move leaves what the trial said), and the rules for what the ticked voices are moved to
//   - 3.88.0: a moved voice keeps its loudness wobble (the fit's window is as short as keeping the voices apart allows, overtone by overtone); a voice with
//     a track of its own is followed there, quick dips of its pitch and all; "Wobble" makes its pitch wobble straighter or wider; "How far" stops it short
//   - 3.89.0: a voice that comes in during the note and climbs: nothing is taken out before it sounds, its entry is brought to the target with the rest (Drift),
//     the next note's overtones are left alone after it has stopped, and with no Drift given the move is 3.88.0's
//   - 3.90.0: on a track where the moved voice is heard alone its own sound is shifted, not fitted: as loud after the move as before, at every moment
// Build and run with tools/reharmoniser-check.sh (or: g++ -std=c++17 -O2 -pthread tests/reharmoniser_voices_test.cpp src/reharmoniser/Engine.cpp src/reharmoniser/Dsp.cpp).
#include "../src/reharmoniser/Engine.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
using namespace rehar;

static int failures = 0;
static void expect (const char* what, bool ok, double value, const char* unit = "")
{
    if (! ok) ++failures;
    std::printf ("%-62s %9.3f %-3s %s\n", what, value, unit, ok ? "ok" : "FAIL");
}

struct Lcg { unsigned s = 12345u; double next() { s = s * 1664525u + 1013904223u; return (double) (s >> 8) / 16777216.0 - 0.5; } };

static const int kSr = 48000;

/** One sung voice: pitch in cents from f_ref (a slow drift and a vibrato), ten overtones falling away as 1/h. */
struct Voice { double cents0, vibCents, vibHz, phase; double level; };
static Vec voiceCents (const Voice& v, size_t n, double moveCents = 0.0)
{
    Vec c (n);
    for (size_t i = 0; i < n; ++i) { const double t = (double) i / kSr; c[i] = v.cents0 + moveCents + v.vibCents * std::sin (2.0 * kPi * v.vibHz * t + v.phase) + 3.0 * std::sin (2.0 * kPi * 0.7 * t + 2.0 * v.phase); }
    return c;
}
static Vec voiceHz (const Vec& cents, double fRef) { Vec f (cents.size()); for (size_t i = 0; i < f.size(); ++i) f[i] = fRef * std::pow (2.0, cents[i] / 1200.0); return f; }
static void addVoice (Block& b, const Vec& f, double level, const double* chanGain)
{
    double ph = 0.0;
    for (size_t i = 0; i < f.size(); ++i)
    {
        ph += 2.0 * kPi * f[i] / kSr;
        double s = 0; for (int h = 1; h <= 10; ++h) s += std::sin ((double) h * ph) / (double) h;
        for (size_t c = 0; c < b.size(); ++c) b[c][i] += (float) (level * chanGain[c] * s);
    }
}
/** Phase-blind energy of the overtones 1..6 of a line, in a narrow band, over all channels, between samples a and b. */
static double lineEnergy (const Block& b, const Vec& f, size_t a, size_t e, double bw = 8.0)
{
    const size_t n = e - a; Vec ff (f.begin() + (long) a, f.begin() + (long) e);
    double ph = 0; Vec phi (n); for (size_t i = 0; i < n; ++i) { ph += 2.0 * kPi * ff[i] / kSr; phi[i] = ph; }
    double tot = 0;
    for (int h = 1; h <= 6; ++h)
        for (size_t c = 0; c < b.size(); ++c)
        {
            CVec z (n); for (size_t i = 0; i < n; ++i) z[i] = (double) b[c][a + i] * std::polar (1.0, -(double) h * phi[i]);
            const CVec lp = lowpassGaussian (z, kSr, bw * h);
            for (size_t i = 0; i < n; ++i) tot += std::norm (lp[i]);
        }
    return tot;
}
static double db (double ratio) { return 10.0 * std::log10 (ratio + 1e-30); }

int main()
{
    // ------------------------------------------------------------------ the timecode detector
    {
        const size_t n = (size_t) (4 * kSr);
        std::vector<float> ltc (n), voice (n), quiet (n, 0.0f), noise (n);
        // biphase-mark-like: a bit every 24 samples (2000 bits/s), a flip at every bit start and in the middle of a 1; then softened like a recorded signal
        { Lcg r; double lvl = 0.35; int cnt = 0; for (size_t i = 0; i < n; ++i) { if (i % 24 == 0) { lvl = -lvl; cnt = r.next() > 0 ? 1 : 0; } if (cnt && i % 24 == 12) lvl = -lvl; ltc[i] = (float) lvl; }
          for (int pass = 0; pass < 3; ++pass) { for (size_t i = 1; i < n; ++i) ltc[i] = 0.5f * ltc[i] + 0.5f * ltc[i - 1]; }
          for (auto& v : ltc) v *= 1.5f; }
        { Voice v { 0, 15, 5.5, 0.3, 0.1 }; Block b (1, std::vector<float> (n, 0.0f)); const double g = 1.0; addVoice (b, voiceHz (voiceCents (v, n), 600.0), 0.1, &g); voice = b[0];
          for (size_t i = 0; i < n; ++i) voice[i] *= (float) (0.55 + 0.45 * std::sin (2.0 * kPi * 0.4 * (double) i / kSr)); }                      // phrasing: the level moves
        { Lcg r; for (size_t i = 0; i < n; ++i) noise[i] = (float) (0.2 * r.next()); }
        expect ("timecode channel is recognised", looksLikeTimecode ({ ltc.data(), n }, kSr), 1);
        expect ("singing is not taken for timecode", ! looksLikeTimecode ({ voice.data(), n }, kSr), 0);
        expect ("noise is not taken for timecode", ! looksLikeTimecode ({ noise.data(), n }, kSr), 0);
        expect ("silence is not taken for timecode", ! looksLikeTimecode ({ quiet.data(), n }, kSr), 0);
        expect ("under a second is not judged", ! looksLikeTimecode ({ ltc.data(), (size_t) (kSr / 2) }, kSr), 0);
    }

    // ------------------------------------------------------------------ 3.80.0: measuring at a lower rate
    {
        // the rate a note is measured at: the lowest half / quarter / eighth that holds its eighth overtone (and a voice 110 cents above it)
        expect ("C5 at 96 kHz is measured at 12 kHz", measuringDivisor (96000, 556.0) == 8, measuringDivisor (96000, 556.0));
        expect ("C5 at 48 kHz is measured at 12 kHz", measuringDivisor (48000, 556.0) == 4, measuringDivisor (48000, 556.0));
        expect ("C6 at 96 kHz is measured at 24 kHz", measuringDivisor (96000, 1110.0) == 4, measuringDivisor (96000, 1110.0));
        expect ("a 4 kHz note keeps the full rate", measuringDivisor (96000, 4000.0) == 1, measuringDivisor (96000, 4000.0));
        expect ("never under 11 kHz", measuringDivisor (44100, 100.0) == 4, measuringDivisor (44100, 100.0));
        // the filter's values at every 120th sample are the full filter's (the padding differs: the last places only)
        Lcg r; const size_t L = 48000 * 2 + 137; CVec z (L);
        for (size_t i = 0; i < L; ++i) z[i] = cplx (r.next(), r.next()) + std::polar (0.7, 2.0 * kPi * 9.0 * (double) i / 48000.0);
        const CVec full = lowpassGaussian (z, 48000.0, 40.0), part = lowpassGaussianAt (z, 48000.0, 40.0, 120);
        double worst = 0.0, big = 0.0; for (size_t k = 0; k < part.size(); ++k) { worst = std::max (worst, std::abs (part[k] - full[k * 120])); big = std::max (big, std::abs (full[k * 120])); }
        expect ("every 120th value: as many as there are", part.size() == (L + 119) / 120, (double) part.size());
        expect ("every 120th value of the filter is the same (relative)", worst / big < 1.0e-9, worst / big * 1.0e9, "e-9");
        // the sharp decimator: a tone at 0.44 of the new rate keeps its level and its place in time; one just above the new half-rate is gone
        const int down = 8; const double newSr = 96000.0 / down; const size_t n = 96000;
        std::vector<float> in (n), hi (n), out, outHi;
        const double fIn = 0.44 * newSr, fAbove = 0.52 * newSr;
        for (size_t i = 0; i < n; ++i) { in[i] = (float) std::sin (2.0 * kPi * fIn * (double) i / 96000.0); hi[i] = (float) std::sin (2.0 * kPi * fAbove * (double) i / 96000.0); }
        decimateSharp (in.data(), n, down, out); decimateSharp (hi.data(), n, down, outHi);
        double err = 0.0, left = 0.0;
        for (size_t k = 600; k + 600 < out.size(); ++k) { err = std::max (err, std::abs ((double) out[k] - std::sin (2.0 * kPi * fIn * (double) (k * down) / 96000.0))); left = std::max (left, std::abs ((double) outHi[k])); }
        expect ("decimated: a tone at 0.44 of the new rate is where it was", err < 2.0e-3, err * 1000.0, "e-3");
        expect ("decimated: a tone above the new half-rate is gone", 20.0 * std::log10 (left + 1e-30) < -80.0, 20.0 * std::log10 (left + 1e-30), "dB");
    }

    // ------------------------------------------------------------------ a boxed note beside a louder voice
    const double fRef = 600.0;
    const size_t n = (size_t) (3.4 * kSr);
    const double t0 = 0.7, t1 = 2.7;
    const Voice target { -30.0, 12.0, 5.5, 0.4, 1.0 }, neigh { 4.0, 8.0, 6.1, 1.9, 1.7 };      // the neighbour is louder and 34 cents above the boxed voice
    const double cg[3] = { 1.0, 0.8, 0.6 };
    const double moveCents = -30.0;                                  // down, away from the voice beside it (so the level at the new pitch is its own)
    const Vec cT = voiceCents (target, n), cN = voiceCents (neigh, n), cTnew = voiceCents (target, n, moveCents);
    const Vec fT = voiceHz (cT, fRef), fN = voiceHz (cN, fRef), fTnew = voiceHz (cTnew, fRef);
    Block mix (3, std::vector<float> (n, 0.0f)), ideal (3, std::vector<float> (n, 0.0f)), nbOnly (3, std::vector<float> (n, 0.0f));
    addVoice (mix, fT, target.level, cg); addVoice (mix, fN, neigh.level, cg);
    addVoice (ideal, fTnew, target.level, cg); addVoice (ideal, fN, neigh.level, cg);
    addVoice (nbOnly, fN, neigh.level, cg);
    { Lcg r; for (auto& ch : mix) for (auto& v : ch) v += (float) (0.004 * r.next()); }

    const double fLo = fRef * std::pow (2.0, -90.0 / 1200.0), fHi = fRef * std::pow (2.0, 30.0 / 1200.0);       // a box round the boxed voice (it is not centred on it)
    const double s0 = 0.0;
    const Tracking tk = trackingInputs (spansOf (mix), kSr, fLo, fHi);
    std::vector<Span> chans; for (int c : tk.channels) chans.push_back ({ mix[(size_t) c].data(), mix[(size_t) c].size() });
    const NoteMeasure m = measureNote (chans, tk.weights, kSr, s0, t0, t1, fLo, fHi);

    double rms = 0; size_t cnt = 0;
    for (size_t k = 0; k < m.ts.size(); ++k) { if (m.ts[k] < t0 + 0.25 || m.ts[k] > t1 - 0.25) continue; const size_t i = (size_t) (m.ts[k] * kSr); const double e = 1200.0 * std::log2 (m.f0[k] / fT[i]); rms += e * e; ++cnt; }
    rms = std::sqrt (rms / (double) std::max<size_t> (1, cnt));
    expect ("the boxed voice's line follows it (rms error)", rms < 3.0, rms, "c");

    expect ("the voice beside it is found", ! m.nb.empty(), (double) m.nb.size());
    if (! m.nb.empty())
    {
        double bestRms = 1e9;
        for (auto& line : m.nb)
        {
            double r2 = 0; size_t k2 = 0;
            for (size_t k = 0; k < m.ts.size(); ++k) { if (m.ts[k] < t0 + 0.25 || m.ts[k] > t1 - 0.25) continue; const size_t i = (size_t) (m.ts[k] * kSr); const double e = 1200.0 * std::log2 (line[k] / fN[i]); r2 += e * e; ++k2; }
            bestRms = std::min (bestRms, std::sqrt (r2 / (double) std::max<size_t> (1, k2)));
        }
        expect ("its line follows it (rms error)", bestRms < 4.0, bestRms, "c");
    }

    // ------------------------------------------------------------------ retune: the boxed note up 30 cents; the neighbour must keep its sound
    Params p; p.a4 = 440.0; p.move = moveCents; p.snap = 0.0; p.ease = 0.0;
    const Plan pl = planCurve (m.ts, m.f0, p, 74);
    const double ta = m.ts.front() - 0.45, tb = m.ts.back() + p.hold + p.fadeOut + 0.3;
    const size_t i0 = (size_t) std::max (0.0, ta * kSr), i1 = std::min (n, (size_t) (tb * kSr));
    auto cut = [&] (const Block& b) { Block o (b.size()); for (size_t c = 0; c < b.size(); ++c) o[c].assign (b[c].begin() + (long) i0, b[c].begin() + (long) i1); return o; };
    auto run = [&] (const std::vector<Vec>& nb, bool lone) { Params q = p; q.lone = lone; Block done = retuneSegment (cut (mix), kSr, (double) i0 / kSr, m.ts, m.f0, pl.off, q, {}, nb); Block full = mix; for (size_t c = 0; c < full.size(); ++c) std::copy (done[c].begin(), done[c].end(), full[c].begin() + (long) i0); return full; };
    const Block withNb = run (m.nb, true), without = run ({}, true), withoutNarrow = run ({}, false);
    const size_t a = (size_t) ((t0 + 0.3) * kSr), e = (size_t) ((t1 - 0.3) * kSr);
    for (int pass = 0; pass < 3; ++pass)
    {
        const Block& out = pass == 0 ? withNb : pass == 1 ? without : withoutNarrow;
        const double landing = db (lineEnergy (out, fTnew, a, e) / lineEnergy (ideal, fTnew, a, e));
        const double ghost = db (lineEnergy (out, fT, a, e) / lineEnergy (mix, fT, a, e));
        const double nbMove = db (lineEnergy (out, fN, a, e) / lineEnergy (mix, fN, a, e));
        std::printf ("  %s: landing %+.2f dB, old pitch left %+.1f dB, neighbour %+.2f dB\n", pass == 0 ? "neighbour found: fitted together" : pass == 1 ? "neighbour missed, lone bands (as wide as the wobble)" : "neighbour missed, narrow Gaussian bands (2.56)", landing, ghost, nbMove);
        if (pass == 0)
        {
            expect ("retuned note lands at the new pitch (level error)", std::abs (landing) < 1.0, landing, "dB");
            expect ("the old pitch is gone from it", ghost < -12.0, ghost, "dB");
            expect ("the voice beside it is left as it was", std::abs (nbMove) < 0.5, nbMove, "dB");
        }
    }

    // ------------------------------------------------------------------ a voice on its own in a room: the ring-out must move with it, nothing left at the old pitch
    {
        // the room: what the voice sang up to 0.4 s ago rings on (a hundred delayed, decaying copies), so the room's sound is spread over the whole vibrato
        const size_t n2 = (size_t) (3.4 * kSr);
        const Voice lone { 30.0, 22.0, 5.8, 0.2, 1.0 };                  // 30 cents sharp, a big vibrato
        const Vec cL = voiceCents (lone, n2), cLnew = voiceCents (lone, n2, -30.0);
        const Vec fL = voiceHz (cL, fRef), fLnew = voiceHz (cLnew, fRef);
        Block dry (3, std::vector<float> (n2, 0.0f)), dryNew (3, std::vector<float> (n2, 0.0f));
        addVoice (dry, fL, lone.level, cg); addVoice (dryNew, fLnew, lone.level, cg);
        auto withRoom = [&] (const Block& d)
        {
            Block o = d; Lcg r;
            for (size_t c = 0; c < o.size(); ++c)
                for (int k = 0; k < 100; ++k)
                {
                    const size_t delay = (size_t) ((0.01 + 0.39 * (r.next() + 0.5)) * kSr); const double gain = 0.12 * (r.next() + 0.5) * std::exp (-3.0 * (double) delay / (0.4 * kSr));
                    for (size_t i = delay; i < n2; ++i) o[c][i] += (float) (gain * d[c][i - delay]);
                }
            for (auto& ch : o) for (auto& v : ch) v += (float) (0.003 * r.next());
            return o;
        };
        const Block room = withRoom (dry), roomIdeal = withRoom (dryNew);
        const double lo2 = fRef * std::pow (2.0, -40.0 / 1200.0), hi2 = fRef * std::pow (2.0, 90.0 / 1200.0);
        const Tracking tk2 = trackingInputs (spansOf (room), kSr, lo2, hi2);
        std::vector<Span> ch2; for (int c : tk2.channels) ch2.push_back ({ room[(size_t) c].data(), room[(size_t) c].size() });
        const NoteMeasure m2 = measureNote (ch2, tk2.weights, kSr, 0.0, t0, t1, lo2, hi2);
        expect ("a voice on its own: no other voice is found beside it", m2.nb.empty(), (double) m2.nb.size());
        Params p2; p2.a4 = 440.0; p2.move = -30.0; p2.snap = 0.0; p2.ease = 0.0;
        const Plan pl2 = planCurve (m2.ts, m2.f0, p2, 74);
        const double ta2 = m2.ts.front() - 0.45, tb2 = m2.ts.back() + p2.hold + p2.fadeOut + p2.tailMax + 0.3;
        const size_t j0 = (size_t) std::max (0.0, ta2 * kSr), j1 = std::min (n2, (size_t) (tb2 * kSr));
        auto run2 = [&] (bool loneBands)
        {
            Params q = p2; q.lone = loneBands;
            Block seg (room.size()); for (size_t c = 0; c < seg.size(); ++c) seg[c].assign (room[c].begin() + (long) j0, room[c].begin() + (long) j1);
            Block done = retuneSegment (seg, kSr, (double) j0 / kSr, m2.ts, m2.f0, pl2.off, q);
            Block full = room; for (size_t c = 0; c < full.size(); ++c) std::copy (done[c].begin(), done[c].end(), full[c].begin() + (long) j0); return full;
        };
        const Block wide = run2 (true), narrow = run2 (false);
        const size_t a2 = (size_t) ((t0 + 0.3) * kSr), e2 = (size_t) ((t1 - 0.3) * kSr);
        double ghostWide = 0, ghostNarrow = 0;
        for (int pass = 0; pass < 2; ++pass)
        {
            const Block& out = pass == 0 ? wide : narrow;
            const double landing = db (lineEnergy (out, fLnew, a2, e2) / lineEnergy (roomIdeal, fLnew, a2, e2));
            const double ghost = db (lineEnergy (out, fL, a2, e2) / lineEnergy (room, fL, a2, e2));
            // the room's sound round the old pitch (+-45 cents, all of it) against what an in-tune voice would have left there
            const double spread = db (lineEnergy (out, fL, a2, e2, 0.045 * fRef) / lineEnergy (roomIdeal, fL, a2, e2, 0.045 * fRef));
            std::printf ("  %s: landing %+.2f dB, old pitch left %+.1f dB, room round the old pitch vs ideal %+.1f dB\n", pass == 0 ? "flat bands as wide as the wobble" : "narrow Gaussian bands (2.56)", landing, ghost, spread);
            if (pass == 0) { ghostWide = ghost; expect ("lone voice: lands at the new pitch (level error)", std::abs (landing) < 2.0, landing, "dB"); expect ("lone voice: the old pitch is gone", ghost < -18.0, ghost, "dB"); expect ("lone voice: the room round the old pitch is as an in-tune voice leaves it", std::abs (spread) < 3.0, spread, "dB"); }
            else ghostNarrow = ghost;
        }
        expect ("lone voice: the wide bands leave far less of the old pitch than the narrow ones", ghostWide < ghostNarrow - 6.0, ghostWide - ghostNarrow, "dB");
    }

    // ------------------------------------------------------------------ "One voice only" (2.64)
    {
        // on the two-voice mix: nothing is looked for beside the note, and a line handed in anyway is not kept apart
        const NoteMeasure m1 = measureNote (chans, tk.weights, kSr, s0, t0, t1, fLo, fHi, {}, 20.0, false);
        expect ("one voice only: nothing is looked for beside the note", m1.nb.empty(), (double) m1.nb.size());
        Params q = p; q.oneVoice = true;
        const Block a1 = retuneSegment (cut (mix), kSr, (double) i0 / kSr, m.ts, m.f0, pl.off, q, {}, m.nb);
        const Block b1 = retuneSegment (cut (mix), kSr, (double) i0 / kSr, m.ts, m.f0, pl.off, q, {}, {});
        bool same = true; for (size_t c = 0; c < a1.size() && same; ++c) same = a1[c] == b1[c];
        expect ("one voice only: a line found beside it is not kept apart", same, same ? 1.0 : 0.0);

        // a voice with a strong upper spectrum (24 overtones): ALL of them must move, not only the first ten (the upper ones left at the old pitch sound like a second
        // singer a little off the first)
        const double fR = 300.0; const size_t n3 = (size_t) (3.0 * kSr);
        const Voice v3 { 30.0, 15.0, 5.5, 0.7, 1.0 };
        const Vec c3 = voiceCents (v3, n3), c3new = voiceCents (v3, n3, -30.0);
        const Vec f3 = voiceHz (c3, fR), f3new = voiceHz (c3new, fR);
        auto addRich = [&] (Block& b, const Vec& f)
        {
            double ph = 0.0;
            for (size_t i = 0; i < f.size(); ++i)
            {
                ph += 2.0 * kPi * f[i] / kSr;
                double sm = 0; for (int h = 1; h <= 24; ++h) sm += std::sin ((double) h * ph) / std::pow ((double) h, 0.7);
                for (size_t c = 0; c < b.size(); ++c) b[c][i] += (float) (0.3 * cg[c] * sm);
            }
        };
        Block rich (2, std::vector<float> (n3, 0.0f)); addRich (rich, f3);
        { Lcg r; for (auto& ch : rich) for (auto& v : ch) v += (float) (0.002 * r.next()); }
        const double lo3 = fR * std::pow (2.0, -40.0 / 1200.0), hi3 = fR * std::pow (2.0, 90.0 / 1200.0);
        const Tracking tk3 = trackingInputs (spansOf (rich), kSr, lo3, hi3);
        std::vector<Span> ch3; for (int c : tk3.channels) ch3.push_back ({ rich[(size_t) c].data(), rich[(size_t) c].size() });
        const NoteMeasure m3 = measureNote (ch3, tk3.weights, kSr, 0.0, 0.6, 2.4, lo3, hi3, {}, 20.0, false);
        Params p3; p3.a4 = 440.0; p3.move = -30.0; p3.snap = 0.0; p3.ease = 0.0; p3.oneVoice = true;
        const Plan pl3 = planCurve (m3.ts, m3.f0, p3, 62);
        // the energy of overtones hA..hB along a line, in a band 20 Hz wide whatever the overtone (the old and new lines are 50-90 Hz apart up there)
        auto upper = [&] (const Block& b, const Vec& f, size_t a, size_t e, int hA, int hB)
        {
            const size_t len = e - a; double ph = 0; Vec phi (len); for (size_t i = 0; i < len; ++i) { ph += 2.0 * kPi * f[a + i] / kSr; phi[i] = ph; }
            double tot = 0;
            for (int h = hA; h <= hB; ++h) for (size_t c = 0; c < b.size(); ++c)
            {
                CVec z (len); for (size_t i = 0; i < len; ++i) z[i] = (double) b[c][a + i] * std::polar (1.0, -(double) h * phi[i]);
                const CVec lp = lowpassGaussian (z, kSr, 20.0); for (size_t i = 0; i < len; ++i) tot += std::norm (lp[i]);
            }
            return tot;
        };
        const size_t a3 = (size_t) (0.9 * kSr), e3 = (size_t) (2.1 * kSr);
        auto run3 = [&] (double topHz)
        {
            Params q3 = p3; q3.loneTopHz = topHz;
            return retuneSegment (rich, kSr, 0.0, m3.ts, m3.f0, pl3.off, q3);
        };
        const Block all = run3 (8000.0), ten = run3 (0.0);
        const double ghostAll = db (upper (all, f3, a3, e3, 12, 22) / upper (rich, f3, a3, e3, 12, 22));
        const double ghostTen = db (upper (ten, f3, a3, e3, 12, 22) / upper (rich, f3, a3, e3, 12, 22));
        Block rich3new (2, std::vector<float> (n3, 0.0f)); addRich (rich3new, f3new);
        const double landAll = db (upper (all, f3new, a3, e3, 12, 22) / upper (rich3new, f3new, a3, e3, 12, 22));
        std::printf ("  overtones 12-22 at the old pitch: %+.1f dB moving them all, %+.1f dB moving only the first ten; landing %+.2f dB\n", ghostAll, ghostTen, landAll);
        expect ("one voice only: the upper overtones leave the old pitch", ghostAll < -15.0, ghostAll, "dB");
        expect ("one voice only: and land at the new pitch (level error)", std::abs (landAll) < 2.0, landAll, "dB");
        expect ("(with only the first ten moved they stayed behind)", ghostTen > -3.0, ghostTen, "dB");
    }
    // ------------------------------------------------------------------ a note struck under the voice (2.91)
    {
        // A piano note is struck inside the box, an octave below the voice: its 2nd, 4th, 6th ... overtones lie on the voice's 1st, 2nd, 3rd ..., 20 cents below it, and are louder
        // than the voice's. The line of the boxed voice used to be taken by them (the steady sound had no one to compare with: no voice was found beside it, the line
        // stayed on the piano all through the note, and the piano's overtones were moved with it). The window before the strike stops 0.6 s ahead of it: a measuring
        // window reaches that far, and the strike is in it.
        const double fV = 600.0, fP = 300.0;
        const size_t n4 = (size_t) (4.4 * kSr);
        const double t0b = 0.7, t1b = 3.8, tOn = 2.0;
        const Voice sop { 20.0, 10.0, 5.5, 0.9, 1.0 };
        const Vec cS = voiceCents (sop, n4), cSnew = voiceCents (sop, n4, 35.0);
        const Vec fS = voiceHz (cS, fV), fSnew = voiceHz (cSnew, fV);
        const double gv[3] = { 1.0, 0.8, 0.6 }, gp[3] = { 0.5, 0.8, 1.2 };
        auto addPiano = [&] (Block& b)
        {
            for (size_t i = (size_t) (tOn * kSr); i < n4; ++i)
            {
                const double t = (double) i / kSr - tOn, env = std::min (1.0, t / 0.005) * std::exp (-t / 0.9);
                double sm = 0; for (int h = 1; h <= 16; ++h) sm += std::sin (2.0 * kPi * fP * (double) h * (double) i / kSr) * (h % 2 == 0 ? 2.4 : 1.0) / (double) h;
                for (size_t c = 0; c < b.size(); ++c) b[c][i] += (float) (2.0 * gp[c] * env * sm);
            }
        };
        Block mixP (3, std::vector<float> (n4, 0.0f)), idealP (3, std::vector<float> (n4, 0.0f));
        addVoice (mixP, fS, 1.0, gv); addPiano (mixP);
        addVoice (idealP, fSnew, 1.0, gv); addPiano (idealP);
        { Lcg r; for (auto& ch : mixP) for (auto& v : ch) v += (float) (0.004 * r.next()); }
        const double loP = fV * std::pow (2.0, -35.0 / 1200.0), hiP = fV * std::pow (2.0, 85.0 / 1200.0);        // a box round the voice
        const Tracking tkP = trackingInputs (spansOf (mixP), kSr, loP, hiP);
        std::vector<Span> chP; for (int c : tkP.channels) chP.push_back ({ mixP[(size_t) c].data(), mixP[(size_t) c].size() });
        const NoteMeasure mP = measureNote (chP, tkP.weights, kSr, 0.0, t0b, t1b, loP, hiP);
        auto rmsOver = [&] (double ta, double tb)
        {
            double r2 = 0; size_t k2 = 0;
            for (size_t k = 0; k < mP.ts.size(); ++k) { if (mP.ts[k] < ta || mP.ts[k] > tb) continue; const size_t i = (size_t) (mP.ts[k] * kSr); const double e = 1200.0 * std::log2 (mP.f0[k] / fS[i]); r2 += e * e; ++k2; }
            return std::sqrt (r2 / (double) std::max<size_t> (1, k2));
        };
        const double rmsBefore = rmsOver (t0b + 0.25, tOn - 0.6), rmsDuring = rmsOver (tOn + 0.05, tOn + 1.2), rmsAfter = rmsOver (tOn + 1.3, t1b - 0.25);
        std::printf ("  the voice's line against the truth: before the strike %.1f c, while the piano is loud %.1f c, after %.1f c; %zu sound(s) kept apart\n", rmsBefore, rmsDuring, rmsAfter, mP.nb.size());
        expect ("struck note: the line follows the voice before the strike (rms error)", rmsBefore < 3.0, rmsBefore, "c");
        expect ("struck note: and while the piano is loudest (the line is not taken by it)", rmsDuring < 3.0, rmsDuring, "c");
        expect ("struck note: and after it", rmsAfter < 3.0, rmsAfter, "c");
        expect ("struck note: the piano is found beside the voice", ! mP.nb.empty(), (double) mP.nb.size());
        // the retune, with the piano handed in as a sound that is there from the strike on (as a measure that finds it only for a part of the note hands it in), as a sound
        // there all through the note, and not found at all
        Params pP; pP.a4 = 440.0; pP.move = 35.0; pP.snap = 0.0; pP.ease = 0.0;
        const Plan plP = planCurve (mP.ts, mP.f0, pP, 74);
        const double taP = mP.ts.front() - 0.45, tbP = mP.ts.back() + pP.hold + pP.fadeOut + 0.3;
        const size_t j0 = (size_t) std::max (0.0, taP * kSr), j1 = std::min (n4, (size_t) (tbP * kSr));
        Block segP (3); for (size_t c = 0; c < 3; ++c) segP[c].assign (mixP[c].begin() + (long) j0, mixP[c].begin() + (long) j1);
        const Vec fPiano (n4, fP);
        Vec lineP (mP.ts.size (), fP), actP (mP.ts.size (), 0.0);                                   // the piano's line on the grid of the note, and when it sounds
        for (size_t k = 0; k < mP.ts.size(); ++k) actP[k] = std::min (1.0, std::max (0.0, (mP.ts[k] - (tOn - 0.05)) / 0.1));
        auto runP = [&] (const std::vector<Vec>& nb, const std::vector<Vec>& act)
        {
            const Block done = retuneSegment (segP, kSr, (double) j0 / kSr, mP.ts, mP.f0, plP.off, pP, {}, nb, act);
            Block out = mixP; for (size_t c = 0; c < 3; ++c) std::copy (done[c].begin(), done[c].end(), out[c].begin() + (long) j0); return out;
        };
        const size_t aE = (size_t) (1.0 * kSr), eE = (size_t) (1.8 * kSr), aP = (size_t) ((tOn + 0.15) * kSr), eP = (size_t) ((tOn + 1.2) * kSr);
        for (int pass = 0; pass < 3; ++pass)
        {
            const Block out = pass == 0 ? runP ({ lineP }, { actP }) : pass == 1 ? runP ({ lineP }, {}) : runP ({}, {});
            const double earlyLanding = db (lineEnergy (out, fSnew, aE, eE) / lineEnergy (idealP, fSnew, aE, eE));
            const double landing = db (lineEnergy (out, fSnew, aP, eP) / lineEnergy (idealP, fSnew, aP, eP));
            const double ghost = db (lineEnergy (out, fS, aP, eP) / lineEnergy (mixP, fS, aP, eP));
            const double pianoMoved = db (lineEnergy (out, fPiano, aP, eP, 3.0) / lineEnergy (idealP, fPiano, aP, eP, 3.0));
            std::printf ("  %s: voice lands %+.2f dB before the strike, %+.2f dB after it; old pitch left %+.1f dB; the piano's overtones %+.2f dB\n",
                         pass == 0 ? "piano kept apart from its strike on" : pass == 1 ? "piano kept apart all through the note" : "piano not found (the whole band moves)", earlyLanding, landing, ghost, pianoMoved);
            if (pass == 0)
            {
                expect ("struck note: the voice lands at the new pitch before the strike (level error)", std::abs (earlyLanding) < 2.0, earlyLanding, "dB");
                expect ("struck note: and while the piano sounds", std::abs (landing) < 2.0, landing, "dB");
                expect ("struck note: the old pitch is gone from the voice", ghost < -10.0, ghost, "dB");
                expect ("struck note: the piano's own overtones are left as they were", std::abs (pianoMoved) < 2.0, pianoMoved, "dB");
            }
            if (pass == 2) expect ("(with the piano not found, its overtones are moved with the voice)", pianoMoved < -3.0, pianoMoved, "dB");
        }
    }

    // ------------------------------------------------------------------ 3.87.0, Section ReFinement: what the voices are, and what a move leaves of them
    {
        // three channels: a spot on one player (a single line with a little vibrato, 30 cents sharp), a spot on a section (twelve players spread over
        // +-12 cents, most of them near the middle, each drifting a few cents at a pace of its own as real players do, a bright sound: every overtone
        // nine tenths of the one below), and a main pair that hears both alike
        const double fG = 392.0; const size_t n3 = (size_t) (3.4 * kSr); const double b0 = 0.3, b1 = 3.1;
        auto addPlayer = [&] (Block& b, const double* gains, double cents0, double vibCents, double vibHz, double phase, double level, double tilt, double drift, double driftHz)
        {
            double ph = 0.0;
            for (size_t i = 0; i < n3; ++i)
            {
                const double t = (double) i / kSr;
                const double c = cents0 + vibCents * std::sin (2.0 * kPi * vibHz * t + phase) + drift * std::sin (2.0 * kPi * driftHz * t + 1.7 * phase) + 0.6 * drift * std::sin (2.0 * kPi * 2.3 * driftHz * t + 2.9 * phase);
                ph += 2.0 * kPi * fG * std::pow (2.0, c / 1200.0) / kSr;
                double sum = 0, amp = 1.0; for (int h = 1; h <= 10; ++h) { sum += amp * std::sin ((double) h * ph + 0.9 * h * phase); amp *= tilt; }
                for (size_t ch = 0; ch < b.size(); ++ch) b[ch][i] += (float) (gains[ch] * level * sum);
            }
        };
        Lcg r; r.s = 6u * 7919u;
        Block b (3, std::vector<float> (n3, 0.0f));
        const double gLine[3] = { 1.0, 0.12, 0.7 }, gSect[3] = { 0.12, 1.0, 0.7 };
        addPlayer (b, gLine, 30.0, 6.0, 5.3, 0.4, 0.05, 0.6, 2.0, 0.6);
        const double spread[12] = { -12.0, -8.0, -5.6, -3.8, -2.2, -0.7, 0.7, 2.2, 3.8, 5.6, 8.0, 12.0 };
        for (int i = 0; i < 12; ++i)
        {
            const double vib = 2.0 + 3.0 * (r.next() + 0.5); const double hz = 4.5 + 2.0 * (r.next() + 0.5); const double ph = 6.0 * r.next(); const double dh = 0.35 + 0.9 * (r.next() + 0.5);
            addPlayer (b, gSect, spread[i], vib, hz, ph, 0.05 / std::sqrt (12.0), 0.9, 3.0, dh);
        }
        for (auto& ch : b) for (auto& v : ch) v += (float) (0.0004 * r.next());

        const VoiceSet plain = detectVoices (spansOf (b), kSr, 0.0, b0, b1, 67, 440.0, {}, {}, false);
        expect ("voices: without the description there is none", plain.info.empty(), (double) plain.info.size());
        const VoiceSet vs = detectVoices (spansOf (b), kSr, 0.0, b0, b1, 67, 440.0);
        const Vec mean = vs.means();
        expect ("voices: the section and the single line are found (two voices)", mean.size() == 2 && vs.info.size() == 2, (double) mean.size());
        if (mean.size() == 2 && vs.info.size() == 2)
        {
            const size_t sect = mean[0] < mean[1] ? 0 : 1, line = 1 - sect;
            expect ("voices: the describing changes nothing that was found (the lines are the same)", plain.C == vs.C && plain.strength == vs.strength, 0);
            expect ("voices: the single line is 30 cents above the note", std::abs (mean[line] - 30.0) < 3.0, mean[line], "c");
            expect ("voices: the single line stands out on its own spot", vs.info[line].channel == 0 && vs.info[line].named, vs.info[line].channel);
            expect ("voices: the section stands out on its own spot", vs.info[sect].channel == 1 && vs.info[sect].named, vs.info[sect].channel);
            expect ("voices: each is most of the sound on its spot", vs.info[line].share > 0.8 && vs.info[sect].share > 0.8, std::min (vs.info[line].share, vs.info[sect].share));
            expect ("voices: a trial move leaves next to nothing of the single line", vs.info[line].left >= 0.0 && vs.info[line].left < 0.02, vs.info[line].left);
            // (3.88.0: with the fit's windows as short as the 30 cents between the voices allow, the section goes nearly whole too. With 0.2 s at every overtone
            // a fifth of it stayed behind: the window reached 7.5 Hz either side of the line whatever the overtone, and the section is wider than that higher up)
            expect ("voices: ... and little of the section (more than of the line)", vs.info[sect].left < 0.06 && vs.info[sect].left > vs.info[line].left, vs.info[sect].left);
            expect ("voices: both move whole", ! vs.info[sect].partly() && ! vs.info[line].partly(), 0);
            expect ("voices: each has its own track, its channel first", ! vs.info[line].own.empty() && vs.info[line].own[0] == 0 && ! vs.info[sect].own.empty() && vs.info[sect].own[0] == 1, 0);
            expect ("voices: the section is the wider of the two", vs.info[sect].width > vs.info[line].width + 4.0, vs.info[sect].width - vs.info[line].width, "c");
            expect ("voices: the line's width is its own swing (a vibrato that is followed)", vs.info[line].width * vs.info[line].width - vs.info[line].wobble * vs.info[line].wobble < 64.0, vs.info[line].width, "c");

            // the real move, on every channel: what it leaves at the old pitch on a voice's own spot is what the trial said (the same lines, the same fit)
            const VoiceInputs trk = voiceInputs (spansOf (b), kSr, vs.fT);
            auto leftAfter = [&] (size_t j, double cents, size_t spot)
            {
                Vec offs (2, 0.0); offs[j] = cents;
                const Block out = retuneVoices (b, kSr, 0.0, vs.fT, vs.ts, vs.C, offs, vs.t0, vs.t1, trk);
                const size_t a = (size_t) ((b0 + 0.3) * kSr), e = (size_t) ((b1 - 0.3) * kSr);
                Vec f (n3, vs.fT * std::pow (2.0, mean[j] / 1200.0));
                const Block before1 (1, b[spot]), after1 (1, out[spot]);
                double sb = 0, sa = 0;
                // (overtones 2 to 8, each through a flat band 12 cents either side of the old line - measured another way than the trial measures it, and
                // with the moved sound, 40 cents away, well outside the band)
                for (int h = 2; h <= 8; ++h)
                {
                    const size_t m3 = e - a; CVec zb (m3), za (m3); double ph = 0;
                    for (size_t i = 0; i < m3; ++i) { ph += 2.0 * kPi * f[a + i] / kSr; const cplx w = std::polar (1.0, -(double) h * ph); zb[i] = (double) before1[0][a + i] * w; za[i] = (double) after1[0][a + i] * w; }
                    const double perCent = h * vs.fT * (std::pow (2.0, 1.0 / 1200.0) - 1.0);
                    const CVec lb = lowpassFlat (zb, kSr, 12.0 * perCent, 3.0 * perCent), la = lowpassFlat (za, kSr, 12.0 * perCent, 3.0 * perCent);
                    for (size_t i = 0; i < m3; ++i) { sb += std::norm (lb[i]); sa += std::norm (la[i]); }
                }
                return sa / sb;
            };
            const double realSect = leftAfter (sect, -40.0, 1), realLine = leftAfter (line, 40.0, 0);
            std::printf ("  the section: the trial said %.3f is left, the real move leaves %.3f; the single line: %.3f and %.3f\n", vs.info[sect].left, realSect, vs.info[line].left, realLine);
            expect ("voices: the real move leaves little of the section too", realSect < 0.06, realSect);
            expect ("voices: ... as the trial said (within 0.03)", std::abs (realSect - vs.info[sect].left) < 0.03, realSect - vs.info[sect].left);
            expect ("voices: the real move takes the single line whole", realLine < 0.02, realLine);
        }
        // a note with one voice only is still described (and named: there is no other voice to share the channel with)
        {
            Block one (2, std::vector<float> (n3, 0.0f)); const double g1[2] = { 0.2, 1.0 };
            addPlayer (one, g1, -12.0, 8.0, 5.6, 0.3, 0.05, 0.6, 2.0, 0.6);
            { Lcg r2; for (auto& ch : one) for (auto& v : ch) v += (float) (0.0004 * r2.next()); }
            const VoiceSet v1 = detectVoices (spansOf (one), kSr, 0.0, b0, b1, 67, 440.0);
            expect ("one voice: found and described", v1.C.size() == 1 && v1.info.size() == 1, (double) v1.C.size());
            if (v1.info.size() == 1)
            {
                expect ("one voice: on the channel where it is loudest", v1.info[0].channel == 1 && v1.info[0].named, v1.info[0].channel);
                expect ("one voice: it moves whole", v1.info[0].left >= 0.0 && ! v1.info[0].partly(), v1.info[0].left);
            }
            // a channel hidden in the visual mixer is not looked at: the voice is then named by the other one
            const VoiceSet v2 = detectVoices (spansOf (one), kSr, 0.0, b0, b1, 67, 440.0, { 0.0, -100.0 });
            expect ("one voice: a hidden channel does not name it", v2.info.size() == 1 && v2.info[0].channel == 0, v2.info.empty() ? -1.0 : v2.info[0].channel);
        }
    }

    // ------------------------------------------------------------------ 3.88.0: the wobble of a moved voice
    {
        const double fG = 391.9954, gapC = 29.0; const size_t n4 = (size_t) (3.4 * kSr); const double b0 = 0.3, b1 = 3.1;
        const size_t a = (size_t) ((b0 + 0.4) * kSr), e = (size_t) ((b1 - 0.4) * kSr);
        // the loudness of overtone h along a line (Hz, every sample), in a flat band bw Hz either side of it, at 1000 points a second
        auto loudness = [&] (const std::vector<float>& x, const Vec& line, int h, double bw)
        {
            CVec z (n4); double ph = 0;
            for (size_t i = 0; i < n4; ++i) { ph += 2.0 * kPi * h * line[i] / kSr; z[i] = (double) x[i] * std::polar (1.0, -ph); }
            const CVec lp = lowpassFlat (z, kSr, bw, 0.3 * bw);
            Vec env; for (size_t i = a; i < e; i += 48) env.push_back (std::abs (lp[i]));
            return env;
        };
        auto rmsWobble = [] (const Vec& env) { double m = 0; for (double v : env) m += v; m /= (double) env.size(); double s2 = 0; for (double v : env) s2 += (v / m - 1.0) * (v / m - 1.0); return std::sqrt (s2 / (double) env.size()); };
        // the pitch wobble (cents rms) of overtone h round a steady centre
        auto pitchWobble = [&] (const std::vector<float>& x, double centreHz, int h, double bw)
        {
            CVec z (n4); for (size_t i = 0; i < n4; ++i) z[i] = (double) x[i] * std::polar (1.0, -2.0 * kPi * h * centreHz * (double) i / kSr);
            const CVec lp = lowpassFlat (z, kSr, bw, 0.3 * bw);
            Vec ang; for (size_t i = a; i < e; i += 48) ang.push_back (std::arg (lp[i]));
            const Vec g = gradient (unwrap (ang));
            Vec c (g.size()); double m = 0; for (size_t i = 0; i < g.size(); ++i) { c[i] = 1200.0 * std::log2 ((h * centreHz + g[i] * 1000.0 / (2.0 * kPi)) / (h * centreHz)); m += c[i]; }
            m /= (double) c.size(); double s2 = 0; for (double v : c) s2 += (v - m) * (v - m);
            return std::sqrt (s2 / (double) c.size());
        };

        // the windows themselves: two voices 29 cents apart on a G4
        {
            const std::vector<Vec> two { Vec (4, 0.0), Vec (4, gapC) };
            const Vec w = voiceMoveWindows (fG, two, 12);
            expect ("windows: one for each overtone", w.size() == 12, (double) w.size());
            expect ("windows: the 1st overtone keeps its 0.2 s (the voices are 6.6 Hz apart there)", w[0] == 0.2, w[0], "s");
            expect ("windows: two waves of the gap at the 2nd (13.2 Hz: 0.15 s) and the 4th (26.4 Hz: 0.076 s)", std::abs (w[1] - 2.0 / 13.3) < 0.004 && std::abs (w[3] - 2.0 / 26.6) < 0.003, w[1], "s");
            bool falls = true, inside = true; for (size_t i = 0; i < w.size(); ++i) { if (i > 0 && w[i] > w[i - 1] + 1e-12) falls = false; if (w[i] < 0.05 - 1e-12 || w[i] > 0.2 + 1e-12) inside = false; }
            expect ("windows: shorter the higher the overtone, never under 0.05 s nor over 0.2 s", falls && inside, w.back(), "s");
            const Vec lone = voiceMoveWindows (fG, { Vec (4, 0.0) }, 12);
            expect ("windows: a voice with nothing beside it stays within 50 cents of its line (0.174 s at the 1st overtone of a G4, 0.05 s from the 4th)", std::abs (lone[0] - 0.174) < 0.002 && lone[3] == 0.05, lone[0], "s");
            const Vec close = voiceMoveWindows (fG, { Vec (4, 0.0), Vec (4, 10.0) }, 12);
            expect ("windows: voices 10 cents apart keep 0.2 s up to the 4th overtone", close[3] == 0.2 && close[11] < 0.2, close[3], "s");
        }

        // 1. a line with a vibrato in its loudness (5.5 Hz, 20 % rms) and a little in its pitch, beside another line 29 cents below: moved to an empty pitch, its
        //    loudness wobbles as it did. (With 0.2 s windows about 60 % of the wobble arrived at every overtone.)
        {
            Block b (2, std::vector<float> (n4, 0.0f)); Vec lineA (n4);
            double phA = 0, phB = 0; Lcg r;
            for (size_t i = 0; i < n4; ++i)
            {
                const double t = (double) i / kSr;
                lineA[i] = fG * std::pow (2.0, (gapC + 6.0 * std::sin (2.0 * kPi * 5.5 * t + 0.4)) / 1200.0);
                phA += 2.0 * kPi * lineA[i] / kSr; phB += 2.0 * kPi * fG * std::pow (2.0, 3.0 * std::sin (2.0 * kPi * 0.7 * t) / 1200.0) / kSr;
                double sa = 0, sb = 0, amp = 1.0; for (int h = 1; h <= 8; ++h) { sa += amp * std::sin (h * phA + 0.36 * h); sb += amp * std::sin (h * phB + 1.1 * h); amp *= 0.7; }
                sa *= 1.0 + 0.28 * std::sin (2.0 * kPi * 5.5 * t + 1.4);
                const double nz = 0.0004 * r.next();
                b[0][i] = (float) (0.05 * sa + 0.006 * sb + nz); b[1][i] = (float) (0.02 * sa + 0.05 * sb + nz);
            }
            const VoiceSet vs = detectVoices (spansOf (b), kSr, 0.0, b0, b1, 67, 440.0, {}, {}, false);
            const Vec mean = vs.means();
            expect ("loudness wobble: the two lines are found", mean.size() == 2, (double) mean.size());
            if (mean.size() == 2)
            {
                const size_t jA = mean[0] > mean[1] ? 0 : 1;
                Vec offs (2, 0.0); offs[jA] = 60.0;
                const Block out = retuneVoices (b, kSr, 0.0, vs.fT, vs.ts, vs.C, offs, vs.t0, vs.t1, voiceInputs (spansOf (b), kSr, vs.fT));
                Vec lineNew (n4); for (size_t i = 0; i < n4; ++i) lineNew[i] = lineA[i] * std::pow (2.0, 60.0 / 1200.0);
                double worst = 1e9;
                for (int h = 3; h <= 5; ++h)                               // (from the 3rd overtone up the other line is far enough away to measure this one alone)
                {
                    const double w0 = rmsWobble (loudness (b[0], lineA, h, 12.0)), w1 = rmsWobble (loudness (out[0], lineNew, h, 12.0));
                    std::printf ("  overtone %d: the loudness wobbles %.1f %% before the move, %.1f %% after it\n", h, 100 * w0, 100 * w1);
                    worst = std::min (worst, w1 / w0);
                }
                expect ("loudness wobble: nine tenths of it or more arrive, 3rd to 5th overtone", worst > 0.9 && worst < 1.1, worst, "x");
            }
        }

        // 2. a flute-like line - its pitch dips 20 cents for 80 ms five times a second, its loudness with it, its first two overtones much the strongest - on a
        //    track of its own, beside a section. Followed on that track, the move carries the dips; followed on the loudest channels in narrow bands it cannot see
        //    them, and the moved voice's 2nd overtone comes out with dips several dB too deep.
        {
            Block A (3, std::vector<float> (n4, 0.0f)), mix; Vec lineA (n4);
            const double gLine[3] = { 1.0, 0.12, 0.7 }, gSect[3] = { 0.12, 1.0, 0.7 };
            const double amps[10] = { 1.0, 1.4, 0.2, 0.25, 0.3, 0.14, 0.08, 0.05, 0.03, 0.02 };
            { double ph = 0; for (size_t i = 0; i < n4; ++i)
              {
                  const double t = (double) i / kSr, u = std::fmod (t, 0.2) / 0.08, p = u < 1.0 ? 0.5 - 0.5 * std::cos (2.0 * kPi * u) : 0.0;
                  lineA[i] = fG * std::pow (2.0, (gapC - 20.0 * p + 1.5 * std::sin (2.0 * kPi * 0.6 * t)) / 1200.0); ph += 2.0 * kPi * lineA[i] / kSr;
                  double sa = 0; for (int h = 1; h <= 10; ++h) sa += amps[h - 1] * (1.0 - (h >= 3 ? 0.6 : 0.25) * p) * std::sin (h * ph + 0.36 * h);
                  for (int c = 0; c < 3; ++c) A[(size_t) c][i] = (float) (gLine[c] * 0.03 * sa);
              } }
            mix = A;
            Lcg r; r.s = 6u * 7919u;
            const double spread[12] = { -12.0, -8.0, -5.6, -3.8, -2.2, -0.7, 0.7, 2.2, 3.8, 5.6, 8.0, 12.0 };
            for (int q = 0; q < 12; ++q)
            {
                const double vib = 2.0 + 3.0 * (r.next() + 0.5); const double hz = 4.5 + 2.0 * (r.next() + 0.5); const double ph0 = 6.0 * r.next(); const double dh = 0.35 + 0.9 * (r.next() + 0.5);
                double ph = 0.0;
                for (size_t i = 0; i < n4; ++i)
                {
                    const double t = (double) i / kSr;
                    const double c = spread[q] + vib * std::sin (2.0 * kPi * hz * t + ph0) + 3.0 * std::sin (2.0 * kPi * dh * t + 1.7 * ph0) + 1.8 * std::sin (2.0 * kPi * 2.3 * dh * t + 2.9 * ph0);
                    ph += 2.0 * kPi * fG * std::pow (2.0, c / 1200.0) / kSr;
                    double sum = 0, amp = 1.0; for (int h = 1; h <= 10; ++h) { sum += amp * std::sin ((double) h * ph + 0.9 * h * ph0); amp *= 0.9; }
                    for (size_t ch = 0; ch < 3; ++ch) mix[ch][i] += (float) (gSect[ch] * 0.05 / std::sqrt (12.0) * sum);
                }
            }
            for (auto& ch : mix) for (auto& v : ch) v += (float) (0.0004 * r.next());
            const VoiceSet vs = detectVoices (spansOf (mix), kSr, 0.0, b0, b1, 67, 440.0);
            const Vec mean = vs.means();
            expect ("own track: the flute-like line and the section are found", mean.size() == 2 && vs.info.size() == 2, (double) mean.size());
            if (mean.size() == 2 && vs.info.size() == 2)
            {
                const size_t jA = mean[0] > mean[1] ? 0 : 1;
                const auto own = voiceOwnTracks (vs);
                expect ("own track: the line is nine tenths of its track, and the trial found it better followed there", vs.info[jA].share >= 0.9 && vs.info[jA].followOwn && own.size() == 2 && ! own[jA].empty() && own[jA][0] == 0, vs.info[jA].share);
                expect ("own track: the trial (which follows it there) leaves next to nothing of it", vs.info[jA].left >= 0.0 && vs.info[jA].left < 0.03, vs.info[jA].left);
                expect ("own track: its line is seen to swing as far as it does (12 cents or more)", vs.info[jA].wobble > 12.0, vs.info[jA].wobble, "c");
                expect ("own track: the section is nine tenths of ITS track too, but is not better followed there (its line would chase its players' beating)",
                        vs.info[1 - jA].share >= 0.9 && ! vs.info[1 - jA].followOwn && own[1 - jA].empty(), vs.info[1 - jA].share);
                { VoiceSet one = vs; one.C.resize (1); one.info.resize (1); one.info[0].followOwn = true; expect ("own track: never a voice with nothing found beside it", voiceOwnTracks (one)[0].empty(), 0); }
                Vec offs (2, 0.0); offs[jA] = 60.0;
                const VoiceInputs trk = voiceInputs (spansOf (mix), kSr, vs.fT);
                VoiceMoveOptions how; how.own = own;
                const Block plain = retuneVoices (mix, kSr, 0.0, vs.fT, vs.ts, vs.C, offs, vs.t0, vs.t1, trk);
                const Block close = retuneVoices (mix, kSr, 0.0, vs.fT, vs.ts, vs.C, offs, vs.t0, vs.t1, trk, {}, 12, 45.0, 0.15, 0.8, true, &how);
                Vec lineNew (n4); for (size_t i = 0; i < n4; ++i) lineNew[i] = lineA[i] * std::pow (2.0, 60.0 / 1200.0);
                // the moved voice's 2nd overtone (its strongest) on its own track, against the real one's (the line alone, before the mix): the deepest it dips too far
                const Vec real = loudness (A[0], lineA, 2, 14.0), gotPlain = loudness (plain[0], lineNew, 2, 14.0), gotClose = loudness (close[0], lineNew, 2, 14.0);
                double tooDeepPlain = 0, tooDeepClose = 0;
                for (size_t i = 0; i < real.size(); ++i) { tooDeepPlain = std::max (tooDeepPlain, 20.0 * std::log10 (real[i] / (gotPlain[i] + 1e-12))); tooDeepClose = std::max (tooDeepClose, 20.0 * std::log10 (real[i] / (gotClose[i] + 1e-12))); }
                std::printf ("  the moved line's 2nd overtone dips too deep by %.1f dB at worst followed on the loudest channels, %.1f dB followed on its own track\n", tooDeepPlain, tooDeepClose);
                expect ("own track: followed there, the moved voice's dips are right within 2 dB", tooDeepClose < 2.0, tooDeepClose, "dB");
                expect ("own track: ... which the loudest channels' narrow bands could not do (3 dB or more too deep)", tooDeepPlain > 3.0, tooDeepPlain, "dB");
                // a voice that is not moved keeps its plain line: the section moved with and without the option gives the same samples
                Vec offs2 (2, 0.0); offs2[1 - jA] = -40.0;
                const Block s1 = retuneVoices (mix, kSr, 0.0, vs.fT, vs.ts, vs.C, offs2, vs.t0, vs.t1, trk), s2 = retuneVoices (mix, kSr, 0.0, vs.fT, vs.ts, vs.C, offs2, vs.t0, vs.t1, trk, {}, 12, 45.0, 0.15, 0.8, true, &how);
                expect ("own track: only a voice that is MOVED is followed on its own track (the section moved: the same with and without)", s1 == s2, 0);
            }
        }

        // 3. "Wobble": a line with a pitch vibrato of 6 cents (4.2 rms) on its own, moved with its wobble as played, taken away, and doubled
        {
            Block b (1, std::vector<float> (n4, 0.0f)); double ph = 0; Lcg r;
            for (size_t i = 0; i < n4; ++i)
            {
                const double t = (double) i / kSr;
                ph += 2.0 * kPi * fG * std::pow (2.0, 6.0 * std::sin (2.0 * kPi * 5.5 * t + 0.4) / 1200.0) / kSr;
                double sa = 0, amp = 1.0; for (int h = 1; h <= 8; ++h) { sa += amp * std::sin (h * ph + 0.36 * h); amp *= 0.7; }
                b[0][i] = (float) (0.05 * sa + 0.0004 * r.next());
            }
            const VoiceSet vs = detectVoices (spansOf (b), kSr, 0.0, b0, b1, 67, 440.0, {}, {}, false);
            expect ("wobble: the line is found (one voice)", vs.C.size() == 1, (double) vs.C.size());
            if (vs.C.size() == 1)
            {
                const VoiceInputs trk = voiceInputs (spansOf (b), kSr, vs.fT);
                const double centre = fG * std::pow (2.0, 60.0 / 1200.0);
                auto movedWith = [&] (double wob, double off) { VoiceMoveOptions how; how.wobble = { wob }; return retuneVoices (b, kSr, 0.0, vs.fT, vs.ts, vs.C, { off }, vs.t0, vs.t1, trk, {}, 12, 45.0, 0.15, 0.8, true, &how); };
                const double was = pitchWobble (b[0], fG, 2, 40.0);
                const double as = pitchWobble (movedWith (1.0, 60.0)[0], centre, 2, 40.0), none = pitchWobble (movedWith (0.0, 60.0)[0], centre, 2, 40.0), twice = pitchWobble (movedWith (2.0, 60.0)[0], centre, 2, 40.0);
                std::printf ("  pitch wobble: %.2f c rms as played; moved with Wobble at 100 %% %.2f, at 0 %% %.2f, at 200 %% %.2f\n", was, as, none, twice);
                expect ("wobble: as played is 4.2 cents rms", std::abs (was - 4.24) < 0.2, was, "c");
                expect ("wobble: at 100 % the moved voice has it all", std::abs (as - was) < 0.3, as, "c");
                expect ("wobble: at 0 % it is a straight line", none < 0.5, none, "c");
                expect ("wobble: at 200 % it is twice as wide", std::abs (twice - 2.0 * was) < 0.6, twice, "c");
                // the wobble alone, with no move at all: the voice stays where it is, straightened
                const Block flat = movedWith (0.0, 0.0);
                expect ("wobble: changed with no move, the voice is still moved (straightened where it is)", flat != b && pitchWobble (flat[0], fG, 2, 40.0) < 0.5, pitchWobble (flat[0], fG, 2, 40.0), "c");
                expect ("wobble: at 100 % with no move nothing changes", movedWith (1.0, 0.0) == b, 0);
            }
        }
    }

    // ------------------------------------------------------------------ 3.89.0: a voice that comes in during the note, climbs, stops, and plays on
    {
        // A section (six players round the note) sounds all through. A line - a flute, say - comes in a second later AT THE SECTION'S PITCH and climbs
        // 29 cents in a quarter of a second, stops at 2.6 s, and plays the next note (a tone higher) from 2.7 s. The line is nearly alone on channel 0.
        // It is moved down to the section.
        const double fG = 391.9954, up = 29.0, tIn = 1.0, tOut = 2.6, tNext = 2.7; const size_t n = (size_t) (3.9 * kSr); const double b0 = 0.8, b1 = 3.3;
        const double gLine[3] = { 1.0, 0.30, 0.25 }, gSect[3] = { 0.04, 1.0, 0.8 };
        Block mix (3, std::vector<float> (n, 0.0f)), lineOnly (3, std::vector<float> (n, 0.0f)); Lcg r;
        Vec lineC (n, 0.0);
        {
            double ph = 0.0, ph2 = 0.0;
            for (size_t i = 0; i < n; ++i)
            {
                const double t = (double) i / kSr;
                const double climb = up * (1.0 - std::exp (-std::max (0.0, t - tIn) / 0.08)), vib = 6.0 * std::min (1.0, std::max (0.0, (t - tIn - 0.3) / 0.3)) * std::sin (2.0 * kPi * 5.5 * t);
                lineC[i] = climb + vib;
                ph += 2.0 * kPi * fG * std::pow (2.0, lineC[i] / 1200.0) / kSr;
                ph2 += 2.0 * kPi * fG * std::pow (2.0, (200.0 + up) / 1200.0) / kSr;
                const double env = std::min (1.0, std::max (0.0, (t - tIn) / 0.04)) * std::min (1.0, std::max (0.0, (tOut - t) / 0.06));
                const double env2 = std::min (1.0, std::max (0.0, (t - tNext) / 0.04)) * std::min (1.0, std::max (0.0, (3.75 - t) / 0.06));
                double sa = 0.0, sb = 0.0, amp = 1.0; for (int h = 1; h <= 10; ++h) { sa += amp * std::sin (h * ph + 0.36 * h); sb += amp * std::sin (h * ph2 + 0.5 * h); amp *= 0.75; }
                for (size_t c = 0; c < 3; ++c) { lineOnly[c][i] = (float) (0.05 * gLine[c] * env * sa); mix[c][i] = lineOnly[c][i] + (float) (0.05 * gLine[c] * env2 * sb); }
            }
        }
        for (int q = 0; q < 6; ++q)
        {
            const double off = -4.0 + 1.6 * q, vib = 2.0 + 2.0 * (r.next() + 0.5), hz = 4.8 + 1.5 * (r.next() + 0.5), ph0 = 6.0 * r.next();
            double ph = 0.0;
            for (size_t i = 0; i < n; ++i)
            {
                const double t = (double) i / kSr;
                ph += 2.0 * kPi * fG * std::pow (2.0, (off + vib * std::sin (2.0 * kPi * hz * t + ph0)) / 1200.0) / kSr;
                double sum = 0.0, amp = 1.0; for (int h = 1; h <= 10; ++h) { sum += amp * std::sin (h * ph + 0.9 * h * ph0); amp *= 0.85; }
                for (size_t c = 0; c < 3; ++c) mix[c][i] += (float) (gSect[c] * 0.05 / std::sqrt (6.0) * sum);
            }
        }
        for (auto& ch : mix) for (auto& v : ch) v += (float) (0.0004 * r.next());

        expect ("overtones: a G4 is moved at 20 (every one up to 8 kHz)", voiceMoveOvertones (fG, 48000) == 20, voiceMoveOvertones (fG, 48000));
        expect ("overtones: never more than 40 (an A2)", voiceMoveOvertones (110.0, 48000) == 40, voiceMoveOvertones (110.0, 48000));
        expect ("overtones: 12 at the least, but none above 0.45 of the rate (a 2 kHz note at 48 kHz: 10)", voiceMoveOvertones (2000.0, 48000) == 10 && voiceMoveOvertones (700.0, 96000) == 12, voiceMoveOvertones (2000.0, 48000));

        const VoiceSet vs = detectVoices (spansOf (mix), kSr, 0.0, b0, b1, 67, 440.0);
        const Vec mean = vs.means();
        expect ("entry: the line and the section are found", mean.size() == 2 && vs.info.size() == 2, (double) mean.size());
        if (mean.size() == 2 && vs.info.size() == 2)
        {
            const size_t jL = mean[0] > mean[1] ? 0 : 1, jS = 1 - jL;
            const auto heard = voiceHeardTracks (vs);
            expect ("entry: the line is heard clearest on its own channel", heard.size() == 2 && ! heard[jL].empty() && heard[jL][0] == 0, heard[jL].empty() ? -1.0 : (double) heard[jL][0]);
            Vec offs (2, 0.0); offs[jL] = mean[jS] - mean[jL];
            std::printf ("  found: the line %.1f c, the section %.1f c; the line is moved %.1f c\n", mean[jL], mean[jS], offs[jL]);
            const VoiceInputs trk = voiceInputs (spansOf (mix), kSr, vs.fT);
            const int H = voiceMoveOvertones (vs.fT, kSr);
            auto move = [&] (bool fine, double keep, Block& taken, std::vector<VoiceMoved>& told)
            {
                VoiceMoveOptions how; how.own = voiceOwnTracks (vs); how.taken = &taken;
                if (fine) { how.drift.assign (2, 1.0); how.drift[jL] = keep; how.heard = heard; how.told = &told; }
                return retuneVoices (mix, kSr, 0.0, vs.fT, vs.ts, vs.C, offs, vs.t0, vs.t1, trk, {}, H, 45.0, 0.15, 0.8, true, &how);
            };
            Block takenOld, takenNew, takenKept; std::vector<VoiceMoved> none, told, toldKept;
            const Block was = move (false, 1.0, takenOld, none), now = move (true, 0.0, takenNew, told), kept = move (true, 1.0, takenKept, toldKept);
            auto power = [&] (const std::vector<float>& x, double ta, double tb) { double p = 0.0; for (size_t i = (size_t) (ta * kSr); i < (size_t) (tb * kSr) && i < x.size(); ++i) p += (double) x[i] * x[i]; return p / std::max (1.0, (tb - ta) * kSr); };
            // 1. nothing is taken out before the line sounds (on the channel the section is loudest on, against what is taken while the line sounds)
            const double ghostOld = db (power (takenOld[1], 0.72, 0.93) / power (takenOld[1], 1.5, 2.4)), ghostNew = db (power (takenNew[1], 0.72, 0.93) / power (takenNew[1], 1.5, 2.4));
            std::printf ("  taken out before the line sounds, against while it sounds: %.1f dB as 3.88.0 moved it, %.1f dB now\n", ghostOld, ghostNew);
            expect ("entry: before the line sounds next to nothing is taken out", ghostNew < -45.0, ghostNew, "dB");
            expect ("entry: ... where 3.88.0 took a ghost of the note (20 dB or more over that)", ghostOld > ghostNew + 20.0, ghostOld - ghostNew, "dB");
            // 2. where it was heard to start and stop
            expect ("entry: the move was told about both voices", told.size() == 2, (double) told.size());
            if (told.size() == 2)
            {
                std::printf ("  the line: starts %.3f s, ends %.3f s, drift %.1f to %.1f c round its middle, comes in at %.1f; own loudness on %d tracks; moved at %d overtones\n",
                             told[jL].starts, told[jL].ends, told[jL].driftLo, told[jL].driftHi, told[jL].entry, told[jL].ownLoud, told[jL].overtones);
                expect ("entry: the line is heard to start where it starts (within 0.06 s)", std::abs (told[jL].starts - tIn) < 0.06, told[jL].starts, "s");
                expect ("entry: ... and to stop where it stops (within 0.1 s)", std::abs (told[jL].ends - tOut) < 0.1, told[jL].ends, "s");
                expect ("entry: the section sounds from before the box to after it", told[jS].starts < 0.0 && told[jS].ends < 0.0 && ! told[jS].moved && told[jL].moved, told[jS].starts);
                expect ("entry: the line is seen to come in well under its middle (15 cents or more)", told[jL].entry < -15.0 && told[jL].driftLo < -15.0, told[jL].entry, "c");
                expect ("entry: its loudness is read on its own track", told[jL].ownLoud >= 1, told[jL].ownLoud);
            }
            // 3. the pitch of the moved line on its own channel: its 2nd overtone against the section's middle, at the entry and while it is held
            auto pitchAt = [&] (const std::vector<float>& x, double ta, double tb)
            {
                const double f = 2.0 * vs.fT * std::pow (2.0, mean[jS] / 1200.0);
                CVec z (n); for (size_t i = 0; i < n; ++i) z[i] = (double) x[i] * std::polar (1.0, -2.0 * kPi * f * (double) i / kSr);
                const CVec lp = lowpassGaussian (z, kSr, 80.0);
                double num = 0.0, den = 0.0;
                for (size_t i = (size_t) (ta * kSr); i + 1 < (size_t) (tb * kSr); ++i) { const double w = std::norm (lp[i]); num += w * std::arg (lp[i + 1] * std::conj (lp[i])); den += w; }
                return 1200.0 * std::log2 (1.0 + (num / den) * kSr / (2.0 * kPi) / f);
            };
            const double inOld = pitchAt (was[0], tIn + 0.03, tIn + 0.11), inNew = pitchAt (now[0], tIn + 0.03, tIn + 0.11), inKept = pitchAt (kept[0], tIn + 0.03, tIn + 0.11);
            const double heldOld = pitchAt (was[0], 1.6, 2.4), heldNew = pitchAt (now[0], 1.6, 2.4), heldKept = pitchAt (kept[0], 1.6, 2.4), inWas = pitchAt (mix[0], tIn + 0.03, tIn + 0.11);
            std::printf ("  the line's pitch from the section's middle, at its entry / held: as played %.1f c; 3.88.0 %.1f / %.1f; Drift 0 %% %.1f / %.1f; Drift 100 %% %.1f / %.1f\n", inWas, inOld, heldOld, inNew, heldNew, inKept, heldKept);
            expect ("drift 0 %: held, the line is on the section", std::abs (heldNew) < 3.0, heldNew, "c");
            expect ("drift 0 %: its entry is on the section too (within 7 cents)", std::abs (inNew) < 7.0, inNew, "c");
            expect ("drift 100 %: one amount for the whole note - held it is on the section, its entry is thrown flat (10 cents or more), as in 3.88.0", std::abs (heldKept) < 3.0 && inKept < -10.0 && inOld < -10.0, inKept, "c");
            // 4. the next note: its 8th overtone lies 3 cents from the moved note's 9th. How much of it the move takes out (the line's own channel, after the note has stopped)
            auto shareTaken = [&] (const Block& taken)
            {
                const double f = 8.0 * fG * std::pow (2.0, (200.0 + up) / 1200.0);
                auto at = [&] (const std::vector<float>& x) { CVec z (n); for (size_t i = 0; i < n; ++i) z[i] = (double) x[i] * std::polar (1.0, -2.0 * kPi * f * (double) i / kSr); const CVec lp = lowpassGaussian (z, kSr, 30.0);
                                                              double p = 0.0; for (size_t i = (size_t) (2.85 * kSr); i < (size_t) (3.25 * kSr); ++i) p += std::norm (lp[i]); return p; };
                return std::sqrt (at (taken[0]) / at (mix[0]));
            };
            const double nextOld = shareTaken (takenOld), nextNew = shareTaken (takenNew);
            std::printf ("  the next note's 8th overtone, the share of it the move takes out: %.0f %% as 3.88.0 moved it, %.0f %% now\n", 100.0 * nextOld, 100.0 * nextNew);
            expect ("ring: the next note's 8th overtone is left alone (under 15 % of it taken)", nextNew < 0.15, 100.0 * nextNew, "%");
            expect ("ring: ... where 3.88.0 took half of it or more", nextOld > 0.5, 100.0 * nextOld, "%");
            // 5. what is taken out while the line is held is the line (its own channel: against the line alone)
            {
                double err = 0.0, ref = 0.0;
                for (size_t i = (size_t) (1.5 * kSr); i < (size_t) (2.4 * kSr); ++i) { const double d = (double) takenNew[0][i] - lineOnly[0][i]; err += d * d; ref += (double) lineOnly[0][i] * lineOnly[0][i]; }
                expect ("held: what is taken out on its own channel is the line (wrong by under a tenth)", std::sqrt (err / ref) < 0.1, std::sqrt (err / ref));
            }
            // 3.90.0: on its own channel the moved line is as loud as it was played at every moment, overtone by overtone (the channel's own sound is
            //    shifted there, not fitted: nothing stays behind to beat against the moved note - no hole and no bulge)
            {
                double worst = 0.0;
                for (int h = 1; h <= 3; ++h)
                {
                    const double f = (double) h * vs.fT * std::pow (2.0, (mean[jS] + 0.5 * up) / 1200.0);
                    auto env = [&] (const std::vector<float>& x)
                    {
                        CVec z (n); for (size_t i = 0; i < n; ++i) z[i] = (double) x[i] * std::polar (1.0, -2.0 * kPi * f * (double) i / kSr);
                        const CVec lp = lowpassGaussian (z, kSr, 160.0); Vec e (n); for (size_t i = 0; i < n; ++i) e[i] = std::norm (lp[i]);
                        const size_t w = (size_t) (0.03 * kSr); Vec sm (n, 0.0); double run = 0.0;
                        for (size_t i = 0; i < n; ++i) { run += e[i]; if (i >= w) run -= e[i - w]; sm[i] = run / (double) w; }
                        return sm;
                    };
                    const Vec a = env (mix[0]), b = env (now[0]);
                    for (size_t i = (size_t) (1.3 * kSr); i < (size_t) (2.5 * kSr); i += 48) worst = std::max (worst, std::abs (db (b[i] / a[i])));
                }
                expect ("own channel: the moved line is as loud as it was played at every moment, overtones 1 to 3 (within 1.5 dB: the section, 28 dB down there, beats against it by a third of a dB before and after)", worst < 1.5, worst, "dB");
                expect ("own channel: its sound is shifted whole there (told: on 1 track or more)", told.size() == 2 && told[jL].ownLoud >= 1, told.size() == 2 ? told[jL].ownLoud : -1);
            }
            // 6. with no drift given, nothing of this is used: the move of 3.88.0 to the sample
            { VoiceMoveOptions how; how.own = voiceOwnTracks (vs); how.heard = heard; expect ("no Drift given: the move of 3.88.0 to the sample", retuneVoices (mix, kSr, 0.0, vs.fT, vs.ts, vs.C, offs, vs.t0, vs.t1, trk, {}, H, 45.0, 0.15, 0.8, true, &how) == was, 0); }
        }
    }

    // ------------------------------------------------------------------ 3.87.0: what the ticked voices are moved to (the rules of the Section ReFinement panel)
    {
        // the user's first note in numbers: voices found from a written note counted at a measured A4 of 446.4 Hz (5 seconds of music, mostly that note):
        // a wide section 25.3 cents under it (at A = 440 it is 0.3 under: where the orchestra really is), a single line 3.7 above (28.7 above at A = 440)
        VoiceSet vs; vs.a4 = 446.4; vs.midi = 67; vs.fT = 446.4 * std::pow (2.0, (67 - 69) / 12.0); vs.ts = { 0.5, 1.0, 1.5 };
        vs.C = { Vec (3, -25.3), Vec (3, 3.7) }; vs.strength = { 0.89, 1.0 };
        VoiceInfo wide; wide.channel = 0; wide.named = true; wide.share = 0.83; wide.width = 22.5; wide.wobble = 6.9; wide.left = 0.18;
        VoiceInfo thin; thin.channel = 1; thin.named = true; thin.share = 0.94; thin.width = 15.8; thin.wobble = 8.4; thin.left = 0.033;
        vs.info = { wide, thin };
        VoiceTarget found; found.a4 = 446.4;
        VoiceTarget concert; concert.a4 = 440.0;
        VoiceTarget toWide; toWide.voice = 0;
        const double shift = 1200.0 * std::log2 (446.4 / 440.0);                     // 25.0: how much higher the written note is at the measured A4
        expect ("target: the written note at the A4 the voices were found with is where they are counted from", std::abs (voiceTargetCents (vs, found)) < 1e-9, voiceTargetCents (vs, found));
        expect ("target: the written note at A = 440 is lower by the difference of the two A4s", std::abs (voiceTargetCents (vs, concert) + shift) < 1e-9, voiceTargetCents (vs, concert), "c");
        expect ("target: a voice is where that voice is", std::abs (voiceTargetCents (vs, toWide) + 25.3) < 1e-9, voiceTargetCents (vs, toWide), "c");
        {
            const Vec c = voiceCentsFromTarget (vs, concert);
            expect ("from A = 440: the section is on the note", std::abs (c[0] - (-25.3 + shift)) < 1e-9 && std::abs (c[0]) < 1.0, c[0], "c");
            expect ("from A = 440: the single line is 29 cents sharp", std::abs (c[1] - (3.7 + shift)) < 1e-9 && c[1] > 28.0, c[1], "c");
            const auto t = voiceDefaultTicks (vs, concert);
            expect ("from A = 440: only the single line is ticked", ! t[0] && t[1], 0);
            const Vec o = voiceOffsets (vs, concert, t);
            expect ("from A = 440: it moves down to the note, the section stays", o[0] == 0.0 && std::abs (o[1] + c[1]) < 1e-9, o[1], "c");
            expect ("from A = 440: nothing wide is moved, so no advice", voiceSteer (vs, concert, t) == -1, voiceSteer (vs, concert, t));
        }
        {
            const auto t = voiceDefaultTicks (vs, found);
            expect ("from the measured A4: the section is ticked, the line (3.7 c off) is not", t[0] && ! t[1], 0);
            const Vec o = voiceOffsets (vs, found, t);
            expect ("from the measured A4: the section would be moved up 25 cents", std::abs (o[0] - 25.3) < 1e-9 && o[1] == 0.0, o[0], "c");
            expect ("from the measured A4: the advice is to move the line to the section instead", voiceSteer (vs, found, t) == 0, voiceSteer (vs, found, t));
            std::vector<bool> none (2, false);
            expect ("... but not while the section is not ticked", voiceSteer (vs, found, none) == -1, voiceSteer (vs, found, none));
        }
        {
            const Vec c = voiceCentsFromTarget (vs, toWide);
            const auto t = voiceDefaultTicks (vs, toWide);
            expect ("to the section: it is the target (0, never ticked), the line is 29 cents above it and ticked", c[0] == 0.0 && ! t[0] && t[1] && std::abs (c[1] - 29.0) < 1e-9, c[1], "c");
            std::vector<bool> both (2, true);
            const Vec o = voiceOffsets (vs, toWide, both);
            expect ("to the section: ticking the target itself moves nothing of it", o[0] == 0.0 && std::abs (o[1] + 29.0) < 1e-9, o[1], "c");
            expect ("to the section: no advice (what moves, moves whole)", voiceSteer (vs, toWide, both) == -1, voiceSteer (vs, toWide, both));
        }
        // the A4 a search starts on: the measured one - unless it was measured from too little music and somebody sits on the note at A = 440
        expect ("5.2 s measured for a 2.7 s note is too little", referenceIsWeak (5.2, 2.7), 1);
        expect ("3.2 s is too little whatever the note", referenceIsWeak (3.2, 0.5), 1);
        expect ("13 s measured for a 2.7 s note is enough", ! referenceIsWeak (13.0, 2.7), 0);
        expect ("22 s for a 6 s note is enough; 10 s for a 6 s note is not", ! referenceIsWeak (22.0, 6.0) && referenceIsWeak (10.0, 6.0), 0);
        expect ("start: a thin measurement gives way to A = 440 when a voice sits on it there", voiceStartA4 (vs, true) == 440.0, voiceStartA4 (vs, true), "Hz");
        expect ("start: a sound measurement is kept", voiceStartA4 (vs, false) == 446.4, voiceStartA4 (vs, false), "Hz");
        {
            VoiceSet choir = vs; choir.a4 = 432.0; choir.C = { Vec (3, -13.0), Vec (3, -3.0), Vec (3, 7.0) }; choir.strength = { 0.5, 1.0, 0.7 }; choir.info.clear();
            expect ("start: a thin measurement is kept when nobody is nearer the note at A = 440 (a choir a third of a semitone flat)", voiceStartA4 (choir, true) == 432.0, voiceStartA4 (choir, true), "Hz");
            expect ("no description, no advice", voiceSteer (choir, found, { true, true, true }) == -1, 0);
        }
        {   // two wide voices and one single line: the advice names the stronger wide voice; with no single line there is none
            VoiceSet three = vs; three.C = { Vec (3, -25.0), Vec (3, 0.0), Vec (3, 20.0) }; three.strength = { 0.6, 1.0, 0.8 };
            VoiceInfo w2 = wide; w2.left = 0.3; three.info = { wide, thin, w2 };
            expect ("advice: of two wide voices being moved, the stronger", voiceSteer (three, found, { true, false, true }) == 2, voiceSteer (three, found, { true, false, true }));
            three.info = { wide, w2, w2 };
            expect ("advice: none when nothing moves whole", voiceSteer (three, found, { true, false, true }) == -1, 0);
        }
        {   // 3.88.0: how far each voice goes
            const auto t = voiceDefaultTicks (vs, concert);
            const Vec all = voiceOffsets (vs, concert, t), most = voiceOffsets (vs, concert, t, { 1.0, 0.85 }), over = voiceOffsets (vs, concert, t, { 1.0, 7.0 }), under = voiceOffsets (vs, concert, t, { 1.0, -1.0 });
            expect ("how far: 85 % of the way is 85 % of the move", std::abs (most[1] - 0.85 * all[1]) < 1e-9 && most[0] == 0.0, most[1], "c");
            expect ("how far: never more than all the way, never backwards", over[1] == all[1] && under[1] == 0.0, over[1], "c");
        }
        expect ("words: 3 % is hardly any", fractionWords (0.03) == "hardly any", 0);
        expect ("words: 18 % is about a fifth", fractionWords (0.18) == "about a fifth", 0);
        expect ("words: 25 % is about a quarter", fractionWords (0.25) == "about a quarter", 0);
        expect ("words: 90 % is most", fractionWords (0.9) == "most", 0);
    }
    std::printf (failures == 0 ? "ALL OK\n" : "%d FAILED\n", failures);
    return failures == 0 ? 0 : 1;
}
