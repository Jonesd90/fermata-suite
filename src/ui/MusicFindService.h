#pragma once
#include "../core/Project.h"
#include "../core/CrashReport.h"
#include "../core/AudioEngine.h"
#include "../core/MusicFind.h"
#include "../core/AudioFormats.h"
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
    already had recording safeguards but it NEEDS to not slow down or lag the playback of fermata either"): it stands aside for PLAYBACK and for the
    person at work, too. While anything plays, and for 3 s after; and for 3 s after any click, drag or turn of the mouse wheel anywhere in fermata:
    it reads nothing and works at nothing. It waits where it is in the take (analyseFiles' pause) and carries on from there, so a long take is not
    started again each time. (Recording and Rec mode still drop the take in hand and close its files, as before.) The take window the person chose
    on the Full Session Export page goes first (setFirst). */
class MusicFindService : private juce::Thread, private juce::Timer, private juce::MouseListener
{
public:
    MusicFindService (Project& p, AudioEngine& e) : juce::Thread ("Music finder"), project (p), engine (e)
    {
        registerAudioFormats (formats);
        juce::Desktop::getInstance().addGlobalMouseListener (this);
        startThread (juce::Thread::Priority::low);
        startTimer (kTickMs);
    }
    ~MusicFindService() override
    {
        *alive = false;
        juce::Desktop::getInstance().removeGlobalMouseListener (this);
        stop();
        if (isThreadRunning()) stopThread (2000);
    }
    /** Stops the background work (early in closing). Waits up to 3 s for the block being read; never killed half-way. Safe to call again. */
    void stop()
    {
        stopTimer();
        cancel = true; signalThreadShouldExit(); wake.signal();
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

    /** Why the finder is not at work, when it is not: 0 nothing holds it, 1 recording or Rec mode, 2 fermata is playing, 3 the person is at work. */
    int waitingFor() const noexcept { return held() ? 1 : pauseWhy.load(); }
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
    static constexpr int kTickMs = 250, kQuietMs = 3000;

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
    bool held() const { return recHeld.load() || engine.isRecording(); }

    // the person at work: any click, drag or wheel anywhere in fermata (message thread)
    void mouseDown (const juce::MouseEvent&) override { lastUserMs = juce::Time::getMillisecondCounter(); }
    void mouseUp (const juce::MouseEvent&) override   { lastUserMs = juce::Time::getMillisecondCounter(); }
    void mouseDrag (const juce::MouseEvent&) override { lastUserMs = juce::Time::getMillisecondCounter(); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override { lastUserMs = juce::Time::getMillisecondCounter(); }

    /** Four times a second: is fermata playing, or the person at work? Then the finder waits (see the class's comment). Every 2 s: the sweep. */
    void timerCallback() override
    {
        const auto now = juce::Time::getMillisecondCounter();
        const bool playing = engine.isPlaying();
        if (playing) lastPlayMs = now;
        const bool afterPlay = playing || (lastPlayMs != 0 && now - lastPlayMs < (juce::uint32) kQuietMs);
        const bool afterUser = lastUserMs != 0 && now - lastUserMs < (juce::uint32) kQuietMs;
        const bool was = pause.load();
        pauseWhy = afterPlay ? 2 : afterUser ? 3 : 0;
        pause = afterPlay || afterUser;
        if (pause.load()) { const juce::ScopedLock sl (lock); if (! current.isNull()) waitedMs += kTickMs; }
        else if (was) wake.signal();
        if (++ticks % (2000 / kTickMs) == 0) sweep();
    }

    /** The sweep: every take of a switched-on window that has not been looked at yet is queued, in the project's order. */
    void sweep()
    {
        if (held()) { cancel = true; return; }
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
            if (pause.load()) { wake.wait (kTickMs); continue; }            // (playing, or the person at work: nothing is begun)
            Job job; bool have = false;
            {
                const juce::ScopedLock sl (lock);
                if (! queue.empty())
                {
                    auto it = queue.begin();                               // the chosen window's takes first
                    if (! first.isNull()) { auto f = std::find_if (queue.begin(), queue.end(), [this] (const Job& j) { return j.windowId == first; }); if (f != queue.end()) it = f; }
                    job = std::move (*it); queue.erase (it); have = true; current = job.takeId; currentWindow = job.windowId; currentProgress = 0.0f; waitedMs = 0;
                }
            }
            if (! have) { wake.wait (1000); continue; }
            cancel = false;
            musicfind::TakeResult res;
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            if (! held()) res = musicfind::analyseFiles (formats, job.files, job.length, job.rate, &cancel, [this] (float p) { currentProgress = p; }, 32, &pause);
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
                                      + (waited > 0 ? " (and it stood aside for " + juce::String (waited / 1000.0, 1) + " s while fermata played or was in use)" : juce::String()) + ": "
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
    std::atomic<bool> pause { false };                   // playing, or the person at work (set by the timer; read by the thread and by analyseFiles)
    std::atomic<int> pauseWhy { 0 };                     // 2 playing, 3 the person at work
    juce::uint32 lastPlayMs = 0, lastUserMs = 0; int ticks = 0;      // (message thread)
    std::atomic<float> currentProgress { 0.0f };
    int generation = 0;                                  // (under 'lock') counts the projects: a result for an earlier one is thrown away
    std::atomic<bool> cancel { false }, recHeld { false };
    juce::WaitableEvent wake;
    bool stopLogged = false;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
};
} // namespace td
