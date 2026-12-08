#pragma once
/** fermata 4.2.9 - the "already used" overlay of the take window (asked for on 7 December 2026: "a light green overlay, that automatically covers
    every take ... that contains audio that I've already put into the edit window. So let's say take 1, 2, 3, 4, 5 and 6 all contain bars 1 to 50
    ... and I'm using take 6 for bars 1 to 30 ... I have sent the audio from take 6, bars 1 to 30, to the edit window. Now ... the other takes
    that contain bars 1 to 30 ... because Fermata knows that that is the same musical content that I've already put into the edit window, it is
    going to cover that portion of their takes with this green overlay ... So I can just put my playhead down just where the green overlay
    finishes into the next bit ... It'll save a lot of time going back and forth finding the right place").

    For every take window: the stretches of its takes that are in the edit it sends to (EditRegion::takeId / srcIn / srcOut; pieces that follow on
    in the take are one stretch) are green on their own take, and each is looked for in the window's other takes with the search of the take
    window's "other versions" (VersionSearch.h, the take matching's fingerprints) - around the stretch's bars where the takes have bars, from
    end to end otherwise. Where it is found is green too; where only the stretch without the music either side is found ("possible") paler.
    4.2.12: a take that has ALL the stretch's bars is searched with leeway (VersionSearch.h: a wider limit and tempo round its bars, then the
    whole take, then the likeliest place as "possible"), and a search round a take's bars that the usual limits did not settle writes a line
    to the log (logSearch).

    Nothing of it may disturb a recording or playback:
      - the searches are run by a thread of this service's own, at low priority, one take at a time (each a fraction of a second, with no file
        read: only fingerprints already made);
      - nothing is searched while anything RECORDS or PLAYS (the thread asks the engine before each search), and it carries on a moment after;
      - while REC MODE is on nothing is done at all, here or on the message thread;
      - the message thread's part (a timer, four times a second) only compares what is in the edit with what it had, and fetches at most a few
        fingerprints a tick from the take matching (it may read one back from the Analysis folder) - never while playing.
    What has been found is kept by stretch and take (the take's length and bars in the key), so a change to the edit only searches for what is
    new. Take matching must be on for the window: it is switched on, once, when the overlay first has something to look for there.
    Message thread throughout, except run(). */
#include "../core/Project.h"
#include "../core/AudioEngine.h"
#include "../core/CrashReport.h"
#include "TakeMatchService.h"
#include "VersionSearch.h"
#include "BusyLabel.h"
#include <deque>
#include <map>
#include <set>

namespace td::usedparts
{
/** The stretches of this take window's takes that are in the edit (pieces that follow on in a take joined). */
inline std::vector<Piece> piecesOf (const EditDef& e, TakeWindowDef& w)
{
    std::vector<Piece> pieces;
    for (auto& rg : e.regions)
    {
        if (rg.takeId.isNull() || rg.sampleRate <= 0 || rg.srcOut <= rg.srcIn) continue;
        auto* g = w.findGroup (rg.takeId);
        if (g == nullptr) continue;
        const double len = g->lengthSeconds();
        const double a = juce::jlimit (0.0, len, (double) rg.srcIn / rg.sampleRate), b = juce::jlimit (0.0, len, (double) rg.srcOut / rg.sampleRate);
        if (b > a) pieces.push_back ({ rg.takeId, a, b });
    }
    return mergePieces (std::move (pieces));
}

class Service : private juce::Thread, private juce::Timer
{
public:
    using TakeParts = std::map<juce::Uuid, std::vector<Part>>;       // a take window's takes -> their green parts, in order of time

    Service (Project& p, AudioEngine& e, TakeMatchService& m) : juce::Thread ("Used parts finder"), project (p), engine (e), matching (m)
    {
        startThread (juce::Thread::Priority::low);
        startTimer (kTickMs);
    }
    ~Service() override { stop(); if (isThreadRunning()) stopThread (2000); }

