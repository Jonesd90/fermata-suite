#pragma once
#include "CoreReservation.h"
#include <atomic>
#include <algorithm>
#include <mutex>
#include <thread>
#include <vector>

namespace td::workers
{
/** 3.30.0: how many threads a heavy offline job may use for 'items' independent pieces of work (the tracks of a ReTouch, the files of a write-back):
    the machine's logical processors, less those reserved for the audio engine, less one for the windows - never fewer than 1, never more than there are
    items, and no more than kMostThreads. So it scales itself: a four-core laptop gets 3 (2 when a core is reserved), the 12-core / 24-thread studio PC
    with 6 cores (12 logical processors) reserved gets 11.
    4.2.18 (asked for on 15 December 2026, of the fix tools on 48 tracks: "I'm happy for that to use all the cores"): the most was 16 ("past that the
    memory bandwidth, not the cores, is the limit" - a guess that was never measured); it is 32, so that a 24-thread PC whose cores are not kept for
    the audio just now (CoreReservationSettings::when: they stand by until a track is armed) gives the work 23. What is "reserved" is what is IN
    FORCE at this moment (CoreReservation::reservedLogicalProcessors): 0 while the cores stand by. */
constexpr int kMostThreads = 32;
/** 4.10.0: 'sharePercent' - the part of those processors the work may have in the role the program is in (CoreReservationSettings: the
    roles): all of them while nothing plays, what the CPU cores window says while something plays or a track is armed. */
inline int threadsFor (int items, int hardwareThreads, int reservedForAudio, int sharePercent = 100)
{
    int n = hardwareThreads - std::max (0, reservedForAudio) - 1;
    if (sharePercent < 100) n = (n * std::max (1, sharePercent)) / 100;
    n = std::max (1, std::min (n, kMostThreads));
    return std::max (1, std::min (std::max (0, items), n));
}
inline int threadsFor (int items)
{
    return threadsFor (items, (int) std::thread::hardware_concurrency(), CoreReservation::get().reservedLogicalProcessors(), CoreReservation::get().workSharePercent());
}

/** 4.10.0: what heavy work of Fermata's own is running at this moment, and on how many threads - for the line the log writes about a late
    block ("... Fermata's own work then: a spectrogram picture, on 17 threads") and for the CPU cores window. A Busy stands for one piece of
    work for as long as it lives; 'what' is a string literal (it is read from the audio thread: nothing is copied, nothing locked) or null
    for work that has no name of its own. Any thread. */
inline std::atomic<int> busyThreadCount { 0 };
inline std::atomic<const char*> busyLabel { nullptr };
struct Busy
{
    Busy (const char* what, int threads) noexcept : n (std::max (0, threads))
    {
        busyThreadCount.fetch_add (n, std::memory_order_relaxed);
        if (what != nullptr) busyLabel.store (what, std::memory_order_relaxed);
    }
    ~Busy() { if (busyThreadCount.fetch_sub (n, std::memory_order_relaxed) - n <= 0) busyLabel.store (nullptr, std::memory_order_relaxed); }
    Busy (const Busy&) = delete; Busy& operator= (const Busy&) = delete;
    int n;
};
/** 4.11.0: the spectrogram pictures made since the last look (Noise mode's pages as it plays, the picture windows), for the log's
    once-a-minute line: how many, on how many threads at most, and how long the longest took. Any thread. */
inline std::atomic<int> picturesMade { 0 }, pictureMostThreads { 0 }, pictureLongestMs { 0 };
inline void notePicture (int threads, int ms) noexcept
{
    picturesMade.fetch_add (1, std::memory_order_relaxed);
    for (int cur = pictureMostThreads.load(); threads > cur && ! pictureMostThreads.compare_exchange_weak (cur, threads);) {}
    for (int cur = pictureLongestMs.load(); ms > cur && ! pictureLongestMs.compare_exchange_weak (cur, ms);) {}
}
struct PictureStats { int made = 0, mostThreads = 0, longestMs = 0; };
inline PictureStats takePictureStats() noexcept { return { picturesMade.exchange (0), pictureMostThreads.exchange (0), pictureLongestMs.exchange (0) }; }
inline int busyThreads() noexcept { return std::max (0, busyThreadCount.load (std::memory_order_relaxed)); }
inline const char* busyWhat() noexcept { return busyLabel.load (std::memory_order_relaxed); }

/** 3.30.1: the threads for 'items' pieces of work of about 'bytesPerItem' each: as threadsFor, but never so many that their working memory together
    would pass half of the machine's (a fix over a long area on many tracks: the memory is multiplied by the threads, and running out used to be a
    message, never a crash - see forEach). 0 bytes: no memory limit. */
inline int threadsForMemory (int items, juce::int64 bytesPerItem)
{
    int n = threadsFor (items);
    if (bytesPerItem > 0)
    {
        const juce::int64 budget = (juce::int64) juce::SystemStats::getMemorySizeInMegabytes() * 1024 * 1024 / 2;
        if (budget > 0) n = std::max (1, std::min (n, (int) std::max<juce::int64> (1, budget / bytesPerItem)));
    }
    return n;
}

/** Runs fn (i) for every i in 0 .. items - 1 on up to threadsFor (items) threads (the calling thread is one of them) and returns when all are done.
    fn returns an error text ("" = fine): the first error is returned, and once one has failed, or cancelled() says so, no further item is started
    (the ones under way finish). fn must be safe to run alongside itself on other items: everything it touches is its own item's, or read-only, or locked.
    3.30.1: an exception inside fn (running out of memory, above all) is an error text like any other, never the end of the program - a std::thread
    that lets one escape ends the program, and so does unwinding past a joinable std::thread; the AudioJob's own catch used to cover this work. */
template <typename Fn, typename Cancelled>
inline juce::String forEach (int items, Fn fn, Cancelled cancelled, int threads = -1)
{
    if (items <= 0) return {};
    const int nT = threads > 0 ? std::min (threads, items) : threadsFor (items);
    const Busy busy (nullptr, nT);                                           // (4.10.0: counted, for the late-block line and the CPU cores window)
    std::atomic<int> next { 0 }; std::atomic<bool> stop { false };
    std::mutex errLock; juce::String firstError;
    auto fail = [&] (const juce::String& err) { std::lock_guard<std::mutex> g (errLock); if (firstError.isEmpty()) firstError = err; stop = true; };
    auto worker = [&]
    {
        for (;;)
        {
            if (stop.load() || cancelled()) break;
            const int i = next.fetch_add (1);
            if (i >= items) break;
            juce::String err;
            try { err = fn (i); }
            catch (const std::bad_alloc&) { err = "Not enough memory for this fix: try a shorter area, or fewer tracks at once."; }
            catch (...)                   { err = "Something went wrong while processing."; }
            if (err.isNotEmpty()) fail (err);
        }
    };
    // 4.2.18: the helpers run a step below the rest of the program (CoreReservation::lowerThisThread). With every core of the PC theirs while no
    // track is armed, the windows, the playback's reader and whatever else wants a core now and then must get it at once; nothing is lost when
    // nobody else wants it. (The calling thread - the job's own - stays as it is.)
    std::vector<std::thread> pool;
    for (int k = 1; k < nT; ++k)
    {
        try { pool.emplace_back ([&worker] { CoreReservation::lowerThisThread(); worker(); }); }
        catch (...) { break; }                                               // (a thread that cannot be made: the ones made, and this thread, do the work)
    }
    worker();
    for (auto& th : pool) th.join();
    if (firstError.isEmpty() && cancelled()) return "Cancelled.";
    return firstError;
}

/** 4.2.18: a line for the log that says how long a piece of offline work took, and on how many threads - "Fix timing: ReTouch (48 tracks x 61.2 s)
    on 23 threads: mend 0.41 s, picture 0.03 s". With these the next log says which part of a slow fix is the slow one. Any thread. */
inline void logTiming (const juce::String& what, int threads, const juce::String& parts)
{
    juce::Logger::writeToLog ("Fix timing: " + what + " on " + juce::String (threads) + (threads == 1 ? " thread: " : " threads: ") + parts);
}
/** 4.2.18: what the offline work has at this moment, for a status line: "on 23 of this PC's 24 processors" - and, when some are kept for the
    audio engine just now, why, and what gives them back: "on 11 of this PC's 24 processors: 12 are kept for the audio while a track is armed -
    Arm None gives them to this". So a fix that is slower than it could be says so itself. */
inline juce::String coresLine()
{
    const int hw = std::max (1, (int) std::thread::hardware_concurrency()), kept = CoreReservation::get().reservedLogicalProcessors();
    juce::String t = "on " + juce::String (threadsFor (1 << 20)) + " of this PC's " + juce::String (hw) + " processors";
    if (kept > 0)
    {
        const auto why = CoreReservation::get().why();                         // (4.2.20: what holds them just now, as the program last said)
        t << ": " << kept << (kept == 1 ? " is" : " are") << " kept for the audio"
          << (why == CoresWhy::armed ? " while a track is armed - Arm None gives them to this"
            : why == CoresWhy::recMode ? " while Rec mode is on"
            : why == CoresWhy::pre ? " while Pre is on - switch Pre off and they are this work's"
            : why == CoresWhy::recording ? " while a take records"
            : why == CoresWhy::playing ? " while it plays - stop, and they are this work's"                    // (4.10.0)
            : why == CoresWhy::held ? " while a role is held in the CPU cores monitor - Auto there gives them back"   // (4.11.0)
            : " (Project > CPU cores: they can be kept only while a track is armed or something plays)");
        if (const int share = CoreReservation::get().workSharePercent(); share < 100)                          // (4.10.0: the role's share)
            t << "; and this work has " << share << "% of the others just now (Project > CPU cores)";
    }
    return t;
}
/** Seconds since 'ticks' (juce::Time::getHighResolutionTicks), as "0.41 s". */
inline juce::String secondsSince (juce::int64 ticks)
{
    return juce::String (juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - ticks), 2) + " s";
}
} // namespace td::workers
