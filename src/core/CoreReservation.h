#pragma once
#include <juce_core/juce_core.h>
#include <atomic>
#include <memory>
#include <vector>

namespace td
{
/** Reserved CPU cores ("ring-fencing", in the spirit of Pyramix MassCore, but done the way Windows allows a normal program to do it).

    What it does (Windows 10 and later, through "CPU sets"):
      - the audio engine's threads with a deadline every block (the driver's audio callback and the mixer helpers) are placed on the reserved cores only;
        the disk writer and the playback reader, which work seconds ahead, run on the other cores at high priority, out of their way;
      - everything else in Fermata (windows, plug-in scanning, exports ...) is kept on the other cores;
      - optionally, the other programs on the PC are asked to stay off the reserved cores as well (what Process Lasso does);
      - the audio callback joins the Windows "Pro Audio" scheduling class (MMCSS), and Fermata is told not to be throttled for power saving.

    What it cannot do: Windows kernel work (DPCs and interrupts from drivers such as network, USB, graphics, Wi-Fi) runs on whichever core the driver's interrupt was sent to, whatever any program asks.
    That is why the cores are chosen by measurement (quietest first), and why the cores that handle the most interrupts are best left to Windows.

    The planning (which cores are the audio cores, which the rest) is plain code and is tested everywhere; the Windows calls are in CoreReservation.cpp. On other systems nothing is changed. */

/** One physical core and the logical processors (hyper-threads) that belong to it. */
struct CpuCore
{
    int number = 0;                    // 0, 1, 2 ... in the order Windows lists them
    std::vector<int> logical;          // the logical processor numbers on this core (one, or two with hyper-threading)
    int efficiency = 0;                // Windows' efficiency class: on a CPU with big and small cores the big ones have the higher number
};

struct CoreReservationSettings
{
    bool enabled = false;
    bool keepOthersOff = false;        // also ask the other programs to stay off the reserved cores
    std::vector<int> reserved;         // physical core numbers
    /** 4.2.18 (asked for on 15 December 2026: "why dont we ONLY reserve the CPU cores for recording when in Rec mode?" - "Or, when any track is
        armed makes more sense"): WHEN the cores are kept. kAlways: all the time, as it was. kArmed: only while a track is armed (live input is
        running through the engine) or a take records. kRecMode: only while Rec mode is on (a take cannot start without it) or a take records.
        The rest of the time nothing is kept: the cores "stand by", and the fix tools, bounces and exports have every core of the PC - with
        48 tracks to mend, the half of the machine kept for an engine that is only playing back was simply idle. Who says when: the program
        (CoreReservation::setNeeded, from AppContext::updateCoreHold); coresNeededNow is the rule.
        4.2.20 (15 December 2026: "Yes, pre should hold the cores"): and, with either of the two, while Pre is on - it keeps the last seconds
        of every input ahead of a take, so what a take begins with was captured before anything was armed or Rec switched on. */
    enum When { kAlways = 0, kArmed = 1, kRecMode = 2 };
    int when = kAlways;
    /** 4.10.0 (asked for on 30 December 2026, after dropouts while Noise mode played with every processor of the PC on its pictures: "the
        priority is keeping the stereo monitoring feed clean, so it must have the resources it needs not to drop out ... Then I need the rest
        of the resources spent on processing the visuals" - "design the hierarchy for the role being used"): THE ROLES. What the program is
        doing decides who has which cores (CoreRole, coreRoleNow):
          recording - a track is armed / Rec mode is on (as 'when' says), Pre is on, or a take records: the cores are the audio's, and
                      Fermata's own background work (pictures, mends, exports) has 'workRecording' percent of the others;
          playing   - anything plays and nothing of the above: the cores are the audio's when 'whilePlaying' is ticked, and the background
                      work has 'workPlaying' percent of the others;
          working   - neither: nothing is kept (unless 'when' is kAlways), and the background work has every processor less one.
        The shares are of the processors that are not the audio's, and count only while the cores are in force. */
    bool whilePlaying = true;
    int workPlaying = 100, workRecording = 50;                // percent (kWorkLeast .. 100)
    static constexpr int kWorkLeast = 10;

