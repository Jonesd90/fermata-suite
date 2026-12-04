#include "Engine.h"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <cstdlib>

namespace rehar
{
namespace
{
double dbLin (double db) { return db <= -59.5 ? 0.0 : std::pow (10.0, db / 20.0); }
double roundEven (double x) { return std::nearbyint (x); }
size_t pow2Round (double sr2, double seconds) { return (size_t) std::pow (2.0, roundEven (std::log2 (seconds * sr2))); }
double clip (double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
double smoothstep (double u) { u = clip (u, 0, 1); return u * u * (3 - 2 * u); }

/** np.interp on the frequency axis of a padded FFT (bin i is at i * df), done directly. */
double interpUniform (const Vec& sp, double df, double x)
{
    const double pos = x / df;
    if (pos <= 0.0) return sp.front();
    if (pos >= (double) (sp.size() - 1)) return sp.back();
    const size_t j = (size_t) pos;
    return sp[j] + (sp[j + 1] - sp[j]) * (pos - (double) j);
}

Vec combScore (const Vec& sp, double df, const Vec& fcs, int nharm)
{
    Vec s (fcs.size(), 0.0);
    for (size_t k = 0; k < fcs.size(); ++k)
        for (int h = 1; h <= nharm; ++h) s[k] += std::log (interpUniform (sp, df, fcs[k] * (double) h) + 1e-9);
    return s;
}

/** np.arange (start, stop, step) */
Vec arange (double start, double stop, double step)
{
    const long n = (long) std::ceil ((stop - start) / step);
    Vec v; if (n > 0) v.reserve ((size_t) n);
    for (long i = 0; i < n; ++i) v.push_back (start + (double) i * step);
    return v;
}

struct Decimated { std::vector<std::vector<float>> x; int sr2 = 0; };
Decimated decimateAll (const std::vector<Span>& chans, int sr)
{
    Decimated d; d.x.resize (chans.size());
    parallelFor (chans.size(), [&] (size_t c) { decimateTo (chans[c].p, chans[c].n, sr, d.x[c]); });
    d.sr2 = (sr + 23999) / 24000 <= 1 ? sr : sr / ((sr + 23999) / 24000);
    return d;
}

/** The spectrum of the channels added by power (the prototype's spec_at): sqrt (sum (w * |rfft|)^2) at time t. */
bool powerSpectrumAt (const Decimated& d, const Vec& ws, const Vec& win, size_t N, size_t pad, double tSeg0, double t, Vec& out)
{
    const long i = (long) roundEven ((t - tSeg0) * d.sr2) - (long) (N / 2);
    if (i < 0 || (size_t) i + N > d.x[0].size()) return false;
    Vec buf (N), mag;
    out.assign (N * pad / 2 + 1, 0.0);
    for (size_t c = 0; c < d.x.size(); ++c)
    {
        for (size_t k = 0; k < N; ++k) buf[k] = (double) d.x[c][(size_t) i + k] * win[k];
        rfftMagnitude (buf.data(), N, N * pad, mag);
        for (size_t k = 0; k < out.size(); ++k) { const double v = ws[c] * mag[k]; out[k] += v * v; }
    }
    for (auto& v : out) v = std::sqrt (v);
    return true;
}

/** exp (i * sign * h * phi[k]) */
CVec phasor (const Vec& phi, double h, double sign)
{
    CVec b (phi.size());
    for (size_t k = 0; k < phi.size(); ++k) { const double a = sign * h * phi[k]; b[k] = cplx (std::cos (a), std::sin (a)); }
    return b;
}

Vec cumPhase (const Vec& f, double sr)
{
    Vec phi (f.size()); double acc = 0.0;
    for (size_t i = 0; i < f.size(); ++i) { acc += f[i]; phi[i] = 2.0 * kPi * acc / sr; }
    return phi;
}

double maxOf (const Vec& v) { return v.empty() ? 0.0 : *std::max_element (v.begin(), v.end()); }
double minOf (const Vec& v) { return v.empty() ? 0.0 : *std::min_element (v.begin(), v.end()); }
double meanOf (const Vec& v) { return v.empty() ? 0.0 : std::accumulate (v.begin(), v.end(), 0.0) / (double) v.size(); }
} // namespace

// ================================================================================================== measuring a note
bool looksLikeTimecode (const Span& x, int sr)
{
    if (x.p == nullptr || sr <= 0 || x.n < (size_t) sr) return false;                 // under a second: cannot tell
    const size_t blk = (size_t) (0.2 * sr), sub = std::max<size_t> (8, (size_t) (0.02 * sr)), nb = x.n / blk;
    const size_t step = std::max<size_t> (1, nb / 40);
    int loud = 0, steady = 0;
    for (size_t b = 0; b < nb; b += step)
    {
        const float* p = x.p + b * blk;
        double pk = 0, ss = 0; size_t zc = 0;
        for (size_t k = 0; k < blk; ++k) { const double v = p[k]; pk = std::max (pk, std::abs (v)); ss += v * v; if (k > 0 && ((p[k - 1] < 0.0f) != (p[k] < 0.0f))) ++zc; }
        if (pk < 0.003) continue;                                                      // silence (below -50 dBFS)
        ++loud;
        const double rms = std::sqrt (ss / (double) blk), crest = pk / (rms + 1e-12), zcr = (double) zc / 0.2;
        double m = 0, m2 = 0; size_t cnt = 0;                                          // how much the level of 20 ms pieces moves
        for (size_t q = 0; q + sub <= blk; q += sub) { double e = 0; for (size_t k = 0; k < sub; ++k) e += (double) p[q + k] * (double) p[q + k]; e = std::sqrt (e / (double) sub); m += e; m2 += e * e; ++cnt; }
        m /= (double) std::max<size_t> (1, cnt); const double cv = std::sqrt (std::max (0.0, m2 / (double) std::max<size_t> (1, cnt) - m * m)) / (m + 1e-12);
        if (crest < 1.9 && cv < 0.06 && zcr > 1200.0 && zcr < 6000.0) ++steady;
    }
    return loud >= 5 && steady * 5 >= loud * 4;
}

Tracking trackingInputs (const std::vector<Span>& seg, int sr, double fLo, double fHi, const Vec& visGainDb, int kmax)
{
    const size_t nch = seg.size();
    Vec w (nch, 1.0);
    for (size_t c = 0; c < nch && c < visGainDb.size(); ++c) w[c] = dbLin (visGainDb[c]);
    Tracking t;
    if (nch == 1) { t.channels = { 0 }; t.weights = { 1.0 }; return t; }
    const auto sos = butterBandpass (2, std::max (20.0, 0.8 * fLo), std::min (0.45 * 24000.0, 3.0 * fHi), 24000.0);
    Vec en (nch);
    parallelFor (nch, [&] (size_t c)
    {
        std::vector<float> x2; decimateTo (seg[c].p, seg[c].n, sr, x2);
        Vec xd (x2.begin(), x2.end());
        const Vec y = sosfilt (sos, xd);
        double s = 0.0; for (double v : y) s += v * v;
        en[c] = (y.empty() ? 0.0 : s / (double) y.size()) * w[c] * w[c];
    });
    std::vector<size_t> order (nch); std::iota (order.begin(), order.end(), (size_t) 0);
    std::stable_sort (order.begin(), order.end(), [&] (size_t a, size_t b) { return en[a] < en[b]; });
    std::reverse (order.begin(), order.end());
    std::vector<size_t> top;
    for (size_t i = 0; i < order.size() && (int) i < kmax; ++i) if (en[order[i]] > 0) top.push_back (order[i]);
    if (top.empty()) throw std::runtime_error ("Nothing to measure: the box is silent on every track, or every channel is turned down in the visual mixer.");
    double mx = 0.0; for (auto c : top) mx = std::max (mx, w[c]);
    for (auto c : top) { t.channels.push_back ((int) c); t.weights.push_back (w[c] / mx); }
    return t;
}

Track trackNote (const std::vector<Span>& chans, const Vec& ws, int sr, double tSeg0, double t0, double t1, double fLo, double fHi, double hopS)
{
    const auto d = decimateAll (chans, sr);
    const double sr2 = d.sr2;
    const size_t N = pow2Round (sr2, 0.34), pad = 4;
    const Vec win = hanning (N);
    const double df = sr2 / (double) (N * pad);
    const int nharm = (int) std::max (1.0, std::min (6.0, 0.42 * sr2 / fHi));
    const double span = std::max (1.0, 1200.0 * std::log2 (fHi / fLo));
    Vec cand;
    { const long nc = (long) std::ceil ((span + 3.0) / 3.0); for (long k = 0; k < nc; ++k) cand.push_back (fLo * std::pow (2.0, (double) (k * 3) / 1200.0)); }
    Vec acc (cand.size(), 0.0), sp;
    int n = 0;
    for (double t : arange (t0, t1, 0.05))
        if (powerSpectrumAt (d, ws, win, N, pad, tSeg0, t, sp)) { const Vec s = combScore (sp, df, cand, nharm); for (size_t k = 0; k < acc.size(); ++k) acc[k] += s[k]; ++n; }
    if (n == 0) throw std::runtime_error ("Selection is too close to the start/end of the file.");
    const double fc = cand[(size_t) (std::max_element (acc.begin(), acc.end()) - acc.begin())];
    Vec grid;
    { const long ng = (long) std::ceil ((70.1 + 70.0) / 0.5); for (long k = 0; k < ng; ++k) grid.push_back (fc * std::pow (2.0, (-70.0 + (double) k * 0.5) / 1200.0)); }
    Track tr; tr.ts = arange (t0, t1, hopS);
    Vec f0 (tr.ts.size(), 0.0); std::vector<char> ok (tr.ts.size(), 0);
    for (size_t k = 0; k < tr.ts.size(); ++k)
        if (powerSpectrumAt (d, ws, win, N, pad, tSeg0, tr.ts[k], sp))
        {
            const Vec s = combScore (sp, df, grid, nharm);
            f0[k] = grid[(size_t) (std::max_element (s.begin(), s.end()) - s.begin())]; ok[k] = 1;
        }
    Vec tOk, fOk;
    for (size_t k = 0; k < ok.size(); ++k) if (ok[k]) { tOk.push_back (tr.ts[k]); fOk.push_back (f0[k]); }
    if (tOk.size() < 5) throw std::runtime_error ("Could not track a pitch in that selection.");
    f0 = interp (tr.ts, tOk, fOk);
    tr.f0 = gaussianFilter1d (medianFilter (f0, 5), 1.5, Edge::Nearest);
    return tr;
}

namespace
{
/** The comb score of every candidate pitch (every 2 cents inside +-halfCents of fMid) at every time of the grid ts. */
struct CombField
{
    Vec cents, cand;
    std::vector<Vec> emis;
    std::vector<char> ok;
    double fMid = 0.0, halfCents = 0.0;
};
CombField combField (const Decimated& d, const Vec& ws, double tSeg0, const Vec& ts, double fMid, double halfCents)
{
    CombField F; F.fMid = fMid; F.halfCents = halfCents;
    const double sr2 = d.sr2;
    const size_t N = pow2Round (sr2, 0.34), pad = 4;
    const Vec win = hanning (N);
    const double df = sr2 / (double) (N * pad);
    const double fTop = fMid * std::pow (2.0, halfCents / 1200.0);
    const int nharm = (int) std::max (1.0, std::min (6.0, 0.42 * sr2 / fTop));
    const double step = 2.0;
    const int nc = (int) std::ceil (2.0 * halfCents / step) + 1;
    F.cents.resize ((size_t) nc); F.cand.resize ((size_t) nc);
    for (int k = 0; k < nc; ++k) { F.cents[(size_t) k] = -halfCents + step * k; F.cand[(size_t) k] = fMid * std::pow (2.0, F.cents[(size_t) k] / 1200.0); }
    const size_t nf = ts.size();
    F.emis.resize (nf); F.ok.assign (nf, 0);
    Vec sp;
    for (size_t k = 0; k < nf; ++k)
        if (powerSpectrumAt (d, ws, win, N, pad, tSeg0, ts[k], sp))
        {
            Vec sc = combScore (sp, df, F.cand, nharm);
            const double mx = maxOf (sc);
            for (auto& v : sc) v -= mx;
            F.emis[k] = std::move (sc); F.ok[k] = 1;
        }
    size_t nok = 0; for (char c : F.ok) nok += (size_t) c;
    if (nok < 5) throw std::runtime_error ("Could not track a pitch in that selection.");
    return F;
}

/** The best path of the comb score through time, for one voice. The path is drawn towards the middle (prior) and moves smoothly; cents within keepOut of any of the
    'avoid' lines (on the same time grid) are not allowed. Returns the line in Hz. */
Vec combViterbi (const CombField& F, size_t nf, double prior, const std::vector<Vec>& avoid, double keepOut, double lambda = 0.25)
{
    const double halfCents = F.halfCents;
    const int nc = (int) F.cents.size();
    const double step = 2.0, dref = 10.0;
    const Vec& cents = F.cents;
    std::vector<Vec> avc;                                                   // the lines to keep clear of, in cents from fMid
    for (auto& l : avoid) { Vec a (nf); for (size_t k = 0; k < nf && k < l.size(); ++k) a[k] = 1200.0 * std::log2 (l[k] / F.fMid); avc.push_back (std::move (a)); }
    std::vector<std::vector<int>> from (nf, std::vector<int> ((size_t) nc, 0));
    Vec prev ((size_t) nc, 0.0);
    bool first = true;
    const int maxJump = (int) std::ceil (45.0 / step);
    for (size_t k = 0; k < nf; ++k)
    {
        Vec cur ((size_t) nc, 0.0);
        for (int c = 0; c < nc; ++c)
        {
            double e = (F.ok[k] ? F.emis[k][(size_t) c] : 0.0) - prior * (cents[(size_t) c] / halfCents) * (cents[(size_t) c] / halfCents);
            for (auto& a : avc) if (std::abs (cents[(size_t) c] - a[k]) < keepOut) { e -= 1.0e4; break; }
            if (first) { cur[(size_t) c] = e; continue; }
            double bv = -1e300; int bi = c;
            for (int q = std::max (0, c - maxJump); q <= std::min (nc - 1, c + maxJump); ++q)
            {
                const double dc = (cents[(size_t) c] - cents[(size_t) q]) / dref;
                const double v = prev[(size_t) q] - lambda * dc * dc;
                if (v > bv) { bv = v; bi = q; }
            }
            cur[(size_t) c] = bv + e; from[k][(size_t) c] = bi;
        }
        prev = cur; first = false;
    }
    int c = (int) (std::max_element (prev.begin(), prev.end()) - prev.begin());
    Vec f0 (nf);
    for (size_t k = nf; k-- > 0;) { f0[k] = F.cand[(size_t) c]; c = from[k][(size_t) c]; }
    return gaussianFilter1d (medianFilter (f0, 5), 1.5, Edge::Nearest);
}

Vec combPath (const Decimated& d, const Vec& ws, double tSeg0, const Vec& ts, double fMid, double halfCents, double prior, const std::vector<Vec>& avoid, double keepOut, double lambda = 0.25)
{
    return combViterbi (combField (d, ws, tSeg0, ts, fMid, halfCents), ts.size(), prior, avoid, keepOut, lambda);
}
} // namespace

Track trackNoteLocked (const std::vector<Span>& chans, const Vec& ws, int sr, double tSeg0, double t0, double t1, double fLo, double fHi, double hopS, double prior)
{
    const auto d = decimateAll (chans, sr);
    Track tr; tr.ts = arange (t0, t1, hopS);
    const double fMid = std::sqrt (fLo * fHi), hw = std::max (15.0, 600.0 * std::log2 (fHi / fLo));        // the box: its middle and half width in cents
    const CombField F = combField (d, ws, tSeg0, tr.ts, fMid, hw + 6.0);
    const size_t nf = tr.ts.size();
    // WHICH voice: a firm pull towards the middle of the box, so a louder voice beside the boxed one is not taken for it. The path is then rather flat (vibrato is
    // smeared in the picture): only a first guess, the vibrato is followed by the refinement.
    tr.f0 = combViterbi (F, nf, 2.0 * prior, {}, 0.0);
    return tr;
}

int detectPartial (const std::vector<Span>& chans, const Vec& ws, int sr, double tSeg0, const Vec& ts, const Vec& f0)
{
    try
    {
        const auto d = decimateAll (chans, sr);
        const double sr2 = d.sr2;
        const size_t N = pow2Round (sr2, 0.34), pad = 4;
        const Vec win = hanning (N);
        const double df = sr2 / (double) (N * pad);
        const size_t nb = N * pad / 2 + 1;
        const double fm = median (f0);
        Vec P (nb, 0.0), buf (N), mag;
        int n = 0;
        for (int k = 0; k < 30; ++k)
        {
            const double t = ts.front() + (ts.back() - ts.front()) * (double) k / 29.0;           // np.linspace (ts[0], ts[-1], 30)
            const long i = (long) roundEven ((t - tSeg0) * sr2) - (long) (N / 2);
            if (i < 0 || (size_t) i + N > d.x[0].size()) continue;
            for (size_t c = 0; c < d.x.size(); ++c)
            {
                for (size_t q = 0; q < N; ++q) buf[q] = (double) d.x[c][(size_t) i + q] * win[q];
                rfftMagnitude (buf.data(), N, N * pad, mag);
                for (size_t q = 0; q < nb; ++q) { const double v = ws[c] * mag[q]; P[q] += v * v; }
            }
            ++n;
        }
        if (n < 3) return 1;
        Vec db (nb);
        for (size_t q = 0; q < nb; ++q) db[q] = 10.0 * std::log10 (P[q] / (double) n + 1e-18);
        auto level = [&] (double f)
        {
            double best = -999.0; bool any = false;
            for (size_t q = 0; q < nb; ++q) { const double fq = (double) q * df; if (fq >= f * std::pow (2.0, -60.0 / 1200.0) && fq <= f * std::pow (2.0, 60.0 / 1200.0)) { best = any ? std::max (best, db[q]) : db[q]; any = true; } }
            return any ? best : -999.0;
        };
        for (int k : { 4, 3, 2 })
        {
            if (fm / k < 45.0) continue;
            Vec sel;
            for (size_t q = 0; q < nb; ++q) { const double fq = (double) q * df; if (fq >= 0.8 * fm / k && fq <= 1.1 * fm) sel.push_back (db[q]); }
            const double floorDb = median (sel);
            const double Lk = level (fm);
            Vec L; for (int j = 1; j < k; ++j) L.push_back (level (fm * j / k));
            if (Lk < floorDb + 6) continue;
            bool all6 = true, all20 = true;
            for (double l : L) { if (l < floorDb + 6) all6 = false; if (l < Lk - 20) all20 = false; }
            if (all6 && L[0] >= Lk - 12 && all20) return k;
        }
    }
    catch (...) {}
    return 1;
}

Vec refineTrack (const std::vector<Span>& chans, const Vec& ws, int sr, double tSeg0, const Vec& tsIn, const Vec& f0In, double bw, int nh, int iters, double smoothS)
{
    const Vec& ts = tsIn;
    Vec f0 = gaussianFilter1d (f0In, 4.0, Edge::Nearest);
    const long i0 = std::max<long> (0, (long) ((ts.front() - tSeg0) * sr));
    const long i1 = std::min<long> ((long) chans[0].n, (long) ((ts.back() - tSeg0) * sr));
    if (i1 <= i0) return f0;
    const size_t n = (size_t) (i1 - i0);
    Vec tt (n);
    for (size_t k = 0; k < n; ++k) tt[k] = tSeg0 + (double) (i0 + (long) k) / sr;
    std::vector<Vec> sigs (chans.size());
    for (size_t c = 0; c < chans.size(); ++c) { sigs[c].assign (chans[c].p + i0, chans[c].p + i1); }
    const int dec = std::max (1, (int) (sr / 400));
    Vec td; for (size_t k = 0; k < n; k += (size_t) dec) td.push_back (tt[k]);
    const double rate = (double) sr / dec;
    for (int it = 0; it < iters; ++it)
    {
        const Vec phi = cumPhase (interp (tt, ts, f0), sr);
        Vec num (td.size(), 0.0), den (td.size(), 0.0);
        const double f0max = maxOf (f0);
        for (int h = 1; h <= nh; ++h)
        {
            if (h * f0max > 0.45 * sr) break;
            const CVec base = phasor (phi, h, -1.0);
            std::vector<Vec> pn (sigs.size(), Vec (td.size(), 0.0)), pd (sigs.size(), Vec (td.size(), 0.0));
            parallelFor (sigs.size(), [&] (size_t c)
            {
                CVec z (n);
                for (size_t k = 0; k < n; ++k) z[k] = sigs[c][k] * base[k];
                const CVec lp = lowpassGaussian (z, sr, bw);
                Vec ang (td.size()), p2 (td.size());
                for (size_t k = 0; k < td.size(); ++k) { const cplx a = lp[k * (size_t) dec]; ang[k] = std::atan2 (a.imag(), a.real()); p2[k] = std::norm (a); }
                const Vec g = gradient (unwrap (ang));
                const Vec wgt = gaussianFilter1d (p2, 0.05 * rate);
                for (size_t k = 0; k < td.size(); ++k)
                {
                    const double inst = g[k] * rate / (2.0 * kPi), wg = wgt[k] * ws[c] * ws[c];
                    pn[c][k] = wg * inst / h; pd[c][k] = wg;
                }
            });
            for (size_t c = 0; c < sigs.size(); ++c) for (size_t k = 0; k < td.size(); ++k) { num[k] += pn[c][k]; den[k] += pd[c][k]; }
        }
        Vec q (td.size()); for (size_t k = 0; k < td.size(); ++k) q[k] = num[k] / (den[k] + 1e-30);
        const Vec dlt = gaussianFilter1d (q, smoothS * rate);
        const Vec add = interp (ts, td, dlt);
        for (size_t k = 0; k < f0.size(); ++k) f0[k] += add[k];
    }
    return f0;
}

Vec refineTrackLocked (const std::vector<Span>& chans, const Vec& ws, int sr, double tSeg0, const Vec& tsIn, const Vec& f0In, double b0, bool wide)
{
    // the line is followed a little beyond the note's ends too (held flat there to begin with), so the filters see real sound right up to its ends
    const double hop = tsIn.size() > 1 ? (tsIn.back() - tsIn.front()) / (double) (tsIn.size() - 1) : 0.02;
    const size_t nPad = (size_t) std::floor (0.2 / hop);
    Vec ts, f0;
    for (size_t k = nPad; k > 0; --k) { ts.push_back (tsIn.front() - (double) k * hop); f0.push_back (f0In.front()); }
    ts.insert (ts.end(), tsIn.begin(), tsIn.end()); f0.insert (f0.end(), f0In.begin(), f0In.end());
    for (size_t k = 1; k <= nPad; ++k) { ts.push_back (tsIn.back() + (double) k * hop); f0.push_back (f0In.back()); }
    const long i0 = std::max<long> (0, (long) ((ts.front() - tSeg0) * sr));
    const long i1 = std::min<long> ((long) chans[0].n, (long) ((ts.back() - tSeg0) * sr));
    if (i1 <= i0) return f0In;
    const size_t n = (size_t) (i1 - i0);
    Vec tt (n);
    for (size_t k = 0; k < n; ++k) tt[k] = tSeg0 + (double) (i0 + (long) k) / sr;
    const size_t useCh = std::min<size_t> (chans.size(), 4);                      // (the strongest come first)
    std::vector<Vec> sigs (useCh);
    for (size_t c = 0; c < useCh; ++c) sigs[c].assign (chans[c].p + i0, chans[c].p + i1);
    const int dec = std::max (1, (int) (sr / 400));
    Vec td; for (size_t k = 0; k < n; k += (size_t) dec) td.push_back (tt[k]);
    const double rate = (double) sr / dec;
    const int nhMax = 8;
    struct Stage { double scale, smoothS; int iters; };
    // from wide and slow to narrow and quick. The wide one starts with a window twice as wide, so a voice that swings far from where the line is (a big vibrato) is still
    // caught: use it only where no other voice is near (they would be caught too).
    static const Stage narrow[] = { { 1.0, 0.03, 4 }, { 0.8, 0.025, 3 }, { 0.6, 0.02, 3 } };
    static const Stage broad[] = { { 2.0, 0.04, 4 }, { 1.4, 0.03, 3 }, { 1.0, 0.025, 3 }, { 0.6, 0.02, 3 } };
    const Stage* stages = wide ? broad : narrow;
    const size_t nStages = wide ? 4 : 3;
    for (size_t si = 0; si < nStages; ++si)
        for (int it = 0, nIt = stages[si].iters; it < nIt; ++it)
        {
            const Stage& st = stages[si];
            const Vec phi = cumPhase (interp (tt, ts, f0), sr);
            const double f0max = maxOf (f0);
            std::vector<Vec> qh, wh;                                    // per overtone: the estimated shift of the fundamental (Hz) and its weight, on the td grid
            // 3.80.0: the overtones are counted first (up to the eighth, under 0.45 of the rate - as the loop that did them one after another stopped),
            // and every (overtone, channel) pair is ONE job, so all the cores work (it was one thread for each channel, four at most, an overtone at a
            // time); and of the filtered signal only the values that are read - every dec-th - are made (lowpassGaussianAt). The sums are the same.
            int nH = 0;
            for (int h = 1; h <= nhMax; ++h) { if (h * f0max * 1.05 > 0.45 * sr) break; nH = h; }
            if (nH == 0) break;
            const size_t nC = sigs.size(), nT = td.size();
            std::vector<CVec> bases ((size_t) nH);
            parallelFor ((size_t) nH, [&] (size_t j) { bases[j] = phasor (phi, (double) (j + 1), -1.0); });
            std::vector<Vec> pn ((size_t) nH * nC), pd ((size_t) nH * nC);
            parallelFor ((size_t) nH * nC, [&] (size_t job)
            {
                const size_t j = job / nC, c = job % nC;
                const int h = (int) j + 1;
                const double bw = std::min (160.0, b0 * st.scale * (double) h);       // the same width in pitch at every overtone: a neighbour a few Hz away stays out of all of them
                const CVec& base = bases[j];
                CVec z (n);
                for (size_t k = 0; k < n; ++k) z[k] = sigs[c][k] * base[k];
                const CVec lp = lowpassGaussianAt (z, sr, bw, (size_t) dec);
                Vec ang (nT), p2 (nT);
                for (size_t k = 0; k < nT; ++k) { const cplx a = lp[k]; ang[k] = std::atan2 (a.imag(), a.real()); p2[k] = std::norm (a); }
                const Vec g = gradient (unwrap (ang));
                const Vec wgt = gaussianFilter1d (p2, 0.05 * rate);
                pn[job].resize (nT); pd[job].resize (nT);
                for (size_t k = 0; k < nT; ++k) { const double inst = g[k] * rate / (2.0 * kPi), wg = wgt[k] * ws[c] * ws[c]; pn[job][k] = wg * inst / h; pd[job][k] = wg; }
            });
            for (int h = 1; h <= nH; ++h)
            {
                Vec q (nT, 0.0), w (nT, 0.0);
                for (size_t k = 0; k < nT; ++k)
                {
                    double a = 0, b = 0; for (size_t c = 0; c < nC; ++c) { a += pn[(size_t) (h - 1) * nC + c][k]; b += pd[(size_t) (h - 1) * nC + c][k]; }
                    q[k] = a / (b + 1e-30); w[k] = b * (double) h;
                }
                qh.push_back (std::move (q)); wh.push_back (std::move (w));
            }
            Vec cons (td.size(), 0.0);
            const double sTol = std::max (0.8, 0.4 * b0 * st.scale);      // how far an overtone may differ from the rest (Hz of the fundamental) before it counts for less
            for (size_t k = 0; k < td.size(); ++k)
            {
                double a = 0, b = 0; for (size_t j = 0; j < qh.size(); ++j) { a += wh[j][k] * qh[j][k]; b += wh[j][k]; }
                double m = a / (b + 1e-30);
                for (int pass = 0; pass < 3; ++pass)
                {
                    a = 0; b = 0;
                    for (size_t j = 0; j < qh.size(); ++j) { const double r = (qh[j][k] - m) / sTol; const double w = wh[j][k] / (1.0 + r * r * r * r); a += w * qh[j][k]; b += w; }
                    m = a / (b + 1e-30);
                }
                cons[k] = m;
            }
            const Vec dlt = gaussianFilter1d (cons, st.smoothS * rate);
            const Vec add = interp (ts, td, dlt);
            for (size_t k = 0; k < f0.size(); ++k) f0[k] += add[k];
        }
    return Vec (f0.begin() + (long) nPad, f0.begin() + (long) (nPad + tsIn.size()));
}

namespace
{
/** Takes the sound of one voice (its overtones 1..nh, each through a window bw0*h Hz wide) out of the channels, in place. sig[c][k] is at tStart + k / sr.
    The voice's line is on the grid ts; nothing is taken outside it (and the ends are eased). */
void peelLine (std::vector<Vec>& sig, int sr, double tStart, const Vec& ts, const Vec& line, double bw0, int nh, const Vec* act = nullptr)
{
    if (sig.empty() || sig[0].empty() || ts.size() < 2) return;
    const size_t n = sig[0].size();
    Vec tt (n), w (n);
    for (size_t k = 0; k < n; ++k)
    {
        tt[k] = tStart + (double) k / sr;
        w[k] = smoothstep ((tt[k] - (ts.front() - 0.3)) / 0.08) * smoothstep (((ts.back() + 0.3) - tt[k]) / 0.08);       // (the line is held flat for 0.3 s beyond its ends)
    }
    if (act != nullptr && act->size() == ts.size()) { const Vec a2 = interp (tt, ts, *act); for (size_t k = 0; k < n; ++k) w[k] *= a2[k]; }       // (a sound that is there for a part of the note only)
    const Vec f = interp (tt, ts, line);
    const Vec phi = cumPhase (f, sr);
    const double fmax = maxOf (line);
    for (int h = 1; h <= nh; ++h)
    {
        if (h * fmax * 1.05 > 0.45 * sr) break;
        const CVec base = phasor (phi, h, -1.0);
        parallelFor (sig.size(), [&] (size_t c)
        {
            CVec z (n); for (size_t k = 0; k < n; ++k) z[k] = sig[c][k] * base[k];
            const CVec a = lowpassGaussian (z, sr, bw0 * (double) h);
            for (size_t k = 0; k < n; ++k) sig[c][k] -= w[k] * (a[k] * std::conj (base[k])).real();
        });
    }
}

/** How much sound one voice has in the channels, sample by sample (power, over overtones 1..nh). */
Vec linePower (const std::vector<Vec>& sig, const Vec& ws, int sr, double tStart, const Vec& ts, const Vec& line, int nh, double bw0)
{
    const size_t n = sig[0].size();
    Vec tt (n);
    for (size_t k = 0; k < n; ++k) tt[k] = tStart + (double) k / sr;
    const Vec f = interp (tt, ts, line);
    const Vec phi = cumPhase (f, sr);
    const double fmax = maxOf (line);
    Vec P (n, 0.0);
    for (int h = 1; h <= nh; ++h)
    {
        if (h * fmax * 1.05 > 0.45 * sr) break;
        const CVec base = phasor (phi, h, -1.0);
        std::vector<Vec> part (sig.size());
        parallelFor (sig.size(), [&] (size_t c)
        {
            CVec z (n); for (size_t k = 0; k < n; ++k) z[k] = sig[c][k] * base[k];
            const CVec a = lowpassGaussian (z, sr, bw0 * (double) h);
            part[c].resize (n); for (size_t k = 0; k < n; ++k) part[c][k] = std::norm (a[k]) * ws[c] * ws[c];
        });
        for (const auto& pc : part) for (size_t k = 0; k < n; ++k) P[k] += pc[k];
    }
    return P;
}

/** How much sound one voice has in the channels (power, over overtones 1..nh, inside the line's own time range). */
double lineEnergy (const std::vector<Vec>& sig, const Vec& ws, int sr, double tStart, const Vec& ts, const Vec& line, int nh, double bw0)
{
    const Vec P = linePower (sig, ws, sr, tStart, ts, line, nh, bw0);
    double e = 0;
    for (size_t k = 0; k < P.size(); ++k) { const double t = tStart + (double) k / sr; if (t >= ts.front() && t <= ts.back()) e += P[k]; }
    return e;
}

/** The sound of a line (power over overtones 1..4) and of four lines beside it (45 and 75 cents above and below, the same shape), sample by sample: what a line has to
    stand above to be a voice. */
struct LineRefs
{
    Vec P; std::vector<Vec> R; double tStart = 0.0; int sr = 0;
    double sum (const Vec& v, double a, double b) const
    {
        const long i0 = std::max<long> (0, (long) std::ceil ((a - tStart) * sr)), i1 = std::min<long> ((long) v.size(), (long) std::floor ((b - tStart) * sr));
        double e = 0; for (long k = i0; k < i1; ++k) e += v[(size_t) k]; return e;
    }
    double refMedian (double a, double b) const { Vec r; for (const auto& v : R) r.push_back (sum (v, a, b)); return median (r); }
};
LineRefs lineRefs (const std::vector<Vec>& sig, const Vec& ws, int sr, double tStart, const Vec& ts, const Vec& line)
{
    LineRefs L; L.tStart = tStart; L.sr = sr;
    L.P = linePower (sig, ws, sr, tStart, ts, line, 4, 8.0);
    for (double sh : { 45.0, -45.0, 75.0, -75.0 }) { Vec l2 = line; for (auto& x : l2) x *= std::pow (2.0, sh / 1200.0); L.R.push_back (linePower (sig, ws, sr, tStart, ts, l2, 4, 8.0)); }
    return L;
}

/** Is the line a voice that is there all through the note? Its sound is compared with what is at the same distance on either side of it, stretch by stretch (0.3 s);
    returns the share of the stretches in which it stands clearly above that, and (total) how much it stands above it over the whole note. */
double persistence (const LineRefs& L, const Vec& ts, double* totalRatio = nullptr)
{
    if (totalRatio != nullptr) *totalRatio = L.sum (L.P, ts.front(), ts.back()) / (L.refMedian (ts.front(), ts.back()) + 1e-30);
    const double w = 0.3;
    int good = 0, tot = 0;
    for (double a = ts.front() + 0.05; a + w <= ts.back() - 0.05 + 1e-9; a += w)
    {
        ++tot;
        if (L.sum (L.P, a, a + w) > 3.0 * L.refMedian (a, a + w)) ++good;
    }
    return tot > 0 ? (double) good / (double) tot : 1.0;
}

/** Where a line stands clearly above what is beside it for a stretch of the note only (a piano note that starts, or dies away, inside the box; a singer that joins):
    the longest run of 0.15 s windows (every 0.05 s) in which its sound is more than 4 times that of the lines beside it. a, b: the ends of the run (seconds), ratio: how
    far above the lines beside it it stands over the run. False when no run lasts minLen. */
bool standingRun (const LineRefs& L, const Vec& ts, double minLen, double& a, double& b, double& ratio)
{
    const double win = 0.15, hop = 0.05;
    double bestA = 0, bestB = 0, runA = 0, runB = 0; bool inRun = false;
    for (double w0 = ts.front(); w0 + win <= ts.back() + 1e-9; w0 += hop)
    {
        const bool good = L.sum (L.P, w0, w0 + win) > 4.0 * L.refMedian (w0, w0 + win);
        if (good) { if (! inRun) { runA = w0; inRun = true; } runB = w0 + win; }
        if ((! good || w0 + hop + win > ts.back() + 1e-9) && inRun)
        {
            if (runB - runA > bestB - bestA) { bestA = runA; bestB = runB; }
            inRun = false;
        }
    }
    if (bestB - bestA < minLen) return false;
    a = bestA; b = bestB; ratio = L.sum (L.P, a, b) / (L.refMedian (a, b) + 1e-30);
    return true;
}
} // namespace

Vec refineTrackPeeled (const std::vector<Span>& chans, const Vec& ws, int sr, double tSeg0, const Vec& ts, const Vec& f0In, const std::vector<Vec>& nb, double b0, bool wide, const std::vector<Vec>* nbActive)
{
    const long m = (long) (0.45 * sr);
    const long i0 = std::max<long> (0, (long) ((ts.front() - tSeg0) * sr) - m);
    const long i1 = std::min<long> ((long) chans[0].n, (long) ((ts.back() - tSeg0) * sr) + m);
    if (i1 <= i0) return f0In;
    const double tStart = tSeg0 + (double) i0 / sr;
    std::vector<Vec> clean (chans.size());
    for (size_t c = 0; c < chans.size(); ++c) clean[c].assign (chans[c].p + i0, chans[c].p + i1);
    for (size_t i = 0; i < nb.size(); ++i) peelLine (clean, sr, tStart, ts, nb[i], 8.0, 8, nbActive != nullptr && i < nbActive->size() && ! (*nbActive)[i].empty() ? &(*nbActive)[i] : nullptr);
    std::vector<std::vector<float>> cf (clean.size());
    std::vector<Span> cs;
    for (size_t c = 0; c < clean.size(); ++c) { cf[c].assign (clean[c].begin(), clean[c].end()); cs.push_back ({ cf[c].data(), cf[c].size() }); }
    return refineTrackLocked (cs, ws, sr, tStart, ts, f0In, b0, wide);
}

std::vector<Vec> findNeighbours (const std::vector<Span>& chans, const Vec& ws, int sr, double tSeg0, const Vec& ts, const Vec& f0, double span, int maxVoices, std::vector<Vec>* active)
{
    std::vector<Vec> found;
    if (active != nullptr) active->clear();
    if (chans.empty() || ts.size() < 8 || f0.size() != ts.size()) return found;
    const long m = (long) (0.4 * sr);                                              // a little of the music each side of the note, so the picture of the spectrum is whole at its ends
    const long i0 = std::max<long> (0, (long) ((ts.front() - tSeg0) * sr) - m), i1 = std::min<long> ((long) chans[0].n, (long) ((ts.back() - tSeg0) * sr) + m);
    if (i1 - i0 < sr / 2) return found;
    const double tStart = tSeg0 + (double) i0 / sr;
    std::vector<Vec> sig (chans.size());
    for (size_t c = 0; c < chans.size(); ++c) sig[c].assign (chans[c].p + i0, chans[c].p + i1);
    const double eT = lineEnergy (sig, ws, sr, tStart, ts, f0, 4, 8.0);
    if (eT <= 0.0) return found;
    const Vec P0 = active != nullptr ? linePower (sig, ws, sr, tStart, ts, f0, 4, 8.0) : Vec();       // the boxed voice's own sound, to judge a sound that is only there for a while by
    const double peelBw = 16.0;                                                    // (wide: what is left beside a voice - its own vibrato sidebands - must not be taken for a voice)
    peelLine (sig, sr, tStart, ts, f0, peelBw, 8);                                 // the boxed voice out first
    std::vector<Vec> avoid = { f0 };
    const double fMid = median (f0);
    for (int v = 0; v < maxVoices; ++v)
    {
        std::vector<std::vector<float>> cf (sig.size());
        std::vector<Span> cs;
        for (size_t c = 0; c < sig.size(); ++c) { cf[c].assign (sig[c].begin(), sig[c].end()); cs.push_back ({ cf[c].data(), cf[c].size() }); }
        Vec path;
        try { path = combPath (decimateAll (cs, sr), ws, tStart, ts, fMid, span, 0.0, avoid, 7.0, 0.25); } catch (...) { break; }
        const Vec line = refineTrackLocked (cs, ws, sr, tStart, ts, path, 14.0);
        // is it really a voice? It must stand clear of what is at the same distance on either side of it all through the note (not only in a stretch of it: a
        // line that is only strong where the boxed voice was lost is a piece of that voice), and not be a faint rest of the boxed voice
        const double eN = lineEnergy (sig, ws, sr, tStart, ts, line, 4, 8.0);
        const LineRefs L = lineRefs (sig, ws, sr, tStart, ts, line);
        double ratio = 0.0;
        const double share = persistence (L, ts, &ratio);
        size_t close = 0; for (size_t k = 0; k < line.size(); ++k) if (std::abs (1200.0 * std::log2 (line[k] / f0[k])) < 6.0) ++close;
        if (ratio > 4.0 && share >= 0.7 && eN > 0.01 * eT && close * 2 < line.size())
        {
            found.push_back (line); avoid.push_back (line);
            if (active != nullptr) active->push_back (Vec());                      // (empty: there all through the note)
            peelLine (sig, sr, tStart, ts, line, peelBw, 8);
            continue;
        }
        // not there all through the note. A sound that joins it for a while - a piano note that is struck inside the box, or dies away in it, another singer who
        // comes in - is kept apart too, over the stretch where it stands clear (a steady stretch of 0.3 s at least, well above what is beside it, clearly apart from
        // the boxed voice's own line and not a faint rest of it). Held flat on either side of that stretch.
        double ra = 0.0, rb = 0.0, rr = 0.0;
        const bool sr_ok = active != nullptr && standingRun (L, ts, 0.3, ra, rb, rr);
        if (! sr_ok || rr <= 6.0) break;
        size_t inRun = 0, apart = 0;
        for (size_t k = 0; k < line.size(); ++k) if (ts[k] >= ra && ts[k] <= rb) { ++inRun; if (std::abs (1200.0 * std::log2 (line[k] / f0[k])) >= 6.0) ++apart; }
        if (inRun == 0 || apart * 2 <= inRun || L.sum (L.P, ra, rb) <= 0.03 * L.sum (P0, ra, rb)) break;
        Vec ln = line, act (ts.size(), 0.0);
        size_t kA = ts.size(), kB = 0;
        for (size_t k = 0; k < ts.size(); ++k) if (ts[k] >= ra && ts[k] <= rb) { kA = std::min (kA, k); kB = std::max (kB, k); }
        for (size_t k = 0; k < ts.size(); ++k) { if (k < kA) ln[k] = line[kA]; else if (k > kB) ln[k] = line[kB]; }
        for (size_t k = 0; k < ts.size(); ++k) act[k] = smoothstep ((ts[k] - (ra - 0.05)) / 0.1) * smoothstep (((rb + 0.05) - ts[k]) / 0.1);
        found.push_back (ln); avoid.push_back (ln); active->push_back (act);
        peelLine (sig, sr, tStart, ts, ln, peelBw, 8, &act);
    }
    return found;
}

namespace
{
/** The boxed line can be taken, for a while, by a steady sound beside the voice that has just become strong (a piano note struck under the choir, whose overtones
    lie on the voice's): the line then jumps onto it - 15 cents or more in 60 ms - and stays still for as long as that sound is the strongest, a thing no voice does. For each such
    stretch the sound is taken out of the channels, the voice is looked for again near where it was just before and after (a path through the comb scores, in 45 cents
    either side of that), and when it is there, standing clear, and nearer to that than the steady line was, the stretch of f0 is the voice's. The steady line is then kept (in
    part, with when it sounds) so the retune leaves it alone. Returns true when a stretch was put right. */
bool recoverCaptured (const std::vector<Span>& chans, const Vec& ws, int sr, double tSeg0, const Vec& ts, Vec& f0, std::vector<Vec>& part, std::vector<Vec>& partAct)
{
    const size_t n = ts.size();
    if (n < 40 || f0.size() != n || chans.empty()) return false;
    const double hop = (ts.back() - ts.front()) / (double) (n - 1);
    const long ctx = std::max<long> (6, (long) std::lround (0.4 / hop)), gap = std::max<long> (1, (long) std::lround (0.06 / hop)), three = 3;
    const long minLen = (long) std::lround (0.25 / hop), maxLen = (long) std::lround (2.5 / hop), settle = (long) std::lround (0.2 / hop);
    const double ref = median (f0);
    Vec cF (n); for (size_t k = 0; k < n; ++k) cF[k] = 1200.0 * std::log2 (f0[k] / ref);
    auto medRange = [&] (long a, long b, bool& ok)
    {
        a = std::max<long> (0, a); b = std::min<long> ((long) n, b);
        Vec w; for (long k = a; k < b; ++k) w.push_back (cF[(size_t) k]);
        ok = w.size() >= 4; return ok ? median (w) : 0.0;
    };
    bool any = false;
    long k = ctx;
    while (k + three + settle < (long) n)
    {
        const double jump = cF[(size_t) (k + three)] - cF[(size_t) k];
        if (std::abs (jump) < 15.0) { ++k; continue; }
        // the line after the jump must be still for the next 0.2 s
        long a = k + three;
        double lo = 1e9, hi = -1e9;
        for (long q = a; q <= a + settle && q < (long) n; ++q) { lo = std::min (lo, cF[(size_t) q]); hi = std::max (hi, cF[(size_t) q]); }
        if (hi - lo > 14.0) { k += three; continue; }
        // how long it stays within 12 cents of where it settled
        Vec w0; for (long q = a; q <= a + settle && q < (long) n; ++q) w0.push_back (cF[(size_t) q]);
        const double plat = median (w0);
        long b = a;
        while (b + 1 < (long) n && b - a < maxLen && std::abs (cF[(size_t) (b + 1)] - plat) <= 12.0) ++b;
        if (b - a < minLen) { k = std::max (k + 1, b); continue; }
        bool okPre = false, okPost = false;
        const double pre = medRange (a - three - gap - ctx, a - three - gap, okPre), post = medRange (b + 1 + gap, b + 1 + gap + ctx, okPost);
        if (! okPre) { k = b + 1; continue; }                                  // (a stretch at the very start of the note: nothing to say where the voice was)
        const double Eend = okPost ? post : pre;
        if (std::abs (plat - pre) < 14.0 && std::abs (plat - Eend) < 14.0) { k = b + 1; continue; }           // (a still stretch that is where the voice was before and after: just a held note)
        const long aPlat = a;                                                    // (where the line has settled on the steady sound)
        a = k;                                                                   // (the stretch is taken from where the line starts to leave the voice)
        // look for the voice again, in the stretch (and 0.15 s round it) of the channels with the steady line taken out
        const long ga = std::max<long> (0, a - (long) std::lround (0.15 / hop)), gb = std::min<long> ((long) n - 1, b + (long) std::lround (0.15 / hop));
        Vec tsub (ts.begin() + ga, ts.begin() + gb + 1);
        // the steady sound as it is, held flat on either side of the stretch: the line on its way to it (and back) is on the voice's own pitch, and is not the sound's
        Vec steady = f0;
        const double s0 = f0[(size_t) aPlat], s1 = f0[(size_t) b];
        for (size_t q = 0; q < n; ++q) { const long qi = (long) q; if (qi < aPlat) steady[q] = s0; else if (qi > b) steady[q] = s1; }
        Vec S (tsub.size()), onset (tsub.size());                                  // (it sounds from where the line leaves the voice)
        for (size_t q = 0; q < S.size(); ++q) { S[q] = steady[(size_t) ga + q]; onset[q] = smoothstep ((tsub[q] - (ts[(size_t) a] - 0.05)) / 0.1); }
        const double m = 0.4;
        const long i0 = std::max<long> (0, (long) ((tsub.front() - tSeg0) * sr - m * sr)), i1 = std::min<long> ((long) chans[0].n, (long) ((tsub.back() - tSeg0) * sr + m * sr));
        if (i1 - i0 < sr / 2) { k = b + 1; continue; }
        const double tStart = tSeg0 + (double) i0 / sr;
        std::vector<Vec> sig (chans.size());
        for (size_t c = 0; c < chans.size(); ++c) sig[c].assign (chans[c].p + i0, chans[c].p + i1);
        Vec Sf (tsub.size()); for (size_t q = 0; q < Sf.size(); ++q) Sf[q] = f0[(size_t) ga + q];
        const Vec Pf = linePower (sig, ws, sr, tStart, tsub, Sf, 4, 8.0);                   // the sound of the line as it was
        auto meanPow = [&] (double x0, double x1) { double e = 0; size_t c = 0; for (size_t q = 0; q < Pf.size(); ++q) { const double t = tStart + (double) q / sr; if (t >= x0 && t < x1) { e += Pf[q]; ++c; } } return c > 0 ? e / (double) c : 0.0; };
        const double lvlJump = meanPow (ts[(size_t) a] + 0.05, ts[(size_t) a] + 0.25) / (meanPow (ts[(size_t) a] - 0.25, ts[(size_t) a] - 0.05) + 1e-30);
        peelLine (sig, sr, tStart, tsub, S, 16.0, 8, &onset);
        std::vector<std::vector<float>> cf (sig.size());
        std::vector<Span> cs;
        for (size_t c = 0; c < sig.size(); ++c) { cf[c].assign (sig[c].begin(), sig[c].end()); cs.push_back ({ cf[c].data(), cf[c].size() }); }
        // where the voice is expected: the line's own pitch before the stretch, carried across to its pitch after it
        Vec E (tsub.size()); double eMid = 0.0;
        for (size_t q = 0; q < E.size(); ++q)
        {
            const double u = std::min (1.0, std::max (0.0, (double) ((long) q + ga - a) / (double) std::max<long> (1, b - a)));
            E[q] = pre + (Eend - pre) * u; eMid += E[q];
        }
        eMid /= (double) E.size();
        const double fMid = ref * std::pow (2.0, eMid / 1200.0);
        Vec path;
        try { path = combPath (decimateAll (cs, sr), ws, tStart, tsub, fMid, 45.0, 10.0, { S }, 7.0); } catch (...) { k = b + 1; continue; }
        const Vec L = refineTrackLocked (cs, ws, sr, tStart, tsub, path, 14.0);
        const LineRefs R = lineRefs (sig, ws, sr, tStart, tsub, L);
        const double ta = ts[(size_t) a], tb = ts[(size_t) b];
        const double ratio = R.sum (R.P, ta, tb) / (R.refMedian (ta, tb) + 1e-30);
        double dF = 0, dL = 0, apart = 0; size_t cnt = 0;
        for (long q = a; q <= b; ++q)
        {
            const size_t qs = (size_t) (q - ga);
            const double cl = 1200.0 * std::log2 (L[qs] / ref);
            dF += std::abs (cF[(size_t) q] - E[qs]); dL += std::abs (cl - E[qs]); apart += std::abs (cl - cF[(size_t) q]); ++cnt;
        }
        dF /= (double) cnt; dL /= (double) cnt; apart /= (double) cnt;
        // (a sound that takes the line has just arrived: the line's sound at least doubles at the jump. A voice that is only swinging in its vibrato does not do that.)
        if (! (lvlJump >= 2.0 && ratio > 4.0 && apart >= 10.0 && dL <= dF + 4.0 && dL <= 30.0)) { k = b + 1; continue; }
        // the voice's own line for the stretch (eased in and out); the steady line is kept, held flat on either side. It sounds from where it took the line for as long as it
        // goes on after the stretch (a struck note dies away slowly): with the voice taken out, it still stands above what is beside it
        Vec act (n, 0.0);
        double te = tb;
        if (b + 4 < (long) n)
        {
            Vec tx (ts.begin() + a, ts.end());
            Vec voice (tx.size()), Sx (tx.size());
            for (size_t q = 0; q < tx.size(); ++q) { const long qi = (long) q + a; voice[q] = qi <= b ? L[(size_t) (qi - ga)] : f0[(size_t) qi]; Sx[q] = steady[(size_t) qi]; }
            const long j0 = std::max<long> (0, (long) ((tx.front() - tSeg0) * sr - m * sr)), j1 = std::min<long> ((long) chans[0].n, (long) ((tx.back() - tSeg0) * sr + m * sr));
            if (j1 - j0 > sr / 2)
            {
                const double tS = tSeg0 + (double) j0 / sr;
                std::vector<Vec> sg (chans.size());
                for (size_t c = 0; c < chans.size(); ++c) sg[c].assign (chans[c].p + j0, chans[c].p + j1);
                peelLine (sg, sr, tS, tx, voice, 16.0, 8);
                const LineRefs Rx = lineRefs (sg, ws, sr, tS, tx, Sx);
                int bad = 0;
                for (double w0 = tb - 0.05; w0 + 0.15 <= ts.back() + 1e-9; w0 += 0.05)
                {
                    const bool good = Rx.sum (Rx.P, w0, w0 + 0.15) > 4.0 * Rx.refMedian (w0, w0 + 0.15);
                    if (good) { te = w0 + 0.15; bad = 0; } else if (++bad >= 2) break;
                }
            }
        }
        for (size_t q = 0; q < n; ++q) act[q] = smoothstep ((ts[q] - (ta - 0.05)) / 0.1) * smoothstep (((te + 0.05) - ts[q]) / 0.1);
        for (long q = a; q <= b; ++q)
        {
            const double ramp = std::min (1.0, std::min ((double) (q - a), (double) (b - q)) / 2.0);              // (two hops each side to blend)
            const size_t qs = (size_t) (q - ga);
            f0[(size_t) q] = std::exp (std::log (f0[(size_t) q]) * (1.0 - ramp) + std::log (L[qs]) * ramp);
        }
        part.push_back (steady); partAct.push_back (act);
        any = true;
        k = b + 1;
    }
    return any;
}
} // namespace

namespace
{
/** A sound that is there for only a part of the note (the line 'part', active over a stretch: a piano note struck inside the box) can have taken the boxed line for
    that stretch: the line then follows the sound - steady, and with a jump where the sound starts or stops - and the voice itself shows up as 'part'. The voice is the one of the
    two lines that keeps to where the voice was just before and just after the stretch (its pitch there, carried across); when that is the other line, the two are swapped over
    the stretch. Returns true when swapped. */
bool resolveCapture (Vec& f0, Vec& part, const Vec& act, const Vec& ts)
{
    const size_t n = ts.size();
    if (n < 16 || f0.size() != n || part.size() != n || act.size() != n) return false;
    size_t ia = n, ib = 0;
    for (size_t k = 0; k < n; ++k) if (act[k] > 0.5) { ia = std::min (ia, k); ib = std::max (ib, k); }
    if (ia >= ib) return false;
    const double hop = (ts.back() - ts.front()) / (double) (n - 1);
    const long ctx = std::max<long> (4, (long) std::lround (0.4 / hop)), gap = std::max<long> (1, (long) std::lround (0.1 / hop));
    const double ref = median (f0);
    Vec cF (n), cL (n);
    for (size_t k = 0; k < n; ++k) { cF[k] = 1200.0 * std::log2 (f0[k] / ref); cL[k] = 1200.0 * std::log2 (part[k] / ref); }
    auto medOf = [&] (long a, long b, bool& ok)           // the middle value of the boxed line over [a, b) (clipped to the note); ok = at least 4 points
    {
        a = std::max<long> (0, a); b = std::min<long> ((long) n, b);
        Vec w; for (long k = a; k < b; ++k) w.push_back (cF[(size_t) k]);
        ok = w.size() >= 4; return ok ? median (w) : 0.0;
    };
    bool okPre = false, okPost = false;
    const double pre = medOf ((long) ia - gap - ctx, (long) ia - gap, okPre), post = medOf ((long) ib + 1 + gap, (long) ib + 1 + gap + ctx, okPost);
    if (! okPre && ! okPost) return false;
    double dF = 0, dL = 0; size_t cnt = 0;
    for (size_t k = ia; k <= ib; ++k)
    {
        const double u = ib > ia ? (double) (k - ia) / (double) (ib - ia) : 0.0;
        const double E = okPre && okPost ? pre + (post - pre) * u : okPre ? pre : post;
        dF += std::abs (cF[k] - E); dL += std::abs (cL[k] - E); ++cnt;
    }
    dF /= (double) cnt; dL /= (double) cnt;
    // a line that has been taken by a steady sound steps where the sound begins or ends; a singer does not jump 12 cents in 60 ms
    double jump = 0.0;
    for (long e : { (long) ia, (long) ib })
        for (long k = e - 4; k <= e + 4; ++k)
        {
            const long q = k + 3;
            if (k < 0 || q >= (long) n) continue;
            jump = std::max (jump, std::abs (cF[(size_t) q] - cF[(size_t) k]));
        }
    if (! (dL + 10.0 < dF && dL < 30.0 && jump >= 12.0)) return false;
    for (size_t k = ia; k <= ib; ++k) std::swap (f0[k], part[k]);
    return true;
}
} // namespace

int measuringDivisor (int sr, double fHi)
{
    // the top of what is followed: the eighth overtone of a line 110 cents above the box's top (a voice beside the note), with the 5 % the
    // loops allow themselves and 3 % for a vibrato's reach; it has to be under 0.45 of the rate, the loops' own limit
    const double need = 8.0 * 1.05 * 1.0656 * 1.03 * fHi / 0.45;
    int d = 1;
    while (sr % (d * 2) == 0 && sr / (d * 2) >= 11000 && (double) (sr / (d * 2)) >= need) d *= 2;
    return d;
}

namespace { NoteMeasure measureNoteAtRate (const std::vector<Span>& chans, const Vec& ws, int sr, double tSeg0, double t0, double t1, double fLo, double fHi, const Hooks& hooks, double prior, bool lookForOthers); }

NoteMeasure measureNote (const std::vector<Span>& chans, const Vec& ws, int sr, double tSeg0, double t0, double t1, double fLo, double fHi, const Hooks& hooks, double prior,
                         bool lookForOthers)
{
    // 3.80.0 (asked for on 28 November 2026: "it takes AGES each time I select a note, the measure of the note"): a note is measured from a copy
    // of the channels at a LOWER RATE - half, a quarter or an eighth, the lowest that still holds everything the measuring follows (the line, the
    // voices up to 110 cents above it, their overtones up to the eighth: measuringDivisor). Every filter of the measuring runs over the whole
    // stretch at the rate it is given, several thousand times for a note with voices beside it, and reads the answer 400 times a second; at
    // 96 kHz a note up to C5 is measured at 12 kHz - an eighth of the work - with the same overtones as before. Times are in seconds
    // throughout, and the copy's samples stand where the original's did (decimateSharp), so the line comes back on the same grid.
    const int down = measuringDivisor (sr, fHi);
    if (down <= 1) return measureNoteAtRate (chans, ws, sr, tSeg0, t0, t1, fLo, fHi, hooks, prior, lookForOthers);
    hooks.report ("Measuring the note", 0.02);
    std::vector<std::vector<float>> low (chans.size());
    parallelFor (chans.size(), [&] (size_t c) { decimateSharp (chans[c].p, chans[c].n, down, low[c]); });
    std::vector<Span> lc; for (auto& v : low) lc.push_back ({ v.data(), v.size() });
    return measureNoteAtRate (lc, ws, sr / down, tSeg0, t0, t1, fLo, fHi, hooks, prior, lookForOthers);
}

namespace
{
NoteMeasure measureNoteAtRate (const std::vector<Span>& chans, const Vec& ws, int sr, double tSeg0, double t0, double t1, double fLo, double fHi, const Hooks& hooks, double prior,
                               bool lookForOthers)
{
    NoteMeasure r;
    hooks.report ("Measuring the note", 0.05);
    const Track tr = trackNoteLocked (chans, ws, sr, tSeg0, t0, t1, fLo, fHi, 0.02, prior);
    hooks.check(); hooks.report ("Measuring the note", 0.15);
    // 1) the line of the voice near the first guess, with wide windows to begin with so the swings of a big vibrato are caught
    Vec f0 = refineTrackLocked (chans, ws, sr, tSeg0, tr.ts, tr.f0, 20.0, true);
    hooks.check(); hooks.report (lookForOthers ? "Looking for the voices beside it" : "Measuring the note", 0.3);
    std::vector<Vec> nbAct;
    std::vector<Vec> nbsAll = lookForOthers ? findNeighbours (chans, ws, sr, tSeg0, tr.ts, f0, 110.0, 2, &nbAct) : std::vector<Vec>();       // "One voice only": nothing beside it
    // the voices that are there all through the note, and (part) the sounds that are there for a part of it only (a piano note struck inside the box), with when (0..1)
    std::vector<Vec> nbs, part, partAct;
    for (size_t i = 0; i < nbsAll.size(); ++i) { if (i < nbAct.size() && ! nbAct[i].empty()) { part.push_back (nbsAll[i]); partAct.push_back (nbAct[i]); } else nbs.push_back (nbsAll[i]); }
    // 2) With louder voices close by, that line can have gone over to one of them for a while, and the voice that was left is then found as a "neighbour" over the same
    //    stretch. The lines found together hold every voice, so the boxed one is picked again moment by moment: the line whose pitch (the middle value over 0.4 s, so a vibrato or a brief mix-up does not count)
    //    is nearest the middle of the box (a line is only given up for another that is clearly nearer: 8 cents). lines[0] is the boxed voice afterwards.
    const double fMidBox = std::sqrt (fLo * fHi);
    // slow[i][k]: line i's pitch in cents from the middle of the box, the middle value over 0.4 s (a vibrato or a brief mix-up does not count)
    auto slowOf = [fMidBox] (const std::vector<Vec>& lines)
    {
        std::vector<Vec> slow;
        for (auto& l : lines)
        {
            Vec c (l.size()); for (size_t k = 0; k < l.size(); ++k) c[k] = 1200.0 * std::log2 (l[k] / fMidBox);
            Vec med (c.size()); const long half = 10;
            for (long k = 0; k < (long) c.size(); ++k) { Vec w; for (long q = std::max<long> (0, k - half); q <= std::min<long> ((long) c.size() - 1, k + half); ++q) w.push_back (c[(size_t) q]); std::nth_element (w.begin(), w.begin() + (long) (w.size() / 2), w.end()); med[(size_t) k] = w[w.size() / 2]; }
            slow.push_back (med);
        }
        return slow;
    };
    // Puts the boxed voice first, moment by moment. Over stretches (brief = false): the line whose slow pitch is nearest the middle of the box, given up only for a line clearly
    // nearer (8 cents). For brief mix-ups (brief = true, when the lines are already right over the long stretches): the line (of those not far apart in the other way round) whose own
    // pitch at that moment is nearest the slow pitch of the boxed one, and it takes a good reason (30 cents' worth) to change from one line to another.
    auto pickBoxed = [&] (std::vector<Vec>& lines, bool brief)
    {
        const size_t L = lines.size(), nf = lines[0].size();
        if (L < 2) return;
        const std::vector<Vec> slow = slowOf (lines);
        size_t first = 0; double bm = 1e300;
        for (size_t i = 0; i < L; ++i) { double m = 0; for (double v : slow[i]) m += std::abs (v); m /= (double) nf; if (m < bm) { bm = m; first = i; } }
        std::vector<size_t> pick (nf, first);
        if (! brief)
        {
            size_t cur = first;
            for (size_t k = 0; k < nf; ++k)
            {
                double bd = std::abs (slow[cur][k]);
                for (size_t i = 0; i < L; ++i) if (std::abs (slow[i][k]) < bd - 8.0) { bd = std::abs (slow[i][k]); cur = i; }
                pick[k] = cur;
            }
        }
        else
        {
            const double penalty = 30.0, cap = 40.0;
            std::vector<Vec> cost (nf, Vec (L, 0.0)); std::vector<std::vector<size_t>> from (nf, std::vector<size_t> (L, 0));
            for (size_t k = 0; k < nf; ++k)
            {
                for (size_t i = 0; i < L; ++i)
                {
                    const double own = 1200.0 * std::log2 (lines[i][k] / fMidBox), e = std::min (cap, std::abs (own - slow[first][k]));
                    if (k == 0) { cost[k][i] = e; continue; }
                    double bv = 1e300; size_t bi = i;
                    for (size_t q = 0; q < L; ++q) { const double v = cost[k - 1][q] + (q == i ? 0.0 : penalty); if (v < bv) { bv = v; bi = q; } }
                    cost[k][i] = bv + e; from[k][i] = bi;
                }
            }
            size_t st = 0; for (size_t i = 1; i < L; ++i) if (cost[nf - 1][i] < cost[nf - 1][st]) st = i;
            for (size_t k = nf; k-- > 0;) { pick[k] = st; if (k > 0) st = from[k][st]; }
        }
        std::vector<Vec> now = lines;
        for (size_t k = 0; k < nf; ++k) if (pick[k] != 0) std::swap (now[0][k], now[pick[k]][k]);
        lines = now;
    };
    std::vector<Vec> found = { f0 }; for (auto& l : nbs) found.push_back (l);
    pickBoxed (found, false);
    f0 = found[0]; nbs.assign (found.begin() + 1, found.end());
    std::vector<Vec> all = { f0 };
    for (auto& l : nbs) all.push_back (l);
    if (all.size() > 1)
    {
        // two lines whose pitch is about the same are one voice (the first guess was rough, or two singers too close to tell apart): keep the one that follows it better, i.e. holds more of its sound
        const long i0 = std::max<long> (0, (long) ((tr.ts.front() - tSeg0) * sr)), i1 = std::min<long> ((long) chans[0].n, (long) ((tr.ts.back() - tSeg0) * sr));
        std::vector<Vec> sig (chans.size());
        for (size_t c = 0; c < chans.size(); ++c) sig[c].assign (chans[c].p + i0, chans[c].p + i1);
        const double tStart = tSeg0 + (double) i0 / sr;
        Vec en; for (auto& l : all) en.push_back (lineEnergy (sig, ws, sr, tStart, tr.ts, l, 4, 8.0));
        std::vector<char> gone (all.size(), 0);
        for (size_t i = 0; i < all.size(); ++i)
            for (size_t j = i + 1; j < all.size(); ++j)
            {
                if (gone[i] || gone[j]) continue;
                double md = 0; for (size_t k = 0; k < all[i].size(); ++k) md += 1200.0 * std::log2 (all[i][k] / all[j][k]);
                if (std::abs (md / (double) all[i].size()) < 12.0) gone[en[i] >= en[j] ? j : i] = 1;
            }
        std::vector<Vec> kept; for (size_t i = 0; i < all.size(); ++i) if (! gone[i]) kept.push_back (all[i]);
        all = kept;
    }
    if (all.size() > 1 || ! part.empty())
    {
        // each voice is followed again with the others taken out; the boxed voice is the one whose line lies nearest the middle of the box
        hooks.check();
        const int sweeps = 2;                                               // the second sweep uses the lines of the first, which are far truer than the first rough ones
        for (int sw = 0; sw < sweeps; ++sw)
        {
        if (sw > 0) pickBoxed (all, true);                                  // in a sweep the lines of two close voices can swap places for a moment (each is taken out of the other's); put them right before the next one
        for (size_t j = 0; j < all.size(); ++j)
        {
            hooks.check(); hooks.report ("Measuring the note", 0.6 + 0.35 * (double) (sw * (int) all.size() + (int) j) / (double) (sweeps * (int) all.size()));
            std::vector<Vec> others, othersAct; for (size_t i = 0; i < all.size(); ++i) if (i != j) { others.push_back (all[i]); othersAct.push_back (Vec()); }
            for (size_t i = 0; i < part.size(); ++i) { others.push_back (part[i]); othersAct.push_back (partAct[i]); }
            Vec seed = all[j];
            {   // start from the slow drift of the line, not the line itself: a stretch where it was caught by a neighbour (at a vibrato trough, say) would otherwise be too far from the voice to find it again
                Vec c (seed.size()); for (size_t k = 0; k < seed.size(); ++k) c[k] = std::log2 (seed[k]);
                c = gaussianFilter1d (c, 0.15 / 0.02, Edge::Nearest);
                for (size_t k = 0; k < seed.size(); ++k) seed[k] = std::pow (2.0, c[k]);
            }
            all[j] = refineTrackPeeled (chans, ws, sr, tSeg0, tr.ts, seed, others, 20.0, true, &othersAct);
        }
        }
    }
    pickBoxed (all, true);
    if (! part.empty())
    {   // did a sound that is there for a part of the note take the line for that part? Then the voice is the other line there, and is followed again with that sound taken out
        bool swapped = false;
        for (size_t i = 0; i < part.size(); ++i) swapped = resolveCapture (all[0], part[i], partAct[i], tr.ts) || swapped;
        if (swapped)
        {
            hooks.check();
            std::vector<Vec> others, othersAct; for (size_t i = 1; i < all.size(); ++i) { others.push_back (all[i]); othersAct.push_back (Vec()); }
            for (size_t i = 0; i < part.size(); ++i) { others.push_back (part[i]); othersAct.push_back (partAct[i]); }
            Vec seed = all[0];
            Vec c (seed.size()); for (size_t k = 0; k < seed.size(); ++k) c[k] = std::log2 (seed[k]);
            c = gaussianFilter1d (c, 0.15 / 0.02, Edge::Nearest);
            for (size_t k = 0; k < seed.size(); ++k) seed[k] = std::pow (2.0, c[k]);
            all[0] = refineTrackPeeled (chans, ws, sr, tSeg0, tr.ts, seed, others, 20.0, true, &othersAct);
        }
    }
    if (lookForOthers && recoverCaptured (chans, ws, sr, tSeg0, tr.ts, all[0], part, partAct))
    {   // the line had been taken by a steady sound for a while and is the voice's again there: followed once more, with every other sound (the steady ones too) taken out
        hooks.check();
        std::vector<Vec> others, othersAct; for (size_t i = 1; i < all.size(); ++i) { others.push_back (all[i]); othersAct.push_back (Vec()); }
        for (size_t i = 0; i < part.size(); ++i) { others.push_back (part[i]); othersAct.push_back (partAct[i]); }
        all[0] = refineTrackPeeled (chans, ws, sr, tSeg0, tr.ts, all[0], others, 20.0, false, &othersAct);
    }
    const size_t best = 0;
    r.ts = tr.ts; r.f0 = all[best];
    // after the joint refinement two lines can have ended on the very same sound; a neighbour that follows the note (or another neighbour) to within 8 cents all through is not a voice of its own
    auto rmsCents = [] (const Vec& a, const Vec& b) { double e = 0; for (size_t k = 0; k < a.size() && k < b.size(); ++k) { const double d = 1200.0 * std::log2 (a[k] / b[k]); e += d * d; } return std::sqrt (e / (double) std::max<size_t> (1, a.size())); };
    for (size_t j = 0; j < all.size(); ++j)
    {
        if (j == best || rmsCents (all[j], r.f0) < 8.0) continue;
        bool same = false; for (auto& l : r.nb) if (rmsCents (all[j], l) < 8.0) same = true;
        if (! same) r.nb.push_back (all[j]);
    }
    r.nbActive.assign (r.nb.size(), Vec());
    for (size_t i = 0; i < part.size(); ++i) { r.nb.push_back (part[i]); r.nbActive.push_back (partAct[i]); }          // (the sounds that join the note for a part of it)
    return r;
}
} // namespace

// ================================================================================================== the correction
Plan planCurve (const Vec& ts, const Vec& f0, const Params& p, int midi, const Vec& pull)
{
    Plan pl;
    pl.refMidi = midi; pl.refHz = midiHz (midi, p.a4); pl.refLabel = noteLabel (midi);
    const size_t n = f0.size();
    pl.c.resize (n);
    for (size_t i = 0; i < n; ++i) pl.c[i] = 1200.0 * std::log2 (f0[i] / pl.refHz);
    double hop = 0.02;
    if (ts.size() > 1) { Vec d (ts.size() - 1); for (size_t i = 0; i + 1 < ts.size(); ++i) d[i] = ts[i + 1] - ts[i]; hop = median (d); }
    Vec base;
    if (p.trendFit)
    {
        // the note's pitch (its slow drift): a straight line fitted through the points near each moment (Gaussian weights, p.smooth wide), which follows a
        // rising or falling note right to its ends. (A plain smoothing lagged at the ends and was pulled down by the scoop a note often starts with, so
        // the "wobble" it left had an offset in it, and "Keep wobble" then kept part of that offset: the note came out sharp or flat.)
        // The first moment of the box (the ease-in) hardly counts: that is where the scoop is.
        base.resize (n);
        const double sig = std::max (hop, p.smooth);
        for (size_t i = 0; i < n; ++i)
        {
            double sw = 0, sx = 0, sy = 0, sxx = 0, sxy = 0;
            for (size_t j = 0; j < n; ++j)
            {
                const double dx = ts[j] - ts[i];
                double w = std::exp (-0.5 * (dx / sig) * (dx / sig));
                if (p.ease > 0 && ts[j] - ts[0] < p.ease) w *= 0.05;
                sw += w; sx += w * dx; sy += w * pl.c[j]; sxx += w * dx * dx; sxy += w * dx * pl.c[j];
            }
            const double det = sw * sxx - sx * sx;
            base[i] = std::abs (det) > 1e-12 ? (sxx * sy - sx * sxy) / det : (sw > 0 ? sy / sw : pl.c[i]);     // the fitted line's value at ts[i]
        }
    }
    else base = gaussianFilter1d (pl.c, std::max (0.5, p.smooth / hop), Edge::Nearest);
    pl.wob.resize (n); pl.off.resize (n); pl.planned.resize (n);
    const bool hasPull = pull.size() == ts.size() && ! pull.empty();
    const double s = clip (p.snap, 0, 1);
    for (size_t i = 0; i < n; ++i)
    {
        pl.wob[i] = pl.c[i] - base[i];
        const double delta = p.move + (hasPull ? pull[i] : 0.0);
        const double planned = (1 - s) * (pl.c[i] + delta) + s * p.keep * pl.wob[i];
        double off = planned - pl.c[i];
        if (p.ease > 0) off *= smoothstep ((ts[i] - ts[0]) / p.ease);
        off *= p.strength;
        pl.off[i] = off; pl.planned[i] = pl.c[i] + off;
    }
    const double med = median (pl.c);
    if (std::abs (med) > 60) { char b[200]; std::snprintf (b, sizeof b, "What was sung is about %+.0f cents from %s. Check the note name.", med, pl.refLabel.c_str()); pl.warning = b; }
    return pl;
}

namespace
{
/** _band_energy_gain: how much the added sound must be scaled, moment by moment, so the band energy is kept. x, removed, added: [channel][sample]. */
Vec bandEnergyGain (const std::vector<Vec>& x, const std::vector<Vec>& removed, const std::vector<Vec>& added, double sr, double lo, double hi, double winS = 0.06, double smoothS = 0.05)
{
    const auto sos = butterBandpass (4, lo, hi, sr);
    const size_t nch = x.size(), n = x[0].size();
    std::vector<Vec> xb (nch), rb (nch), pb (nch);
    parallelFor (nch, [&] (size_t c)
    {
        xb[c] = sosfilt (sos, x[c]);
        Vec r (n); for (size_t i = 0; i < n; ++i) r[i] = x[c][i] - removed[c][i];
        rb[c] = sosfilt (sos, r);
        pb[c] = sosfilt (sos, added[c]);
    });
    const size_t fr = std::max<size_t> (8, (size_t) (winS * sr));
    const size_t hop = fr / 2;
    Vec centres, gs;
    const size_t limit = std::max<size_t> (1, n > fr ? n - fr : 0);
    for (size_t i = 0; i < limit; i += hop)
    {
        const size_t e = std::min (n, i + fr);
        double E = 0, pp = 0, rp = 0, rr = 0;
        for (size_t c = 0; c < nch; ++c)
            for (size_t k = i; k < e; ++k) { E += xb[c][k] * xb[c][k]; pp += pb[c][k] * pb[c][k]; rp += rb[c][k] * pb[c][k]; rr += rb[c][k] * rb[c][k]; }
        double g;
        if (pp < 1e-18) g = 1.0;
        else
        {
            const double disc = rp * rp - pp * (rr - E);
            if (disc < 0) g = -rp / pp;
            else { const double sq = std::sqrt (disc); const double g1 = (-rp + sq) / pp, g2 = (-rp - sq) / pp; g = std::abs (g1 - 1) < std::abs (g2 - 1) ? g1 : g2; }
        }
        gs.push_back (clip (g, 0.6, 1.5));
        centres.push_back ((double) (i + fr / 2));
    }
    gs = gaussianFilter1d (gs, std::max (0.3, smoothS * sr / (double) hop), Edge::Nearest);
    Vec idx (n); for (size_t i = 0; i < n; ++i) idx[i] = (double) i;
    return interp (idx, centres, gs);
}

/** 3.89.0: the loudness of one voice on one of its own tracks, overtone by overtone, as that track itself has it round the voice's line (its entry, its dips,
    its end as that microphone heard them): about 1 while the voice sounds, nothing before it starts. byH[h - 1] is at t0 + k * dt seconds from the first
    sample given to separateAndMove; an empty one = that overtone's wave is the plain one on this track too. */
/** 3.90.0: where a track has this (the voice is 8 dB or more over every other voice there, at that overtone), the voice is no longer fitted on it at
    all: the track's own sound in the band round the voice's line (flat[h - 1] Hz wide, rolling off over roll[h - 1]) IS the voice, and it is taken out
    and put back shifted, sample for sample. Nothing of it stays behind at the old pitch to beat against the moved note, and its loudness is the
    track's own at every moment (reported on 3 December 2026: the flute "bulges out for a short time towards the end of the note"; on another note
    the fit left holes of 6 to 15 dB in single overtones on the flute's own track). on: 0 before the voice starts, 1 once it sounds. */
struct OwnLoudness { size_t voice = 0, channel = 0; double t0 = 0.0, dt = 1.0; std::vector<Vec> byH; Vec flat, roll, on; };

/** 3.89.0: a voice that stops before the end of the stretch. What is round its line after that is its ring - and whatever else comes to lie there: the
    next note of the same players has overtones on some of this note's (a tone higher, its 8th is on this note's 9th), and the fit, which cannot tell
    them from the ring, moved them (on the user's note 85 % of the 8th overtone of the winds' next note went 29 cents flat with the note before it).
    A ring only dies away, and every overtone of it at much the same pace. So on each channel the voice's part at an overtone, after the voice has
    stopped, may be no more than what it was just before, times how the voice dies away on THAT channel (byChannel: the amplitude of its ring against
    its amplitude before it stopped, as most of the overtones it is timed by have it - one that another note also has does not count), with 6 dB to
    spare. byChannel[c] is at t0 + k * dt seconds from the first sample given to separateAndMove (t0: where the voice stops, tEnd); empty = no rule there. */
struct RingRule { size_t voice = 0; double tEnd = 0.0, t0 = 0.0, dt = 1.0; std::vector<Vec> byChannel; };

/** 3.89.0: what a voice move adds to the fit below. None of it is used by a note correction (Note ReShape), whose results stay as they were. */
struct MoveExtras
{
    /** Every wave is held back by this much of a full window's weight (added to its place on the Gram matrix's diagonal). A wave that is next to nothing
        in a window - a voice that has not started yet - is then given no amplitude there, instead of a huge one times next to nothing. */
    double hold = 1.0e-3;
    /** The share of a neighbouring voice's sound that a voice's wave picks up as if it were its own (the neighbour's edge: a player's vibrato puts some
        of the sound that far out). On each channel and at each overtone, a moved voice whose part is no more than this beside the strongest other voice
        there is not moved at all; from four times this it is moved in full (compared where the voice itself sounds). 0 = every part is moved. */
    double edge = 0.02;
    /** 3.90.0: in no window is more taken out of a channel, at an overtone, than this many times (in energy) what the channel has there for that voice's
        wave alone. Where two voices' lines are too close for a window to tell apart, the joint fit gives them huge parts that cancel each other; moved,
        the one no longer cancels the other - a short bulge or a hole in the note (reported on 3 December 2026). 0 = no limit. */
    double cap = 2.0;
    /** 3.90.0: the least half-width (Hz) of the band that is shifted whole on a voice's own track (see OwnLoudness). */
    double ownBandHz = 14.0;
    std::vector<OwnLoudness> own;
    /** A moved voice that stops inside the stretch: after it has stopped only its ring is moved (see RingRule). */
    std::vector<RingRule> rings;
    /** Counted for the log: [voice][h - 1] = on how many channels the voice was moved (by half or more) at that overtone. */
    std::vector<std::vector<int>>* movedOn = nullptr;
};

/** Splits the sound into its voices, overtone by overtone, by sliding least squares: in every short window each voice's overtone is a complex amplitude (and how it is
    changing) times a wave that follows the voice's own line, and all the voices' amplitudes are fitted TOGETHER, so a voice near another is not carried along with it.
    The parts of the voices to be moved (fNew[j] != nullptr) are returned twice: where they were (removed) and as they would be at the new pitch (added).
    x[c][k]; f[j][k] (Hz, every sample); the same length m.
    winByH (3.88.0): the window of each overtone (seconds; [h - 1]), where they are not all 'win' long. A voice's loudness can only change as fast as a window lets
    it (the amplitude is a straight line across each one), so a window as short as the voices' distance apart allows keeps a vibrato in the loudness. */
void separateAndMove (const std::vector<Vec>& x, int sr, const std::vector<const Vec*>& f, const std::vector<const Vec*>& fNew, int nh, double win,
                      std::vector<Vec>& removed, std::vector<Vec>& added, const Hooks& hooks, const std::vector<const Vec*>* active = nullptr, const Vec* winByH = nullptr,
                      const MoveExtras* ex = nullptr)
{
    const size_t nch = x.size(), m = x[0].size(), K = f.size();
    size_t W = 0, hop = 0, nF = 0; Vec wA, u, norm; std::vector<long> starts;
    auto setWindow = [&] (double seconds)                                      // the windows of one length: their weights, where they start, and what they add up to
    {
        const size_t w2 = std::max<size_t> (64, (size_t) (seconds * sr));
        if (w2 == W) return;
        W = w2; hop = std::max<size_t> (1, W / 4);
        wA.assign (W, 0.0); u.assign (W, 0.0);
        for (size_t i = 0; i < W; ++i) { wA[i] = 0.5 - 0.5 * std::cos (2.0 * kPi * ((double) i + 0.5) / (double) W); u[i] = (((double) i + 0.5) - 0.5 * (double) W) / (0.5 * (double) W); }
        starts.clear();
        for (long st = -(long) (W / 2); st < (long) m - (long) (W / 2) + 1; st += (long) hop) starts.push_back (st);
        nF = starts.size();
        norm.assign (m, 0.0);
        for (size_t q = 0; q < nF; ++q) for (size_t i = 0; i < W; ++i) { const long k = starts[q] + (long) i; if (k >= 0 && k < (long) m) norm[(size_t) k] += 0.5 * wA[i]; }
        for (auto& v : norm) v = std::max (v, 0.2);
    };
    setWindow (win);
    std::vector<Vec> phase (K), phaseNew (K);
    for (size_t j = 0; j < K; ++j) { phase[j] = cumPhase (*f[j], sr); if (fNew[j] != nullptr) phaseNew[j] = cumPhase (*fNew[j], sr); }
    std::vector<double> fmax (K); for (size_t j = 0; j < K; ++j) fmax[j] = maxOf (*f[j]);
    for (int h = 1; h <= nh; ++h)
    {
        hooks.check();
        std::vector<size_t> act;                                              // the voices that have this overtone below the top of the band
        for (size_t j = 0; j < K; ++j) if ((double) h * fmax[j] * 1.03 < 0.45 * sr && (fNew[j] == nullptr || (double) h * maxOf (*fNew[j]) * 1.03 < 0.45 * sr)) act.push_back (j);
        bool any = false; for (size_t j : act) if (fNew[j] != nullptr) any = true;
        if (! any) continue;
        if (winByH != nullptr && (size_t) (h - 1) < winByH->size()) setWindow ((*winByH)[(size_t) (h - 1)]);
        const size_t Ka = act.size(), B = 2 * Ka;
        std::vector<CVec> e (Ka), eN (Ka);
        for (size_t a = 0; a < Ka; ++a)
        {
            const size_t j = act[a]; e[a].resize (m);
            for (size_t k = 0; k < m; ++k) { const double ang = (double) h * phase[j][k]; e[a][k] = cplx (std::cos (ang), std::sin (ang)); }
            if (active != nullptr && j < active->size() && (*active)[j] != nullptr && (*active)[j]->size() == m)        // a sound that is there for a part of the note only: its wave is nothing outside that part
                for (size_t k = 0; k < m; ++k) e[a][k] *= (*(*active)[j])[k];
            if (fNew[j] != nullptr) { eN[a].resize (m); for (size_t k = 0; k < m; ++k) { const double ang = (double) h * phaseNew[j][k]; eN[a][k] = cplx (std::cos (ang), std::sin (ang)); } }
        }
        if (ex != nullptr)
        {
            // ---- 3.89.0, a voice move. The same fit, with three things added (see MoveExtras): every wave is held back a little, so one that is nothing in
            //      a window gets nothing; on a voice's own tracks its wave has that track's own loudness; and on each channel a voice is only moved where
            //      it stands clear of the other voices' edge.
            for (size_t a = 0; a < Ka; ++a)                                   // (a wave that begins with its voice is put back beginning with it too)
            {
                const size_t j = act[a];
                if (fNew[j] != nullptr && active != nullptr && j < active->size() && (*active)[j] != nullptr && (*active)[j]->size() == m)
                    for (size_t k = 0; k < m; ++k) eN[a][k] *= (*(*active)[j])[k];
            }
            double full0 = 0.0, full2 = 0.0; for (size_t i = 0; i < W; ++i) { full0 += wA[i]; full2 += wA[i] * u[i] * u[i]; }
            // the Gram matrix of every window for a set of waves, inverted; and each wave's own three sums there (for the energy of its part)
            auto gramOf = [&] (const std::vector<const CVec*>& E, std::vector<CVec>& inverse, std::vector<Vec>& self)
            {
                inverse.assign (nF, CVec()); self.assign (nF, Vec (3 * Ka, 0.0));
                parallelFor (nF, [&] (size_t q)
                {
                    const long st = starts[q];
                    const size_t i0 = (size_t) std::max<long> (0, -st), i1 = (size_t) std::min<long> ((long) W, (long) m - st);
                    CVec G (B * B, cplx (0, 0));
                    for (size_t a = 0; a < Ka; ++a)
                        for (size_t b = a; b < Ka; ++b)
                        {
                            cplx s0 (0, 0), s1 (0, 0), s2 (0, 0);
                            const CVec& ea = *E[a]; const CVec& eb = *E[b];
                            for (size_t i = i0; i < i1; ++i)
                            {
                                const cplx pr = std::conj (ea[(size_t) (st + (long) i)]) * eb[(size_t) (st + (long) i)] * wA[i];
                                s0 += pr; s1 += pr * u[i]; s2 += pr * (u[i] * u[i]);
                            }
                            G[(2 * a) * B + 2 * b] = s0; G[(2 * a) * B + 2 * b + 1] = s1; G[(2 * a + 1) * B + 2 * b] = s1; G[(2 * a + 1) * B + 2 * b + 1] = s2;
                            if (b != a) { G[(2 * b) * B + 2 * a] = std::conj (s0); G[(2 * b) * B + 2 * a + 1] = std::conj (s1); G[(2 * b + 1) * B + 2 * a] = std::conj (s1); G[(2 * b + 1) * B + 2 * a + 1] = std::conj (s2); }
                            else { self[q][3 * a] = s0.real(); self[q][3 * a + 1] = s1.real(); self[q][3 * a + 2] = s2.real(); }
                        }
                    for (size_t a = 0; a < Ka; ++a)
                    {
                        G[(2 * a) * B + 2 * a] = G[(2 * a) * B + 2 * a] * (1.0 + 1.0e-3) + ex->hold * full0;
                        G[(2 * a + 1) * B + 2 * a + 1] = G[(2 * a + 1) * B + 2 * a + 1] * (1.0 + 1.0e-3) + ex->hold * full2;
                    }
                    CVec inv (B * B, cplx (0, 0)); for (size_t a = 0; a < B; ++a) inv[a * B + a] = 1.0;
                    for (size_t c = 0; c < B; ++c)
                    {
                        size_t piv = c; for (size_t r = c + 1; r < B; ++r) if (std::abs (G[r * B + c]) > std::abs (G[piv * B + c])) piv = r;
                        if (piv != c) for (size_t k = 0; k < B; ++k) { std::swap (G[c * B + k], G[piv * B + k]); std::swap (inv[c * B + k], inv[piv * B + k]); }
                        const cplx d = G[c * B + c]; const cplx di = std::abs (d) > 1e-30 ? 1.0 / d : cplx (0, 0);
                        for (size_t k = 0; k < B; ++k) { G[c * B + k] *= di; inv[c * B + k] *= di; }
                        for (size_t r = 0; r < B; ++r) if (r != c) { const cplx fct = G[r * B + c]; if (fct == cplx (0, 0)) continue; for (size_t k = 0; k < B; ++k) { G[r * B + k] -= fct * G[c * B + k]; inv[r * B + k] -= fct * inv[c * B + k]; } }
                    }
                    inverse[q] = std::move (inv);
                });
            };
            // one channel with a set of waves: the amplitudes of every window first, then how much of each moved voice's part is moved, then the parts
            std::vector<Vec> gains (nch);
            auto fitChannel = [&] (size_t c, const std::vector<const CVec*>& E, const std::vector<const CVec*>& EN, const std::vector<CVec>& inverse, const std::vector<Vec>& self, const std::vector<char>* shifted = nullptr)
            {
                CVec co (nF * B), r (B); Vec P (nF * Ka, 0.0), lim (ex->cap > 0.0 && Ka > 1 ? nF * Ka : 0, 1.0);
                for (size_t q = 0; q < nF; ++q)
                {
                    const long st = starts[q];
                    const size_t i0 = (size_t) std::max<long> (0, -st), i1 = (size_t) std::min<long> ((long) W, (long) m - st);
                    for (size_t a = 0; a < Ka; ++a)
                    {
                        cplx s0 (0, 0), s1 (0, 0); const CVec& ea = *E[a];
                        for (size_t i = i0; i < i1; ++i) { const cplx t = std::conj (ea[(size_t) (st + (long) i)]) * (x[c][(size_t) (st + (long) i)] * wA[i]); s0 += t; s1 += t * u[i]; }
                        r[2 * a] = s0; r[2 * a + 1] = s1;
                    }
                    for (size_t a = 0; a < B; ++a) { cplx v (0, 0); for (size_t b = 0; b < B; ++b) v += inverse[q][a * B + b] * r[b]; co[q * B + a] = v; }
                    for (size_t a = 0; a < Ka; ++a)                           // the energy of this voice's part in this window
                    {
                        const cplx c0 = co[q * B + 2 * a], c1 = co[q * B + 2 * a + 1];
                        P[q * Ka + a] = std::max (0.0, self[q][3 * a] * std::norm (c0) + 2.0 * self[q][3 * a + 1] * (std::conj (c0) * c1).real() + self[q][3 * a + 2] * std::norm (c1));
                        if (! lim.empty() && fNew[act[a]] != nullptr && P[q * Ka + a] > 0.0)
                        {
                            // what this wave alone finds in the channel here (its own two-by-two fit, held back as the joint one is): the most the voice can have
                            const double g0 = self[q][3 * a] * (1.0 + 1.0e-3) + ex->hold * full0, g1 = self[q][3 * a + 1], g2 = self[q][3 * a + 2] * (1.0 + 1.0e-3) + ex->hold * full2;
                            const double det = g0 * g2 - g1 * g1;
                            if (det > 1e-30)
                            {
                                const cplx a0 = (g2 * r[2 * a] - g1 * r[2 * a + 1]) / det, a1 = (g0 * r[2 * a + 1] - g1 * r[2 * a]) / det;
                                const double alone = std::max (0.0, self[q][3 * a] * std::norm (a0) + 2.0 * self[q][3 * a + 1] * (std::conj (a0) * a1).real() + self[q][3 * a + 2] * std::norm (a1));
                                if (P[q * Ka + a] > ex->cap * alone) { lim[q * Ka + a] = std::sqrt (ex->cap * alone / P[q * Ka + a]); P[q * Ka + a] = ex->cap * alone; }
                            }
                        }
                    }
                }
                Vec gain (Ka, 1.0);
                if (ex->edge > 0.0 && Ka > 1)
                    for (size_t a = 0; a < Ka; ++a)
                    {
                        if (fNew[act[a]] == nullptr) continue;
                        double num = 0.0, den = 0.0;                           // this voice against the strongest other, where this voice itself sounds
                        for (size_t q = 0; q < nF; ++q)
                        {
                            double other = 0.0; for (size_t b = 0; b < Ka; ++b) if (b != a) other = std::max (other, P[q * Ka + b]);
                            num += P[q * Ka + a] * P[q * Ka + a]; den += P[q * Ka + a] * other;
                        }
                        gain[a] = den > 0.0 ? smoothstep ((num / den - ex->edge) / (3.0 * ex->edge)) : 1.0;
                    }
                // after a voice has stopped, only its ring: in each window after that its part is brought down to what a ring can be there
                std::vector<Vec> ring (Ka);
                for (const auto& rr : ex->rings)
                    for (size_t a = 0; a < Ka; ++a)
                    {
                        if (act[a] != rr.voice || fNew[act[a]] == nullptr || c >= rr.byChannel.size() || rr.byChannel[c].size() < 2) continue;
                        const Vec& R = rr.byChannel[c];
                        const double kEnd = rr.tEnd * sr; double before = 0.0;
                        for (size_t q = 0; q < nF; ++q) { const double mid = (double) starts[q] + 0.5 * (double) W; if (mid <= kEnd && mid >= kEnd - 0.2 * sr) before = std::max (before, P[q * Ka + a]); }
                        ring[a].assign (nF, 1.0);
                        for (size_t q = 0; q < nF; ++q)
                        {
                            const double mid = (double) starts[q] + 0.5 * (double) W;
                            if (mid <= kEnd) continue;
                            const double pos = clip ((mid / sr - rr.t0) / rr.dt, 0.0, (double) (R.size() - 1));
                            const size_t p0 = std::min ((size_t) pos, R.size() - 2); const double r1 = R[p0] + (pos - (double) p0) * (R[p0 + 1] - R[p0]);
                            const double cap = 4.0 * before * r1 * r1;
                            if (P[q * Ka + a] > cap) ring[a][q] = std::sqrt (cap / P[q * Ka + a]);
                        }
                    }
                Vec rem (m, 0.0), add (m, 0.0);
                for (size_t q = 0; q < nF; ++q)
                {
                    const long st = starts[q];
                    const size_t i0 = (size_t) std::max<long> (0, -st), i1 = (size_t) std::min<long> ((long) W, (long) m - st);
                    for (size_t a = 0; a < Ka; ++a)
                    {
                        const double g = gain[a] * (ring[a].empty() ? 1.0 : ring[a][q]) * (lim.empty() ? 1.0 : lim[q * Ka + a]);
                        if (fNew[act[a]] == nullptr || g <= 0.0 || (shifted != nullptr && (*shifted)[a])) continue;      // (a voice whose own sound was shifted on this channel is not put in twice)
                        const cplx c0 = 2.0 * g * co[q * B + 2 * a], c1 = 2.0 * g * co[q * B + 2 * a + 1];     // (a real wave is half in the positive frequencies, half in the negative)
                        const CVec& ea = *E[a]; const CVec& en = *EN[a];
                        for (size_t i = i0; i < i1; ++i)
                        {
                            const size_t k = (size_t) (st + (long) i);
                            const cplx amp = c0 + c1 * u[i]; const double sw = 0.5 * wA[i];
                            rem[k] += sw * (amp * ea[k]).real(); add[k] += sw * (amp * en[k]).real();
                        }
                    }
                }
                for (size_t k = 0; k < m; ++k) { removed[c][k] += rem[k] / norm[k]; added[c][k] += add[k] / norm[k]; }
                gains[c] = std::move (gain);
            };
            // which channels are fitted with a loudness of their own at this overtone
            std::vector<std::vector<const OwnLoudness*>> mine (nch);
            for (const auto& o : ex->own)
                if (o.channel < nch && (size_t) (h - 1) < o.byH.size() && o.byH[(size_t) (h - 1)].size() > 1)
                    for (size_t a = 0; a < Ka; ++a) if (act[a] == o.voice && fNew[o.voice] != nullptr) mine[o.channel].push_back (&o);
            std::vector<const CVec*> E (Ka), EN (Ka);
            for (size_t a = 0; a < Ka; ++a) { E[a] = &e[a]; EN[a] = &eN[a]; }
            std::vector<CVec> ginv; std::vector<Vec> self;
            gramOf (E, ginv, self);
            std::vector<size_t> plain; for (size_t c = 0; c < nch; ++c) if (mine[c].empty()) plain.push_back (c);
            parallelFor (plain.size(), [&] (size_t i) { fitChannel (plain[i], E, EN, ginv, self); });
            std::vector<size_t> shiftedOn; for (size_t c = 0; c < nch; ++c) if (! mine[c].empty()) shiftedOn.push_back (c);
            hooks.check();
            parallelFor (shiftedOn.size(), [&] (size_t ci)
            {
                const size_t c = shiftedOn[ci];
                // 3.90.0: on a voice's own track its sound is not fitted but shifted (see OwnLoudness): the band round its line, as the track has it
                std::vector<char> shifted (Ka, 0);
                for (const OwnLoudness* o : mine[c])
                    for (size_t a = 0; a < Ka; ++a)
                    {
                        if (act[a] != o->voice || shifted[a]) continue;
                        const size_t j = act[a];
                        if (! (o->flat[(size_t) (h - 1)] > 0.0) || o->on.size() < 2) continue;
                        // the band: wide enough for the player's own loudness wobble (its sidebands lie 5 to 7 Hz out) even where the next voice is
                        // nearer than that - on this track that voice is 8 dB or more down, and what little of it lies in the band goes along
                        const double flat = std::max (o->flat[(size_t) (h - 1)], ex->ownBandHz), roll = std::max (o->roll[(size_t) (h - 1)], 0.5 * ex->ownBandHz);
                        CVec z (m);
                        for (size_t k = 0; k < m; ++k) { const double a0 = -(double) h * phase[j][k]; z[k] = x[c][k] * cplx (std::cos (a0), std::sin (a0)); }
                        const CVec lp = lowpassFlat (z, (double) sr, flat, roll);
                        Vec gate (m, 1.0);                                    // nothing before the voice starts; after it has stopped, no more than its ring
                        for (size_t k = 0; k < m; ++k)
                        {
                            const double pos = clip (((double) k / sr - o->t0) / o->dt, 0.0, (double) (o->on.size() - 1));
                            const size_t p0 = std::min ((size_t) pos, o->on.size() - 2);
                            gate[k] = o->on[p0] + (pos - (double) p0) * (o->on[p0 + 1] - o->on[p0]);
                        }
                        for (const auto& rr : ex->rings)
                        {
                            if (rr.voice != j || c >= rr.byChannel.size() || rr.byChannel[c].size() < 2) continue;
                            const Vec& R = rr.byChannel[c];
                            const size_t kEnd = (size_t) clip (rr.tEnd * sr, 0.0, (double) (m - 1)), kA = (size_t) std::max (0.0, (double) kEnd - 0.2 * sr);
                            double before = 0.0; for (size_t k = kA; k <= kEnd; ++k) before = std::max (before, std::abs (lp[k]));
                            for (size_t k = kEnd + 1; k < m; ++k)
                            {
                                const double pos = clip (((double) k / sr - rr.t0) / rr.dt, 0.0, (double) (R.size() - 1));
                                const size_t p0 = std::min ((size_t) pos, R.size() - 2); const double r1 = R[p0] + (pos - (double) p0) * (R[p0 + 1] - R[p0]);
                                const double top = 2.0 * before * r1, has = std::abs (lp[k]);
                                if (has > top) gate[k] *= top / has;
                            }
                        }
                        for (size_t k = 0; k < m; ++k)
                        {
                            const cplx v = gate[k] * lp[k];                 // (lowpassFlat gives the whole amplitude: a real wave's two halves)
                            const double a0 = (double) h * phase[j][k], a1 = (double) h * phaseNew[j][k];
                            removed[c][k] += (v * cplx (std::cos (a0), std::sin (a0))).real(); added[c][k] += (v * cplx (std::cos (a1), std::sin (a1))).real();
                        }
                        shifted[a] = 1;
                    }
                fitChannel (c, E, EN, ginv, self, &shifted);                 // (any other moved voice on this channel: fitted as everywhere)
                for (size_t a = 0; a < Ka; ++a) if (shifted[a] && a < gains[c].size()) gains[c][a] = 1.0;
            });
            if (ex->movedOn != nullptr)
                for (size_t a = 0; a < Ka; ++a)
                {
                    const size_t j = act[a];
                    if (fNew[j] == nullptr || j >= ex->movedOn->size()) continue;
                    auto& row = (*ex->movedOn)[j]; if (row.size() < (size_t) h) row.resize ((size_t) h, 0);
                    for (size_t c = 0; c < nch; ++c) if (a < gains[c].size() && gains[c][a] >= 0.5) ++row[(size_t) (h - 1)];
                }
            continue;
        }
        // the Gram matrix of every window (the same for all channels), inverted
        std::vector<CVec> ginv (nF);
        parallelFor (nF, [&] (size_t q)
        {
            const long st = starts[q];
            const size_t i0 = (size_t) std::max<long> (0, -st), i1 = (size_t) std::min<long> ((long) W, (long) m - st);
            CVec G (B * B, cplx (0, 0));
            for (size_t a = 0; a < Ka; ++a)
                for (size_t b = a; b < Ka; ++b)
                {
                    cplx s0 (0, 0), s1 (0, 0), s2 (0, 0);
                    for (size_t i = i0; i < i1; ++i)
                    {
                        const cplx pr = std::conj (e[a][(size_t) (st + (long) i)]) * e[b][(size_t) (st + (long) i)] * wA[i];
                        s0 += pr; s1 += pr * u[i]; s2 += pr * (u[i] * u[i]);
                    }
                    G[(2 * a) * B + 2 * b] = s0; G[(2 * a) * B + 2 * b + 1] = s1; G[(2 * a + 1) * B + 2 * b] = s1; G[(2 * a + 1) * B + 2 * b + 1] = s2;
                    if (b != a) { G[(2 * b) * B + 2 * a] = std::conj (s0); G[(2 * b) * B + 2 * a + 1] = std::conj (s1); G[(2 * b + 1) * B + 2 * a] = std::conj (s1); G[(2 * b + 1) * B + 2 * a + 1] = std::conj (s2); }
                }
            for (size_t a = 0; a < B; ++a) G[a * B + a] *= 1.0 + 1.0e-3;                                  // (a touch of regularisation, for voices on top of each other)
            if (active != nullptr)
            {   // a sound that is not there in this window has no wave in it (a zero row): give it a diagonal so the inverse gives it no amplitude, and leaves the others alone
                double dmax = 0.0; for (size_t a = 0; a < B; ++a) dmax = std::max (dmax, std::abs (G[a * B + a]));
                for (size_t a = 0; a < B; ++a) if (std::abs (G[a * B + a]) < 1.0e-9 * dmax + 1.0e-30) G[a * B + a] = dmax > 0.0 ? dmax : 1.0;
            }
            // inverse by Gauss-Jordan
            CVec inv (B * B, cplx (0, 0)); for (size_t a = 0; a < B; ++a) inv[a * B + a] = 1.0;
            for (size_t c = 0; c < B; ++c)
            {
                size_t piv = c; for (size_t r = c + 1; r < B; ++r) if (std::abs (G[r * B + c]) > std::abs (G[piv * B + c])) piv = r;
                if (piv != c) for (size_t k = 0; k < B; ++k) { std::swap (G[c * B + k], G[piv * B + k]); std::swap (inv[c * B + k], inv[piv * B + k]); }
                const cplx d = G[c * B + c]; const cplx di = std::abs (d) > 1e-30 ? 1.0 / d : cplx (0, 0);
                for (size_t k = 0; k < B; ++k) { G[c * B + k] *= di; inv[c * B + k] *= di; }
                for (size_t r = 0; r < B; ++r) if (r != c) { const cplx fct = G[r * B + c]; if (fct == cplx (0, 0)) continue; for (size_t k = 0; k < B; ++k) { G[r * B + k] -= fct * G[c * B + k]; inv[r * B + k] -= fct * inv[c * B + k]; } }
            }
            ginv[q] = std::move (inv);
        });
        // every channel: the amplitudes of each window, and the parts of the moved voices put together again
        parallelFor (nch, [&] (size_t c)
        {
            Vec rem (m, 0.0), add (m, 0.0);
            CVec r (B), co (B);
            for (size_t q = 0; q < nF; ++q)
            {
                const long st = starts[q];
                const size_t i0 = (size_t) std::max<long> (0, -st), i1 = (size_t) std::min<long> ((long) W, (long) m - st);
                for (size_t a = 0; a < Ka; ++a)
                {
                    cplx s0 (0, 0), s1 (0, 0);
                    for (size_t i = i0; i < i1; ++i) { const cplx t = std::conj (e[a][(size_t) (st + (long) i)]) * (x[c][(size_t) (st + (long) i)] * wA[i]); s0 += t; s1 += t * u[i]; }
                    r[2 * a] = s0; r[2 * a + 1] = s1;
                }
                for (size_t a = 0; a < B; ++a) { cplx v (0, 0); for (size_t b = 0; b < B; ++b) v += ginv[q][a * B + b] * r[b]; co[a] = v; }
                for (size_t a = 0; a < Ka; ++a)
                {
                    if (fNew[act[a]] == nullptr) continue;
                    for (size_t i = i0; i < i1; ++i)
                    {
                        const size_t k = (size_t) (st + (long) i);
                        const cplx amp = 2.0 * (co[2 * a] + co[2 * a + 1] * u[i]);                  // (a real wave is half in the positive frequencies, half in the negative)
                        const double sw = 0.5 * wA[i];
                        rem[k] += sw * (amp * e[a][k]).real();
                        add[k] += sw * (amp * eN[a][k]).real();
                    }
                }
            }
            for (size_t k = 0; k < m; ++k) { removed[c][k] += rem[k] / norm[k]; added[c][k] += add[k] / norm[k]; }
        });
    }
}

/** The region [lo, hi) where w > 0. */
bool activeRange (const Vec& w, size_t& lo, size_t& hi)
{
    lo = w.size(); hi = 0;
    for (size_t i = 0; i < w.size(); ++i) if (w[i] > 0) { if (lo == w.size()) lo = i; hi = i + 1; }
    return lo < w.size();
}
Vec timeAxis (size_t n, double tSeg0, double sr) { Vec t (n); for (size_t i = 0; i < n; ++i) t[i] = tSeg0 + (double) i / sr; return t; }
} // namespace

namespace
{
/** A voice on its own: how far (cents) the note's line wanders from where it was over the last 0.6 s (the room's ring-out lags the voice by that much),
    so the band round each overtone can hold the ring-out too. One figure for the whole note (the 95th percentile). */
double loneSpreadCents (const Vec& ts, const Vec& f0)
{
    const size_t n = f0.size();
    if (n < 2) return 0.0;
    Vec c (n); for (size_t i = 0; i < n; ++i) c[i] = 1200.0 * std::log2 (std::max (1.0, f0[i]));
    Vec spread;
    for (size_t i = 0; i < n; ++i)
    {
        if (ts[i] - ts.front() < 0.2) continue;                                       // (the first moment of a note is often a scoop: not its wobble)
        double sp = 0;
        for (size_t j = i; j-- > 0 && ts[i] - ts[j] <= 0.6;) if (ts[j] - ts.front() >= 0.2) sp = std::max (sp, std::abs (c[j] - c[i]));
        spread.push_back (sp);
    }
    return spread.empty() ? 0.0 : percentile (spread, 95.0);
}

/** A voice on its own, before its band is made as wide as its wobble: is there another sound close by that the band would catch? The sound round the note's
    line is looked at (its overtones 1..4, each window of 0.25 s, all channels, in cents from the line): the note and its room make one hump round 0; another
    voice makes a second hump further out. The band is then kept short of that hump. Returns the half-width (cents) the band may have, at most 'wantCents'. */
double loneBandLimit (const std::vector<Vec>& x, int sr, const Vec& fTrack, size_t lo, size_t hi, double wantCents, double ownSpread)
{
    const size_t m = hi - lo, nch = x.size();
    if (m < (size_t) (0.3 * sr)) return wantCents;
    const Vec fSeg (fTrack.begin() + (long) lo, fTrack.begin() + (long) hi);
    const Vec phi = cumPhase (fSeg, sr);
    const double fmean = median (fSeg);
    const double span = 160.0;                                                         // cents either side looked at
    const int nb = 161; Vec prof (nb, 0.0);                                             // 2 c per bin
    const size_t W = (size_t) (0.25 * sr), hop = W / 2;
    const Vec win = hanning (W);
    const size_t nfft = nextFastLen (W * 4);
    CVec buf (nfft);
    for (int h = 1; h <= 4; ++h)
    {
        if ((double) h * fmean * std::pow (2.0, span / 1200.0) > 0.45 * sr) break;
        const CVec base = phasor (phi, h, -1.0);
        for (size_t c = 0; c < nch; ++c)
            for (size_t st = 0; st + W <= m; st += hop)
            {
                std::fill (buf.begin(), buf.end(), cplx (0, 0));
                for (size_t k = 0; k < W; ++k) buf[k] = x[c][lo + st + k] * base[st + k] * win[k];
                fftComplex (buf, false);
                for (int b = 0; b < nb; ++b)
                {
                    const double cents = -span + 2.0 * b;
                    const double offHz = (double) h * fmean * (std::pow (2.0, cents / 1200.0) - 1.0);
                    long k = (long) std::llround (offHz / sr * (double) nfft); k = ((k % (long) nfft) + (long) nfft) % (long) nfft;
                    prof[(size_t) b] += std::norm (buf[(size_t) k]) / (double) h;          // (the lower overtones count most)
                }
            }
    }
    const double own = maxOf (prof); if (own <= 0) return wantCents;
    const int centre = nb / 2;
    // out from the line on each side, the sound should only fall away. Where it turns UP again (by 2.5 dB over what it had fallen to) another sound
    // starts: the band stops before it. (The note's own hump is smeared by its vibrato, so this is read on the smoothed profile.)
    Vec sm (nb); for (int b = 0; b < nb; ++b) { double acc = 0; int cnt = 0; for (int q = std::max (0, b - 2); q <= std::min (nb - 1, b + 2); ++q) { acc += prof[(size_t) q]; ++cnt; } sm[(size_t) b] = acc / cnt; }
    double limit = wantCents;
    for (int side = -1; side <= 1; side += 2)
    {
        double runMin = sm[(size_t) centre]; int minAt = centre;
        for (int b = centre + side; b > 0 && b < nb - 1 && std::abs (-span + 2.0 * b) <= wantCents + 30.0; b += side)
        {
            if (sm[(size_t) b] < runMin) { runMin = sm[(size_t) b]; minAt = b; }
            else if (sm[(size_t) b] > runMin * 1.78 && sm[(size_t) b] > 0.05 * own) { limit = std::min (limit, std::abs (-span + 2.0 * minAt) - 4.0); break; }
        }
    }
    // and beyond the note's own hump it must be quiet (under -15 dB): where other sound lies there, whatever it is, the band stays close to the hump
    for (int side = -1; side <= 1; side += 2)
    {
        double loudest = 0;
        for (int b = centre + side * (int) std::ceil ((ownSpread + 15.0) / 2.0); b >= 0 && b < nb && std::abs (-span + 2.0 * b) <= ownSpread + 60.0; b += side) loudest = std::max (loudest, sm[(size_t) b]);
        if (loudest > 0.03 * own) limit = std::min (limit, ownSpread + 5.0);
    }
    return std::max (limit, 15.0);
}

/** Where the correction of a voice on its own should stop: the room's ring-out after the box is followed (the sound round the last pitch, its overtones 1..3,
    on all channels) until it has died away (40 dB down), or something new starts there (the band's level turns up again), or tailMax. Returns the time the
    fade-out should END (at least tEnd + hold + fadeOut). */
double ringOutEnd (const std::vector<Vec>& x, int sr, double t0, const Vec& fTrack, double tEnd, double hold, double& fadeOut, double tailMax, double flat1, double roll1)
{
    const size_t m = x[0].size(), nch = x.size();
    const double tLast = t0 + (double) (m - 1) / sr;
    const double least = tEnd + hold + fadeOut;
    if (tailMax <= 0.0 || least >= tLast) return std::min (least, tLast);
    const Vec phi = cumPhase (fTrack, sr);
    Vec env (m, 0.0), all (m, 0.0);
    for (size_t c = 0; c < nch; ++c) for (size_t k = 0; k < m; ++k) all[k] += x[c][k] * x[c][k];
    for (int h = 1; h <= 3; ++h)
    {
        const CVec base = phasor (phi, h, -1.0);
        for (size_t c = 0; c < nch; ++c)
        {
            CVec z (m); for (size_t k = 0; k < m; ++k) z[k] = x[c][k] * base[k];
            const CVec a = lowpassFlat (z, sr, flat1 * h, roll1 * h);
            for (size_t k = 0; k < m; ++k) env[k] += std::norm (a[k]);
        }
    }
    auto smooth = [&] (Vec& v)
    {   // smoothed over 60 ms (a running average, twice: a gaussianFilter1d this wide would take seconds)
        const size_t half = (size_t) (0.03 * sr);
        for (int pass = 0; pass < 2; ++pass)
        {
            Vec cs (m + 1, 0.0); for (size_t k = 0; k < m; ++k) cs[k + 1] = cs[k] + v[k];
            for (size_t k = 0; k < m; ++k) { const size_t a = k > half ? k - half : 0, b = std::min (m, k + half + 1); v[k] = (cs[b] - cs[a]) / (double) (b - a); }
        }
    };
    smooth (env); smooth (all);
    auto at = [&] (double t) { return (size_t) std::min<double> ((double) m - 1, std::max (0.0, (t - t0) * sr)); };
    double e0 = 0.0, a0 = 0.0; for (size_t k = at (tEnd - 0.1); k <= at (tEnd); ++k) { e0 = std::max (e0, env[k]); a0 = std::max (a0, all[k]); }
    if (e0 <= 0.0) return least;
    // the singer moving straight on to the next note (legato): the sound leaves this pitch while the voice goes on. Then there is no ring-out to follow,
    // and holding the correction would catch the glide to the next note: the correction fades out as the voice leaves, over the box's last moment instead
    const double share0 = e0 / std::max (a0, 1e-30);                                         // how much of the sound was on this pitch at the end of the box
    for (size_t k = at (tEnd + 0.03); k <= at (tEnd + 0.3) && k < m; ++k)
        if (all[k] > 0.1 * a0 && env[k] < 0.2 * share0 * all[k])                               // the voice goes on (within 10 dB), but no longer on this pitch
        {
            const double tau = t0 + (double) k / sr - tEnd;
            fadeOut = std::max (0.04, tau);
            return tEnd + tau;
        }
    double runMin = e0, tStop = std::min (tLast, tEnd + tailMax);
    for (size_t k = at (tEnd + hold); k < m; ++k)
    {
        const double t = t0 + (double) k / sr;
        if (t >= tEnd + tailMax) { tStop = t; break; }
        runMin = std::min (runMin, env[k]);
        if (env[k] < e0 * 1e-4) { tStop = t; break; }                                         // the ring-out has died away
        if (env[k] > 2.5 * runMin && env[k] > e0 * 1e-3) { tStop = t; break; }                // something new has started on this pitch: stop before it
        if (env[k] > e0 * std::pow (10.0, -0.8 * (t - tEnd - hold))) { tStop = t; break; }   // not dying away (at least 8 dB a second): other voices go on there, not a ring-out
    }
    return std::max (least, std::min (tLast, tStop));
}
} // namespace

Block retuneSegment (const Block& seg, int sr, double tSeg0, const Vec& ts, const Vec& f0, const Vec& off, const Params& p, const Hooks& hooks, const std::vector<Vec>& nb, const std::vector<Vec>& nbActive)
{
    const size_t nch = seg.size(), n = seg[0].size();
    const Vec t = timeAxis (n, tSeg0, sr);
    const Vec f0t = interp (t, ts, f0), offt = interp (t, ts, off);
    Vec f0n (n);
    for (size_t i = 0; i < n; ++i) f0n[i] = f0t[i] * std::pow (2.0, offt[i] / 1200.0);
    const double fi = 0.15, hold = p.hold;
    double fo = p.fadeOut;
    const bool lone = p.oneVoice || (p.lone && nb.empty());           // ("One voice only": whatever is in nb is not kept apart)
    // a voice on its own: flat bands as wide as the note's own wobble (plus a margin), so the room's ring-out moves with the note
    const double f0mean = median (f0), f0min = minOf (f0);
    const double ownSpread = lone ? loneSpreadCents (ts, f0) : 0.0;
    double halfCents = lone ? clip (ownSpread + p.loneMargin, 35.0, p.loneMaxHalf) : 0.0;
    if (lone && ! p.oneVoice)
    {   // another sound close by that the finder did not take for a voice (not steady enough): the band stops short of it ("One voice only": there is none)
        size_t lo0, hi0; Vec w0 (n, 0.0);
        const double from = ts.back() - ts.front() > 0.6 ? ts.front() + 0.2 : ts.front();        // (not the scoop at the start, when the note is long enough to spare it)
        for (size_t i = 0; i < n; ++i) if (t[i] >= from && t[i] <= ts.back()) w0[i] = 1.0;
        if (activeRange (w0, lo0, hi0))
        {
            std::vector<Vec> xs (nch, Vec (n)); for (size_t c = 0; c < nch; ++c) for (size_t k = 0; k < n; ++k) xs[c][k] = (double) seg[c][k];
            halfCents = loneBandLimit (xs, sr, f0t, lo0, hi0, halfCents, ownSpread);
        }
    }
    double flat1 = lone ? f0mean * (std::pow (2.0, halfCents / 1200.0) - 1.0) : 0.0;
    double roll1 = lone ? std::max (4.0, 0.35 * flat1) : 0.0;
    if (lone && flat1 + roll1 > 0.45 * f0min) { const double k = 0.45 * f0min / (flat1 + roll1); flat1 *= k; roll1 *= k; }     // never reaching the next overtone
    // the band of overtone h, in Hz either side of it: h times the band of the note, but never reaching half way to the next overtone (the bands grow with h, the
    // overtones do not get further apart, so high up they would overlap and some sound would be moved twice)
    auto loneBand = [&] (int h, double& fl, double& rl)
    {
        fl = flat1 * h; rl = roll1 * h;
        if (fl + rl > 0.45 * f0min) { const double k = 0.45 * f0min / (fl + rl); fl *= k; rl *= k; }
    };
    // the window of the correction: a fade in before the box, the box, a hold after it, then the fade out (for a voice on its own: after the ring-out)
    double tFadeEnd = ts.back() + hold + fo;
    std::vector<Vec> xAll;
    if (lone && p.tailMax > 0.0)
    {
        hooks.report ("Following the ring-out", 0.05);
        xAll.assign (nch, Vec (n));
        for (size_t c = 0; c < nch; ++c) for (size_t k = 0; k < n; ++k) xAll[c][k] = (double) seg[c][k];
        tFadeEnd = ringOutEnd (xAll, sr, tSeg0, f0t, ts.back(), hold, fo, p.tailMax, flat1, roll1);       // (fo may come back shorter: a legato note)
        xAll.clear();
    }
    Vec w (n);
    for (size_t i = 0; i < n; ++i)
    {
        double v = clip ((t[i] - (ts.front() - fi)) / fi, 0, 1) * clip ((tFadeEnd - t[i]) / fo, 0, 1);
        const double s = std::sin (0.5 * kPi * v); w[i] = s * s;
    }
    size_t lo, hi;
    if (! activeRange (w, lo, hi)) return seg;
    const size_t m = hi - lo;
    const Vec phi0 = cumPhase (Vec (f0t.begin() + (long) lo, f0t.begin() + (long) hi), sr), phi1 = cumPhase (Vec (f0n.begin() + (long) lo, f0n.begin() + (long) hi), sr);
    std::vector<Vec> x (nch, Vec (m)), removed (nch, Vec (m, 0.0)), added (nch, Vec (m, 0.0));
    for (size_t c = 0; c < nch; ++c) for (size_t k = 0; k < m; ++k) x[c][k] = (double) seg[c][lo + k];
    std::vector<Vec> others;                                          // the voices beside the note, as lines over the samples of this stretch
    const Vec tLo (t.begin() + (long) lo, t.begin() + (long) hi);
    std::vector<Vec> othersAct;                                        // when each of them sounds (empty = all through)
    if (! p.oneVoice)
        for (size_t i = 0; i < nb.size(); ++i)
            if (nb[i].size() == ts.size())
            {
                others.push_back (interp (tLo, ts, nb[i]));
                othersAct.push_back (i < nbActive.size() && nbActive[i].size() == ts.size() ? interp (tLo, ts, nbActive[i]) : Vec());
            }
    const double fmaxNew = maxOf (Vec (f0n.begin() + (long) lo, f0n.begin() + (long) hi));
    if (! others.empty())
    {
        // with other voices close by, the note and the voices are fitted together, window by window, so only the note's own sound is moved
        hooks.report ("Correcting the note", 0.2);
        const Vec fOld (f0t.begin() + (long) lo, f0t.begin() + (long) hi), fNew (f0n.begin() + (long) lo, f0n.begin() + (long) hi);
        std::vector<const Vec*> fp = { &fOld }, fn = { &fNew }, act = { nullptr };
        for (size_t i = 0; i < others.size(); ++i) { fp.push_back (&others[i]); fn.push_back (nullptr); act.push_back (othersAct[i].empty() ? nullptr : &othersAct[i]); }
        separateAndMove (x, sr, fp, fn, p.nharm, p.sepWindow, removed, added, hooks, &act);
        for (size_t c = 0; c < nch; ++c) for (size_t k = 0; k < m; ++k) { removed[c][k] *= w[lo + k]; added[c][k] *= w[lo + k]; }
    }
    else
    {
    // a voice on its own: its upper overtones are moved too (the first nharm only left the upper ones - the singer's ring, 2.5-4 kHz - at the old pitch,
    // which sounded like a second singer a little off the first). "One voice only": every overtone up to loneTopHz. Found alone without being told: up to
    // the overtone where its band would fill all the room between overtones (above that it would also move whatever else sounds there - another voice's
    // or an accompaniment's upper overtones), at least nharm.
    int hTop = p.nharm;
    if (lone)
    {
        const int hMax = (int) std::floor (p.loneTopHz / std::max (1.0, fmaxNew));
        int hFill = hMax;
        if (! p.oneVoice && flat1 + roll1 > 0.0) hFill = (int) std::floor (0.45 * f0min / (flat1 + roll1));
        hTop = std::max (p.nharm, std::min (hMax, hFill));
    }
    for (int h = 1; h <= hTop; ++h)
    {
        hooks.check();
        hooks.report ("Correcting the note", 0.1 + 0.6 * (double) (h - 1) / (double) hTop);
        if (h * fmaxNew > 0.45 * sr) break;
        const CVec base = phasor (phi0, h, -1.0), up1 = phasor (phi1, h, 1.0);
        const double bw = p.bw * std::sqrt ((double) h);
        double flH = 0.0, rlH = 0.0;
        if (lone) loneBand (h, flH, rlH);
        parallelFor (nch, [&] (size_t c)
        {
            CVec z (m);
            for (size_t k = 0; k < m; ++k) z[k] = x[c][k] * base[k];
            const CVec a = lone ? lowpassFlat (z, sr, flH, rlH) : lowpassGaussian (z, sr, bw);
            for (size_t k = 0; k < m; ++k)
            {
                const cplx ak = a[k] * w[lo + k];
                removed[c][k] += (ak * std::conj (base[k])).real();
                added[c][k] += (ak * up1[k]).real();
            }
        });
    }
    }
    Vec g;
    if (p.match)
    {
        hooks.report ("Matching the level", 0.75);
        const double bandLo = std::max (40.0, 0.8 * minOf (f0)), bandHi = std::min (0.45 * sr, 2.2 * maxOf (f0));
        g = bandEnergyGain (x, removed, added, sr, bandLo, bandHi);
    }
    Block out = seg;
    for (size_t c = 0; c < nch; ++c)
        for (size_t k = 0; k < m; ++k)
            out[c][lo + k] = (float) (x[c][k] - removed[c][k] + added[c][k] * (p.match ? g[k] : 1.0));
    return out;
}

Block soloSegment (const Block& seg, int sr, double tSeg0, const Vec& ts, const Vec& fPts, const Params& p, double tA, double tB, double fade)
{
    const size_t nch = seg.size(), n = seg[0].size();
    const Vec t = timeAxis (n, tSeg0, sr);
    Vec m (n);
    for (size_t i = 0; i < n; ++i) { const double v = clip ((t[i] - tA) / fade, 0, 1) * clip ((tB - t[i]) / fade, 0, 1); const double s = std::sin (0.5 * kPi * v); m[i] = s * s; }
    size_t lo, hi;
    if (! activeRange (m, lo, hi)) return seg;
    const size_t len = hi - lo;
    Vec tsl (t.begin() + (long) lo, t.begin() + (long) hi);
    const Vec ft = interp (tsl, ts, fPts);
    const Vec phi = cumPhase (ft, sr);
    std::vector<Vec> x (nch, Vec (len)), solo (nch, Vec (len, 0.0));
    for (size_t c = 0; c < nch; ++c) for (size_t k = 0; k < len; ++k) x[c][k] = (double) seg[c][lo + k];
    const double ftMax = maxOf (ft);
    for (int h = 1; h <= p.nharm; ++h)
    {
        if (h * ftMax > 0.45 * sr) break;
        const CVec base = phasor (phi, h, -1.0);
        const double bw = p.bw * std::sqrt ((double) h);
        parallelFor (nch, [&] (size_t c)
        {
            CVec z (len); for (size_t k = 0; k < len; ++k) z[k] = x[c][k] * base[k];
            const CVec a = lowpassGaussian (z, sr, bw);
            for (size_t k = 0; k < len; ++k) solo[c][k] += (a[k] * std::conj (base[k])).real();
        });
    }
    double sf = 0, ss = 0; size_t cnt = 0;
    for (size_t c = 0; c < nch; ++c) for (size_t k = 0; k < len; ++k) { const double mm = m[lo + k]; sf += (x[c][k] * mm) * (x[c][k] * mm); ss += (solo[c][k] * mm) * (solo[c][k] * mm); ++cnt; }
    const double rf = std::sqrt (sf / (double) cnt) + 1e-12, rs = std::sqrt (ss / (double) cnt) + 1e-12;
    const double g = clip (0.7 * rf / rs, 1.0, 4.0);
    Block out = seg;
    for (size_t c = 0; c < nch; ++c) for (size_t k = 0; k < len; ++k) { const double mm = m[lo + k]; out[c][lo + k] = (float) (x[c][k] * (1 - mm) + solo[c][k] * g * mm); }
    return out;
}

LevelReport levelReport (const Block& before, const Block& after, int sr, double tSeg0, double tA, double tB, double bandLo, double bandHi)
{
    const auto sos = butterBandpass (4, bandLo, bandHi, sr);
    const size_t n = before[0].size(), nch = before.size();
    Vec mb (n, 0.0), ma (n, 0.0);
    for (size_t c = 0; c < nch; ++c) for (size_t i = 0; i < n; ++i) { mb[i] += (double) before[c][i] / (double) nch; ma[i] += (double) after[c][i] / (double) nch; }
    const Vec xb = sosfilt (sos, mb), yb = sosfilt (sos, ma);
    const size_t fr = (size_t) (0.05 * sr);
    Vec ts, d;
    for (double t : arange (tA, tB, 0.025))
    {
        const long i = (long) ((t - tSeg0) * sr);
        if (i < 0 || (size_t) i + fr > xb.size()) continue;
        double ex = 0, ey = 0;
        for (size_t k = 0; k < fr; ++k) { ex += xb[(size_t) i + k] * xb[(size_t) i + k]; ey += yb[(size_t) i + k] * yb[(size_t) i + k]; }
        ex = std::sqrt (ex / (double) fr) + 1e-12; ey = std::sqrt (ey / (double) fr) + 1e-12;
        ts.push_back (t); d.push_back (20.0 * std::log10 (ey / ex));
    }
    LevelReport r;
    if (d.empty()) return r;
    const size_t imax = (size_t) (std::max_element (d.begin(), d.end()) - d.begin()), imin = (size_t) (std::min_element (d.begin(), d.end()) - d.begin());
    r.rise = d[imax]; r.riseT = ts[imax]; r.dip = d[imin]; r.dipT = ts[imin];
    const double mean = meanOf (d); double v = 0; for (double x : d) v += (x - mean) * (x - mean);
    r.stdev = std::sqrt (v / (double) d.size());
    return r;
}

// ================================================================================================== Erase ReBrush
std::pair<double, double> brushRegion (const Brush& b)
{
    double lo = 1e300, hi = -1e300;
    for (auto& p : b.pts) { lo = std::min (lo, p.first); hi = std::max (hi, p.first); }
    return { lo - b.rt - 0.1, hi + b.rt + 0.1 };
}

Block brushSegment (const Block& seg, int sr, double tSeg0, const Brush& b, int nharm, const Hooks& hooks)
{
    auto pts = b.pts;
    std::sort (pts.begin(), pts.end());
    const double rt = std::max (0.02, b.rt), rc = std::max (5.0, b.rc), amt = clip (b.amount, 0, 1);
    const size_t nch = seg.size(), n = seg[0].size();
    const Vec t = timeAxis (n, tSeg0, sr);
    Vec pt, pf;
    for (size_t i = 0; i < pts.size(); ++i) { pt.push_back (pts[i].first + (double) i * 1e-9); pf.push_back (std::log2 (pts[i].second)); }
    Vec cen;
    if (pt.back() > pt.front()) cen = arange (pt.front(), pt.back() + 1e-9, rt / 4); else cen = { pt.front() };
    Vec wd (n, 0.0);
    for (double tc : cen)
    {
        const long j0 = std::max<long> (0, (long) ((tc - rt - tSeg0) * sr)), j1 = std::min<long> ((long) n, (long) ((tc + rt - tSeg0) * sr) + 1);
        for (long j = j0; j < j1; ++j) { const double u = (t[(size_t) j] - tc) / rt; wd[(size_t) j] = std::max (wd[(size_t) j], std::sqrt (clip (1 - u * u, 0, 1))); }
    }
    Vec m (n);
    for (size_t i = 0; i < n; ++i) { const double s = std::sin (0.5 * kPi * clip (wd[i], 0, 1)); m[i] = s * s * amt; }
    size_t lo = n, hi = 0;
    for (size_t i = 0; i < n; ++i) if (m[i] > 1e-4) { if (lo == n) lo = i; hi = i + 1; }
    if (lo == n) return seg;
    const size_t len = hi - lo;
    Vec tsl (t.begin() + (long) lo, t.begin() + (long) hi);
    Vec ft = interp (tsl, pt, pf); for (auto& v : ft) v = std::pow (2.0, v);
    const Vec phi = cumPhase (ft, sr);
    std::vector<Vec> x (nch, Vec (len)), gone (nch, Vec (len, 0.0));
    for (size_t c = 0; c < nch; ++c) for (size_t k = 0; k < len; ++k) x[c][k] = (double) seg[c][lo + k];
    const int top = b.harm ? nharm : 1;
    const double kk = std::pow (2.0, rc / 1200.0) - 1.0, ftMax = maxOf (ft), ftMean = meanOf (ft);
    for (int h = 1; h <= top; ++h)
    {
        hooks.check();
        if (h * ftMax > 0.45 * sr) break;
        const CVec base = phasor (phi, h, -1.0);
        const double bw = std::max (1.5, 2.0 * h * ftMean * kk);
        parallelFor (nch, [&] (size_t c)
        {
            CVec z (len); for (size_t k = 0; k < len; ++k) z[k] = x[c][k] * base[k];
            const CVec a = lowpassGaussian (z, sr, bw);
            for (size_t k = 0; k < len; ++k) gone[c][k] += (a[k] * std::conj (base[k])).real();
        });
    }
    Block out = seg;
    for (size_t c = 0; c < nch; ++c) for (size_t k = 0; k < len; ++k) out[c][lo + k] = (float) (x[c][k] - gone[c][k] * m[lo + k]);
    return out;
}

// ================================================================================================== Section ReFinement
VoiceInputs voiceInputs (const std::vector<Span>& seg, int sr, double fT, const Vec& visGainDb)
{
    const Tracking tk = trackingInputs (seg, sr, fT, 2.0 * fT, visGainDb);
    VoiceInputs v; v.ws = tk.weights;
    for (int c : tk.channels) { std::vector<float> x2; v.sr = decimateTo (seg[(size_t) c].p, seg[(size_t) c].n, sr, x2); v.chans.emplace_back (x2.begin(), x2.end()); }
    return v;
}

namespace
{
void voicePeaks (const VoiceInputs& in, double tSeg0, double t0, double t1, double fT, int H, double span, double win, double hop, Vec& tsOut, std::vector<std::vector<VoicePeak>>& out)
{
    const double sr = in.sr;
    const size_t n = (size_t) (win * sr);
    const Vec w = hanning (n);
    tsOut = arange (t0 + win / 2, t1 - win / 2 + 1e-9, hop);
    const double k = std::pow (2.0, span / 1200.0);
    const size_t nfft = n * 8;
    out.clear();
    Vec buf (n), mag;
    for (double tc : tsOut)
    {
        std::vector<VoicePeak> all;
        const long i = (long) ((tc - win / 2 - tSeg0) * sr);
        if (i < 0 || (size_t) i + n > in.chans[0].size()) { out.push_back (all); continue; }
        Vec F (nfft / 2 + 1, 0.0);
        for (size_t c = 0; c < in.chans.size(); ++c)
        {
            for (size_t q = 0; q < n; ++q) buf[q] = in.chans[c][(size_t) i + q] * w[q];
            rfftMagnitude (buf.data(), n, nfft, mag);
            for (size_t q = 0; q < F.size(); ++q) F[q] += in.ws[c] * mag[q];
        }
        const double dfr = sr / (double) nfft;
        for (int h = 1; h <= H; ++h)
        {
            const double lo = h * fT / k, hi = h * fT * k;
            if (hi > 0.45 * sr) break;
            Vec Fm, frm;
            for (size_t q = 0; q < F.size(); ++q) { const double fq = (double) q * dfr; if (fq > lo && fq < hi) { Fm.push_back (20.0 * std::log10 (F[q] + 1e-9)); frm.push_back (fq); } }
            if (Fm.size() < 5) continue;
            for (int p : findPeaks (Fm, 6.0))
            {
                double d = 0.0;
                if (p > 0 && p < (int) Fm.size() - 1) { const double a = Fm[(size_t) p - 1], b = Fm[(size_t) p], c = Fm[(size_t) p + 1]; d = 0.5 * (a - c) / (a - 2 * b + c + 1e-12); }
                const double f = frm[(size_t) p] + d * (frm[1] - frm[0]);
                all.push_back ({ 1200.0 * std::log2 (f / (h * fT)), std::pow (10.0, Fm[(size_t) p] / 20.0), h });
            }
        }
        out.push_back (all);
    }
}

double sepHz (int h, double fT, const std::vector<Vec>& C, size_t j)
{
    double s = 1e9;
    for (size_t i = 0; i < C.size(); ++i)
        if (i != j) for (size_t k = 0; k < C[j].size(); ++k) s = std::min (s, h * fT * std::abs (std::pow (2.0, C[i][k] / 1200.0) - std::pow (2.0, C[j][k] / 1200.0)));
    return s;
}

/** The frequency track of one voice that follows its vibrato; false when no overtone is clear of the other voices.
    gapShare: how wide the band a voice is followed in may be at an overtone, as a share of the distance to the nearest other voice there. */
bool refineVoice (const VoiceInputs& in, double tSeg0, double fT, const Vec& ts, const std::vector<Vec>& C, size_t j, double tA, double tB, Vec& fOut, Vec& ttOut,
                  int iters = 6, double smoothS = 0.012, double bwMin = 9.0, double bwMax = 30.0, int H = 14, double gapShare = 0.6)
{
    const double sr = in.sr;
    const long i0 = std::max<long> (0, (long) ((tA - tSeg0) * sr)), i1 = std::min<long> ((long) in.chans[0].size(), (long) ((tB - tSeg0) * sr));
    if (i1 <= i0) return false;
    const size_t n = (size_t) (i1 - i0);
    Vec tt (n); for (size_t k = 0; k < n; ++k) tt[k] = tSeg0 + (double) (i0 + (long) k) / sr;
    std::vector<Vec> sigs; for (auto& c : in.chans) sigs.emplace_back (c.begin() + i0, c.begin() + i1);
    const Vec cj = interp (tt, ts, C[j]);
    Vec f0 (n); for (size_t k = 0; k < n; ++k) f0[k] = fT * std::pow (2.0, cj[k] / 1200.0);
    const int dec = std::max (1, (int) ((int) sr / 400));
    Vec td; for (size_t k = 0; k < n; k += (size_t) dec) td.push_back (tt[k]);
    const double rate = sr / dec;
    std::vector<std::pair<int, double>> hs;
    const double f0max = maxOf (f0);
    for (int h = 1; h <= H; ++h)
    {
        if (h * f0max * 1.03 > 0.45 * sr) break;
        const double bw = std::min (bwMax, gapShare * sepHz (h, fT, C, j));
        if (bw >= bwMin) hs.emplace_back (h, bw);
    }
    if (hs.empty()) return false;
    for (int it = 0; it < iters; ++it)
    {
        const Vec phi = cumPhase (f0, sr);
        Vec num (td.size(), 0.0), den (td.size(), 0.0);
        for (auto& hb : hs)
        {
            const CVec base = phasor (phi, hb.first, -1.0);
            std::vector<Vec> pn (sigs.size(), Vec (td.size(), 0.0)), pd (sigs.size(), Vec (td.size(), 0.0));
            parallelFor (sigs.size(), [&] (size_t c)
            {
                CVec z (n); for (size_t k = 0; k < n; ++k) z[k] = sigs[c][k] * base[k];
                const CVec lp = lowpassGaussian (z, sr, hb.second);
                Vec ang (td.size()), p2 (td.size());
                for (size_t k = 0; k < td.size(); ++k) { const cplx a = lp[k * (size_t) dec]; ang[k] = std::atan2 (a.imag(), a.real()); p2[k] = std::norm (a); }
                const Vec g = gradient (unwrap (ang));
                const Vec wgt = gaussianFilter1d (p2, 0.05 * rate);
                for (size_t k = 0; k < td.size(); ++k) { const double inst = g[k] * rate / (2.0 * kPi), wg = wgt[k] * in.ws[c] * in.ws[c]; pn[c][k] = wg * inst / hb.first; pd[c][k] = wg; }
            });
            for (size_t c = 0; c < sigs.size(); ++c) for (size_t k = 0; k < td.size(); ++k) { num[k] += pn[c][k]; den[k] += pd[c][k]; }
        }
        Vec q (td.size()); for (size_t k = 0; k < td.size(); ++k) q[k] = num[k] / (den[k] + 1e-30);
        const Vec dlt = gaussianFilter1d (q, smoothS * rate);
        const Vec add = interp (tt, td, dlt);
        for (size_t k = 0; k < n; ++k) f0[k] += add[k];
    }
    fOut = f0; ttOut = tt;
    return true;
}

/** 3.88.0: refineVoice for a voice move, made close. The same following (the same overtones, the same bands, the same weights), but every overtone of every
    channel is brought down ONCE to a few hundred samples a second - round the voice's slow line, in a flat band wide enough for the voice to swing 35 cents
    either side of it - and the rounds are made there, where one costs next to nothing. So there are sixteen of them, not six: beside another voice the bands
    are narrow, each round then finds only a part of what is still missing, and after six the line was about a third short of a vibrato (measured on a made-up
    line with a known vibrato beside a section: 1.2 cents rms off after six rounds, 0.25 after fourteen). What a line misses of the pitch's wobble comes out of
    the move as a wobble in the loudness, and is not there for "Wobble" to scale. It also costs a sixth of the time. */
bool followVoice (const VoiceInputs& in, double tSeg0, double fT, const Vec& ts, const std::vector<Vec>& C, size_t j, double tA, double tB, Vec& fOut, Vec& ttOut,
                  int rounds = 16, double smoothS = 0.012, double bwMin = 9.0, double bwMax = 30.0, int H = 14, double gapShare = 0.6)
{
    const double sr = in.sr;
    const long i0 = std::max<long> (0, (long) ((tA - tSeg0) * sr)), i1 = std::min<long> ((long) in.chans[0].size(), (long) ((tB - tSeg0) * sr));
    if (i1 <= i0) return false;
    const size_t n = (size_t) (i1 - i0);
    Vec tt (n); for (size_t k = 0; k < n; ++k) tt[k] = tSeg0 + (double) (i0 + (long) k) / sr;
    std::vector<Vec> sigs; for (auto& c : in.chans) sigs.emplace_back (c.begin() + i0, c.begin() + i1);
    const Vec cj = interp (tt, ts, C[j]);
    Vec f0 (n); for (size_t k = 0; k < n; ++k) f0[k] = fT * std::pow (2.0, cj[k] / 1200.0);
    std::vector<std::pair<int, double>> hs;
    const double f0max = maxOf (f0);
    for (int h = 1; h <= H; ++h)
    {
        if (h * f0max * 1.03 > 0.45 * sr) break;
        const double bw = std::min (bwMax, gapShare * sepHz (h, fT, C, j));
        if (bw >= bwMin) hs.emplace_back (h, bw);
    }
    if (hs.empty()) return false;
    // the flat band each overtone is kept in (Hz either side of the slow line): the following band's own reach, and the swing allowed for
    const double swing = f0max * (std::pow (2.0, 35.0 / 1200.0) - 1.0);
    Vec flat (hs.size()); double widest = 0.0;
    for (size_t q = 0; q < hs.size(); ++q) { flat[q] = 0.7 * hs[q].second + (double) hs[q].first * swing; widest = std::max (widest, flat[q]); }
    const int dec = std::max (1, (int) (sr / std::max (400.0, 3.4 * widest)));           // (the band's roll-off ends at 1.3 x flat: well under half the low rate)
    const double rate = sr / dec;
    const size_t nd = (n + (size_t) dec - 1) / (size_t) dec;
    Vec td (nd); for (size_t k = 0; k < nd; ++k) td[k] = tt[k * (size_t) dec];
    const Vec phi = cumPhase (f0, sr);
    std::vector<std::vector<CVec>> low (hs.size(), std::vector<CVec> (sigs.size()));
    for (size_t q = 0; q < hs.size(); ++q)
    {
        const CVec base = phasor (phi, hs[q].first, -1.0);
        parallelFor (sigs.size(), [&] (size_t c)
        {
            CVec z (n); for (size_t k = 0; k < n; ++k) z[k] = sigs[c][k] * base[k];
            const CVec lp = lowpassFlat (z, sr, flat[q], 0.3 * flat[q]);
            CVec& out = low[q][c]; out.resize (nd);
            for (size_t k = 0; k < nd; ++k) out[k] = lp[k * (size_t) dec];
        });
    }
    Vec d (nd, 0.0);                                                         // Hz at the 1st overtone: what the rounds have added to the slow line so far
    for (int it = 0; it < rounds; ++it)
    {
        const Vec psi = cumPhase (d, rate);
        Vec num (nd, 0.0), den (nd, 0.0);
        for (size_t q = 0; q < hs.size(); ++q)
        {
            const double h = (double) hs[q].first;
            for (size_t c = 0; c < sigs.size(); ++c)
            {
                CVec y (nd); for (size_t k = 0; k < nd; ++k) { const double a = -h * psi[k]; y[k] = low[q][c][k] * cplx (std::cos (a), std::sin (a)); }
                const CVec lp = lowpassGaussian (y, rate, hs[q].second);
                Vec ang (nd), p2 (nd);
                for (size_t k = 0; k < nd; ++k) { ang[k] = std::atan2 (lp[k].imag(), lp[k].real()); p2[k] = std::norm (lp[k]); }
                const Vec g = gradient (unwrap (ang));
                const Vec wgt = gaussianFilter1d (p2, 0.05 * rate);
                for (size_t k = 0; k < nd; ++k) { const double inst = g[k] * rate / (2.0 * kPi), wg = wgt[k] * in.ws[c] * in.ws[c]; num[k] += wg * inst / h; den[k] += wg; }
            }
        }
        Vec q (nd); for (size_t k = 0; k < nd; ++k) q[k] = num[k] / (den[k] + 1e-30);
        const Vec dlt = gaussianFilter1d (q, smoothS * rate);
        for (size_t k = 0; k < nd; ++k) d[k] = clip (d[k] + dlt[k], -swing, swing);       // (never further from the slow line than the band that was kept allows)
    }
    const Vec add = interp (tt, td, d);
    for (size_t k = 0; k < n; ++k) f0[k] += add[k];
    fOut = f0; ttOut = tt;
    return true;
}
} // namespace

VoiceScan findVoices (const VoiceInputs& in, double tSeg0, double t0, double t1, double fT, int H, double span, double win, double hop)
{
    VoiceScan s;
    voicePeaks (in, tSeg0, t0, t1, fT, H, span, win, hop, s.ts, s.peaks);
    const size_t ng = (size_t) std::ceil ((2 * span + 1e-9) / 0.5 + 1e-9) ;
    s.grid.clear(); for (size_t k = 0; k < ng; ++k) s.grid.push_back (-span + (double) k * 0.5);
    s.hist.assign (s.grid.size(), 0.0);
    for (auto& pks : s.peaks)
        for (auto& pk : pks)
        {
            const double sgm = clip (3.0 / pk.partial, 1.2, 3.0);
            for (size_t g = 0; g < s.grid.size(); ++g) { const double z = (s.grid[g] - pk.cents) / sgm; s.hist[g] += pk.amp * std::exp (-0.5 * z * z); }
        }
    const double hmax = maxOf (s.hist);
    if (hmax <= 0) return s;
    for (int p : findPeaks (s.hist, 0.12 * hmax, -1e300, 8.0)) s.centres.push_back (s.grid[(size_t) p]);
    return s;
}

std::vector<Vec> trackVoices (const Vec& ts, const std::vector<std::vector<VoicePeak>>& peaks, const Vec& cl, double minsep)
{
    const size_t nv = cl.size(), nt = ts.size();
    std::vector<Vec> C (nv, Vec (nt, std::nan ("")));
    Vec cur = cl;
    for (size_t k = 0; k < peaks.size(); ++k)
        for (size_t j = 0; j < nv; ++j)
        {
            double sep = 40.0;
            if (nv > 1) { sep = 1e300; for (size_t i = 0; i < nv; ++i) if (i != j) sep = std::min (sep, std::abs (cur[i] - cur[j])); }
            const double wdt = std::min (std::max (minsep, 0.45 * sep), 18.0);
            double num = 0, den = 0;
            for (auto& pk : peaks[k]) if (std::abs (pk.cents - cur[j]) < wdt) { num += pk.amp * pk.cents; den += pk.amp; }
            if (den > 0) { C[j][k] = num / den; cur[j] = 0.7 * cur[j] + 0.3 * C[j][k]; }
        }
    for (size_t j = 0; j < nv; ++j)
    {
        Vec tk, ck;
        for (size_t k = 0; k < nt; ++k) if (std::isfinite (C[j][k])) { tk.push_back (ts[k]); ck.push_back (C[j][k]); }
        if (tk.size() >= 2) C[j] = interp (ts, tk, ck); else C[j].assign (nt, cl[j]);
    }
    return C;
}

Vec VoiceSet::means() const { Vec m; for (auto& c : C) m.push_back (meanOf (c)); return m; }

Vec voiceMoveWindows (double fT, const std::vector<Vec>& C, int nh)
{
    const double kWaves = 2.0, kShortest = 0.05, kLongest = 0.2, kLoneCents = 50.0;
    Vec wins ((size_t) std::max (0, nh), kLongest);
    for (int h = 1; h <= nh; ++h)
    {
        double gap = 1e9;                                                  // Hz: the smallest distance between two voices at this overtone
        for (size_t j = 0; j < C.size(); ++j) gap = std::min (gap, sepHz (h, fT, C, j));
        const double forGap = gap > 0.0 ? kWaves / gap : kLongest;
        const double forLone = 2.0 / ((double) h * fT * (std::pow (2.0, kLoneCents / 1200.0) - 1.0));     // (a window T reaches about 2 / T Hz either side of the line)
        wins[(size_t) (h - 1)] = clip (std::max (forGap, forLone), kShortest, kLongest);
    }
    return wins;
}

double voiceTargetCents (const VoiceSet& vs, const VoiceTarget& t)
{
    if (t.voice >= 0) { const Vec m = vs.means(); return (size_t) t.voice < m.size() ? m[(size_t) t.voice] : 0.0; }
    return vs.a4 > 0.0 && t.a4 > 0.0 ? 1200.0 * std::log2 (t.a4 / vs.a4) : 0.0;       // (a higher A4 = a higher written note)
}

Vec voiceCentsFromTarget (const VoiceSet& vs, const VoiceTarget& t)
{
    Vec m = vs.means(); const double at = voiceTargetCents (vs, t);
    for (size_t j = 0; j < m.size(); ++j) m[j] = (int) j == t.voice ? 0.0 : m[j] - at;
    return m;
}

std::vector<bool> voiceDefaultTicks (const VoiceSet& vs, const VoiceTarget& t)
{
    const Vec c = voiceCentsFromTarget (vs, t);
    std::vector<bool> ticks (c.size(), false);
    for (size_t j = 0; j < c.size(); ++j) ticks[j] = (int) j != t.voice && std::abs (c[j]) > 6.0;
    return ticks;
}

Vec voiceOffsets (const VoiceSet& vs, const VoiceTarget& t, const std::vector<bool>& ticks, const Vec& howFar)
{
    const Vec c = voiceCentsFromTarget (vs, t);
    Vec offs (c.size(), 0.0);
    for (size_t j = 0; j < c.size() && j < ticks.size(); ++j) if (ticks[j] && (int) j != t.voice) offs[j] = -c[j] * (j < howFar.size() ? clip (howFar[j], 0.0, 1.0) : 1.0);
    return offs;
}

std::vector<std::vector<int>> voiceOwnTracks (const VoiceSet& vs)
{
    std::vector<std::vector<int>> own (vs.C.size());
    if (vs.C.size() < 2) return own;                                       // (a voice with nothing found beside it is followed well as it is)
    for (size_t j = 0; j < own.size() && j < vs.info.size(); ++j) if (vs.info[j].followOwn) own[j] = vs.info[j].own;
    return own;
}

std::vector<std::vector<int>> voiceHeardTracks (const VoiceSet& vs)
{
    std::vector<std::vector<int>> heard (vs.C.size());
    for (size_t j = 0; j < heard.size() && j < vs.info.size(); ++j) heard[j] = vs.info[j].own;
    return heard;
}

int voiceMoveOvertones (double fT, int sr)
{
    if (! (fT > 0.0)) return 12;
    const int toEightK = (int) std::floor (8000.0 / fT), underTheTop = (int) std::floor (0.45 * sr / (fT * 1.03));
    return std::max (1, std::min (std::max (12, std::min (40, toEightK)), std::max (1, underTheTop)));
}

bool referenceIsWeak (double measuredSeconds, double noteSeconds)
{
    return measuredSeconds - std::max (0.0, noteSeconds) < std::max (4.0, noteSeconds);
}

double voiceStartA4 (const VoiceSet& vs, bool weak)
{
    if (! weak || std::abs (vs.a4 - 440.0) < 0.05 || vs.C.empty()) return vs.a4;
    VoiceTarget std440; std440.a4 = 440.0;
    VoiceTarget found; found.a4 = vs.a4;
    auto nearest = [&] (const VoiceTarget& t) { double best = 1e300; for (double c : voiceCentsFromTarget (vs, t)) best = std::min (best, std::abs (c)); return best; };
    return nearest (std440) + 1.0 < nearest (found) ? 440.0 : vs.a4;
}

int voiceSteer (const VoiceSet& vs, const VoiceTarget& t, const std::vector<bool>& ticks)
{
    const Vec offs = voiceOffsets (vs, t, ticks), m = vs.means();
    int best = -1;
    for (size_t p = 0; p < m.size() && p < vs.info.size(); ++p)
    {
        if (std::abs (offs[p]) < 0.5 || ! vs.info[p].partly()) continue;
        bool others = false;                                               // a voice that moves whole and is not already where this one is
        for (size_t q = 0; q < m.size() && q < vs.info.size(); ++q)
            if (q != p && vs.info[q].left >= 0.0 && ! vs.info[q].partly() && std::abs (m[q] - m[p]) > 6.0) others = true;
        if (! others) continue;
        if (best < 0 || (p < vs.strength.size() && (size_t) best < vs.strength.size() && vs.strength[p] > vs.strength[(size_t) best])) best = (int) p;
    }
    return best;
}

std::string fractionWords (double f)
{
    if (f < 0.035) return "hardly any";
    if (f < 0.075) return "about a twentieth";
    if (f < 0.125) return "about a tenth";
    if (f < 0.175) return "about a sixth";
    if (f < 0.225) return "about a fifth";
    if (f < 0.29)  return "about a quarter";
    if (f < 0.42)  return "about a third";
    if (f < 0.58)  return "about half";
    if (f < 0.80)  return "about two thirds";
    return "most";
}

namespace
{
constexpr int kRelCents = 40;                  // how far either side of a voice's line its width is looked for

/** How the sound of ONE channel lies round each voice's line on a note. x: the channel at the rate sr2 (its sample 0 at tSeg0). In every stride-th frame
    ('win' long, centred on ts[k]) and for every overtone h (1..H) of the note fT, the power within half[j] cents of voice j's line there (C[j][k]) is added
    to power[j]. With rel given, the power at every whole cent from -kRelCents to +kRelCents from that line is added to (*rel)[j] - from the 2nd overtone
    up, where a cent is wide enough for the frame to tell it from the next (the 1st only when it is all there is) - and blur[j] gets how wide the frame
    itself draws a perfectly steady line there (cents: the middle 80 % of it, weighted like rel). */
void bandPowers (const float* x, size_t nx, int sr2, double tSeg0, const Vec& ts, double win, double fT, int H, const std::vector<Vec>& C, const Vec& half, size_t stride,
                 Vec& power, std::vector<Vec>* rel = nullptr, Vec* blur = nullptr)
{
    const size_t nv = C.size(), n = (size_t) (win * sr2), nfft = n * 8;
    power.assign (nv, 0.0);
    if (rel != nullptr) rel->assign (nv, Vec ((size_t) (2 * kRelCents + 1), 0.0));
    Vec blurNum (nv, 0.0), blurDen (nv, 0.0);
    if (n < 16 || nv == 0) return;
    const Vec w = hanning (n);
    const double dfr = (double) sr2 / (double) nfft;
    Vec ratio ((size_t) (2 * kRelCents + 1)); for (int cc = -kRelCents; cc <= kRelCents; ++cc) ratio[(size_t) (cc + kRelCents)] = std::pow (2.0, cc / 1200.0);
    const bool onlyFirst = 2.0 * fT * 1.05 > 0.45 * sr2;
    // a steady line seen through a Hann window 'win' long: the middle 80 % of its power is 1.5 / win Hz wide (worked out from the window's own spectrum)
    const double blurHz = 1.5 / win;
    Vec buf (n), mag;
    for (size_t k = 0; k < ts.size(); k += std::max<size_t> (1, stride))
    {
        const long i = (long) ((ts[k] - win / 2 - tSeg0) * sr2);
        if (i < 0 || (size_t) i + n > nx) continue;
        for (size_t q = 0; q < n; ++q) buf[q] = (double) x[(size_t) i + q] * w[q];
        rfftMagnitude (buf.data(), n, nfft, mag);
        auto at = [&] (double f)                // the power per cent at f Hz (a cent is wider in Hz higher up)
        {
            const double q = f / dfr; const size_t q0 = (size_t) q;
            if (q0 + 1 >= mag.size()) return 0.0;
            const double v = mag[q0] + (q - (double) q0) * (mag[q0 + 1] - mag[q0]);
            return v * v * f;
        };
        for (int h = 1; h <= H; ++h)
        {
            if (h * fT * 1.05 > 0.45 * sr2) break;
            for (size_t j = 0; j < nv; ++j)
            {
                if (k >= C[j].size()) continue;
                const double fc = h * fT * std::pow (2.0, C[j][k] / 1200.0);
                const int hw = std::min (kRelCents, (int) std::floor (half[j]));
                double inBand = 0.0;
                for (int cc = -hw; cc <= hw; ++cc) inBand += at (fc * ratio[(size_t) (cc + kRelCents)]);
                power[j] += inBand;
                if (rel != nullptr && (h >= 2 || onlyFirst))
                {
                    for (int cc = -kRelCents; cc <= kRelCents; ++cc) (*rel)[j][(size_t) (cc + kRelCents)] += at (fc * ratio[(size_t) (cc + kRelCents)]);
                    blurNum[j] += inBand * 1200.0 * std::log2 (1.0 + blurHz / fc); blurDen[j] += inBand;
                }
            }
        }
    }
    if (blur != nullptr) { blur->assign (nv, 0.0); for (size_t j = 0; j < nv; ++j) if (blurDen[j] > 0.0) (*blur)[j] = blurNum[j] / blurDen[j]; }
}

/** Every voice's line (Hz) at the times tt: the line that follows its vibrato where an overtone is clear of the other voices, else its slow line. */
std::vector<Vec> voiceLines (const VoiceInputs& trk, double tSeg0, double fT, const Vec& ts, const std::vector<Vec>& C, double tA, double tB, const Vec& tt, const Hooks& hooks,
                             double prog0, double prog1, int how = 0, double gapShare = 0.6, int iters = 6)
{
    std::vector<Vec> lines (C.size());
    for (size_t j = 0; j < C.size(); ++j)
    {
        hooks.check();
        hooks.report ("Following the voices", prog0 + (prog1 - prog0) * (double) j / (double) C.size());
        Vec fj, ttj, f0 (tt.size());
        const bool got = how == 0 ? followVoice (trk, tSeg0, fT, ts, C, j, tA, tB, fj, ttj)
                                  : how == 1 ? refineVoice (trk, tSeg0, fT, ts, C, j, tA, tB, fj, ttj, iters, 0.012, 9.0, 30.0, 14, gapShare)
                                             : followVoice (trk, tSeg0, fT, ts, C, j, tA, tB, fj, ttj, iters, 0.012, 9.0, 30.0, 14, gapShare);
        if (! got) { const Vec cj = interp (tt, ts, C[j]); for (size_t k = 0; k < tt.size(); ++k) f0[k] = fT * std::pow (2.0, cj[k] / 1200.0); }
        else f0 = interp (tt, ttj, fj);
        lines[j] = std::move (f0);
    }
    return lines;
}

/** The line of voice j followed on its OWN tracks (channels of seg), in bands twice the distance to the nearest voice wide (see VoiceMoveOptions::own):
    Hz at the times tt. False (out untouched) when it cannot be - no usable track, or no overtone with a band wide enough. */
bool ownLine (const std::vector<Span>& seg, int sr, const VoiceInputs& trk, double tSeg0, double fT, const Vec& ts, const std::vector<Vec>& C, size_t j, double tA, double tB,
              const Vec& tt, const std::vector<int>& tracks, Vec& out)
{
    if (tracks.empty() || C.size() < 2) return false;
    VoiceInputs mine; mine.sr = trk.sr;
    for (int c : tracks)
    {
        if (c < 0 || (size_t) c >= seg.size() || seg[(size_t) c].n < 64) continue;
        std::vector<float> x2;
        if (decimateTo (seg[(size_t) c].p, seg[(size_t) c].n, sr, x2) != trk.sr || (! trk.chans.empty() && x2.size() != trk.chans[0].size())) continue;
        mine.chans.emplace_back (x2.begin(), x2.end()); mine.ws.push_back (1.0);
    }
    if (mine.chans.empty()) return false;
    Vec fj, ttj;
    if (! followVoice (mine, tSeg0, fT, ts, C, j, tA, tB, fj, ttj, 16, 0.012, 9.0, 30.0, 14, 2.0)) return false;
    out = interp (tt, ttj, fj);
    return true;
}

// ---------------------------------------------------------------------------------------------------- 3.89.0: the start of a voice, its drift, its own loudness

/** The middle one of some values, each counting by its weight (the value below which half the weight lies). */
double weightedMiddle (std::vector<std::pair<double, double>>& vw)
{
    if (vw.empty()) return 0.0;
    std::sort (vw.begin(), vw.end());
    double total = 0.0; for (auto& p : vw) total += p.second;
    double acc = 0.0; for (auto& p : vw) { acc += p.second; if (acc >= 0.5 * total) return p.first; }
    return vw.back().first;
}

/** When a voice sounds, read on the tracks it is heard clearest on. At a few hundred points a second (td): how loud it is against its own level (rel:
    1 = at its level - the amplitude of an overtone of it round its followed line, in a band that leaves the other voices out), and 'on': nothing before
    it sounds, rising with its own entry, 1 from when it has reached its level, and 1 from then on (the room rings on after a voice has stopped, more on
    a far microphone than on its own, and that ring is the voice's too). Both are the MIDDLE ONE of the overtones it is timed by, the stronger ones
    counting for more: another note - the one before, the one after - has overtones on a few of this note's, and those few must not say that the voice
    is already, or still, sounding. kOn / kOff: the first and the last point where it sounds. hs: the overtones it is timed by, and their bands. */
struct VoiceTimes
{
    Vec td, rel, on; size_t kOn = 0, kOff = 0; bool any = false; std::vector<std::pair<int, double>> hs; size_t step = 1; long iA = 0; size_t nD = 0;
    bool entersInside() const { return any && kOn > 0; }
    bool stopsInside() const { return any && kOff + 1 < td.size(); }
    bool sounds (size_t k) const { return k >= kOn && k <= kOff && rel[k] >= 0.15; }
};
/** chans: the tracks at the rate srd, their sample 0 at tChan0 (weights wts). tt, line: the voice's followed line (Hz) at the times it is moved over. */
VoiceTimes voiceTimes (const std::vector<const Vec*>& chans, const Vec& wts, double srd, double tChan0, const Vec& tt, const Vec& line, double fT, const std::vector<Vec>& C, size_t j, int H)
{
    VoiceTimes vt;
    if (chans.empty() || tt.size() < 2 || ! (srd > 0.0)) return vt;
    const long iA = (long) std::ceil ((tt.front() - tChan0) * srd - 1e-9), iB = std::min ((long) chans[0]->size() - 1, (long) std::floor ((tt.back() - tChan0) * srd + 1e-9));
    if (iA < 0 || iB - iA < 64) return vt;
    const size_t nD = (size_t) (iB - iA + 1);
    Vec tD (nD); for (size_t k = 0; k < nD; ++k) tD[k] = tChan0 + (double) (iA + (long) k) / srd;
    const Vec lineD = interp (tD, tt, line);
    const Vec phi = cumPhase (lineD, srd);
    const double f0max = maxOf (lineD);
    const size_t step = (size_t) std::max (1, (int) (srd / 400.0));
    // the overtones it is timed by: those whose band (wide enough to leave the nearest voice out) is wide enough to time an entry; failing that, all
    auto& hs = vt.hs;
    for (int pass = 0; pass < 3 && hs.empty(); ++pass)
        for (int h = 1; h <= H; ++h)
        {
            if (h * f0max * 1.03 > 0.45 * srd) break;
            const double bw = std::min (40.0, 0.9 * (C.size() > 1 ? sepHz (h, fT, C, j) : 1e9));       // (lowpassGaussian's response is half at +-bw / 4, and next to nothing at +-bw)
            if (bw >= (pass == 0 ? 24.0 : pass == 1 ? 8.0 : 0.0)) hs.emplace_back (h, std::max (3.0, bw));
        }
    if (hs.empty()) return vt;
    const size_t nd = (nD + step - 1) / step;
    vt.step = step; vt.iA = iA; vt.nD = nD;
    std::vector<Vec> onH, relH; Vec weight;
    for (auto& hb : hs)
    {
        std::vector<Vec> part (chans.size(), Vec (nd, 0.0));
        parallelFor (chans.size(), [&] (size_t c)
        {
            if (chans[c]->size() <= (size_t) iB) return;
            CVec z (nD); for (size_t k = 0; k < nD; ++k) { const double a = -(double) hb.first * phi[k]; z[k] = (*chans[c])[(size_t) (iA + (long) k)] * cplx (std::cos (a), std::sin (a)); }
            const CVec lp = lowpassGaussianAt (z, srd, hb.second, step);
            const double w2 = c < wts.size() ? wts[c] * wts[c] : 1.0;
            for (size_t k = 0; k < nd && k < lp.size(); ++k) part[c][k] = w2 * std::norm (lp[k]);
        });
        Vec env (nd, 0.0);
        for (auto& pc : part) for (size_t k = 0; k < nd; ++k) env[k] += pc[k];
        for (auto& v : env) v = std::sqrt (v);
        const double top = percentile (env, 98.0);
        if (! (top > 0.0)) continue;
        double sum = 0.0; size_t cnt = 0; for (double v : env) if (v > 0.5 * top) { sum += v; ++cnt; }
        const double level = cnt > 0 ? sum / (double) cnt : top;           // this overtone's level while the voice sounds
        Vec on (nd), rel (nd); double run = 0.0;
        for (size_t k = 0; k < nd; ++k) { run = std::max (run, env[k]); on[k] = clip (run / (0.6 * level), 0.0, 1.0); rel[k] = env[k] / level; }     // (open in full once it is within 4 dB or so of its level)
        onH.push_back (std::move (on)); relH.push_back (std::move (rel)); weight.push_back (level);
    }
    vt.td.resize (nd); vt.rel.assign (nd, 0.0); vt.on.assign (nd, 1.0);
    for (size_t k = 0; k < nd; ++k) vt.td[k] = tD[std::min (nD - 1, k * step)];
    if (onH.empty()) return vt;
    std::vector<std::pair<double, double>> vw (onH.size());
    for (size_t k = 0; k < nd; ++k)
    {
        for (size_t q = 0; q < onH.size(); ++q) vw[q] = { onH[q][k], weight[q] };
        vt.on[k] = weightedMiddle (vw);
        for (size_t q = 0; q < relH.size(); ++q) vw[q] = { relH[q][k], weight[q] };
        vt.rel[k] = weightedMiddle (vw);
    }
    { double run = 0.0; for (size_t k = 0; k < nd; ++k) { run = std::max (run, vt.on[k]); vt.on[k] = run; } }      // (the middle one of rising things need not rise: it stays open once it is)
    vt.kOn = nd; for (size_t k = 0; k < nd; ++k) if (vt.on[k] >= 0.15) { vt.kOn = k; break; }
    vt.kOff = 0; for (size_t k = nd; k-- > 0;) if (vt.rel[k] >= 0.15) { vt.kOff = k; break; }
    vt.any = vt.kOn < nd && vt.kOff > vt.kOn + 8;
    // nothing at all before it sounds: the band that times it rings ahead of the entry (a twentieth of a second and more), and a wave that is faint there
    // instead of absent was still given the sound of a voice at the same pitch (the fit makes up for a faint wave with a big amplitude)
    if (vt.any && vt.kOn > 0) for (size_t k = 0; k < nd; ++k) vt.on[k] = k < vt.kOn ? 0.0 : clip ((vt.on[k] - 0.15) / 0.85, 0.0, 1.0);
    return vt;
}

/** The ring rule of a voice that stops inside the stretch (see RingRule): on every channel, how its overtones die away after it has stopped, against
    what they were just before. low: every channel at the rate srd (null = not to be had), its sample 0 at tChan0. tX0: the time of the first sample
    that will be given to separateAndMove. */
RingRule ringRule (const std::vector<const Vec*>& low, double srd, double tChan0, const Vec& tt, const Vec& line, const VoiceTimes& vt, size_t j, double tX0, const Hooks& hooks)
{
    RingRule rr; rr.voice = j;
    if (! vt.stopsInside() || vt.hs.empty() || vt.td.size() < 16) return rr;
    const size_t nd = vt.td.size(), nD = vt.nD, step = vt.step; const long iA = vt.iA;
    const double rate = (double) (nd - 1) / std::max (1e-9, vt.td.back() - vt.td.front());
    Vec tD (nD); for (size_t k = 0; k < nD; ++k) tD[k] = tChan0 + (double) (iA + (long) k) / srd;
    const Vec phi = cumPhase (interp (tD, tt, line), srd);
    // just before it stops: the last three tenths of a second of it, but for the very end
    const size_t b1 = vt.kOff > (size_t) (0.05 * rate) ? vt.kOff - (size_t) (0.05 * rate) : vt.kOff, b0 = std::max (vt.kOn, b1 > (size_t) (0.3 * rate) ? b1 - (size_t) (0.3 * rate) : 0);
    if (b1 <= b0 + 2) return rr;
    std::vector<CVec> base (vt.hs.size());
    for (size_t q = 0; q < vt.hs.size(); ++q) { base[q].resize (nD); for (size_t k = 0; k < nD; ++k) { const double a = -(double) vt.hs[q].first * phi[k]; base[q][k] = cplx (std::cos (a), std::sin (a)); } }
    rr.tEnd = vt.td[vt.kOff] - tX0; rr.t0 = rr.tEnd; rr.dt = 1.0 / rate;
    rr.byChannel.assign (low.size(), Vec());
    hooks.check();
    parallelFor (low.size(), [&] (size_t c)
    {
        if (low[c] == nullptr || low[c]->size() < (size_t) iA + nD) return;
        std::vector<Vec> relH; Vec weight;
        for (size_t q = 0; q < vt.hs.size(); ++q)
        {
            CVec z (nD); for (size_t k = 0; k < nD; ++k) z[k] = (*low[c])[(size_t) (iA + (long) k)] * base[q][k];
            const CVec lp = lowpassGaussianAt (z, srd, vt.hs[q].second, step);
            double before = 0.0; for (size_t k = b0; k < b1 && k < lp.size(); ++k) before += std::abs (lp[k]);
            before /= (double) (b1 - b0);
            if (! (before > 0.0)) continue;
            Vec rel (nd - vt.kOff, 0.0); for (size_t k = vt.kOff; k < nd && k < lp.size(); ++k) rel[k - vt.kOff] = std::abs (lp[k]) / before;
            relH.push_back (std::move (rel)); weight.push_back (before);
        }
        if (relH.empty()) return;
        Vec R (nd - vt.kOff); std::vector<std::pair<double, double>> vw (relH.size());
        for (size_t k = 0; k < R.size(); ++k) { for (size_t q = 0; q < relH.size(); ++q) vw[q] = { relH[q][k], weight[q] }; R[k] = weightedMiddle (vw); }
        // a ring only dies away: smoothed over a tenth of a second (a ring in a narrow band flutters), then never more than it has already fallen to - so
        // something that comes to lie on most of the voice's overtones later on (another note) does not make the ring look as if it had lasted
        R = gaussianFilter1d (R, 0.05 * rate, Edge::Nearest);
        double run = 1.0; for (size_t k = 0; k < R.size(); ++k) { run = std::min (run, R[k]); R[k] = run; }
        rr.byChannel[c] = std::move (R);
    });
    return rr;
}

/** Where a moved voice goes, sample by sample (Hz at tt). Its slow line - where its pitch is from moment to moment with its vibrato left out, followed
    closely over its entry (there is no vibrato yet to leave out), and held from where it stops (the ring after it goes with its last moments) - is
    brought to the voice's target: by all that it is off it at that moment with keep = 0, by one amount for the whole note with keep = 1. A voice that
    is, for a moment, much nearer its target than it is in the main - its entry, when it comes in in tune and goes sharp - is hardly moved then: while two
    voices are at one pitch the fit cannot tell them apart, and whatever is moved then is moved of both. Its wobble round the slow line is kept as played
    (wob 1), straightened (0) or widened. mean: the voice's own middle (cents from fT); off: how far that is moved. */
Vec voiceNewLine (const Vec& tt, const Vec& line, double fT, double mean, double off, double keep, double wob, const VoiceTimes& vt, VoiceMoved* told)
{
    const size_t n = line.size(); Vec out (n);
    auto oneAmount = [&] { const double r = std::pow (2.0, off / 1200.0); for (size_t k = 0; k < n; ++k) out[k] = line[k] * r; return out; };
    if (! vt.any || vt.td.size() < 16) return oneAmount();
    const size_t nd = vt.td.size();
    const double rate = (double) (nd - 1) / std::max (1e-9, vt.td.back() - vt.td.front());
    const Vec lineD = interp (vt.td, tt, line);
    Vec c (nd), mask (nd, 0.0), cm (nd, 0.0);
    size_t counted = 0;
    for (size_t k = 0; k < nd; ++k)
    {
        c[k] = lineD[k] > 0.0 ? 1200.0 * std::log2 (lineD[k] / fT) : mean;
        if (vt.sounds (k)) { mask[k] = 1.0; cm[k] = c[k]; ++counted; }
    }
    if (counted < 8) return oneAmount();
    // the slow line: the mean of the line round each moment, counting only the moments the voice sounds - over a fifth of a second and more in the main
    // (a vibrato is left out), over well under a tenth at its entry
    auto slowOf = [&] (double seconds)
    {
        const Vec num = gaussianFilter1d (cm, seconds * rate, Edge::Nearest), den = gaussianFilter1d (mask, seconds * rate, Edge::Nearest);
        Vec sl (nd, mean); for (size_t k = 0; k < nd; ++k) if (den[k] > 1e-3) sl[k] = num[k] / den[k];
        return sl;
    };
    const Vec steady = slowOf (0.10), quick = slowOf (0.03);
    Vec slow (nd);
    for (size_t k = 0; k < nd; ++k)
    {
        const double u = vt.entersInside() ? smoothstep ((vt.td[k] - vt.td[vt.kOn]) / 0.3) : 1.0;
        slow[k] = (1.0 - u) * quick[k] + u * steady[k];
    }
    for (size_t k = 0; k < vt.kOn && k < nd; ++k) slow[k] = slow[vt.kOn];
    for (size_t k = vt.kOff + 1; k < nd; ++k) slow[k] = slow[vt.kOff];
    // how far the slow line is moved at each moment
    const double knee = std::min (10.0, std::abs (off) / 3.0);
    Vec shift (nd), sure (nd, 0.0);
    for (size_t k = 0; k < nd; ++k)
    {
        double mv = off - (1.0 - keep) * (slow[k] - mean);
        if (keep < 0.999 && knee > 0.5) mv *= 1.0 - std::exp (-(mv / knee) * (mv / knee));
        shift[k] = mv;
        if (k >= vt.kOn && k <= vt.kOff) sure[k] = 1.0;                    // (where the line is the voice's: outside, what the line does is not a wobble to scale)
    }
    sure = gaussianFilter1d (sure, 0.03 * rate, Edge::Nearest);
    const Vec shiftF = interp (tt, vt.td, shift), slowF = interp (tt, vt.td, slow), sureF = interp (tt, vt.td, sure);
    for (size_t k = 0; k < n; ++k)
    {
        const double ck = line[k] > 0.0 ? 1200.0 * std::log2 (line[k] / fT) : slowF[k];
        out[k] = line[k] * std::pow (2.0, (shiftF[k] + (wob - 1.0) * sureF[k] * (ck - slowF[k])) / 1200.0);
    }
    if (told != nullptr)
    {
        double lo = 1e300, hi = -1e300;
        for (size_t k = vt.kOn; k <= vt.kOff && k < nd; ++k) { lo = std::min (lo, slow[k] - mean); hi = std::max (hi, slow[k] - mean); }
        told->driftLo = lo; told->driftHi = hi; told->entry = vt.entersInside() ? slow[vt.kOn] - mean : 0.0;
    }
    return out;
}

/** The loudness of voice j on one of its own tracks (x at the rate srd, its sample 0 at tChan0), overtone by overtone: the track's own sound round the
    voice's line there, as wide as leaves the nearest voice out (never narrower than a vibrato needs) - but only at the overtones where the voice is 8 dB
    or more over every other voice on that track (elsewhere what is round its line is not its own to that degree, and its wave stays the plain one).
    lines: every voice's line at tt. tX0: the time of the first sample that will be given to separateAndMove. */
OwnLoudness ownLoudness (const Vec& x, double srd, double tChan0, const Vec& tt, const std::vector<Vec>& lines, double fT, const std::vector<Vec>& C, size_t j, size_t channel,
                         int H, const VoiceTimes& vt, double tX0, const Hooks& hooks)
{
    OwnLoudness o; o.voice = j; o.channel = channel; o.byH.assign ((size_t) std::max (0, H), Vec()); o.flat.assign (o.byH.size(), 0.0); o.roll.assign (o.byH.size(), 0.0);
    if (! vt.any || tt.size() < 2) return o;
    const long iA = (long) std::ceil ((tt.front() - tChan0) * srd - 1e-9), iB = std::min ((long) x.size() - 1, (long) std::floor ((tt.back() - tChan0) * srd + 1e-9));
    if (iA < 0 || iB - iA < 64) return o;
    const size_t nD = (size_t) (iB - iA + 1), nv = lines.size();
    Vec tD (nD); for (size_t k = 0; k < nD; ++k) tD[k] = tChan0 + (double) (iA + (long) k) / srd;
    std::vector<Vec> phi (nv); double f0max = 0.0;
    for (size_t i = 0; i < nv; ++i) { const Vec ld = interp (tD, tt, lines[i]); phi[i] = cumPhase (ld, srd); if (i == j) f0max = maxOf (ld); }
    const size_t step = (size_t) std::max (1, (int) (srd / 800.0));
    const size_t nd = (nD + step - 1) / step;
    Vec td (nd); for (size_t k = 0; k < nd; ++k) td[k] = tD[std::min (nD - 1, k * step)];
    const Vec onD = interp (td, vt.td, vt.on), relD = interp (td, vt.td, vt.rel);
    Vec body (nd, 0.0); double bodySum = 0.0;                              // where the voice sounds
    for (size_t k = 0; k < nd; ++k) if (td[k] >= vt.td[vt.kOn] && td[k] <= vt.td[vt.kOff] && relD[k] >= 0.15) { body[k] = 1.0; bodySum += 1.0; }
    if (bodySum < 8.0) return o;
    o.t0 = td[0] - tX0; o.dt = (double) step / srd;
    o.on.resize (nd); for (size_t k = 0; k < nd; ++k) o.on[k] = smoothstep ((onD[k] - 0.03) / 0.12);
    for (int h = 1; h <= H; ++h)
    {
        hooks.check();
        if (h * f0max * 1.03 > 0.45 * srd) break;
        const double gap = sepHz (h, fT, C, j);
        auto down = [&] (size_t i) { CVec z (nD); for (size_t k = 0; k < nD; ++k) { const double a = -(double) h * phi[i][k]; z[k] = x[(size_t) (iA + (long) k)] * cplx (std::cos (a), std::sin (a)); } return z; };
        auto powerAt = [&] (const CVec& z) { const CVec lp = lowpassGaussianAt (z, srd, std::min (40.0, 0.8 * gap), step); double p = 0.0; for (size_t k = 0; k < nd && k < lp.size(); ++k) p += body[k] * std::norm (lp[k]); return p; };
        const CVec zj = down (j);
        const double mineP = powerAt (zj);
        double theirs = 0.0; for (size_t i = 0; i < nv; ++i) if (i != j) theirs = std::max (theirs, powerAt (down (i)));
        if (! (mineP > 6.31 * theirs)) continue;                           // (8 dB)
        const double flat = clip (0.45 * gap, 5.5, 25.0), roll = 0.45 * gap < 5.5 ? std::max (1.0, 1.1 * gap - flat) : 0.5 * flat;
        const CVec lp = lowpassFlat (zj, srd, flat, roll);
        Vec lv (nd); double s2 = 0.0;
        for (size_t k = 0; k < nd; ++k) { lv[k] = std::abs (lp[std::min (nD - 1, k * step)]); s2 += body[k] * lv[k] * lv[k]; }
        const double level = std::sqrt (s2 / bodySum);
        if (! (level > 0.0)) continue;
        // about 1 while it sounds; and nothing before the voice starts (the band is narrow enough to ring a tenth of a second ahead of an entry)
        for (size_t k = 0; k < nd; ++k) lv[k] = std::min (4.0, lv[k] / level) * smoothstep ((onD[k] - 0.03) / 0.12);
        o.byH[(size_t) (h - 1)] = std::move (lv); o.flat[(size_t) (h - 1)] = flat; o.roll[(size_t) (h - 1)] = roll;
    }
    return o;
}

/** How wide a voice is, in cents: the middle 80 % of its sound round its own line (rel: the power at every whole cent from -kRelCents to +kRelCents), with the frame's own
    blur taken off. Another voice close by hides one side of it (the sound there is the other voice's), so the look-out stops half way to it and the open side is
    taken to be mirrored. */
double voiceWidth (const Vec& rel, double blur, const Vec& mean, size_t j)
{
    double lo = -(double) kRelCents, hi = (double) kRelCents; bool loOpen = true, hiOpen = true;
    for (size_t i = 0; i < mean.size(); ++i)
        if (i != j) { const double d = mean[i] - mean[j]; if (d < 0 && 0.5 * d > lo) { lo = 0.5 * d; loOpen = false; } else if (d >= 0 && 0.5 * d < hi) { hi = 0.5 * d; hiOpen = false; } }
    const int a = (int) std::ceil (lo), b = (int) std::floor (hi);
    auto at = [&] (int cc) { return rel[(size_t) (cc + kRelCents)]; };
    // each side on its own: how far from the line the sound on that side reaches before 80 % of it is passed
    auto reach = [&] (int from, int to)
    {
        const int step = to >= from ? 1 : -1; double tot = 0.0;
        for (int cc = from; cc != to + step; cc += step) tot += at (cc) * (cc == 0 ? 0.5 : 1.0);
        if (! (tot > 0.0)) return 0.0;
        double acc = 0.0;
        for (int cc = from; cc != to + step; cc += step)
        {
            const double v = at (cc) * (cc == 0 ? 0.5 : 1.0);
            if (acc + v >= 0.8 * tot) return std::abs ((double) cc) - 0.5 + (0.8 * tot - acc) / (v + 1e-300) * (cc == 0 ? 0.5 : 1.0);
            acc += v;
        }
        return std::abs ((double) to);
    };
    const double below = reach (0, a), above = reach (0, b);
    double raw = below + above;
    if (loOpen && ! hiOpen) raw = 2.0 * below; else if (hiOpen && ! loOpen) raw = 2.0 * above;
    return std::sqrt (std::max (0.0, raw * raw - blur * blur));
}

constexpr double kVoiceFade = 0.15;            // seconds: how a voice move comes in before the note and goes out after it (retuneVoices' own default)
constexpr int kVoiceMoveH = 12;                // the overtones a voice move takes (retuneVoices' own default)

/** Fills vs.info: see VoiceInfo. in: the channels the voices were found with; win: the frame they were found with. */
void describeVoices (const std::vector<Span>& seg, int sr, double tSeg0, const VoiceInputs& in, double win, const Vec& visGainDb, VoiceSet& vs, const Hooks& hooks)
{
    const size_t nch = seg.size(), nv = vs.C.size();
    vs.info.assign (nv, VoiceInfo());
    if (nv == 0 || nch == 0 || vs.ts.empty()) return;
    const Vec mean = vs.means();
    Vec half (nv, 18.0);                                                   // each voice's own band, cents either side of its line (as trackVoices takes it)
    for (size_t j = 0; j < nv; ++j)
    {
        double sep = 40.0; for (size_t i = 0; i < nv; ++i) if (i != j) sep = std::min (sep, std::abs (mean[i] - mean[j]));
        half[j] = std::min (std::max (4.0, 0.45 * sep), 18.0);
    }
    const int H = 8;
    const size_t stride = std::max<size_t> (1, (vs.ts.size() + 15) / 16);  // (a long note: sixteen frames are plenty to tell where a voice is)
    // 1. every channel that is looked at: how much of each voice it holds
    hooks.report ("Finding which track each voice is on", 0.35);
    std::vector<Vec> P (nch);
    parallelFor (nch, [&] (size_t c)
    {
        if (c < visGainDb.size() && dbLin (visGainDb[c]) <= 0.0) return;   // hidden in the visual mixer (a timecode channel always is)
        if (seg[c].n < 64) return;
        std::vector<float> x2; const int sr2 = decimateTo (seg[c].p, seg[c].n, sr, x2);
        bandPowers (x2.data(), x2.size(), sr2, tSeg0, vs.ts, win, vs.fT, H, vs.C, half, stride, P[c]);
    });
    hooks.check();
    // 2. the channel a voice is named by: the one where it is most of the sound, and not faint. (Most of the sound first: on the main pair every voice is loud and
    //    none stands out. The level only keeps a channel that is nearly silent from winning by chance.)
    Vec pmax (nv, 0.0);
    for (size_t c = 0; c < nch; ++c) for (size_t j = 0; j < nv && j < P[c].size(); ++j) pmax[j] = std::max (pmax[j], P[c][j]);
    for (size_t j = 0; j < nv; ++j)
    {
        double best = 0.0;
        for (size_t c = 0; c < nch; ++c)
        {
            if (P[c].size() != nv || ! (pmax[j] > 0.0)) continue;
            double all = 0.0; for (double v : P[c]) all += v;
            if (! (all > 0.0)) continue;
            const double share = P[c][j] / all, score = share * share * share * std::sqrt (P[c][j] / pmax[j]);
            if (score > best) { best = score; vs.info[j].channel = (int) c; vs.info[j].share = share; }
        }
    }
    for (size_t j = 0; j < nv; ++j)
    {
        bool alone = vs.info[j].channel >= 0;
        for (size_t i = 0; i < nv; ++i) if (i != j && vs.info[i].channel == vs.info[j].channel) alone = false;
        vs.info[j].named = alone && (nv == 1 || vs.info[j].share >= 0.6);
    }
    // 3. the tracks a voice is judged on: those where it is most of the sound (its own spot, and the spots beside it that hear it as clearly), the loudest four.
    //    (Not simply the loudest: on the main pair the band round one voice also holds the edges of the others, which no move of this voice touches.)
    std::vector<std::vector<size_t>> own (nv);
    for (size_t j = 0; j < nv; ++j)
    {
        const auto& inf = vs.info[j];
        if (inf.channel < 0) continue;
        std::vector<size_t> cand;
        for (size_t c = 0; c < nch; ++c)
        {
            if (P[c].size() != nv || (int) c == inf.channel) continue;
            double all = 0.0; for (double v : P[c]) all += v;
            if (all > 0.0 && P[c][j] / all >= 0.85 * inf.share && P[c][j] >= 0.0631 * pmax[j]) cand.push_back (c);          // (within 12 dB of where it is loudest)
        }
        std::stable_sort (cand.begin(), cand.end(), [&] (size_t a, size_t b) { return P[a][j] > P[b][j]; });
        own[j].push_back ((size_t) inf.channel);
        for (size_t i = 0; i < cand.size() && own[j].size() < 4; ++i) own[j].push_back (cand[i]);
        for (size_t c : own[j]) vs.info[j].own.push_back ((int) c);
    }
    // 4. on those tracks: how wide each voice is, and how much of it a move would leave where it was. The move is the one retuneVoices makes (the same lines, the
    //    same fit of all the voices together), done on those few channels only, so the answer is what the real move does there.
    //    A long note is tried over its middle four seconds only: following every voice is the slow part of a move, and how much a move leaves behind is the
    //    same along the note.
    double tA = vs.t0, tB = vs.t1;
    Vec tsTry = vs.ts; std::vector<Vec> cTry = vs.C;
    if (tB - tA > 4.0 + 1e-9)
    {
        const double mid = 0.5 * (tA + tB); tA = mid - 2.0; tB = mid + 2.0;
        tsTry.clear(); for (auto& c : cTry) c.clear();
        for (size_t k = 0; k < vs.ts.size(); ++k)
            if (vs.ts[k] - win / 2 >= tA - 1e-9 && vs.ts[k] + win / 2 <= tB + 1e-9) { tsTry.push_back (vs.ts[k]); for (size_t i = 0; i < nv; ++i) cTry[i].push_back (k < vs.C[i].size() ? vs.C[i][k] : mean[i]); }
        if (tsTry.empty()) { tA = vs.t0; tB = vs.t1; tsTry = vs.ts; cTry = vs.C; }
    }
    const size_t strideTry = std::max<size_t> (1, (tsTry.size() + 15) / 16);
    std::vector<Vec> lines; Vec tt, fadeW; size_t i0 = 0, i1 = 0;
    for (size_t j = 0; j < nv; ++j)
    {
        hooks.check();
        auto& inf = vs.info[j];
        if (own[j].empty()) continue;
        std::vector<std::vector<float>> xs (own[j].size()); int sr2 = 0;
        Vec relSum ((size_t) (2 * kRelCents + 1), 0.0); double before = 0.0, blurNum = 0.0;
        for (size_t q = 0; q < own[j].size(); ++q)
        {
            sr2 = decimateTo (seg[own[j][q]].p, seg[own[j][q]].n, sr, xs[q]);
            Vec pw; std::vector<Vec> rel; Vec blur;
            bandPowers (xs[q].data(), xs[q].size(), sr2, tSeg0, vs.ts, win, vs.fT, H, vs.C, half, stride, pw, &rel, &blur);
            for (size_t i = 0; i < relSum.size(); ++i) relSum[i] += rel[j][i];
            before += pw[j]; blurNum += pw[j] * blur[j];
        }
        if (! (before > 0.0)) continue;
        inf.width = voiceWidth (relSum, blurNum / before, mean, j);
        if (in.chans.empty() || sr2 != in.sr) continue;
        double beforeTry = 0.0;                                            // (the same sum over the frames the move is tried on)
        for (size_t q = 0; q < xs.size(); ++q) { Vec pw; bandPowers (xs[q].data(), xs[q].size(), sr2, tSeg0, tsTry, win, vs.fT, H, cTry, half, strideTry, pw); beforeTry += pw[j]; }
        if (! (beforeTry > 0.0)) continue;
        const size_t n = xs[0].size();
        if (lines.empty())
        {
            i0 = (size_t) std::max<long> (0, (long) std::floor ((tA - kVoiceFade - tSeg0) * sr2)); i1 = (size_t) std::min<long> ((long) n, (long) std::ceil ((tB + kVoiceFade - tSeg0) * sr2));
            if (i1 <= i0 + 64) return;
            tt.resize (i1 - i0); fadeW.resize (i1 - i0);
            for (size_t k = 0; k < tt.size(); ++k)
            {
                tt[k] = tSeg0 + (double) (i0 + k) / sr2;
                const double v = clip ((tt[k] - (tA - kVoiceFade)) / kVoiceFade, 0, 1) * clip (((tB + kVoiceFade) - tt[k]) / kVoiceFade, 0, 1), sn = std::sin (0.5 * kPi * v);
                fadeW[k] = sn * sn;
            }
            lines = voiceLines (in, tSeg0, vs.fT, vs.ts, vs.C, tA, tB, tt, hooks, 0.45, 0.8);
        }
        hooks.report ("Trying the move on each voice's own tracks", 0.8 + 0.2 * (double) j / (double) nv);
        const size_t len = i1 - i0;
        bool sizesOk = true; for (auto& xq : xs) if (xq.size() < i1) sizesOk = false;
        if (! sizesOk) continue;
        const Vec wins = voiceMoveWindows (vs.fT, vs.C, kVoiceMoveH);
        // the move of this voice alone with the lines given: how much of its band's sound is left (as VoiceInfo::left), how much sound is left on its tracks in all,
        // and how much was taken
        auto tryWith = [&] (const std::vector<Vec>& use, double& leftOut, double& restOut, double& tookOut)
        {
            std::vector<Vec> x (xs.size(), Vec (len)), rem (xs.size(), Vec (len, 0.0)), add (xs.size(), Vec (len, 0.0));
            for (size_t q = 0; q < xs.size(); ++q) for (size_t k = 0; k < len; ++k) x[q][k] = (double) xs[q][i0 + k];
            std::vector<const Vec*> fp, fn;
            for (size_t i = 0; i < nv; ++i) { fp.push_back (&use[i]); fn.push_back (i == j ? &use[i] : nullptr); }
            separateAndMove (x, sr2, fp, fn, kVoiceMoveH, 0.2, rem, add, hooks, nullptr, &wins);
            double after = 0.0; restOut = 0.0; tookOut = 0.0;
            for (size_t q = 0; q < xs.size(); ++q)
            {
                std::vector<float> y = xs[q];
                for (size_t k = 0; k < len; ++k) { const double t = rem[q][k] * fadeW[k], v = x[q][k] - t; y[i0 + k] = (float) v; restOut += v * v; tookOut += t * t; }
                Vec pw;
                bandPowers (y.data(), y.size(), sr2, tSeg0, tsTry, win, vs.fT, H, cTry, half, strideTry, pw);
                after += pw[j];
            }
            leftOut = clip (after / beforeTry, 0.0, 1.0);
        };
        auto swingOf = [&] (const Vec& line)                                 // how far a line swings round its slow path (a vibrato): the middle 80 % of where it is
        {
            const Vec slow = interp (tt, vs.ts, vs.C[j]);
            Vec dev; for (size_t k = 0; k < tt.size(); ++k) if (tt[k] >= tA && tt[k] <= tB && line[k] > 0.0) dev.push_back (1200.0 * std::log2 (line[k] / vs.fT) - slow[k]);
            return dev.size() > 8 ? percentile (dev, 90.0) - percentile (dev, 10.0) : 0.0;
        };
        double rest = 0.0, took = 0.0;
        tryWith (lines, inf.left, rest, took);
        inf.wobble = swingOf (lines[j]);
        // a voice that is nine tenths of its own track, with another voice beside it, is tried once more: followed on its own tracks, in wide bands. That is kept
        // when the move then accounts for more of the sound on those tracks (by 0.3 % of the voice or more) and leaves no more in the voice's band: a single line
        // gains by it (the real flute: 1.3 % left becomes 0.3 %), a section loses (its "line" chases the beating of its players).
        if (nv >= 2 && inf.share >= 0.9)
        {
            std::vector<Vec> linesOwn = lines;
            if (ownLine (seg, sr, in, tSeg0, vs.fT, vs.ts, vs.C, j, tA, tB, tt, inf.own, linesOwn[j]))
            {
                double leftOwn = 0.0, restOwn = 0.0, tookOwn = 0.0;
                tryWith (linesOwn, leftOwn, restOwn, tookOwn);
                if (rest - restOwn > 0.003 * took && leftOwn <= inf.left + 0.005) { inf.followOwn = true; inf.left = leftOwn; inf.wobble = swingOf (linesOwn[j]); }
            }
        }
    }
}
} // namespace

VoiceSet detectVoices (const std::vector<Span>& seg, int sr, double tSeg0, double t0, double t1, int midi, double a4, const Vec& visGainDb, const Hooks& hooks, bool describe)
{
    VoiceSet vs; vs.t0 = t0; vs.t1 = t1; vs.midi = midi; vs.a4 = a4; vs.fT = a4 * std::pow (2.0, (midi - 69) / 12.0);
    const double win = std::min (0.6, std::max (0.3, (t1 - t0) / 3.0));
    if (t1 - t0 < win + 0.1) throw std::runtime_error ("That note is too short to tell the voices apart (it needs about half a second or more).");
    hooks.report ("Finding the voices", 0.1);
    const VoiceInputs in = voiceInputs (seg, sr, vs.fT, visGainDb);
    const VoiceScan sc = findVoices (in, tSeg0, t0, t1, vs.fT, 8, 60.0, win, win / 4);
    if (sc.centres.empty()) throw std::runtime_error ("No steady voices were found round that note.");
    vs.ts = sc.ts;
    vs.C = trackVoices (sc.ts, sc.peaks, sc.centres);
    const double hmax = maxOf (sc.hist);
    for (double c : sc.centres)
    {
        size_t best = 0; double bd = 1e300;
        for (size_t g = 0; g < sc.grid.size(); ++g) if (std::abs (sc.grid[g] - c) < bd) { bd = std::abs (sc.grid[g] - c); best = g; }
        vs.strength.push_back (sc.hist[best] / hmax);
    }
    if (describe)
    {
        try { describeVoices (seg, sr, tSeg0, in, win, visGainDb, vs, hooks); }
        catch (const Cancelled&) { throw; }
        catch (const std::exception&) {}                                   // (the voices themselves are good: they are just not all described)
        vs.info.resize (vs.C.size());
    }
    return vs;
}

Block retuneVoices (const Block& seg, int sr, double tSeg0, double fT, const Vec& ts, const std::vector<Vec>& C, const Vec& offs, double tA, double tB, const VoiceInputs& trk,
                    const Hooks& hooks, int H, double bwMax, double fade, double bwLow, bool jointFit, const VoiceMoveOptions* how)
{
    auto wobbleOf = [&] (size_t j) { return how != nullptr && j < how->wobble.size() ? clip (how->wobble[j], 0.0, 4.0) : 1.0; };
    // 3.89.0: with VoiceMoveOptions::drift given, the move reads each voice's start, follows a moved voice's drift, gives its own tracks their own loudness
    // and leaves a voice alone where it does not stand clear of the others (see the header). Without it: the move of 3.88.0, to the sample.
    const bool fine = how != nullptr && ! how->drift.empty();
    auto driftOf = [&] (size_t j) { return fine && j < how->drift.size() ? clip (how->drift[j], 0.0, 1.0) : 1.0; };
    auto moved = [&] (size_t j) { return j < offs.size() && (std::abs (offs[j]) >= 0.5 || std::abs (wobbleOf (j) - 1.0) > 0.005 || driftOf (j) < 0.995); };
    // where a voice goes: its own line, offs[j] cents on - and its wobble (what the line does round the slow line) made as wide as asked
    auto newLineOf = [&] (size_t j, const Vec& line, const Vec& tt)
    {
        const double wob = wobbleOf (j); Vec out (line.size());
        if (std::abs (wob - 1.0) <= 0.005) { const double r = std::pow (2.0, offs[j] / 1200.0); for (size_t k = 0; k < line.size(); ++k) out[k] = line[k] * r; return out; }
        const Vec slow = interp (tt, ts, C[j]);
        for (size_t k = 0; k < line.size(); ++k)
        {
            const double slowHz = fT * std::pow (2.0, slow[k] / 1200.0), dev = line[k] > 0.0 ? 1200.0 * std::log2 (line[k] / slowHz) : 0.0;
            out[k] = slowHz * std::pow (2.0, (offs[j] + wob * dev) / 1200.0);
        }
        return out;
    };
    const size_t nch = seg.size(), n = seg[0].size();
    const Vec t = timeAxis (n, tSeg0, sr);
    Vec w (n);
    for (size_t i = 0; i < n; ++i) { const double v = clip ((t[i] - (tA - fade)) / fade, 0, 1) * clip (((tB + fade) - t[i]) / fade, 0, 1); const double s = std::sin (0.5 * kPi * v); w[i] = s * s; }
    size_t lo, hi;
    if (! activeRange (w, lo, hi)) return seg;
    const size_t len = hi - lo;
    std::vector<Vec> x (nch, Vec (len)), rem (nch, Vec (len, 0.0)), add (nch, Vec (len, 0.0));
    for (size_t c = 0; c < nch; ++c) for (size_t k = 0; k < len; ++k) x[c][k] = (double) seg[c][lo + k];
    const Vec tt (t.begin() + (long) lo, t.begin() + (long) hi);
    std::vector<size_t> todo;
    for (size_t j = 0; j < C.size(); ++j) if (moved (j)) todo.push_back (j);
    if (jointFit && ! todo.empty())
    {
        // every voice's line (refined where it can be), then one fit of ALL the voices together, window by window: the moved voices' own sound is taken
        // out and put back at the new pitch, the others' is left exactly as it was (the same fit the note correction uses when voices are found beside the note).
        // A narrow band per voice (the old way) could not hold a voice's vibrato without catching the voice beside it.
        std::vector<Vec> lines = voiceLines (trk, tSeg0, fT, ts, C, tA, tB, tt, hooks, 0.05, 0.3);
        // a voice that is MOVED and has tracks of its own is followed there, closely. (Only a moved one: a voice that stays is only there to keep its sound from
        // being carried along, and a line that swings towards the voice beside it gives that sound away to it - on the note this was made for, moving the violins
        // left 8 % of them behind with the flute followed closely, 4 % with its plain line.)
        if (how != nullptr)
        {
            const auto sp = spansOf (seg);
            for (size_t j = 0; j < C.size() && j < how->own.size(); ++j) if (moved (j)) { hooks.check(); ownLine (sp, sr, trk, tSeg0, fT, ts, C, j, tA, tB, tt, how->own[j], lines[j]); }
        }
        std::vector<Vec> newLines (C.size());
        std::vector<Vec> starts (C.size());                                // (3.89.0) each voice's wave begins with the voice: 0 before it sounds, 1 once it does
        MoveExtras ex; std::vector<std::vector<int>> movedOn (C.size());
        if (fine)
        {
            hooks.report ("Finding where each voice starts", 0.3);
            const auto sp = spansOf (seg);
            if (how->told != nullptr) how->told->assign (C.size(), VoiceMoved());
            // a track brought down to the rate the voices are followed at (once, however many voices are heard on it); null when it cannot be used
            std::vector<Vec> low (nch); std::vector<char> tried (nch, 0);
            auto lowTrack = [&] (int c) -> const Vec*
            {
                if (c < 0 || (size_t) c >= nch || sp[(size_t) c].n < 64) return nullptr;
                if (! tried[(size_t) c])
                {
                    tried[(size_t) c] = 1; std::vector<float> x2;
                    if (decimateTo (sp[(size_t) c].p, sp[(size_t) c].n, sr, x2) == trk.sr && (trk.chans.empty() || x2.size() == trk.chans[0].size())) low[(size_t) c].assign (x2.begin(), x2.end());
                }
                return low[(size_t) c].empty() ? nullptr : &low[(size_t) c];
            };
            std::vector<VoiceTimes> vt (C.size());
            for (size_t j = 0; j < C.size(); ++j)
            {
                hooks.check();
                std::vector<const Vec*> chans; Vec wts;
                if (j < how->heard.size()) for (int c : how->heard[j]) if (const Vec* v = lowTrack (c)) { chans.push_back (v); wts.push_back (1.0); }
                if (chans.empty()) for (size_t c = 0; c < trk.chans.size(); ++c) { chans.push_back (&trk.chans[c]); wts.push_back (c < trk.ws.size() ? trk.ws[c] : 1.0); }
                vt[j] = voiceTimes (chans, wts, trk.sr, tSeg0, tt, lines[j], fT, C, j, std::min (H, 8));
                starts[j] = vt[j].td.size() > 1 ? interp (tt, vt[j].td, vt[j].on) : Vec (len, 1.0);
                if (how->told != nullptr)
                {
                    auto& said = (*how->told)[j]; said.moved = moved (j);
                    if (vt[j].entersInside()) said.starts = vt[j].td[vt[j].kOn];
                    if (vt[j].stopsInside()) said.ends = vt[j].td[vt[j].kOff];
                }
            }
            for (size_t j = 0; j < C.size(); ++j)
                if (moved (j)) newLines[j] = voiceNewLine (tt, lines[j], fT, meanOf (C[j]), offs[j], driftOf (j), wobbleOf (j), vt[j], how->told != nullptr ? &(*how->told)[j] : nullptr);
            // 3.90.0: every track on which a moved voice is 8 dB or more over the others at an overtone has that voice's sound shifted whole there, not
            // fitted (see OwnLoudness) - its own tracks first of all, and any other that hears it as clearly (a pair over its section, a neighbour's spot)
            bool anyMoved = false; for (size_t j = 0; j < C.size(); ++j) if (moved (j)) anyMoved = true;
            if (anyMoved && C.size() >= 2)
            {
                hooks.report ("Finding where each voice is heard alone", 0.34);
                parallelFor (nch, [&] (size_t c) { if (! tried[c] && sp[c].n >= 64) { tried[c] = 1; std::vector<float> x2; if (decimateTo (sp[c].p, sp[c].n, sr, x2) == trk.sr && (trk.chans.empty() || x2.size() == trk.chans[0].size())) low[c].assign (x2.begin(), x2.end()); } });
                hooks.check();
                for (size_t j = 0; j < C.size(); ++j)
                {
                    if (! moved (j)) continue;
                    std::vector<OwnLoudness> got (nch); const Hooks quiet;
                    parallelFor (nch, [&] (size_t c) { if (! low[c].empty()) got[c] = ownLoudness (low[c], trk.sr, tSeg0, tt, lines, fT, C, j, c, H, vt[j], tt.front(), quiet); });
                    hooks.check();
                    for (size_t c = 0; c < nch; ++c)
                    {
                        bool used = false; for (auto& lv : got[c].byH) if (lv.size() > 1) used = true;
                        if (! used) continue;
                        if (how->told != nullptr) ++(*how->told)[j].ownLoud;
                        ex.own.push_back (std::move (got[c]));
                    }
                }
            }
            // a moved voice that stops inside the stretch: after that, only its ring (how it dies away is read on every channel)
            bool anyStops = false; for (size_t j = 0; j < C.size(); ++j) if (moved (j) && vt[j].stopsInside()) anyStops = true;
            if (anyStops)
            {
                hooks.report ("Finding how each voice dies away", 0.37);
                parallelFor (nch, [&] (size_t c)
                {
                    if (tried[c] || sp[c].n < 64) return;
                    tried[c] = 1; std::vector<float> x2;
                    if (decimateTo (sp[c].p, sp[c].n, sr, x2) == trk.sr && (trk.chans.empty() || x2.size() == trk.chans[0].size())) low[c].assign (x2.begin(), x2.end());
                });
                std::vector<const Vec*> all (nch, nullptr); for (size_t c = 0; c < nch; ++c) if (! low[c].empty()) all[c] = &low[c];
                for (size_t j = 0; j < C.size(); ++j)
                    if (moved (j) && vt[j].stopsInside()) { RingRule rr = ringRule (all, trk.sr, tSeg0, tt, lines[j], vt[j], j, tt.front(), hooks); if (! rr.byChannel.empty()) ex.rings.push_back (std::move (rr)); }
            }
            ex.movedOn = &movedOn;
        }
        else
            for (size_t j = 0; j < C.size(); ++j) if (moved (j)) newLines[j] = newLineOf (j, lines[j], tt);
        std::vector<const Vec*> fp, fn;
        for (size_t j = 0; j < C.size(); ++j) { fp.push_back (&lines[j]); fn.push_back (newLines[j].empty() ? nullptr : &newLines[j]); }
        hooks.report ("Moving the voices", fine ? 0.4 : 0.3);
        const Vec wins = voiceMoveWindows (fT, C, H);                      // (3.88.0: as short as keeping the voices apart allows, overtone by overtone)
        if (fine)
        {
            std::vector<const Vec*> from; for (size_t j = 0; j < C.size(); ++j) from.push_back (&starts[j]);
            separateAndMove (x, sr, fp, fn, H, 0.2, rem, add, hooks, &from, &wins, &ex);
            if (how->told != nullptr)
                for (size_t j = 0; j < C.size(); ++j) { auto& said = (*how->told)[j]; said.channelsAt = movedOn[j]; for (int cnt : movedOn[j]) if (cnt > 0) ++said.overtones; }
        }
        else separateAndMove (x, sr, fp, fn, H, 0.2, rem, add, hooks, nullptr, &wins);
        for (size_t c = 0; c < nch; ++c) for (size_t k = 0; k < len; ++k) { rem[c][k] *= w[lo + k]; add[c][k] *= w[lo + k]; }
        todo.clear();
    }
    for (size_t nd = 0; nd < todo.size(); ++nd)
    {
        hooks.check();
        const size_t j = todo[nd];
        hooks.report ("Moving the voices", 0.1 + 0.8 * (double) nd / (double) std::max<size_t> (1, todo.size()));
        Vec fj, ttj;
        Vec f0 (len);
        if (! refineVoice (trk, tSeg0, fT, ts, C, j, tA, tB, fj, ttj)) { const Vec cj = interp (tt, ts, C[j]); for (size_t k = 0; k < len; ++k) f0[k] = fT * std::pow (2.0, cj[k] / 1200.0); }
        else f0 = interp (tt, ttj, fj);
        const Vec f1 = newLineOf (j, f0, tt);
        const Vec p0 = cumPhase (f0, sr), p1 = cumPhase (f1, sr);
        const double f1max = maxOf (f1);
        for (int h = 1; h <= H; ++h)
        {
            if (h * f1max > 0.45 * sr) break;
            const double bw = std::min (bwMax * std::sqrt ((double) h), 0.7 * sepHz (h, fT, C, j));
            if (bw < bwLow) continue;
            const CVec base = phasor (p0, h, -1.0), up = phasor (p1, h, 1.0);
            parallelFor (nch, [&] (size_t c)
            {
                CVec z (len); for (size_t k = 0; k < len; ++k) z[k] = x[c][k] * base[k];
                const CVec a = lowpassGaussian (z, sr, bw);
                for (size_t k = 0; k < len; ++k) { const cplx ak = a[k] * w[lo + k]; rem[c][k] += (ak * std::conj (base[k])).real(); add[c][k] += (ak * up[k]).real(); }
            });
        }
    }
    Block out = seg;
    for (size_t c = 0; c < nch; ++c) for (size_t k = 0; k < len; ++k) out[c][lo + k] = (float) (x[c][k] - rem[c][k] + add[c][k]);
    if (how != nullptr && how->taken != nullptr)
    {
        how->taken->assign (nch, std::vector<float> (n, 0.0f));
        for (size_t c = 0; c < nch; ++c) for (size_t k = 0; k < len; ++k) (*how->taken)[c][lo + k] = (float) rem[c][k];
    }
    return out;
}

// ================================================================================================== Ensemble ReCentre
RefPoints refPoints (const std::vector<Span>& seg, int sr, double segStart, const Vec& visGainDb, int kmax, const Hooks& hooks)
{
    const double dur = (double) seg[0].n / sr;
    if (dur < 2.0) throw std::runtime_error ("Give it at least 2 seconds of music to measure the pitch from.");
    const size_t nch = seg.size();
    Vec w (nch, 1.0); for (size_t c = 0; c < nch && c < visGainDb.size(); ++c) w[c] = dbLin (visGainDb[c]);
    const auto d = decimateAll (seg, sr);
    const double sr2 = d.sr2;
    Vec en (nch);
    for (size_t c = 0; c < nch; ++c) { double s = 0; for (float v : d.x[c]) s += (double) v * (double) v; en[c] = s / (double) d.x[c].size() * w[c] * w[c]; }
    std::vector<size_t> order (nch); std::iota (order.begin(), order.end(), (size_t) 0);
    std::stable_sort (order.begin(), order.end(), [&] (size_t a, size_t b) { return en[a] < en[b]; });
    std::reverse (order.begin(), order.end());
    std::vector<size_t> top; for (size_t i = 0; i < order.size() && (int) i < kmax; ++i) if (en[order[i]] > 0) top.push_back (order[i]);
    if (top.empty()) throw std::runtime_error ("Nothing to measure: the box is silent on every track, or every channel is turned down in the visual mixer.");
    const size_t N = pow2Round (sr2, 0.34), pad = 2;
    const Vec win = hanning (N);
    const double df = sr2 / (double) (N * pad);
    const size_t nb = N * pad / 2 + 1;
    std::vector<size_t> band; for (size_t q = 0; q < nb; ++q) { const double f = (double) q * df; if (f >= 60 && f <= 1100) band.push_back (q); }
    const size_t hop = (size_t) (0.1 * sr2);
    const long nfr = ((long) d.x[0].size() - (long) N) / (long) hop;
    struct Frame { double t; Vec cs, ws; };
    std::vector<Frame> frames;
    Vec buf (N), mag;
    for (long k = 0; k < std::max<long> (0, nfr); ++k)
    {
        const size_t i = (size_t) k * hop;
        Vec P (nb, 0.0);
        for (size_t c : top)
        {
            for (size_t q = 0; q < N; ++q) buf[q] = (double) d.x[c][i + q] * win[q];
            rfftMagnitude (buf.data(), N, N * pad, mag);
            for (size_t q = 0; q < nb; ++q) { const double v = w[c] * mag[q]; P[q] += v * v; }
        }
        Vec db (band.size()); for (size_t q = 0; q < band.size(); ++q) db[q] = 10.0 * std::log10 (P[band[q]] + 1e-18);
        const double mx = maxOf (db);
        Frame fr; fr.t = segStart + ((double) i + (double) N / 2.0) / sr2;
        for (int j : findPeaks (db, 10.0, mx - 45.0))
            if (j > 0 && j < (int) db.size() - 1)
            {
                const double a = db[(size_t) j - 1], b = db[(size_t) j], c2 = db[(size_t) j + 1];
                const double dd = 0.5 * (a - c2) / (a - 2 * b + c2 + 1e-12);
                const double f = (double) band[(size_t) j] * df + dd * df;
                fr.cs.push_back (1200.0 * std::log2 (f / 440.0));
                fr.ws.push_back (std::pow (10.0, (b - mx) / 20.0));
            }
        frames.push_back (std::move (fr));
        if (k % 50 == 0 && nfr > 0) hooks.report ("Measuring the choir's pitch", 0.05 + 0.85 * (double) k / (double) nfr);
        hooks.check();
    }
    RefPoints rp;
    for (size_t k = 1; k + 1 < frames.size(); ++k)
    {
        const auto& f = frames[k];
        if (f.cs.empty()) continue;
        const auto& pv = frames[k - 1].cs; const auto& nx = frames[k + 1].cs;
        if (pv.empty() || nx.empty()) continue;
        for (size_t q = 0; q < f.cs.size(); ++q)
        {
            double mp = 1e300, mn = 1e300;
            for (double v : pv) mp = std::min (mp, std::abs (v - f.cs[q]));
            for (double v : nx) mn = std::min (mn, std::abs (v - f.cs[q]));
            if (mp < 25 && mn < 25)
            {
                rp.T.push_back (f.t);
                double dd = std::fmod (f.cs[q] + 50.0, 100.0); if (dd < 0) dd += 100.0;
                rp.D.push_back (dd - 50.0);
                rp.W.push_back (f.ws[q]);
            }
        }
    }
    return rp;
}

RefStats refStats (const Vec& D, const Vec& W, int minN)
{
    RefStats st;
    if ((int) D.size() < minN) return st;
    Vec bins (100, 0.0);
    for (size_t i = 0; i < D.size(); ++i)
    {
        long idx = (long) roundEven (D[i] + 50.0) % 100; if (idx < 0) idx += 100;
        bins[(size_t) clip ((double) idx, 0, 99)] += W[i];
    }
    Vec sm (100, 0.0);
    for (int o = -30; o <= 30; ++o)
    {
        const double g = std::exp (-0.5 * ((double) o / 5.0) * ((double) o / 5.0));
        for (int i = 0; i < 100; ++i) sm[(size_t) i] += g * bins[(size_t) (((i - o) % 100 + 100) % 100)];       // np.roll (bins, o)
    }
    const double mode = (double) (std::max_element (sm.begin(), sm.end()) - sm.begin()) - 50.0;
    Vec dd, ww;
    for (size_t i = 0; i < D.size(); ++i)
    {
        double v = std::fmod (D[i] - mode + 50.0, 100.0); if (v < 0) v += 100.0; v -= 50.0;
        if (std::abs (v) < 20) { dd.push_back (v); ww.push_back (W[i]); }
    }
    if ((int) dd.size() < minN) return st;
    double sw = 0, sd = 0; for (size_t i = 0; i < dd.size(); ++i) { sw += ww[i]; sd += ww[i] * dd[i]; }
    const double meanOff = sd / sw;
    double mean = mode + meanOff;
    double var = 0; for (size_t i = 0; i < dd.size(); ++i) var += ww[i] * (dd[i] - meanOff) * (dd[i] - meanOff);
    st.spread = std::sqrt (var / sw);
    double m2 = std::fmod (mean + 50.0, 100.0); if (m2 < 0) m2 += 100.0; mean = m2 - 50.0;
    st.cents = mean; st.a4 = 440.0 * std::pow (2.0, mean / 1200.0); st.n = (int) dd.size(); st.ok = true;
    return st;
}

std::vector<RefSeriesPoint> refSeries (const RefPoints& rp)
{
    std::vector<RefSeriesPoint> ser;
    if (rp.T.empty()) return ser;
    const double tmax = maxOf (rp.T);
    for (double a = minOf (rp.T); a < tmax; a += 2.0)
    {
        Vec d, w;
        for (size_t i = 0; i < rp.T.size(); ++i) if (rp.T[i] >= a && rp.T[i] < a + 4.0) { d.push_back (rp.D[i]); w.push_back (rp.W[i]); }
        const auto r = refStats (d, w, 12);
        if (r.ok) ser.push_back ({ a + 2.0, r.cents, r.spread, r.n });
    }
    return ser;
}
} // namespace rehar
