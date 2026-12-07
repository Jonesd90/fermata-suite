// fermata 4.2.8 / fermata:Live 0.10.38: a waveform's outline fetched and written in the background (src/ui/WaveThumb.h, src/ui/WaveStore.h).
// Made-up sound in WAV files of the test's own:
//   - loadInBackground with nothing saved: empty when asked for, then the same outline as the old load() gives, read from the audio; 'then' says so
//   - saveThumbnailInBackground: the outline is in the Waveforms folder soon after, with nothing written on the calling thread
//   - loadThumbnailInBackground with a saved outline: the same outline again, 'then' says it came from the folder, and the audio is not needed
//   - a saved outline that is cut short is not used: the audio is read instead
//   - a file that cannot be read: the thumbnail stays empty, 'then' is still called (once)
//   - a thumbnail that goes before its turn comes: nothing is called, nothing is left waiting
//   - a quick fetch is not kept waiting by a queue of audio files being read
#include "../src/ui/WaveStore.h"
#include "../src/core/AudioFormats.h"
#include <cstdio>
#include <cmath>
using namespace td;
static int fails = 0, checks = 0;
#define CHECK(x) do { ++checks; if (! (x)) { ++fails; std::printf ("  FAIL line %d: %s\n", __LINE__, #x); } } while (0)

// (the tests have no message loop: this runs what was posted with callAsync - as tests/core_test.cpp does)
namespace juce::detail { bool dispatchNextMessageOnSystemQueue (bool returnIfNoPendingMessages); }
template <typename Done> static bool pumpUntil (Done&& done, int ms = 8000)
{
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) ms;
    while (juce::Time::getMillisecondCounter() < until)
    {
        if (done()) return true;
        if (! juce::detail::dispatchNextMessageOnSystemQueue (true)) juce::Thread::sleep (2);
    }
    return done();
}
static void pump (int ms) { pumpUntil ([] { return false; }, ms); }

static juce::File writeWav (const juce::File& f, double seconds, double rate, int channels, double hz)
{
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (f), rate, (unsigned int) channels, 24, {}, 0));
    const int n = (int) (seconds * rate);
    juce::AudioBuffer<float> b (channels, n);
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < n; ++i)
            b.setSample (c, i, (float) (0.6 * std::sin (6.283185307179586 * hz * (c + 1) * i / rate) * (0.2 + 0.8 * i / (double) n)));
    w->writeFromAudioSampleBuffer (b, 0, n);
    w.reset();
    return f;
}
/** Two thumbnails draw the same: every tenth of a second of every channel. */
static bool sameOutline (const WaveThumb& a, const WaveThumb& b)
{
    if (a.isEmpty() || b.isEmpty() || a.getNumChannels() != b.getNumChannels() || std::abs (a.getTotalLength() - b.getTotalLength()) > 1.0e-9) return false;
    for (int c = 0; c < a.getNumChannels(); ++c)
        for (double t = 0.0; t < a.getTotalLength(); t += 0.1)
        {
            float amn = 0, amx = 0, bmn = 0, bmx = 0;
            a.getApproximateMinMax (t, t + 0.1, c, amn, amx); b.getApproximateMinMax (t, t + 0.1, c, bmn, bmx);
            if (amn != bmn || amx != bmx) return false;
        }
    return true;
}