    juce::String reservedText() const;                       // "2,3"
    void setReservedText (const juce::String& text);
    bool operator== (const CoreReservationSettings& o) const
    {
        return enabled == o.enabled && keepOthersOff == o.keepOthersOff && reserved == o.reserved && when == o.when
            && whilePlaying == o.whilePlaying && workPlaying == o.workPlaying && workRecording == o.workRecording;
    }
};
/** 4.2.18: whether the audio engine needs its cores now, for the 'when' that is chosen - and why (4.2.20), so that a fix tool with fewer cores can
    say what holds them. A take that records always needs them: whatever has been disarmed or switched off since it began, the cores are never
    given away under it. 4.2.20: Pre (the seconds kept ahead of a take) needs them too. */
enum class CoresWhy { none = 0, always, recording, armed, recMode, pre, playing, held };
/** 4.10.0: 'playing' - something plays (and for a few seconds after it stops: the caller's business); 'whilePlaying' - the setting. A reason
    to do with recording always comes before it. */
inline CoresWhy coresNeededWhy (int when, bool anyTrackArmed, bool recMode, bool recording, bool pre, bool playing = false, bool whilePlaying = false) noexcept
{
    if (when != CoreReservationSettings::kArmed && when != CoreReservationSettings::kRecMode) return CoresWhy::always;
    if (recording) return CoresWhy::recording;
    if (when == CoreReservationSettings::kArmed && anyTrackArmed) return CoresWhy::armed;
    if (when == CoreReservationSettings::kRecMode && recMode) return CoresWhy::recMode;
    if (pre) return CoresWhy::pre;
    return playing && whilePlaying ? CoresWhy::playing : CoresWhy::none;
}
/** 4.10.0: what the program is doing, for the cores (CoreReservationSettings: the roles). Recording comes first: a take that records, a
    track that is armed (Rec mode instead, when that is what 'when' goes by), Pre. Then playing. Else working. */
enum class CoreRole { working = 0, playing = 1, recording = 2 };
inline CoreRole coreRoleNow (int when, bool anyTrackArmed, bool recMode, bool recording, bool pre, bool playing) noexcept
{
    if (recording || pre) return CoreRole::recording;
    if (when == CoreReservationSettings::kRecMode ? recMode : anyTrackArmed) return CoreRole::recording;
    return playing ? CoreRole::playing : CoreRole::working;
}
/** 4.11.0 (asked for on 31 December 2026: "a way to switch them" - "to force it into record CPU profile"): A ROLE HELD by hand, in the CPU
    cores monitor - 'held' is a CoreRole's number, or kHoldNone for the automatic choice. The held role is the program's role whatever it
    is doing - except that recording is never taken away: a take that records, an armed track, Pre keep the recording role whatever is held.
    Held recording or playing keeps the audio's cores (CoresWhy::held); held working gives them back (unless they are kept all the time). */
constexpr int kHoldNone = -1;
inline CoreRole coreRoleHeld (CoreRole natural, int held) noexcept
{
    return natural == CoreRole::recording || held < 0 || held > 2 ? natural : (CoreRole) held;
}
inline CoresWhy coresWhyHeld (CoresWhy natural, CoreRole naturalRole, int held) noexcept
{
    if (naturalRole == CoreRole::recording || held < 0 || held > 2 || natural == CoresWhy::always) return natural;
    return held == (int) CoreRole::working ? CoresWhy::none : CoresWhy::held;
}
/** The share (percent) of the processors that are not the audio's which Fermata's own background work may use in a role - 100 unless the
    cores are in force. */
inline int coreWorkShare (const CoreReservationSettings& s, CoreRole role, bool inForce) noexcept
{
    if (! inForce) return 100;
    const int v = role == CoreRole::recording ? s.workRecording : role == CoreRole::playing ? s.workPlaying : 100;
    return v < CoreReservationSettings::kWorkLeast ? CoreReservationSettings::kWorkLeast : v > 100 ? 100 : v;
}
inline bool coresNeededNow (int when, bool anyTrackArmed, bool recMode, bool recording, bool pre = false) noexcept
{
    return coresNeededWhy (when, anyTrackArmed, recMode, recording, pre) != CoresWhy::none;
}
/** 4.2.18: whether a reservation with a valid plan is in force (true) or standing by (false): kAlways is always in force. */
inline bool coresInForce (int when, bool needed) noexcept { return when == CoreReservationSettings::kAlways || needed; }

/** Which logical processors are for the audio, which for the rest. */
struct CorePlan
{
    bool valid = false;
    juce::String problem;              // why it is not valid, in words the user can act on
    juce::String warning;              // valid, but worth saying
    std::vector<int> audioCores, generalCores;          // physical core numbers
    std::vector<int> audioLogical, generalLogical;      // logical processor numbers
};

/** 'limitFastCores' (3.13.0): on a CPU with big (fast) and small (slow) cores, at most half of the big ones are kept for the audio - the others are left
    to Windows, the rest of Fermata and the other programs, whatever is ticked (a laptop CPU with two fast cores keeps one of them for the audio). Without
    this, a laptop with two fast cores had both taken away from everything else, which made the whole PC painfully slow. 'false' only to work out what
    an older version did (to set its programs free again: see CoreReservation::releaseLeftovers). */
CorePlan makeCorePlan (const std::vector<CpuCore>& cores, const CoreReservationSettings& s, bool limitFastCores = true);

/** True when the cores are not all alike (big and small cores: Intel 12th generation and later, Core Ultra). */
bool isHybridCpu (const std::vector<CpuCore>& cores);
/** How many of a hybrid CPU's big cores may be kept for the audio: half of them, rounded down (2 -> 1, 4 -> 2, 6 -> 3). Every core, when the CPU is not hybrid. */
int maxFastCoresForAudio (const std::vector<CpuCore>& cores);

/** The 'count' quietest physical cores, from the busy-ness (percent of time in interrupts and DPCs) of each logical processor. A core is as noisy as its noisiest thread; ties go to the higher core number
    (Windows tends to put its own work on the low numbers). */
std::vector<int> pickQuietCores (const std::vector<CpuCore>& cores, const std::vector<double>& loadOfLogical, int count);
/** (3.13.0) On a hybrid CPU it picks big cores only, and no more than maxFastCoresForAudio (so a laptop with two big cores gets one): fewer than 'count'
    is then the right answer, as the small cores are too slow for the audio. */
/** How many cores are sensible to reserve on a PC with this many physical cores. */
int suggestedReserveCount (int physicalCores);

class CoreReservation
{
public:
    static CoreReservation& get() noexcept;

