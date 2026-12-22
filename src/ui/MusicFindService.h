#pragma once
#include "../core/Project.h"
#include "../core/CrashReport.h"
#include "../core/AudioEngine.h"
#include "../core/MusicFind.h"
#include "../core/AudioFormats.h"
#include "BusyLabel.h"
#include <deque>
#include <algorithm>
#include <set>
#include <memory>

namespace td
{
/** fermata 4.2.0 - finds where the music is in each take (core/MusicFind.h), in the background, BETWEEN takes: "This would be analyzed between
    takes and not while recording" (6 December 2026). Made like the take matching's service: a thread of its own at low priority, one take at
    a time; nothing is read while a take is being recorded or while Rec mode is on (work under way is dropped and done later); only the take
    windows the music finder is switched on for (TakeWindowDef::findMusic - the take window's Music button, or the Full Session Export tab) are
    looked at. What it finds is written into the take itself (TakeGroup::musicState / musicIn / musicOut), so it is saved with the project
    and never looked for twice; a take the person has set by hand (musicByHand) is left alone.
    Everything here is called on the message thread except the thread's own run(); results are put into the project on the message thread.

    4.2.4 (asked for on 7 December 2026: "It is really important that this background process ... does NOT interfere with the program playback. It
    already had recording safeguards but it NEEDS to not slow down or lag the playback of fermata either"): it stands aside for PLAYBACK too.
    4.2.6 (7 December 2026: "Maybe the guards of stopping to process are too high now. How about it gets to work after 5 seconds of playback or
    recording stopping and stops instantly when recording or using the playback? Perhaps also we should block it from working entirely when
    fermata is in Record mode"):
      - while anything PLAYS or RECORDS it reads nothing and works at nothing. Its thread asks the engine itself before every block it reads (a
        few thousandths of a second of work), so it stops at once; it waits where it is in the take and carries on from there, so a long take
        is not begun again each time.
      - it gets back to work 5 s after playback or recording has stopped (the timer here, four times a second).
      - while REC MODE is on it does nothing at all: the take in hand is dropped, its files closed, and nothing is begun (as from 4.2.0).
      - 4.2.4's wait for the person's clicks is gone.
    The take window the person chose on the Full Session Export page goes first (setFirst). */
class MusicFindService : private juce::Thread, private juce::Timer
{
public:
    MusicFindService (Project& p, AudioEngine& e) : juce::Thread ("Music finder"), project (p), engine (e)
    {
        registerAudioFormats (formats);
        startThread (juce::Thread::Priority::low);
        startTimer (kTickMs);
    }
    ~MusicFindService() override
    {
        *alive = false;
        stop();
        if (isThreadRunning()) stopThread (2000);
    }
    /** Stops the background work (early in closing). Waits up to 3 s for the block being read; never killed half-way. Safe to call again. */
    void stop()
    {
        stopTimer();
        signalThreadShouldExit(); cancel = true; wake.signal();              // (4.2.32: in this order - see run())
        if (isThreadRunning() && ! waitForThreadToExit (3000))
        {
            if (! stopLogged) juce::Logger::writeToLog ("Music finder: still busy 3 s after being told to stop - left to end with the program");
            stopLogged = true;
            return;
        }
        stopThread (100);
    }
    /** The project has been replaced (opened, new, closed): what was queued belongs to the old one. */
    void projectReplaced()
    {
        const juce::ScopedLock sl (lock);
        cancel = true; queue.clear(); queued.clear(); failed.clear(); ++generation;
    }
    /** Rec mode: nothing is read until it is off again. */
    void setRecHeld (bool on) { if (recHeld.exchange (on) != on) { if (on) cancel = true; wake.signal(); } }
    /** A take is to be looked at again (its "could not be read" is forgotten; the caller has put its musicState back to 0). */
    void lookAgain (const juce::Uuid& takeId) { const juce::ScopedLock sl (lock); failed.erase (takeId); wake.signal(); }
    /** Looks for work now (a window was just switched on), without waiting for the next sweep. */
    void sweepNow() { sweep(); }
    /** This take window's takes are looked at before any other's (the one chosen on the Full Session Export page). Null: in the order they came. */
    void setFirst (const juce::Uuid& takeWindowId) { const juce::ScopedLock sl (lock); first = takeWindowId; }

    /** Why the finder is not at work, when it is not: 0 nothing holds it, 1 Rec mode is on, 2 fermata is playing (or stopped under 5 s ago),
        3 it is recording (or stopped under 5 s ago). */
    int waitingFor() const noexcept { return held() ? 1 : engine.isRecording() ? 3 : engine.isPlaying() ? 2 : pauseWhy.load(); }
    /** The take in hand (null: none), its take window, and how far it has got (0 .. 1) - for the Smart Organiser window. */
    struct Now { juce::Uuid take, window; float progress = 0.0f; int queued = 0; };
    Now now() const { const juce::ScopedLock sl (lock); return { current, currentWindow, currentProgress.load(), (int) queue.size() }; }
    /** How many takes of OTHER take windows will be looked at before this window's next one (the one in hand counts). */
    int othersAhead (const juce::Uuid& takeWindowId) const
    {
        const juce::ScopedLock sl (lock);
        int n = (! currentWindow.isNull() && currentWindow != takeWindowId) ? 1 : 0;
        if (first == takeWindowId) return n;
        bool mineSeen = false;
        for (auto& j : queue)
        {
            if (j.windowId == takeWindowId) { mineSeen = true; continue; }
            if (j.windowId == first || ! mineSeen) ++n;
        }
        return mineSeen ? n : 0;
    }