    /** Stops the background work (early in closing). A search in hand ends by itself within a moment. Safe to call again. */
    void stop()
    {
        stopTimer();
        signalThreadShouldExit(); wake.signal();
        if (isThreadRunning() && ! waitForThreadToExit (3000)) return;      // (left to end with the program: it touches nothing of the project)
        stopThread (100);
    }
    /** The project has been replaced (opened, new, closed): everything found belongs to the old one. */
    void projectReplaced()
    {
        { const juce::ScopedLock sl (lock); queue.clear(); queuedKeys.clear(); cache.clear(); ++generation; }
        results.clear(); states.clear(); infos.clear(); fetched.clear(); asked.clear(); signature = 0; more = false; ++shownGen;
    }
    /** Rec mode: nothing at all until it is off again. */
    void setRecHeld (bool on) { recHeld = on; wake.signal(); }

    std::function<bool()> isOn;                                      // the setting: the overlay is shown (message thread)
    std::function<bool()> includeNoBars;                             // takes with no bars are searched from end to end (the "other versions" setting)
    std::function<void (const juce::Uuid& takeWindowId)> wantMatching;      // a window whose take matching is off and is needed

    /** The green parts of a take window's takes; null when it has none (or the overlay is off). */
    const TakeParts* partsOf (const juce::Uuid& takeWindowId) const { auto it = results.find (takeWindowId); return it != results.end() ? &it->second : nullptr; }
    /** Goes up whenever what partsOf gives has changed: the take windows draw again. */
    int gen() const noexcept { return shownGen; }
    /** For the key's tooltip: how many stretches of this window's takes are in the edit, how many takes are still to be analysed before they
        can be searched, and how many searches are still to be made. */
    struct State { int pieces = 0, waiting = 0, searching = 0; };
    State stateOf (const juce::Uuid& takeWindowId) const { auto it = states.find (takeWindowId); return it != states.end() ? it->second : State(); }
    /** Something the timer does not see has changed (the setting): looked at again at the next tick. */
    void lookNow() { signature = 0; }

    static constexpr int kTickMs = 250, kQuietMs = 700, kFetchesATick = 12, kLogLines = 400;
    static constexpr double kShortest = 0.5;                         // a stretch shorter than this is green on its own take, and not looked for in the others

private:
    struct Info                                                      // a stretch, ready to be looked for
    {
        std::shared_ptr<const takeversions::Passage> cut;
        int barLo = 0, barHi = 0; bool usable = false;
    };
    struct Job
    {
        juce::String key;
        std::shared_ptr<const takeversions::Passage> cut;
        std::shared_ptr<const takematch::Fingerprint> take;
        bool endToEnd = false; int barLo = 0, barHi = 0, gBarIn = 0, gBarOut = 0;
        bool isSource = false; double srcIn = 0.0, srcOut = 0.0, length = 0.0;
        bool barsAgree = false;                                      // 4.2.12: the take has all the stretch's bars
        juce::String what;                                           // 4.2.12: the search in words, for the log (empty: its misses are not written)
        int generation = 0;
    };

    void timerCallback() override
    {
        BusyLabel busyLabelHere ("the already-used overlay keeping up (its timer)");
        const auto now = juce::Time::getMillisecondCounter();
        if (engine.isRecording() || engine.isPlaying()) lastBusyMs = now;
        pause = lastBusyMs != 0 && now - lastBusyMs < (juce::uint32) kQuietMs;
        if (recHeld.load() || engine.isRecording()) return;          // (Rec mode, or a take being recorded: nothing at all)
        if (! (isOn && isOn()))
        {
            if (! results.empty() || ! states.empty()) { results.clear(); states.clear(); ++shownGen; }
            { const juce::ScopedLock sl (lock); queue.clear(); queuedKeys.clear(); }
            fetched.clear(); signature = 0;
            return;
        }
        const auto sig = signatureNow();
        const int done = doneCount.load();
        if (sig == signature && done == seenDone && ! more) return;
        signature = sig; seenDone = done;
        rebuild();
    }

    /** Everything the overlay depends on, as one number: the setting, and for every take window the edit it sends to, that edit's pieces, the
        takes with their lengths and bars and whether each has been analysed. Cheap: nothing is fetched and no file is asked about. */
    juce::uint64 signatureNow() const
    {
        juce::uint64 h = 1469598103934665603ull;
        auto mix = [&h] (juce::uint64 x) { h ^= x + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2); };
        auto id = [&mix] (const juce::Uuid& u) { mix ((juce::uint64) u.hash()); };
        mix (includeNoBars && includeNoBars() ? 2 : 1);
        for (auto& w : project.takeWindows)
        {
            id (w->id); id (w->targetEdit); mix (w->takeMatching ? 2 : 1);
            if (auto* e = project.findEdit (w->targetEdit))
                for (auto& rg : e->regions)
                    if (! rg.takeId.isNull()) { id (rg.takeId); mix ((juce::uint64) rg.srcIn); mix ((juce::uint64) rg.srcOut); }
            for (auto& g : w->groups)
            {
                id (g.id); mix ((juce::uint64) g.lengthSamples); mix ((juce::uint64) (g.barIn * 100003 + g.barOut));
                mix ((juce::uint64) matching.statusOf (g.id).state);
            }
        }
        return h == 0 ? 1 : h;
    }

