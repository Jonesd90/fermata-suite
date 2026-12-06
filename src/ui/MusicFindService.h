#pragma once
#include "../core/Project.h"
#include "../core/CrashReport.h"
#include "../core/AudioEngine.h"
#include "../core/MusicFind.h"
#include "../core/AudioFormats.h"
#include <deque>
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
    Everything here is called on the message thread except the thread's own run(); results are put into the project on the message thread. */
class MusicFindService : private juce::Thread, private juce::Timer
{
public:
    MusicFindService (Project& p, AudioEngine& e) : juce::Thread ("Music finder"), project (p), engine (e)
    {
        registerAudioFormats (formats);
        startThread (juce::Thread::Priority::low);
        startTimer (2000);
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
    void sweepNow() { timerCallback(); }

    struct Progress { int total = 0, looked = 0, withMusic = 0, noMusic = 0, unreadable = 0; bool working = false; float nowProgress = 0.0f; int left() const { return total - looked - unreadable; } };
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
    struct Job { juce::Uuid takeId; std::vector<juce::File> files; juce::int64 length = 0; double rate = 0.0; int generation = 0; };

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

    /** The sweep: every take of a switched-on window that has not been looked at yet is queued, in the project's order. */
    void timerCallback() override
    {
        if (held()) { cancel = true; return; }
        const juce::ScopedLock sl (lock);
        for (auto& w : project.takeWindows)
        {
            if (! w->findMusic) continue;
            for (auto& g : w->groups)
            {
                if (g.musicState != 0 || g.musicByHand || g.lengthSamples <= 0 || g.sampleRate <= 0.0) continue;
                if (queued.count (g.id) > 0 || failed.count (g.id) > 0) continue;
                auto files = filesOf (g);
                if (files.empty()) { failed.insert (g.id); continue; }
                queue.push_back ({ g.id, std::move (files), g.lengthSamples, g.sampleRate, generation });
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
            Job job; bool have = false;
            {
                const juce::ScopedLock sl (lock);
                if (! queue.empty()) { job = std::move (queue.front()); queue.pop_front(); have = true; current = job.takeId; currentProgress = 0.0f; }
            }
            if (! have) { wake.wait (1000); continue; }
            cancel = false;
            musicfind::TakeResult res;
            const auto t0 = juce::Time::getMillisecondCounterHiRes();
            if (! held()) res = musicfind::analyseFiles (formats, job.files, job.length, job.rate, &cancel, [this] (float p) { currentProgress = p; });
            const bool dropped = cancel.load() || held();
            {
                const juce::ScopedLock sl (lock);
                current = juce::Uuid::null();
                queued.erase (job.takeId);                         // (dropped: the sweep queues it again when the time is right)
                if (dropped || job.generation != generation) continue;
                if (! res.ok) { failed.insert (job.takeId); continue; }
            }
            juce::Logger::writeToLog ("Music finder: " + juce::String (res.tracks) + (res.tracks == 1 ? " track" : " tracks") + " of a take (" + juce::String ((double) job.length / job.rate, 1) + " s) looked at in "
                                      + juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t0)) + " ms: "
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
    std::atomic<float> currentProgress { 0.0f };
    int generation = 0;                                  // (under 'lock') counts the projects: a result for an earlier one is thrown away
    std::atomic<bool> cancel { false }, recHeld { false };
    juce::WaitableEvent wake;
    bool stopLogged = false;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
};
} // namespace td