    struct Progress
    {
        int total = 0, looked = 0, withMusic = 0, noMusic = 0, unreadable = 0; bool working = false; float nowProgress = 0.0f;
        int left() const { return total - looked - unreadable; }
        /** 0 .. 1: how much of the window's takes is done, the take in hand counted as far as it has got (the Smart Organiser's bar). */
        float fraction() const { return total <= 0 ? 0.0f : juce::jlimit (0.0f, 1.0f, ((float) (looked + unreadable) + (working ? nowProgress : 0.0f)) / (float) total); }
    };
    /** How far a take window has got: its takes, those looked at (or set by hand), and whether one of them is being read now. */
    Progress progress (const TakeWindowDef& w) const
    {
        Progress p;
        const juce::ScopedLock sl (lock);
        for (auto& g : w.groups)
        {
            if (g.lengthSamples <= 0) continue;
            ++p.total;
            if (g.musicState != 0) { ++p.looked; if (g.hasMusic()) ++p.withMusic; else ++p.noMusic; }
            else if (failed.count (g.id) > 0) ++p.unreadable;
            if (g.id == current) { p.working = true; p.nowProgress = currentProgress.load(); }
        }
        return p;
    }
    /** Called on the message thread after a result has been put into the project (the take windows draw again). */
    std::function<void()> onFound;

private:
    struct Job { juce::Uuid takeId, windowId; std::vector<juce::File> files; juce::int64 length = 0; double rate = 0.0; int generation = 0; };
    static constexpr int kTickMs = 250, kQuietMs = 5000;

    const TrackDef* trackOf (const juce::Uuid& id) const { for (auto& t : project.tracks) if (t.id == id) return &t; return nullptr; }
    /** Every track of the take but the LTC track: a spot microphone hears a soft entry the main pair may not. */
    std::vector<juce::File> filesOf (const TakeGroup& g) const
    {
        std::vector<juce::File> out;
        for (auto& f : g.files)
        {
            if (f.file == juce::File()) continue;
            if (const auto* t = trackOf (f.trackId); t != nullptr && t->isLtc) continue;
            out.push_back (f.file);
        }
        return out;
    }
    bool held() const { return recHeld.load(); }                                         // Rec mode: nothing at all
    bool aside() const { return engine.isRecording() || engine.isPlaying() || pause.load(); }      // playing or recording now, or under 5 s ago (any thread)

    /** Four times a second: has fermata played or recorded in the last 5 s? Then the finder waits (see the class's comment). Every 2 s: the sweep. */
    void timerCallback() override
    {
        const auto now = juce::Time::getMillisecondCounter();
        BusyLabel busyLabelHere ("the Smart Organiser keeping up (its timer)");
        if (engine.isRecording()) { lastBusyMs = now; lastBusyWhy = 3; }
        else if (engine.isPlaying()) { lastBusyMs = now; lastBusyWhy = 2; }
        const bool busy = lastBusyMs != 0 && now - lastBusyMs < (juce::uint32) kQuietMs;
        const bool was = pause.load();
        pauseWhy = busy ? lastBusyWhy : 0;
        pause = busy;
        if (busy) { const juce::ScopedLock sl (lock); if (! current.isNull()) waitedMs += kTickMs; }
        else if (was) wake.signal();
        if (++ticks % (2000 / kTickMs) == 0) sweep();
    }

    /** The sweep: every take of a switched-on window that has not been looked at yet is queued, in the project's order. */
    void sweep()
    {
        if (held()) { cancel = true; return; }
        if (engine.isRecording()) return;                                 // (the take being recorded is not a take to look at yet)
        const juce::ScopedLock sl (lock);
        {   // 4.2.4: a window switched off (its Smart Organiser box unticked) is let go of at once - its takes on the queue, and the one in hand
            std::set<juce::Uuid> on;
            for (auto& w : project.takeWindows) if (w->findMusic) on.insert (w->id);
            for (auto it = queue.begin(); it != queue.end();)
                if (on.count (it->windowId) == 0) { queued.erase (it->takeId); it = queue.erase (it); } else ++it;
            if (! currentWindow.isNull() && on.count (currentWindow) == 0) cancel = true;
        }
        for (auto& w : project.takeWindows)
        {
            if (! w->findMusic) continue;
            for (auto& g : w->groups)
            {
                if (g.musicState != 0 || g.musicByHand || g.lengthSamples <= 0 || g.sampleRate <= 0.0) continue;
                if (queued.count (g.id) > 0 || failed.count (g.id) > 0) continue;
                auto files = filesOf (g);
                if (files.empty()) { failed.insert (g.id); continue; }
                queue.push_back ({ g.id, w->id, std::move (files), g.lengthSamples, g.sampleRate, generation });
                queued.insert (g.id);
            }
        }
        if (! queue.empty()) wake.signal();
    }

