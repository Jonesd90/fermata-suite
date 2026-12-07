// fermata 4.2.0: where the music is in a take (src/core/MusicFind.h). Made-up sound, at the finder's own 16 kHz and through WAV files:
//   - a chord quieter than the room's noise is found, where it starts and where it ends; noise alone is no music
//   - a hum that is there all the time is not music; a chord over the hum is
//   - coughs and clicks before the music do not move its start
//   - talking (a sliding pitch in short syllables) before and after the music is left out; talking alone is no music
//   - a breath just before the first note is taken in; one long before it is not
//   - a voice with a wide vibrato is music; music from the first sample to the last is all music
//   - the reverb after the last note is taken in; digital silence around a note
//   - two tracks: the soft entry only the second one hears starts the music
//   - the files: 48 kHz mono and stereo WAVs read, the result in the take's samples and never outside it
#include <thread>
#include "../src/core/MusicFind.h"
#include "../src/core/AudioFormats.h"
#include <cstdio>
#include <random>
using namespace td;
static int fails = 0, checks = 0;
#define CHECK(x) do { ++checks; if (! (x)) { ++fails; std::printf ("  FAIL line %d: %s\n", __LINE__, #x); } } while (0)

namespace
{
const double R = musicfind::kRate, kTwoPi = 6.283185307179586;
struct Sound
{
    std::vector<float> x; std::mt19937 rng { 12345 };
    explicit Sound (double seconds) : x ((size_t) (seconds * R), 0.0f) {}
    static double db (double d) { return std::pow (10.0, d / 20.0); }
    /** Room noise: white, with more of it low down (a one-pole low-pass added), rms at 'level' dBFS. */
    void room (double level)
    {
        std::normal_distribution<double> n (0.0, 1.0); double lp = 0.0, sum = 0.0; std::vector<double> v (x.size());
        for (auto& s : v) { const double w = n (rng); lp += 0.05 * (w - lp); s = 0.4 * w + 3.0 * lp; sum += s * s; }
        const double g = db (level) / std::sqrt (sum / (double) v.size());
        for (size_t i = 0; i < x.size(); ++i) x[i] += (float) (v[i] * g);
    }
    /** A held note: 'harmonics' partials on f0, each at 'level' dBFS (the higher ones 4 dB lower each), faded in and out over 'fade' seconds;
        'vibCents' at 'vibHz'; after 'to' it rings on, falling 60 dB in 'rt60' seconds (0: it stops). */
    void note (double from, double to, double f0, double level, int harmonics = 4, double fade = 0.05, double vibCents = 0.0, double vibHz = 6.0, double rt60 = 0.0)
    {
        const double end = rt60 > 0.0 ? to + rt60 * 1.5 : to;
        for (int h = 1; h <= harmonics; ++h)
        {
            double ph = 0.0; const double a = db (level - 4.0 * (h - 1));
            for (size_t i = (size_t) juce::jmax (0.0, from * R); i < juce::jmin (x.size(), (size_t) (end * R)); ++i)
            {
                const double t = (double) i / R;
                const double f = f0 * h * std::pow (2.0, vibCents * std::sin (kTwoPi * vibHz * t) / 1200.0);
                ph += kTwoPi * f / R;
                double g = juce::jmin (1.0, (t - from) / fade);
                g *= t <= to ? (rt60 > 0.0 ? 1.0 : juce::jmin (1.0, (to - t) / fade)) : std::pow (10.0, -3.0 * (t - to) / rt60);
                x[i] += (float) (a * g * std::sin (ph));
            }
        }
    }
    /** A burst of noise (a cough, a page turn): 'level' dBFS for 'len' seconds; band: 0 all of it, 1 only above 2 kHz (a breath). */
    void burst (double at, double len, double level, int band = 0)
    {
        std::normal_distribution<double> n (0.0, 1.0); double lp1 = 0.0, lp2 = 0.0;
        for (size_t i = (size_t) (at * R); i < juce::jmin (x.size(), (size_t) ((at + len) * R)); ++i)
        {
            const double t = ((double) i / R - at) / len, w = n (rng);
            lp1 += 0.55 * (w - lp1); lp2 += 0.55 * (lp1 - lp2);                       // (what is under about 2 kHz)
            const double s = band == 1 ? w - lp2 : w;
            x[i] += (float) (db (level) * s * std::sin (3.14159265 * t));
        }
    }
    /** Talking: syllables of 120 - 260 ms, 60 - 120 ms apart, each a pitch that slides by 3 to 7 semitones, 12 harmonics shaped like a vowel. */
    void talk (double from, double to, double level)
    {
        std::uniform_real_distribution<double> u (0.0, 1.0);
        double t = from;
        while (t < to)
        {
            const double len = 0.12 + 0.14 * u (rng), f0 = 105.0 + 70.0 * u (rng), slide = (u (rng) < 0.5 ? -1.0 : 1.0) * (3.0 + 4.0 * u (rng));
            const double formant = 500.0 + 900.0 * u (rng);
            std::vector<double> ph (13, 0.0);
            for (size_t i = (size_t) (t * R); i < juce::jmin (x.size(), (size_t) ((t + len) * R)); ++i)
            {
                const double p = ((double) i / R - t) / len, f = f0 * std::pow (2.0, slide * p / 12.0), env = std::sin (3.14159265 * p);
                double s = 0.0;
                for (int h = 1; h <= 12; ++h) { ph[(size_t) h] += kTwoPi * f * h / R; const double d = (f * h - formant) / 400.0; s += std::exp (-0.5 * d * d) * std::sin (ph[(size_t) h]) + 0.15 * std::sin (ph[(size_t) h]) / h; }
                x[i] += (float) (db (level) * env * s);
            }
            t += len + 0.06 + 0.06 * u (rng);
        }
    }
    musicfind::Looks looks() const { musicfind::Analyser a; for (size_t i = 0; i < x.size(); i += 4000) a.push (x.data() + i, juce::jmin ((size_t) 4000, x.size() - i)); return a.finish(); }
    musicfind::Found find() const { return musicfind::decide (looks()); }
};
bool near (double a, double b, double tol) { return std::abs (a - b) <= tol; }
void say (const char* what, const musicfind::Found& f)
{
    std::printf ("  %-46s %s", what, f.hasMusic ? "music " : "no music");
    if (f.hasMusic) std::printf ("%7.2f .. %7.2f s", f.start, f.end);
    for (auto& s : f.stretches) std::printf ("  [%.2f-%.2f%s]", s.start, s.end, s.likeTalking ? " talk" : "");
    std::printf ("\n");
}
}