    /** True on Windows 10 or later (CPU sets are available); false elsewhere. */
    bool supported() const noexcept;
    /** The physical cores of this PC (empty if not supported). */
    const std::vector<CpuCore>& cores() const noexcept;

    /** Message thread. Puts the settings into effect (or takes them away again when not enabled). Safe to call again with new settings. */
    void configure (const CoreReservationSettings&);
    bool active() const noexcept { return isActive.load(); }
    /** 4.2.18. Message thread. Tells the reservation whether the engine needs its cores now (coresNeededNow). With settings().when other than
        kAlways the cores are kept only while this is true: turning true puts them into force at once (the audio threads move at their next
        block, everything else leaves the cores), turning false gives every core back to the whole program (and, when they were kept off, to
        the other programs). True until the program says otherwise. Returns true when what is in force changed. */
    bool setNeeded (bool needed, CoresWhy why = CoresWhy::none);
    bool needed() const noexcept { return isNeeded.load(); }
    /** 4.2.20: why they are needed now, as the program last said (setNeeded) - for the line that tells a fix tool what holds the cores it has not got. */
    CoresWhy why() const noexcept { return (CoresWhy) whyNow.load (std::memory_order_relaxed); }
    /** 4.2.18: switched on, with cores that can be kept, but not in force now because nothing needs them (see setNeeded). */
    bool standingBy() const noexcept { return isStandby.load(); }
    /** 4.2.18: how many logical processors are kept when the reservation is in force (0: it is off, or cannot be put into force) - in force or
        standing by. For the lines that say how many cores the offline work has. */
    int plannedLogicalProcessors() const noexcept { return plannedLogicalCount.load (std::memory_order_relaxed); }
    /** 4.2.18: settings().when, for a caller that asks ten times a second (no copy of the settings). */
    int when() const noexcept { return whenNow.load (std::memory_order_relaxed); }
    /** A sentence for the user: what is in force now, or why nothing is. */
    juce::String statusText() const;
    /** 4.10.0. Message thread: the role the program is in now (AppContext::updateCoreHold says so ten times a second). It decides how much of
        the PC Fermata's own background work may take (workSharePercent - read by workers::threadsFor from any thread). */
    void setRole (CoreRole) noexcept;
    CoreRole role() const noexcept { return (CoreRole) roleNow.load (std::memory_order_relaxed); }
    int workSharePercent() const noexcept { return workShare.load (std::memory_order_relaxed); }
    /** 4.10.0. Message thread (the CPU cores window, a few times a second): how busy each logical processor has been since the last call,
        in percent - everything that ran on it, Fermata or not. Empty the first time, and where it cannot be measured. */
    std::vector<double> processorBusy();
    /** 4.10.0: the cores of the plan as it stands (in force or standing by): the audio's, physical core numbers. Message thread. */
    std::vector<int> plannedAudioCores() const;

    /** The top of the audio callback (and of a mixer helper's work). Cheap (one atomic read) unless the settings have just changed, or it is the first
        block on this thread: then the thread is moved to the reserved cores (when any) and joins Windows' "Pro Audio" scheduling class (always: a helper
        that is not in it can be pre-empted by any busy program while the audio thread waits for it). */
    void audioThreadCheck() noexcept;
    /** How many logical processors are reserved for the audio right now (0 = none: the reservation is off or not in force). Any thread. */
    int reservedLogicalProcessors() const noexcept { return audioLogicalCount.load (std::memory_order_relaxed); }
    /** A thread of the audio engine that is not the callback (a mixer helper). Call after it has started; unregister before it is deleted. */
    void registerAudioThread (juce::Thread::ThreadID id);
    void unregisterAudioThread (juce::Thread::ThreadID id);

