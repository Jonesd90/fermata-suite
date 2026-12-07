#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <functional>
#include <vector>
#include <array>
#include <cmath>
#include "Dsp.h"
#include "Resampler.h"

namespace td
{
/** fermata 4.2.0 - where the music is in a take (asked for on 6 December 2026: "fermata can do like an analysis of each audio take, find the
    first musical entrance and where the last musical sound finishes ... It doesn't matter if there is a false start or if the take file contains
    multiple takes, it finds the first musical sounds and the last musical sounds ... some classical music can be really quiet so I think using
    volume alone wouldn't be the way to ascertain where the music starts and stops, it needs to look for harmonic content or breaths").

    What it looks for is PITCHED sound, not loud sound. Each track of the take is brought to 16 kHz and looked at 31 times a second through a
    1024-point spectrum (15.6 Hz a line). In each of those:
      - a PEAK is a line that stands 11 dB or more above the middle value of the lines around it (190 Hz either side). That measures the line
        against the noise at that moment and at that pitch, whatever its level: a pianissimo note in a quiet room stands out as far as a forte
        one in a loud room. Pure noise makes such a peak about once in a thousand lines.
      - a peak must also stand 6 dB above what its own line holds for most of the take (the level it is under only 15 % of the time). A hum, a
        lamp's whine, a fan's tone are there all the time: they are their own line's usual level and never count.
      - peaks are followed from one look to the next (within about a third of a semitone, so a singer's vibrato is followed). A PARTIAL is a
        peak followed for 130 ms or more. Coughs, creaks, clicks and page turns make no partials.
      - a STEADY partial lasts 290 ms or more and stays within 180 cents: a held note, with or without vibrato. Talking makes partials too, but
        its pitch slides and its vowels are short: few of its partials are steady.
    A stretch with partials in it for most of half a second is a stretch of SOUND WITH PITCH. Stretches less than 1.5 s apart are one. A stretch
    is "like talking" when under a quarter of it has a steady partial. The music runs from the first stretch that is not like talking to the last
    one (talking at either end is left out; talking between pieces of music is inside and stays). If every stretch is like talking, it is taken
    as music all the same when there are 3 s or more of it - leaving a real take out is the worse mistake - and as no music when there is less.
    The start then goes back over a BREATH: up to a second of airy noise (2 to 6 kHz, 6 dB over the room) that ends within 0.4 s of the first
    note. The end goes on while the sound is still 3 dB over the room (the reverb), for 8 s at the most.

    The tracks are looked at one at a time and their findings put together look by look (a spot microphone hears a soft entry the main pair may
    not), so one decision is made for the take. Known to be taken as music: a tuning note; and missed: music that is all unpitched percussion.
    The person drags the edges, or says so from the take's menu, when it is wrong. Header only; any thread. */
namespace musicfind
{
constexpr double kRate = 16000.0;
constexpr int kN = 1024, kHop = 512, kBins = 384, kLoBin = 7, kHiBandFrom = 128;      // lines 7 .. 383: 109 Hz .. 6 kHz; the breath band from 2 kHz
constexpr double kFps = kRate / (double) kHop;

/** 4.2.4: a track brought down to 16 kHz when its rate is a whole multiple of that (32, 48, 96, 192 kHz: every rate fermata records at but the
    44.1 kHz family, which keeps the general resampler). Asked about on 7 December 2026 ("I'm not sure if fermata is processing ..."): a take of
    32 tracks at 96 kHz took the finder up to a minute and a half, and more than half of that was the general resampler bringing each track down.
    One filter does it here - flat to 6 kHz (all the finder looks at), 60 dB down from 10 kHz (what lies above 10 kHz would fold under 6 kHz;
    8 to 10 kHz folds onto 6 to 8 kHz, which nothing looks at) - as a plain sum over neighbouring samples, which a processor does many at a time.
    The sound comes out in time with what went in (the filter's delay is taken off). */
class Decimator
{
public:
    /** The whole number of samples that become one (2 .. 16), or 0 when the rate is not a whole multiple of 16 kHz. */
    static int ratioFor (double rate)
    {
        const double m = rate / kRate; const int M = (int) std::lround (m);
        return M >= 2 && M <= 16 && std::abs (m - (double) M) < 1.0e-6 ? M : 0;
    }
    explicit Decimator (int ratio) : m ((size_t) juce::jlimit (2, 16, ratio))
    {
        const double pi = 3.14159265358979323846, fs = kRate * (double) m, atten = 60.0;
        const double width = 4000.0 / fs;                                              // 6 kHz to 10 kHz, as a part of the rate
        int n = (int) std::ceil ((atten - 7.95) / (2.285 * 2.0 * pi * width)) + 1;
        n |= 1;                                                                        // (odd: a whole number of samples of delay)
        const double beta = 0.1102 * (atten - 8.7), fc = 8000.0 / fs, centre = 0.5 * (double) (n - 1);
        auto bessel0 = [] (double x) { double sum = 1.0, term = 1.0; for (int k = 1; k < 40; ++k) { term *= (x / (2.0 * k)) * (x / (2.0 * k)); sum += term; if (term < 1.0e-12 * sum) break; } return sum; };
        h.resize ((size_t) n); double total = 0.0;
        for (int i = 0; i < n; ++i)
        {
            const double t = (double) i - centre, r = t / centre;
            const double sinc = std::abs (t) < 1.0e-9 ? 2.0 * fc : std::sin (2.0 * pi * fc * t) / (pi * t);
            const double w = bessel0 (beta * std::sqrt (juce::jmax (0.0, 1.0 - r * r))) / bessel0 (beta);
            h[(size_t) i] = (float) (sinc * w); total += sinc * w;
        }
        for (auto& v : h) v = (float) ((double) v / total);
        buf.assign ((size_t) (n - 1) / 2, 0.0f);                                       // (the delay taken off: the first sample out is the first one in)
    }
    int taps() const noexcept { return (int) h.size(); }
    void process (const float* x, size_t n, std::vector<float>& out)
    {
        buf.insert (buf.end(), x, x + n);
        const size_t N = h.size(); size_t at = 0;
        const float* c = h.data();
        while (buf.size() - at >= N)
        {
            const float* p = buf.data() + at;
            float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f; size_t k = 0;            // (four sums side by side: no sum waits for the one before it)
            for (; k + 4 <= N; k += 4) { s0 += c[k] * p[k]; s1 += c[k + 1] * p[k + 1]; s2 += c[k + 2] * p[k + 2]; s3 += c[k + 3] * p[k + 3]; }
            for (; k < N; ++k) s0 += c[k] * p[k];
            out.push_back ((s0 + s1) + (s2 + s3));
            at += m;
        }
        buf.erase (buf.begin(), buf.begin() + (std::ptrdiff_t) at);
    }
    /** The end of the sound: what is still inside comes out. */
    void finish (std::vector<float>& out) { const std::vector<float> zeros ((h.size() - 1) / 2, 0.0f); process (zeros.data(), zeros.size(), out); }
private:
    size_t m;
    std::vector<float> h, buf;
};

/** What one track shows in each look. */
struct Looks
{
    std::vector<unsigned char> partials, steady;      // how many partials, and how many steady ones, are sounding
    std::vector<float> hiOver, allOver;               // dB over the track's own usual level: the 2 - 6 kHz band, and everything
    int size() const { return (int) partials.size(); }
};

/** One track: fed its sound at 16 kHz (mono) in any pieces, then asked what it saw. */
class Analyser
{
public:
    Analyser() : fft (kN), window (dsp::hann (kN)), work ((size_t) kN), hist ((size_t) kBins) { for (auto& h : hist) h.fill (0); }