int main()
{
    juce::MessageManager::getInstance();
    juce::AudioFormatManager fm; registerAudioFormats (fm);
    const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("fermata-wavethumb-test-" + juce::String (juce::Random::getSystemRandom().nextInt (1 << 30)));
    dir.createDirectory();
    const auto folder = dir.getChildFile ("Waveforms");
    const auto audio = writeWav (dir.getChildFile ("a.wav"), 6.0, 48000.0, 2, 220.0);
    {
        WaveThumb::Pool pool;
        WaveThumb plain (fm, pool);                                    // the old way: the header at once, the samples in the background
        plain.load (audio);
        CHECK (! plain.isEmpty() && std::abs (plain.getTotalLength() - 6.0) < 1.0e-6);
        CHECK (pumpUntil ([&] { return plain.isFullyLoaded(); }));

        std::printf ("-- fetched in the background, nothing saved yet\n");
        WaveThumb t (fm, pool);
        int calls = 0; bool saved = true;
        wavestore::loadThumbnailInBackground (t, folder, audio, [&] (bool s) { ++calls; saved = s; });
        CHECK (t.isEmpty() && t.getTotalLength() == 0.0 && calls == 0);           // nothing of it on the calling thread
        CHECK (pumpUntil ([&] { return calls == 1; }));
        CHECK (! saved && ! t.isEmpty());
        CHECK (pumpUntil ([&] { return t.isFullyLoaded(); }));
        CHECK (sameOutline (t, plain) && calls == 1);

        std::printf ("-- written in the background\n");
        const auto file = wavestore::fileFor (folder, audio, ".fwave2");
        CHECK (! file.existsAsFile());
        wavestore::saveThumbnailInBackground (t, folder, audio);
        CHECK (pumpUntil ([&] { return file.existsAsFile(); }));
        pump (50);
        {   // what was written is what the old saveTo writes
            juce::MemoryOutputStream want; wavestore::writeHeader (want, wavestore::kMagicThumb, audio); CHECK (plain.saveTo (want));
            juce::MemoryBlock got; CHECK (file.loadFileAsData (got));
            CHECK (got.getSize() == want.getDataSize() && std::memcmp (got.getData(), want.getData(), got.getSize()) == 0);
        }

        std::printf ("-- the window's saver: told by 'then', it writes a thumbnail once it is read\n");
        {
            const auto audio2 = writeWav (dir.getChildFile ("b.wav"), 3.0, 44100.0, 1, 330.0);
            const auto file2 = wavestore::fileFor (folder, audio2, ".fwave2");
            wavestore::ThumbSaver saver;
            std::map<juce::String, std::unique_ptr<WaveThumb>> thumbs;
            const auto key = audio2.getFullPathName();
            auto& th = *thumbs.emplace (key, std::make_unique<WaveThumb> (fm, pool)).first->second;
            wavestore::loadThumbnailInBackground (th, folder, audio2, [&saver, key] (bool s) { if (s) saver.markDone (key); else saver.markPending (key); });
            saver.saveFinished (thumbs, folder);                                    // (not known yet: nothing to do)
            CHECK (saver.pending.empty() && saver.done.empty());
            CHECK (pumpUntil ([&] { return th.isFullyLoaded() && saver.pending.count (key) == 1; }));
            saver.saveFinished (thumbs, folder);
            CHECK (saver.pending.empty() && saver.done.count (key) == 1);
            CHECK (pumpUntil ([&] { return file2.existsAsFile(); }));
            pump (50);
            WaveThumb again (fm, pool); bool fromFolder = false; int n = 0;
            wavestore::loadThumbnailInBackground (again, folder, audio2, [&] (bool s) { fromFolder = s; ++n; });
            CHECK (pumpUntil ([&] { return n == 1; }));
            CHECK (fromFolder && sameOutline (again, th));
        }

        std::printf ("-- fetched in the background from the Waveforms folder\n");
        WaveThumb u (fm, pool);
        int ucalls = 0; bool usaved = false;
        wavestore::loadThumbnailInBackground (u, folder, audio, [&] (bool s) { ++ucalls; usaved = s; });
        CHECK (u.isEmpty());
        CHECK (pumpUntil ([&] { return ucalls == 1; }));
        CHECK (usaved && u.isFullyLoaded() && sameOutline (u, plain));

        std::printf ("-- a saved outline cut short is not used\n");
        {
            juce::MemoryBlock all; file.loadFileAsData (all);
            file.replaceWithData (all.getData(), all.getSize() / 2);
        }
        WaveThumb v (fm, pool);
        int vcalls = 0; bool vsaved = true;
        wavestore::loadThumbnailInBackground (v, folder, audio, [&] (bool s) { ++vcalls; vsaved = s; });
        CHECK (pumpUntil ([&] { return vcalls == 1 && v.isFullyLoaded(); }));
        CHECK (! vsaved && sameOutline (v, plain));
        file.deleteFile();

        std::printf ("-- a file that cannot be read\n");
        const auto bad = dir.getChildFile ("bad.wav"); bad.replaceWithText ("this is not sound");
        WaveThumb x (fm, pool);
        int xcalls = 0;
        wavestore::loadThumbnailInBackground (x, folder, bad, [&] (bool) { ++xcalls; });
        CHECK (pumpUntil ([&] { return xcalls == 1; }));
        pump (100);
        CHECK (x.isEmpty() && ! x.isFullyLoaded() && xcalls == 1);
        CHECK (x.writer() == nullptr);

        std::printf ("-- a thumbnail gone before its turn\n");
        int gone = 0;
        for (int i = 0; i < 40; ++i)
        {
            auto y = std::make_unique<WaveThumb> (fm, pool);
            wavestore::loadThumbnailInBackground (*y, folder, audio, [&] (bool) { ++gone; });
        }                                                                          // (each one gone at once)
        pump (600);
        CHECK (gone == 0);
        CHECK (pool.pool.getNumJobs() == 0 && pool.quick.getNumJobs() == 0);

        std::printf ("-- a saved outline is not kept waiting by audio being read\n");
        wavestore::saveThumbnailInBackground (t, folder, audio);
        CHECK (pumpUntil ([&] { return file.existsAsFile(); }));
        pump (50);
        std::vector<juce::File> longs;
        for (int i = 0; i < 6; ++i) longs.push_back (writeWav (dir.getChildFile ("long" + juce::String (i) + ".wav"), 240.0, 96000.0, 1, 100.0 + i));
        std::vector<std::unique_ptr<WaveThumb>> slow;
        int slowKnown = 0;
        for (auto& lf : longs) { slow.push_back (std::make_unique<WaveThumb> (fm, pool)); wavestore::loadThumbnailInBackground (*slow.back(), folder, lf, [&] (bool) { ++slowKnown; }); }
        WaveThumb q (fm, pool);
        int qcalls = 0; bool qsaved = false;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        wavestore::loadThumbnailInBackground (q, folder, audio, [&] (bool s) { ++qcalls; qsaved = s; });
        CHECK (pumpUntil ([&] { return qcalls == 1; }));
        const double waited = juce::Time::getMillisecondCounterHiRes() - t0;
        int stillReading = 0; for (auto& s : slow) if (! s->isFullyLoaded()) ++stillReading;
        std::printf ("   the saved outline came after %.0f ms, with %d of the 6 long files still being read\n", waited, stillReading);
        CHECK (qsaved && q.isFullyLoaded() && sameOutline (q, plain));
        CHECK (stillReading > 0);                                                  // (it did not wait for them)
        slow.clear();                                                              // (their readers stop: the pool's end must not wait long)
        pump (50);
    }
    pump (100);
    dir.deleteRecursively();
    if (fails == 0) std::printf ("WAVEFORM OUTLINE TESTS PASSED (%d checks)\n", checks);
    else std::printf ("WAVEFORM OUTLINE TESTS: %d FAILED of %d\n", fails, checks);
    juce::DeletedAtShutdown::deleteAll();
    juce::MessageManager::deleteInstance();
    return fails == 0 ? 0 : 1;
}