    /** Blocking (sample time in milliseconds, e.g. 3000): the percent of time each logical processor spent in interrupts and DPCs. Empty if it cannot be measured. Call from a background thread. */
    std::vector<double> measureInterruptLoad (int milliseconds) const;

    /** Puts everything back as it was (the programs that were moved, this program's own settings). Called when Fermata closes. */
    void shutdown();

    /** (3.13.0) Call once at start-up, before configure(). A Fermata that crashed or was ended from the Task Manager while it kept the other programs
        off its cores could not set them free again, and Windows does not do it either: they stayed on the remaining cores until they were restarted.
        This sets them free: the programs that still have exactly the cores a Fermata gave them (written down in "cpu-fence.txt" while it runs, and -
        for versions before 3.13.0, which did not write it down - the cores the saved settings would have given them). Returns how many were set free. */
    int releaseLeftovers (const CoreReservationSettings& saved);

    /** True on a PC with a battery (a laptop). */
    static bool isLaptop() noexcept;
    /** "12 cores (2 big, 10 small), laptop, on battery" - for the log. */
    juce::String describeMachine() const;

    /** The calling thread's disk and CPU work gets Windows' "background" priority (the copy to the second recording drive), so the main drive's
        writes always come first. Does nothing on other systems. */
    static void makeThisThreadBackground() noexcept;
    /** 4.2.18: the calling thread runs a step below normal from now on (Windows: THREAD_PRIORITY_BELOW_NORMAL) - a helper thread of heavy
        offline work (workers::forEach, the ReHarmoniSer's parallelFor), which may have every core of the PC: whatever else wants one gets it
        first. Its disk and memory priority are untouched (unlike makeThisThreadBackground). Does nothing on other systems. */
    static void lowerThisThread() noexcept;
    /** 3.53.0: asks Windows not to go to sleep and not to switch the screen off (on = true), or lets it again (false). Asked for while a take
        records: an ASIO driver does not keep Windows awake by itself, so a long take that nobody touched the mouse during could end with the
        computer asleep. ALWAYS from the same thread (the message thread): Windows keeps the request with the thread that made it. Does nothing
        when it is already as asked, and nothing on other systems. Returns true when the request changed. */
    static bool keepAwake (bool on) noexcept;

private:
    CoreReservation();
    ~CoreReservation();
    struct Impl;
    std::unique_ptr<Impl> impl;
    std::atomic<bool> isActive { false }, isNeeded { true }, isStandby { false };
    std::atomic<int> audioLogicalCount { 0 }, plannedLogicalCount { 0 }, whenNow { 0 }, whyNow { 0 };
    std::atomic<int> roleNow { 0 }, workShare { 100 };          // 4.10.0
    void refreshShare() noexcept;
};
/** What the PC and Fermata were doing with the processor over a stretch of time (3.13.0, for the stall watch and the timing lines): take a snapshot
    before and after, and describe the difference. Windows only; elsewhere the snapshots are empty and the description is too. */
struct SystemLoad
{
    struct Snapshot
    {
        bool ok = false;
        double atMs = 0.0;                                  // juce::Time::getMillisecondCounterHiRes
        unsigned long long pcIdle = 0, pcTotal = 0;         // the whole PC, all cores together (100 ns units)
        unsigned long long process = 0;                     // Fermata, all its threads
        unsigned long long mainThread = 0;                  // Fermata's main (message) thread
        std::vector<std::pair<unsigned long, unsigned long long>> threads;   // (take (true) only) each of Fermata's threads: its id and its working time
    };
    /** Call once on the message thread, so that its working time can be read from other threads. */
    static void rememberMessageThread();
    /** Any thread. 'withThreads' (3.15.0, the timing lines): also each of Fermata's threads, so describe() can name the busiest. */
    static Snapshot take (bool withThreads = false);
    /** "main thread working 95% of it, Fermata using 1.2 cores, whole PC 88% busy, on battery", plus a few words on what that means. Empty if unknown.
        When both snapshots have the threads (3.15.0): the main thread's share too, and the busiest threads by name ("busiest: Mixer helper 2 98%,
        main thread 12%") - every thread using a tenth of a core or more, at most four. */
    static juce::String describe (const Snapshot& before, const Snapshot& after, bool forStall);
    /** "on battery" / "on mains" (+ ", battery saver on"); empty on a desktop or when unknown. */
    static juce::String powerText();
    /** (3.17.0) The busiest of Fermata's threads between two snapshots taken with threads: its id (0 if none) and its share of one core (percent). */
    static unsigned long busiestThread (const Snapshot& before, const Snapshot& after, double& percentOfCore);
};
} // namespace td