int main()
{
    std::printf ("music finder\n");
    {   // a chord quieter than the room: each partial 4 dB under the room's noise as a whole (it is found down to there; 8 dB under, part of it; 12 dB under, not)
        Sound s (30.0); s.room (-58.0);
        s.note (8.0, 20.0, 220.0, -62.0); s.note (8.0, 20.0, 277.2, -62.0); s.note (8.0, 20.0, 329.6, -62.0);
        const auto f = s.find(); say ("a chord under the room's noise", f);
        CHECK (f.hasMusic && near (f.start, 8.0, 0.35) && f.end >= 19.6 && f.end <= 21.5);
    }
    {
        Sound s (30.0); s.room (-58.0);
        const auto f = s.find(); say ("the room alone", f);
        CHECK (! f.hasMusic && f.stretches.empty());
    }
    {   // a hum all the way through, 20 dB over the room at each of its lines: not music. A chord over it: music, from where the chord starts
        Sound s (30.0); s.room (-62.0);
        for (int h = 1; h <= 5; ++h) s.note (-1.0, 40.0, 50.0 * h + 100.0, -50.0, 1, 0.01);
        const auto f = s.find(); say ("a hum all the way through", f);
        CHECK (! f.hasMusic);
        s.note (10.0, 15.0, 440.0, -60.0); s.note (10.0, 15.0, 554.4, -60.0);
        const auto g = s.find(); say ("a chord over the hum", g);
        CHECK (g.hasMusic && near (g.start, 10.0, 0.35) && g.end >= 14.6 && g.end <= 17.0);
    }
    {   // coughs and a page turn before the music, a click after
        Sound s (30.0); s.room (-60.0);
        s.burst (3.0, 0.12, -30.0); s.burst (5.0, 0.3, -36.0); s.burst (5.6, 0.08, -28.0); s.burst (26.0, 0.05, -25.0);
        s.note (10.0, 20.0, 196.0, -55.0, 6); s.note (10.0, 20.0, 293.7, -55.0, 6);
        const auto f = s.find(); say ("coughs before, a click after", f);
        CHECK (f.hasMusic && near (f.start, 10.0, 0.35) && f.end <= 21.5);
    }
    {   // talking before and after the music is left out; talking alone is no music
        Sound s (40.0); s.room (-60.0);
        s.talk (2.0, 6.0, -38.0); s.talk (30.0, 33.0, -38.0);
        s.note (12.0, 24.0, 261.6, -50.0, 5); s.note (12.0, 24.0, 392.0, -50.0, 5); s.note (16.0, 24.0, 523.3, -52.0, 5);
        const auto f = s.find(); say ("talking, music, talking", f);
        CHECK (f.hasMusic && near (f.start, 12.0, 0.35) && f.end >= 23.6 && f.end <= 26.0);
        CHECK (f.stretches.size() >= 3 && f.stretches.front().likeTalking && f.stretches.back().likeTalking);
        Sound t (12.0); t.room (-60.0); t.talk (3.0, 5.2, -38.0);
        const auto g = t.find(); say ("a few words and nothing else", g);
        CHECK (! g.hasMusic);
        // talking BETWEEN two pieces of music is inside, and stays
        Sound u (40.0); u.room (-60.0);
        u.note (4.0, 10.0, 220.0, -50.0, 5); u.talk (13.0, 17.0, -38.0); u.note (22.0, 30.0, 246.9, -50.0, 5);
        const auto h = u.find(); say ("music, talking, music", h);
        CHECK (h.hasMusic && near (h.start, 4.0, 0.35) && h.end >= 29.6);
    }
    {   // a breath: half a second of airy noise ending 0.15 s before the first note is taken in; one 3 s before it is not
        Sound s (30.0); s.room (-64.0);
        s.burst (9.35, 0.5, -50.0, 1); s.note (10.0, 18.0, 329.6, -52.0, 5);
        const auto f = s.find(); say ("a breath just before the first note", f);
        CHECK (f.hasMusic && f.start >= 9.2 && f.start <= 9.6);
        Sound t (30.0); t.room (-64.0);
        t.burst (6.5, 0.5, -50.0, 1); t.note (10.0, 18.0, 329.6, -52.0, 5);
        const auto g = t.find(); say ("a breath three seconds before", g);
        CHECK (g.hasMusic && near (g.start, 10.0, 0.35));
    }
    {   // a voice with a wide vibrato (60 cents either way, 6 times a second), alone
        Sound s (30.0); s.room (-60.0);
        s.note (10.0, 16.0, 440.0, -50.0, 6, 0.08, 60.0, 6.0);
        const auto f = s.find(); say ("a voice with a wide vibrato", f);
        CHECK (f.hasMusic && near (f.start, 10.0, 0.4) && f.end >= 15.5 && ! f.stretches.empty() && ! f.stretches.front().likeTalking);
    }
    {   // music from the first sample to the last
        Sound s (20.0); s.room (-60.0);
        for (int i = 0; i < 10; ++i) s.note (2.0 * i - 0.5, 2.0 * i + 2.2, 196.0 * std::pow (2.0, (i * 5 % 12) / 12.0), -40.0, 6);
        const auto f = s.find(); say ("music all the way through", f);
        CHECK (f.hasMusic && f.start <= 0.3 && f.end >= 19.6);
    }
    {   // the reverb after the last note (it falls 60 dB in 3 s) is taken in: the end is well after the note stops
        Sound s (30.0); s.room (-70.0);
        s.note (5.0, 12.0, 220.0, -30.0, 6, 0.05, 0.0, 6.0, 3.0); s.note (5.0, 12.0, 330.0, -30.0, 6, 0.05, 0.0, 6.0, 3.0);
        const auto f = s.find(); say ("a chord that rings on for 3 s", f);
        CHECK (f.hasMusic && near (f.start, 5.0, 0.35) && f.end >= 13.2 && f.end <= 18.0);
    }
    {   // digital silence, a note, digital silence
        Sound s (20.0); s.note (6.0, 9.0, 440.0, -40.0, 3);
        const auto f = s.find(); say ("a note in digital silence", f);
        CHECK (f.hasMusic && near (f.start, 6.0, 0.35) && f.end >= 8.7 && f.end <= 10.0);
        Sound z (20.0);
        CHECK (! z.find().hasMusic);
        Sound tiny (0.1); CHECK (! tiny.find().hasMusic);                           // (too short to look at)
    }
    {   // two tracks: the main pair hears the tutti at 12 s; a spot microphone hears the soft solo entry at 8 s - the take's music starts at 8
        Sound mainPair (30.0); mainPair.room (-55.0); mainPair.note (12.0, 20.0, 196.0, -40.0, 6); mainPair.note (12.0, 20.0, 246.9, -40.0, 6);
        Sound spot (30.0); spot.room (-66.0); spot.note (8.0, 20.0, 587.3, -62.0, 4);
        auto all = mainPair.looks(); CHECK (near (musicfind::decide (all).start, 12.0, 0.35));
        musicfind::merge (all, spot.looks());
        const auto f = musicfind::decide (all); say ("the spot hears the entry first", f);
        CHECK (f.hasMusic && near (f.start, 8.0, 0.35) && f.end >= 19.6);
    }
    {   // through files: 48 kHz, a mono track and a stereo one; the result is in the take's samples and inside it
        juce::AudioFormatManager fm; registerAudioFormats (fm);
        const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("fermata_musicfind_test"); dir.deleteRecursively(); dir.createDirectory();
        auto write = [&dir] (const char* name, const Sound& s, int channels)
        {
            const auto f = dir.getChildFile (name);
            SincResampler up (R, 48000.0, 16); std::vector<float> hi; up.process (s.x.data(), s.x.size(), hi); up.finish (hi);
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (f), 48000.0, (unsigned int) channels, 24, {}, 0));
            juce::AudioBuffer<float> b (channels, (int) hi.size());
            for (int c = 0; c < channels; ++c) b.copyFrom (c, 0, hi.data(), (int) hi.size());
            if (w != nullptr) w->writeFromAudioSampleBuffer (b, 0, (int) hi.size());
            return f;
        };
        Sound a (30.0); a.room (-58.0); a.note (12.0, 20.0, 196.0, -45.0, 6);
        Sound b (30.0); b.room (-64.0); b.note (8.0, 20.0, 587.3, -60.0, 4);
        Sound quiet (30.0); quiet.room (-60.0);
        const auto fa = write ("main.wav", a, 2), fb = write ("spot.wav", b, 1), fq = write ("room.wav", quiet, 1);
        const juce::int64 len = 30 * 48000;
        auto r = musicfind::analyseFiles (fm, { fa, fb }, len, 48000.0);
        std::printf ("  %-46s %s %.2f .. %.2f s (%d tracks)\n", "two files of a take", r.hasMusic ? "music " : "no music", (double) r.in / 48000.0, (double) r.out / 48000.0, r.tracks);
        CHECK (r.ok && r.hasMusic && r.tracks == 2 && near ((double) r.in / 48000.0, 8.0, 0.35) && (double) r.out / 48000.0 >= 19.6 && r.out <= len);
        r = musicfind::analyseFiles (fm, { fa }, len, 48000.0);
        CHECK (r.ok && r.hasMusic && near ((double) r.in / 48000.0, 12.0, 0.35));
        r = musicfind::analyseFiles (fm, { fq }, len, 48000.0);
        CHECK (r.ok && ! r.hasMusic && r.tracks == 1);
        r = musicfind::analyseFiles (fm, { dir.getChildFile ("gone.wav") }, len, 48000.0);
        CHECK (! r.ok && r.tracks == 0);                                               // (nothing could be read: not "no music")
        r = musicfind::analyseFiles (fm, { fa, fb }, 10 * 48000, 48000.0);             // (a take shorter than its files: never outside it)
        CHECK (r.ok && r.in <= 10 * 48000 && r.out <= 10 * 48000);
        std::atomic<bool> stop { true };
        r = musicfind::analyseFiles (fm, { fa, fb }, len, 48000.0, &stop);
        CHECK (! r.ok);                                                                // (stopped: nothing is said)
        dir.deleteRecursively();
    }
    // ---- 4.2.4: the quick way down to 16 kHz (rates that are a whole multiple of it)
    {
        std::printf ("the decimator\n");
        using musicfind::Decimator;
        CHECK (Decimator::ratioFor (96000.0) == 6 && Decimator::ratioFor (48000.0) == 3 && Decimator::ratioFor (192000.0) == 12 && Decimator::ratioFor (32000.0) == 2);
        CHECK (Decimator::ratioFor (44100.0) == 0 && Decimator::ratioFor (88200.0) == 0 && Decimator::ratioFor (16000.0) == 0 && Decimator::ratioFor (0.0) == 0);
        const double pi = 3.14159265358979323846;
        for (int M : { 2, 3, 6, 12 })
        {
            const double fs = 16000.0 * M; const int n = (int) (fs * 2.0);
            auto level = [&] (double hz)                                                  // a tone through it, in pieces of odd sizes: how loud it comes out (dB)
            {
                std::vector<float> x ((size_t) n), y;
                for (int i = 0; i < n; ++i) x[(size_t) i] = (float) std::sin (2.0 * pi * hz * (double) i / fs);
                Decimator d (M);
                for (int at = 0; at < n;) { const int k = std::min (n - at, 1000 + (at % 777)); d.process (x.data() + at, (size_t) k, y); at += k; }
                d.finish (y);
                CHECK (std::abs ((int) y.size() - n / M) <= 1);                           // (as long as what went in)
                double sum = 0.0; int count = 0;
                for (size_t i = 2000; i + 2000 < y.size(); ++i) { sum += (double) y[i] * (double) y[i]; ++count; }
                return 10.0 * std::log10 (std::max (1.0e-20, 2.0 * sum / (double) std::max (1, count)));
            };
            CHECK (std::abs (level (440.0)) < 0.05 && std::abs (level (5900.0)) < 0.2);    // flat over everything the finder looks at
            if (M > 2) { CHECK (level (10500.0) < -55.0 && level (14000.0) < -55.0); }     // what would fold under 6 kHz is gone
            if (M > 2) CHECK (level (0.45 * fs) < -55.0);
            // in time: a click at 1 s comes out at 1 s
            std::vector<float> x ((size_t) n, 0.0f), y; x[(size_t) fs] = 1.0f;
            Decimator d (M); d.process (x.data(), x.size(), y); d.finish (y);
            size_t top = 0; for (size_t i = 0; i < y.size(); ++i) if (std::abs (y[i]) > std::abs (y[top])) top = i;
            CHECK (top == 16000);
        }
        // and a take's file at 96 kHz gives what the same sound at 48 kHz gives (the files test above is at 48 kHz)
        {
            juce::AudioFormatManager fm2; fm2.registerBasicFormats();
            auto dir2 = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("fermata_musicfind_test"); dir2.createDirectory();
            auto write = [&] (const juce::File& f, double rate)
            {
                f.deleteFile();
                const int n = (int) (rate * 20.0); juce::AudioBuffer<float> b (1, n); juce::Random rnd (7);
                for (int i = 0; i < n; ++i)
                {
                    const double t = (double) i / rate; double v = 0.002 * (rnd.nextDouble() - 0.5);
                    if (t >= 6.0 && t < 14.0) for (int hno = 1; hno <= 4; ++hno) v += 0.05 / hno * std::sin (2.0 * pi * 330.0 * hno * t);
                    b.setSample (0, i, (float) v);
                }
                juce::WavAudioFormat wav; std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
                std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (os.get(), rate, 1, 24, {}, 0)); os.release();
                w->writeFromAudioSampleBuffer (b, 0, n);
            };
            const auto f96 = dir2.getChildFile ("d96.wav"), f44 = dir2.getChildFile ("d44.wav");
            write (f96, 96000.0); write (f44, 44100.0);
            const auto a = musicfind::analyseFiles (fm2, { f96 }, 20 * 96000, 96000.0), b = musicfind::analyseFiles (fm2, { f44 }, 20 * 44100, 44100.0);
            CHECK (a.ok && a.hasMusic && near ((double) a.in / 96000.0, 6.0, 0.35) && (double) a.out / 96000.0 >= 13.8 && (double) a.out / 96000.0 <= 19.0);
            CHECK (b.ok && b.hasMusic && near ((double) a.in / 96000.0, (double) b.in / 44100.0, 0.1));       // (the general resampler's way, for 44.1 kHz, agrees)
            // 4.2.4: made to wait (fermata is playing, or the person is at work) it does nothing; let go, it carries on and finds the same
            std::atomic<bool> pause { true }, done { false }; musicfind::TakeResult waited;
            std::thread worker ([&] { waited = musicfind::analyseFiles (fm2, { f96 }, 20 * 96000, 96000.0, nullptr, nullptr, 32, [&] { return pause.load(); }); done = true; });
            juce::Thread::sleep (300);
            CHECK (! done.load());
            pause = false; worker.join();
            CHECK (done.load() && waited.ok && waited.hasMusic && waited.in == a.in && waited.out == a.out);
            // and told to stop while it waits, it stops
            std::atomic<bool> pause2 { true }, stop2 { false }; musicfind::TakeResult stopped; stopped.ok = true;
            std::thread worker2 ([&] { stopped = musicfind::analyseFiles (fm2, { f96 }, 20 * 96000, 96000.0, &stop2, nullptr, 32, [&] { return pause2.load(); }); });
            juce::Thread::sleep (100); stop2 = true; worker2.join();
            CHECK (! stopped.ok);
            dir2.deleteRecursively();
        }
    }
    if (fails == 0) std::printf ("MUSIC FINDER TESTS PASSED (%d checks)\n", checks); else std::printf ("%d FAILURE(S) of %d checks\n", fails, checks);
    return fails == 0 ? 0 : 1;
}
