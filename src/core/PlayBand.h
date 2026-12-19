#pragma once
#include <vector>
#include <cmath>
#include <algorithm>

namespace td
{
/** 4.2.25 (asked for on 18 December 2026: "make a selection in the retouch spectrogram and select a button that plays just the audio at the
    frequencies selected (so if the selection starts at 500Hz and stops at 1KHz it will only play that 500Hz band. Anything above or below will
    not be played"): PLAY BAND, the filter. What is played is heard through a band-pass, lo .. hi Hz: an 8th-order Butterworth high-pass at lo
    and an 8th-order Butterworth low-pass at hi (48 dB an octave each: an octave outside the band is 48 dB down, the band itself untouched
    but for 3 dB at each edge). A band that reaches the bottom of hearing has no high-pass, one that reaches the top no low-pass.

    The engine keeps one of these for its outputs (AudioEngine::setNextPlayBand) and runs it on the audio thread: use() and process() neither
    allocate nor wait; prepare() - on the message thread, before any of it - makes room for the channels. Each channel has its own memory. */
class PlayBand
{
public:
    /** Whether lo .. hi is a band to filter to at this rate (anything else - 0, 0 - is "no band": everything is heard). */
    static bool isBand (double loHz, double hiHz, double rate) noexcept { return rate > 0.0 && hiHz > loHz && hiHz > 0.0 && (cutsLow (loHz) || cutsHigh (hiHz, rate)); }
    static bool cutsLow (double loHz) noexcept { return loHz > 16.0; }
    static bool cutsHigh (double hiHz, double rate) noexcept { return hiHz < rate * 0.45; }

    void prepare (int channels) { state.assign ((size_t) std::max (0, channels) * kPerChannel, 0.0); nCh = std::max (0, channels); lo = hi = sr = 0.0; idleNow = true; }
    int channels() const noexcept { return nCh; }

    /** The band to filter to from now on. The first block after idle() (or of a new play) starts from silence in its memory; a band changed
        while it runs (the box dragged while it plays) keeps its memory, so the sound carries on without a gap. */
    void use (double loHz, double hiHz, double rate) noexcept
    {
        if (idleNow) { std::fill (state.begin(), state.end(), 0.0); idleNow = false; }
        if (loHz == lo && hiHz == hi && rate == sr) return;
        lo = loHz; hi = hiHz; sr = rate;
        hp = cutsLow (lo); lp = cutsHigh (hi, sr);
        static constexpr double q[kStages] = { 0.50979558, 0.60134489, 0.89997622, 2.56291545 };      // the four sections of an 8th-order Butterworth
        for (int s = 0; s < kStages; ++s)
        {
            if (hp) hpC[s] = section (std::min (lo, sr * 0.45), q[s], true);
            if (lp) lpC[s] = section (std::max (hi, 20.0), q[s], false);
        }
    }
    /** Nothing is being filtered: the next use() starts from silence. */
    void idle() noexcept { idleNow = true; }

    void process (float* x, int n, int channel) noexcept
    {
        if (x == nullptr || channel < 0 || channel >= nCh || (! hp && ! lp)) return;
        double* z = state.data() + (size_t) channel * kPerChannel;
        if (hp) for (int s = 0; s < kStages; ++s) run (x, n, hpC[s], z + 2 * s);
        if (lp) for (int s = 0; s < kStages; ++s) run (x, n, lpC[s], z + 2 * (kStages + s));
    }

private:
    static constexpr int kStages = 4, kPerChannel = 4 * kStages;       // two numbers of memory for each section, high-pass and low-pass
    struct Coeffs { double b0 = 1.0, b1 = 0.0, b2 = 0.0, a1 = 0.0, a2 = 0.0; };
    Coeffs section (double fc, double q, bool highPass) const noexcept
    {
        const double w = 2.0 * 3.14159265358979323846 * fc / sr, c = std::cos (w), alpha = std::sin (w) / (2.0 * q), a0 = 1.0 + alpha;
        Coeffs k;
        if (highPass) { k.b0 = (1.0 + c) * 0.5 / a0; k.b1 = -(1.0 + c) / a0; k.b2 = k.b0; }
        else          { k.b0 = (1.0 - c) * 0.5 / a0; k.b1 = (1.0 - c) / a0;  k.b2 = k.b0; }
        k.a1 = -2.0 * c / a0; k.a2 = (1.0 - alpha) / a0;
        return k;
    }
    static void run (float* x, int n, const Coeffs& k, double* z) noexcept
    {
        double z1 = z[0], z2 = z[1];
        for (int i = 0; i < n; ++i)
        {
            const double in = (double) x[i], out = k.b0 * in + z1;
            z1 = k.b1 * in - k.a1 * out + z2;
            z2 = k.b2 * in - k.a2 * out;
            x[i] = (float) out;
        }
        if (std::abs (z1) < 1.0e-30) z1 = 0.0;                         // (no numbers too small to count with once the sound has gone)
        if (std::abs (z2) < 1.0e-30) z2 = 0.0;
        z[0] = z1; z[1] = z2;
    }
    std::vector<double> state; int nCh = 0;
    double lo = 0.0, hi = 0.0, sr = 0.0; bool hp = false, lp = false, idleNow = true;
    Coeffs hpC[kStages], lpC[kStages];
};
} // namespace td