    void run() override
    {
        td::crashreport::nameThisThread (getThreadName());
        while (! threadShouldExit())
        {
            if (held()) { wake.wait (500); continue; }
            if (aside()) { wake.wait (kTickMs); continue; }                 // (playing or recording, or under 5 s since: nothing is begun)
            Job job; bool have = false;
            {
                const juce::ScopedLock sl (lock);
                if (! queue.empty())
                {
                    auto it = queue.begin();                               // the chosen window's takes first
                    if (! first.isNull()) { auto f = std::find_if (queue.begin(), queue.end(), [this] (const Job& j) { return j.windowId == first; }); if (f != queue.end()) it = f; }
                    job = std::move (*it); queue.erase (it); have = true; current = job.takeId; currentWindow = job.windowId; currentProgress = 0.0f; waitedMs = 0;
                    cancel = false;                                       // (4.2.32: here, under the lock - see below)
                }
            }
            if (! have) { wake.wait (1000); continue; }
            // 4.2.32 (the whole-program check): 'cancel' used to be put back to false HERE, after the lock had been let go - a "give this take up"
            // that came in between (the window's Find music switched off, another project opened, the program closing) was wiped out, and the
            // take was read to its end regardless: its result was thrown away afterwards, but closing waited for it (3 s, then the thread was
            // ended by force). It is put back together with taking the job; closing is looked at once more here (stop() asks the thread to end
            // BEFORE it sets 'cancel', so one of the two is always seen).
            if (threadShouldExit()) break;
            musicfind::TakeResult res;
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            if (! held()) res = musicfind::analyseFiles (formats, job.files, job.length, job.rate, &cancel, [this] (float p) { currentProgress = p; }, 32, [this] { return aside(); });
            const bool dropped = cancel.load() || held();
            int waited = 0;
            {
                const juce::ScopedLock sl (lock);
                current = juce::Uuid::null(); currentWindow = juce::Uuid::null(); waited = waitedMs;
                queued.erase (job.takeId);                         // (dropped: the sweep queues it again when the time is right)
                if (dropped || job.generation != generation) continue;
                if (! res.ok) { failed.insert (job.takeId); continue; }
            }
            juce::Logger::writeToLog ("Music finder: " + juce::String (res.tracks) + (res.tracks == 1 ? " track" : " tracks") + " of a take (" + juce::String ((double) job.length / job.rate, 1) + " s) looked at in "
                                      + juce::String (juce::jmax (0, juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t0) - waited)) + " ms"
                                      + (waited > 0 ? " (and it stood aside for " + juce::String (waited / 1000.0, 1) + " s while fermata played or recorded)" : juce::String()) + ": "
                                      + (res.hasMusic ? "music from " + juce::String ((double) res.in / job.rate, 2) + " s to " + juce::String ((double) res.out / job.rate, 2) + " s" : juce::String ("no music")));
            juce::MessageManager::callAsync ([this, ok = alive, job, res]
            {
                if (! *ok) return;
                { const juce::ScopedLock sl (lock); if (job.generation != generation) return; }
                for (auto& w : project.takeWindows)
                    if (auto* g = w->findGroup (job.takeId))
                    {
                        if (g->musicState != 0 || g->musicByHand || g->lengthSamples != job.length) return;      // (set by hand meanwhile, or the take has changed: looked at again)
                        g->musicState = res.hasMusic ? 1 : 2;
                        g->musicIn = res.hasMusic ? res.in : 0; g->musicOut = res.hasMusic ? res.out : 0;
                        project.markDirty();
                        if (onFound) onFound();
                        return;
                    }
            });
        }
    }

    Project& project;
    AudioEngine& engine;
    juce::AudioFormatManager formats;
    mutable juce::CriticalSection lock;
    std::deque<Job> queue;
    std::set<juce::Uuid> queued, failed;                 // (under 'lock') on the queue or being read; could not be read (not tried again for this project)
    juce::Uuid current = juce::Uuid::null();             // (under 'lock') the take being read now
    juce::Uuid currentWindow = juce::Uuid::null();       // (under 'lock') and its take window
    juce::Uuid first = juce::Uuid::null();               // (under 'lock') the take window whose takes go first (setFirst)
    int waitedMs = 0;                                    // (under 'lock') how long the take in hand has stood aside
    std::atomic<bool> pause { false };                   // fermata played or recorded under 5 s ago (set by the timer; read by the thread)
    std::atomic<int> pauseWhy { 0 };                     // 2 it was playing, 3 it was recording
    juce::uint32 lastBusyMs = 0; int lastBusyWhy = 0, ticks = 0;     // (message thread)
    std::atomic<float> currentProgress { 0.0f };
    int generation = 0;                                  // (under 'lock') counts the projects: a result for an earlier one is thrown away
    std::atomic<bool> cancel { false }, recHeld { false };
    juce::WaitableEvent wake;
    bool stopLogged = false;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
};
} // namespace td