    /** A take's fingerprint, fetched from the take matching at most once while there is work (it is let go of when the work is done, so the
        take matching can free the ones it does not need). Null: not to be had now ('budget' spent, or not ready). */
    std::shared_ptr<const takematch::Fingerprint> fingerprint (const juce::Uuid& takeId, int& budget, bool& spent)
    {
        if (auto it = fetched.find (takeId); it != fetched.end()) return it->second;
        if (budget <= 0) { spent = true; return nullptr; }
        --budget;
        auto fp = matching.fingerprintFor (takeId);
        if (fp != nullptr) fetched[takeId] = fp;
        return fp;
    }

    void rebuild()
    {
        using State2 = TakeMatchService::State;
        more = false;
        int budget = engine.isPlaying() ? 0 : kFetchesATick;        // (nothing is fetched while it plays: a fingerprint may be read back from the disc)
        const bool noBars = ! includeNoBars || includeNoBars();
        std::map<juce::Uuid, TakeParts> next; std::map<juce::Uuid, State> nextStates;
        std::set<juce::String> wanted;                                // the searches on the queue that are still wanted
        for (auto& w : project.takeWindows)
        {
            auto* e = project.findEdit (w->targetEdit);
            if (e == nullptr) continue;
            const auto pieces = piecesOf (*e, *w);
            if (pieces.empty()) continue;
            auto& out = next[w->id]; auto& st = nextStates[w->id]; st.pieces = (int) pieces.size();
            for (auto& p : pieces) out[p.take].push_back ({ p.in, p.out, false });      // the stretch itself, on its own take: no search needed
            if (! w->takeMatching)
            {
                st.waiting = (int) w->groups.size();
                if (asked.insert (w->id).second && wantMatching) wantMatching (w->id);      // (once: switched off again by hand, it stays off)
                for (auto& kv : out) tidy (kv.second);
                continue;
            }
            for (auto& p : pieces)
            {
                if (p.out - p.in < kShortest) continue;
                const auto* src = w->findGroup (p.take);
                if (src == nullptr || src->lengthSamples <= 0) continue;
                const auto pkey = p.take.toString() + "|" + juce::String (juce::roundToInt (p.in * 1000.0)) + "|" + juce::String (juce::roundToInt (p.out * 1000.0))
                                  + "|" + juce::String (src->lengthSamples) + "|" + juce::String (src->barIn) + "-" + juce::String (src->barOut);
                auto info = infos.find (pkey);
                if (info == infos.end())
                {
                    const auto s = matching.statusOf (p.take).state;
                    if (s == State2::NoAudio || s == State2::Failed) continue;
                    if (s != State2::Ready) { ++st.waiting; continue; }
                    bool spent = false;
                    auto fp = fingerprint (p.take, budget, spent);
                    if (fp == nullptr) { if (spent) more = true; else ++st.waiting; continue; }
                    Info i;
                    i.cut = std::make_shared<const takeversions::Passage> (takeversions::passageOf (*fp, p.in, p.out));
                    i.usable = ! i.cut->part.empty() && ! takematch::mostlySilent (i.cut->part, 0, i.cut->part.frames());
                    if (src->barIn > 0 && src->lengthSeconds() > 0.0)
                        if (const auto map = takematch::barMapOf (*fp, src->barIn, src->barOut, src->lengthSeconds()); map.valid())
                        { i.barLo = map.barAt (p.in); i.barHi = juce::jmax (i.barLo, map.barAt (juce::jmax (p.in, p.out - 0.01))); }
                    if (infos.size() > 4000) infos.clear();
                    info = infos.emplace (pkey, std::move (i)).first;
                }
                const Info inf = info->second;                        // (a copy: infos may be emptied above, on a later stretch)
                if (! inf.usable) continue;
                for (auto& g : w->groups)
                {
                    if (g.lengthSamples <= 0) continue;
                    bool endToEnd = inf.barLo <= 0, barsAgree = false;
                    if (inf.barLo > 0 && g.id != p.take)
                    {
                        if (g.barIn <= 0) { if (! noBars) continue; endToEnd = true; }
                        else if (! takematch::BarMap { g.barIn, juce::jmax (g.barIn, g.barOut), 0.0, 1.0 }.hasAny (inf.barLo, inf.barHi)) continue;
                        else barsAgree = g.barIn <= inf.barLo && juce::jmax (g.barIn, g.barOut) >= inf.barHi;      // 4.2.12: it has all of them - the search has leeway
                    }
                    const auto key = pkey + "|" + g.id.toString() + "|" + juce::String (g.lengthSamples) + "|" + juce::String (g.barIn) + "-" + juce::String (g.barOut) + (endToEnd ? "|e" : "|b");
                    {
                        const juce::ScopedLock sl (lock);
                        if (auto c = cache.find (key); c != cache.end()) { for (auto& part : c->second) out[g.id].push_back (part); continue; }
                        if (queuedKeys.count (key) > 0) { ++st.searching; wanted.insert (key); continue; }
                    }
                    const auto s = matching.statusOf (g.id).state;
                    if (s == State2::NoAudio || s == State2::Failed) continue;
                    if (s != State2::Ready) { ++st.waiting; continue; }
                    bool spent = false;
                    auto fp = fingerprint (g.id, budget, spent);
                    if (fp == nullptr) { if (spent) { more = true; ++st.searching; } else ++st.waiting; continue; }
                    Job j;
                    j.key = key; j.cut = inf.cut; j.take = fp; j.endToEnd = endToEnd; j.barLo = inf.barLo; j.barHi = inf.barHi; j.gBarIn = g.barIn; j.gBarOut = g.barOut;
                    j.isSource = g.id == p.take; j.srcIn = p.in; j.srcOut = p.out; j.length = g.lengthSeconds();
                    j.barsAgree = barsAgree;
                    if (! endToEnd && ! j.isSource && g.barIn > 0)       // (searched round its bars: a miss there is worth a line in the log)
                        j.what = "bars " + juce::String (inf.barLo) + " - " + juce::String (inf.barHi) + " of take " + juce::String (src->number)
                                 + " (" + juce::String (p.out - p.in, 1) + " s, from " + juce::String (p.in, 1) + " s) in take " + juce::String (g.number)
                                 + " (bars " + juce::String (g.barIn) + " - " + juce::String (juce::jmax (g.barIn, g.barOut)) + ")";
                    {
                        const juce::ScopedLock sl (lock);
                        j.generation = generation;
                        queue.push_back (std::move (j)); queuedKeys.insert (key);
                    }
                    wanted.insert (key);
                    ++st.searching;
                }
            }
            for (auto& kv : out) tidy (kv.second);
        }
        bool idle = ! more;
        {
            const juce::ScopedLock sl (lock);
            // a search for a stretch that is no longer in the edit (the piece was trimmed, moved in its take or deleted) is not made
            for (auto it = queue.begin(); it != queue.end();)
                if (wanted.count (it->key) == 0) { queuedKeys.erase (it->key); it = queue.erase (it); } else ++it;
            idle = idle && queue.empty() && queuedKeys.empty();
            if (! queue.empty()) wake.signal();
        }
        if (idle) fetched.clear();                                    // (the work is done: the fingerprints are the take matching's again)
        if (next != results) { results = std::move (next); ++shownGen; }
        states = std::move (nextStates);
    }