    void push (const float* x, size_t n)
    {
        pending.insert (pending.end(), x, x + n);
        size_t at = 0;
        while (pending.size() - at >= (size_t) kN) { look (pending.data() + at); at += (size_t) kHop; }
        pending.erase (pending.begin(), pending.begin() + (std::ptrdiff_t) at);
    }

    Looks finish()
    {
        Looks out;
        const int F = (int) eAll.size();
        out.partials.assign ((size_t) F, 0); out.steady.assign ((size_t) F, 0); out.hiOver.assign ((size_t) F, 0.0f); out.allOver.assign ((size_t) F, 0.0f);
        if (F < 8) return out;
        // each line's usual level: what it is under 15 % of the time (0.5 dB steps)
        std::array<int, kBins> usual {};
        for (int k = 0; k < kBins; ++k)
        {
            int seen = 0; const int want = juce::jmax (1, (F * 15) / 100);
            for (int q = 0; q < 256; ++q) { seen += hist[(size_t) k][(size_t) q]; if (seen >= want) { usual[(size_t) k] = q; break; } }
        }
        auto lowOf = [F] (std::vector<float> v) { std::nth_element (v.begin(), v.begin() + (F * 20) / 100, v.end()); return v[(size_t) ((F * 20) / 100)]; };
        const float hiUsual = lowOf (eHi), allUsual = lowOf (eAll);
        for (int f = 0; f < F; ++f) { out.hiOver[(size_t) f] = eHi[(size_t) f] - hiUsual; out.allOver[(size_t) f] = eAll[(size_t) f] - allUsual; }

        // the peaks of each look, followed from look to look
        struct Track { double bin, lo, hi; int start, last, hits; };
        std::vector<Track> open;
        auto close = [&out] (const Track& t)
        {
            const int len = t.last - t.start + 1;
            if (len < 4 || t.hits * 4 < len * 3) return;
            const bool steady = len >= 9 && 1200.0 * std::log2 (t.hi / t.lo) <= 180.0;
            for (int f = t.start; f <= t.last; ++f)
            {
                if (out.partials[(size_t) f] < 255) ++out.partials[(size_t) f];
                if (steady && out.steady[(size_t) f] < 255) ++out.steady[(size_t) f];
            }
        };
        struct Peak { double bin; int q; };
        std::vector<Peak> peaks; std::vector<char> taken;
        std::array<unsigned char, 25> around;
        for (int f = 0; f < F; ++f)
        {
            const unsigned char* q = spec.data() + (size_t) f * (size_t) kBins;
            peaks.clear();
            for (int k = kLoBin; k < kBins - 1; ++k)
            {
                const int v = q[k];
                if (v <= q[k - 1] || v < q[k + 1] || v < usual[(size_t) k] + 12) continue;          // a local top, 6 dB over this line's usual level
                int n = 0;
                for (int j = juce::jmax (1, k - 12); j <= juce::jmin (kBins - 1, k + 12); ++j) around[(size_t) n++] = q[j];
                std::nth_element (around.begin(), around.begin() + n / 2, around.begin() + n);
                if (v - (int) around[(size_t) (n / 2)] < 22) continue;                                // 11 dB over the middle of the lines around it
                const double a = q[k - 1], b = v, c = q[k + 1], den = a - 2.0 * b + c;
                peaks.push_back ({ (double) k + (std::abs (den) > 1.0e-9 ? juce::jlimit (-0.5, 0.5, 0.5 * (a - c) / den) : 0.0), v });
            }
            if (peaks.size() > 24) { std::partial_sort (peaks.begin(), peaks.begin() + 24, peaks.end(), [] (const Peak& x, const Peak& y) { return x.q > y.q; }); peaks.resize (24); }
            taken.assign (open.size(), 0);
            const size_t before = open.size();
            for (auto& p : peaks)
            {
                int best = -1; double bestD = 1.0e9;
                for (size_t i = 0; i < before; ++i)
                {
                    if (taken[i]) continue;
                    const double d = std::abs (open[i].bin - p.bin);
                    if (d <= juce::jlimit (0.7, 5.0, 0.05 * open[i].bin) && d < bestD) { bestD = d; best = (int) i; }
                }
                if (best >= 0) { auto& t = open[(size_t) best]; taken[(size_t) best] = 1; t.bin = p.bin; t.lo = juce::jmin (t.lo, p.bin); t.hi = juce::jmax (t.hi, p.bin); t.last = f; ++t.hits; }
                else open.push_back ({ p.bin, p.bin, p.bin, f, f, 1 });
            }
            for (size_t i = 0; i < open.size();)                       // not seen for two looks: it has ended
                if (open[i].last < f - 1) { close (open[i]); open[i] = open.back(); open.pop_back(); } else ++i;
        }
        for (auto& t : open) close (t);
        return out;
    }

private:
    void look (const float* x)
    {
        for (int i = 0; i < kN; ++i) work[(size_t) i] = std::complex<double> ((double) x[i] * window[(size_t) i], 0.0);
        fft.forward (work);
        const size_t at = spec.size(); spec.resize (at + (size_t) kBins);
        double all = 0.0, hi = 0.0;
        for (int k = 0; k < kBins; ++k)
        {
            const double p = std::norm (work[(size_t) k]) / ((double) kN * (double) kN / 16.0);       // (a full-scale sine reads 1)
            const int q = juce::jlimit (0, 255, (int) std::lround ((10.0 * std::log10 (p + 1.0e-14) + 127.0) * 2.0));     // 0.5 dB steps from -127 dB
            spec[at + (size_t) k] = (unsigned char) q; ++hist[(size_t) k][(size_t) q];
            if (k >= kLoBin) { all += p; if (k >= kHiBandFrom) hi += p; }
        }
        eAll.push_back ((float) (10.0 * std::log10 (all + 1.0e-14))); eHi.push_back ((float) (10.0 * std::log10 (hi + 1.0e-14)));
    }
    dsp::FFT fft;
    std::vector<double> window;
    std::vector<std::complex<double>> work;
    std::vector<float> pending, eAll, eHi;
    std::vector<unsigned char> spec;
    std::vector<std::array<int, 256>> hist;           // for each line, how often it was at each level
};

/** A stretch of sound with pitch (seconds). */
struct Stretch { double start = 0.0, end = 0.0; bool likeTalking = false; double seconds = 0.0; };
struct Found
{
    bool hasMusic = false;
    double start = 0.0, end = 0.0;        // seconds: the first sound of the music (its breath included) and the last (its reverb included)
    std::vector<Stretch> stretches;       // (for the tests, and the log)
};

/** Several tracks' looks put together: at each look, the most any track shows. */
inline void merge (Looks& into, const Looks& more)
{
    if (more.size() > into.size()) { into.partials.resize ((size_t) more.size(), 0); into.steady.resize ((size_t) more.size(), 0); into.hiOver.resize ((size_t) more.size(), 0.0f); into.allOver.resize ((size_t) more.size(), 0.0f); }
    for (int f = 0; f < more.size(); ++f)
    {
        into.partials[(size_t) f] = juce::jmax (into.partials[(size_t) f], more.partials[(size_t) f]);
        into.steady[(size_t) f] = juce::jmax (into.steady[(size_t) f], more.steady[(size_t) f]);
        into.hiOver[(size_t) f] = juce::jmax (into.hiOver[(size_t) f], more.hiOver[(size_t) f]);
        into.allOver[(size_t) f] = juce::jmax (into.allOver[(size_t) f], more.allOver[(size_t) f]);
    }
}

/** The decision, from the looks of one track or of several put together. */
inline Found decide (const Looks& L)
{
    Found out;
    const int F = L.size();
    if (F < 8) return out;
    auto pitched = [&L] (int f) { return L.partials[(size_t) f] >= 2 || L.steady[(size_t) f] >= 1; };
    // sound with pitch for most of half a second
    std::vector<int> sum ((size_t) F + 1, 0);
    for (int f = 0; f < F; ++f) sum[(size_t) f + 1] = sum[(size_t) f] + (pitched (f) ? 1 : 0);
    struct Run { int a, b; };
    std::vector<Run> runs;
    for (int f = 0; f < F; ++f)
    {
        const int lo = juce::jmax (0, f - 8), hi = juce::jmin (F, f + 9);
        if (sum[(size_t) hi] - sum[(size_t) lo] < 6) continue;
        if (! runs.empty() && f - runs.back().b <= 1) runs.back().b = f; else runs.push_back ({ f, f });
    }
    std::vector<Run> joined;
    for (auto r : runs)
    {
        while (r.a < r.b && ! pitched (r.a)) ++r.a;                    // (from its first pitched look to its last)
        while (r.b > r.a && ! pitched (r.b)) --r.b;
        if (sum[(size_t) r.b + 1] - sum[(size_t) r.a] < 10) continue;  // (a third of a second of it at least)
        if (! joined.empty() && r.a - joined.back().b < (int) (1.5 * kFps)) joined.back().b = r.b; else joined.push_back (r);
    }
    if (joined.empty()) return out;
    double pitchedSeconds = 0.0;
    for (auto& r : joined)
    {
        int n = 0, st = 0;
        for (int f = r.a; f <= r.b; ++f) if (pitched (f)) { ++n; if (L.steady[(size_t) f] >= 1) ++st; }
        Stretch s; s.start = (double) r.a / kFps; s.end = (double) (r.b + 2) / kFps; s.seconds = (double) n / kFps;
        s.likeTalking = st * 4 < n && (s.end - s.start) < 30.0;
        pitchedSeconds += s.seconds;
        out.stretches.push_back (s);
    }
    int first = -1, last = -1;
    for (int i = 0; i < (int) joined.size(); ++i) if (! out.stretches[(size_t) i].likeTalking) { if (first < 0) first = i; last = i; }
    if (first < 0)                                                     // every stretch is like talking
    {
        if (pitchedSeconds < 3.0) return out;                          // a few words: no music
        first = 0; last = (int) joined.size() - 1;                     // a lot of it: taken as music (to leave a real take out is the worse mistake)
    }
    int a = joined[(size_t) first].a, b = joined[(size_t) last].b;
    // back over a breath: airy noise without pitch, up to a second of it, ending within 0.4 s of the first note
    {
        int end = -1, f = a - 1;
        for (int gap = 0; f >= 0 && gap < 12; --f, ++gap) if (L.hiOver[(size_t) f] >= 6.0f && L.partials[(size_t) f] == 0) { end = f; break; }
        if (end >= 0)
        {
            int start = end, holes = 0;
            for (f = end - 1; f >= 0 && end - f < 36; --f)
            {
                if (L.hiOver[(size_t) f] >= 6.0f && L.partials[(size_t) f] == 0) { start = f; holes = 0; }
                else if (++holes > 1) break;
            }
            if (end - start + 1 >= 3) a = start;
        }
    }
    // on through the reverb: while the sound is still 3 dB over the room, 8 s at the most
    {
        int holes = 0, f = b + 1;
        for (; f < F && f - b < (int) (8.0 * kFps); ++f)
        {
            if (L.allOver[(size_t) f] >= 3.0f) holes = 0;
            else if (++holes > 2) break;
        }
        b = juce::jmax (b, f - 1 - holes);
    }
    out.hasMusic = true;
    out.start = (double) a / kFps;
    out.end = juce::jmin ((double) (F - 1) * (double) kHop / kRate + (double) kN / kRate, (double) (b + 2) / kFps);
    return out;
}

/** A take's result, in samples of the take. */
struct TakeResult
{
    bool ok = false;                 // the files could be read
    bool hasMusic = false;
    juce::int64 in = 0, out = 0;     // the music is [in, out) of the take
    int tracks = 0;                  // how many files were looked at
};

/** Looks at a take's files (each a track: its channels are added together), one after another, and decides for the take. 'takeLength' and
    'takeRate': the take's own (the result is in its samples, never outside it). Stops early, with ok = false, when 'cancel' is set.
    4.2.4: while 'paused' says so it reads nothing and works at nothing - it waits where it is (about 0.7 s of one track at the most is finished
    first: a few thousandths of a second of work) and carries on from there afterwards, so what it has done is not thrown away. (4.2.6: asked
    before every block, as a function - the finder's service looks at the engine itself, so playback and recording stop it at once.) */
inline TakeResult analyseFiles (juce::AudioFormatManager& fm, const std::vector<juce::File>& files, juce::int64 takeLength, double takeRate,
                                const std::atomic<bool>* cancel = nullptr, const std::function<void (float)>& progress = nullptr, int maxFiles = 32,
                                const std::function<bool()>& paused = nullptr)
{
    TakeResult res;
    Looks all;
    const int block = 65536;
    std::vector<float> mono ((size_t) block), down;
    juce::AudioBuffer<float> tmp;
    const int count = juce::jmin (maxFiles, (int) files.size());
    for (int i = 0; i < count; ++i)
    {
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (files[(size_t) i]));
        if (r == nullptr || r->lengthInSamples <= 0 || r->sampleRate <= 0.0 || r->numChannels == 0) continue;
        Analyser an;
        const int whole = Decimator::ratioFor (r->sampleRate);                       // (4.2.4: 32 / 48 / 96 / 192 kHz - the quick way down)
        std::unique_ptr<Decimator> dec; std::unique_ptr<SincResampler> rs;
        if (whole > 0) dec = std::make_unique<Decimator> (whole); else rs = std::make_unique<SincResampler> (r->sampleRate, kRate, 8);
        const float gain = 1.0f / (float) r->numChannels;
        const juce::int64 length = r->lengthInSamples;
        for (juce::int64 pos = 0; pos < length; pos += block)
        {
            while (paused != nullptr && paused() && ! (cancel != nullptr && cancel->load())) juce::Thread::sleep (25);
            if (cancel != nullptr && cancel->load()) return {};
            const int n = (int) juce::jmin ((juce::int64) block, length - pos);
            tmp.setSize ((int) r->numChannels, n, false, false, true);
            if (! r->read (&tmp, 0, n, pos, true, true)) tmp.clear();
            std::fill (mono.begin(), mono.begin() + n, 0.0f);
            for (int ch = 0; ch < (int) r->numChannels; ++ch) { const float* s = tmp.getReadPointer (ch); for (int k = 0; k < n; ++k) mono[(size_t) k] += s[k] * gain; }
            down.clear();
            if (dec != nullptr) dec->process (mono.data(), (size_t) n, down); else rs->process (mono.data(), (size_t) n, down);
            an.push (down.data(), down.size());
            if (progress) progress (((float) i + (float) ((double) (pos + n) / (double) length)) / (float) count);
        }
        down.clear();
        if (dec != nullptr) dec->finish (down); else rs->finish (down);
        an.push (down.data(), down.size());
        merge (all, an.finish());
        ++res.tracks;
    }
    if (res.tracks == 0) return res;
    res.ok = true;
    const auto found = decide (all);
    if (! found.hasMusic || takeLength <= 0 || takeRate <= 0.0) return res;
    res.in = juce::jlimit ((juce::int64) 0, takeLength, (juce::int64) std::llround (found.start * takeRate));
    res.out = juce::jlimit (res.in, takeLength, (juce::int64) std::llround (found.end * takeRate));
    res.hasMusic = res.out > res.in;
    return res;
}
} // namespace musicfind
} // namespace td