    /** 4.2.12: one line in the log for a search round a take's bars that did not find the stretch by the usual limits - what it did instead and
        how near the likeliest place was (0 = the same music; see VersionSearch.h for the limits) - so that the limits can be set from real
        sessions. The finder's own thread; at most kLogLines lines a run of the program. */
    void logSearch (const Job& job, const takeversions::Found& f)
    {
        using How = takeversions::Found::How;
        if (logged >= kLogLines) return;
        const auto secs = [] (double s) { return juce::String (s, 1) + " s"; };
        const auto likeliest = f.nearestCost < 0.0 ? juce::String ("no place at all")
                                               : "difference " + juce::String (f.nearestCost, 3) + " at " + secs (f.nearestAt) + ", tempo x" + juce::String (f.nearestStretch, 2);
        const auto span = secs (f.from) + " to " + secs (f.to);
        juce::String line = "Used overlay: " + job.what + ": ";
        if (f.how == How::withLeeway)     line << "found with the bars' leeway - " << likeliest << " (usual limit " << juce::String (takematch::kVersionCost, 2) << ", with bars " << juce::String (takeversions::kBarsCost, 2) << ")";
        else if (f.how == How::elsewhere) line << "found at " << secs (f.sure.empty() ? 0.0 : f.sure.front().start) << ", not where its bars should be (" << span << "; the likeliest there: " << likeliest << ")";
        else if (f.how == How::nearest)   line << "shown as possible - " << likeliest << " (sure up to " << juce::String (takeversions::kBarsCost, 2) << ", possible up to " << juce::String (takeversions::kBarsNearestCost, 2) << ")";
        else                              line << "not found in " << span << " - the likeliest: " << likeliest
                                               << (job.barsAgree ? juce::String() : " (the take has only some of these bars: the usual limit " + juce::String (takematch::kVersionCost, 2) + ")");
        if (++logged == kLogLines) line << "  [no more of these lines are written in this run]";
        juce::Logger::writeToLog (line);
    }
    void run() override
    {
        td::crashreport::nameThisThread (getThreadName());
        while (! threadShouldExit())
        {
            if (recHeld.load() || engine.isRecording() || engine.isPlaying() || pause.load()) { wake.wait (150); continue; }
            Job job; bool have = false;
            {
                const juce::ScopedLock sl (lock);
                if (! queue.empty()) { job = std::move (queue.front()); queue.pop_front(); have = true; }
            }
            if (! have) { wake.wait (1000); continue; }
            std::vector<Part> parts;
            if (job.cut != nullptr && job.take != nullptr && ! job.take->empty())
            {
                const auto found = takeversions::searchTake (*job.cut, *job.take, job.endToEnd, job.barLo, job.barHi, job.gBarIn, job.gBarOut, job.isSource, job.srcIn, job.srcOut,
                                                             job.barsAgree, job.what.isNotEmpty());
                if (job.what.isNotEmpty() && found.how != takeversions::Found::How::asEver) logSearch (job, found);
                auto add = [&] (const takematch::Version& v, bool possible)
                {
                    const double a = juce::jlimit (0.0, job.length, v.start), b = juce::jlimit (a, job.length, v.end);
                    if (b > a) parts.push_back ({ a, b, possible });
                };
                for (auto& v : found.sure) add (v, false);
                for (auto& v : found.maybe) add (v, true);
            }
            {
                const juce::ScopedLock sl (lock);
                queuedKeys.erase (job.key);
                if (job.generation == generation)
                {
                    if (cache.size() > 30000) cache.clear();           // (a bound; what is still wanted is searched for again)
                    cache[job.key] = std::move (parts);
                }
            }
            doneCount.fetch_add (1);
        }
    }

    Project& project;
    AudioEngine& engine;
    TakeMatchService& matching;
    // ---- message thread
    std::map<juce::Uuid, TakeParts> results;
    std::map<juce::Uuid, State> states;
    std::map<juce::String, Info> infos;                               // the stretches made ready, by their key
    std::map<juce::Uuid, std::shared_ptr<const takematch::Fingerprint>> fetched;      // held only while there is work
    std::set<juce::Uuid> asked;                                       // the take windows whose take matching was switched on by the overlay
    juce::uint64 signature = 0; int seenDone = 0, shownGen = 0; bool more = false;
    juce::uint32 lastBusyMs = 0;
    // ---- both threads
    mutable juce::CriticalSection lock;
    std::deque<Job> queue;                                            // (under 'lock')
    std::set<juce::String> queuedKeys;                                // (under 'lock') on the queue or being searched
    std::map<juce::String, std::vector<Part>> cache;                  // (under 'lock') what each search found
    int generation = 0;                                               // (under 'lock') counts the projects
    std::atomic<int> doneCount { 0 };
    int logged = 0;                                                   // (the finder's thread only) lines written to the log
    std::atomic<bool> recHeld { false }, pause { false };
    juce::WaitableEvent wake;
};
} // namespace td::usedparts
