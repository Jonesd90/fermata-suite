#pragma once
#include "Common.h"
#include "LowCut.h"
#include "Surround.h"
#include "Immersive.h"
#include "HostTransport.h"
#include <algorithm>

namespace td
{
/** A processor placed in an insert slot (the VST3 wrapper implements this). */
class InsertProcessor
{
public:
    virtual ~InsertProcessor() = default;
    /** layout: the channels it is given - 1 mono, 2 stereo, or a surround bus's format (BusFormat, 3.39.0: a plug-in on a 9.1.6 bus is told so;
        Surround.h has the channel order). */
    virtual void prepare (double sampleRate, int maxBlock, int layout) = 0;
    virtual void process (juce::AudioBuffer<float>&) = 0;   // audio thread
    virtual juce::String getName() const = 0;
    /** How many samples later this processor's output comes than its input (look-ahead, linear-phase filters ...). Valid after prepare(). */
    virtual int          getLatencySamples() const          { return 0; }
    virtual juce::String getDescription() const  { return {}; }       // for saving
    virtual juce::String getStateBase64() const  { return {}; }       // for saving
    /** For the automatic saves: the last state fetched, when nothing says the plug-in has changed since (it reported no parameter change,
        its window is closed, and it is less than a minute old); otherwise a fresh one. Asking a big plug-in (a convolution reverb) for its whole
        state can take a noticeable moment, and the automatic save asked every one of them every few seconds. */
    virtual juce::String getStateBase64Quick() const { return getStateBase64(); }

    // Automatable parameters (normalised 0..1). setParamNorm may be called from the audio thread (inside the slot's try-lock).
    virtual int          numParams() const                  { return 0; }
    virtual juce::String paramName (int) const              { return {}; }
    virtual bool         paramAutomatable (int) const       { return false; }
    virtual float        getParamNorm (int) const           { return 0.0f; }
    virtual void         setParamNorm (int, float)          {}
    /** How many positions the parameter has when it is a switch or a selector (2 = on / off, as a bypass; 3, 4 ... = a list): its normalised values are then
        0, 1 / (n - 1) ... 1 and nothing between. 0 = a smooth control (also one with more than 100 steps, which no one can tell from smooth). */
    virtual int          paramSteps (int) const             { return 0; }
    /** The plug-in's own words for a normalised value ("Off", "Bypassed", "Peak"), for the automation lanes; empty if it has none. */
    virtual juce::String paramText (int, float) const       { return {}; }
    /** 3.39.0: the layout the plug-in is really running in, when it is not simply what prepare asked for ("stereo in, 9.1.6 out"; "stereo only: L and R
        of the 9.1.6 bus"); empty when it is. For the slot's tooltip. Message thread. */
    virtual juce::String layoutNote() const                  { return {}; }
    /** 3.39.0: an offline render (a bounce): the plug-in may take its time (most do more when told). Called before prepare. */
    virtual void setNonRealtime (bool)                       {}

    // ---- 4.9.0: the KEY (a plug-in's side-chain input) - for the plug-ins on an immersive mix's encoder bus, which the Dolby Atmos file
    // gets as copies on every bed channel and object (AudioEngine: "the print"). A compressor or limiter set to its external side chain
    // then acts on what it is given by what the WHOLE MIX does - in the file as on the bus.
    /** Before prepare: the plug-in is asked for its side-chain input (when it has one). From then on process() feeds that input what the
        plug-in is given itself - so "side chain: external" on the bus acts as "internal" would - and processKeyed feeds it the key. */
    virtual void setKeyed (bool)                             {}
    /** After prepare: it has a side-chain input and it is fed. */
    virtual bool hasKey() const                              { return false; }
    /** Audio thread (an offline render only): as process, with 'key' on the side-chain input in place of the buffer's own sound. The key has
        the channels the buffer has, in the same layout. A processor without a key simply processes. */
    virtual void processKeyed (juce::AudioBuffer<float>& b, const juce::AudioBuffer<float>&) { process (b); }
    /** After prepare: whether channel c of the layout it was prepared for goes through the plug-in (false: that channel passes it by - a
        stereo-only plug-in on a 7.1.4 bus works on L and R alone). */
    virtual bool processesChannel (int) const                { return true; }
};

/** A fixed delay for a block of channels: used to line up the paths of the mixer when plug-ins delay some of them (delay compensation).
    Made (init) on the message thread when the plan is built; run() on the audio thread never allocates. */
struct PathDelay
{
    int len = 0, ch = 0, pos = 0;
    std::vector<float> data;
    void init (int samples, int channels)
    {
        len = juce::jlimit (0, 1 << 20, samples); ch = channels; pos = 0;
        data.assign ((size_t) len * (size_t) juce::jmax (0, ch), 0.0f);
    }
    void clear() noexcept { std::fill (data.begin(), data.end(), 0.0f); pos = 0; }
    void run (float* const* chans, int numCh, int n) noexcept
    {
        if (len <= 0) return;
        const int nc = juce::jmin (numCh, ch);
        for (int c = 0; c < nc; ++c)
        {
            float* d = data.data() + (size_t) c * (size_t) len;
            float* x = chans[c];
            int p = pos;
            for (int i = 0; i < n; ++i)
            {
                const float o = d[p]; d[p] = x[i]; x[i] = o;
                if (++p == len) p = 0;
            }
        }
        pos = (pos + n) % len;
    }
};

/** 3.81.1: what a plug-in did over a stretch of an offline render, counted by its slot (InsertSlot::countRender). Of the first two channels
    handed to it. Bouncer::render writes it into the log, and compares the start of a render with the same start run again (see there). */
struct RenderSums
{
    juce::int64 samples = 0, firstIn = -1, firstOut = -1;     // how much was counted; where sound (over -80 dB) first went in and first came out (-1: never)
    float peakIn = 0.0f, peakOut = 0.0f;
    double inSq = 0.0, outSq = 0.0, diffSq = 0.0;             // the energy that went in, that came out, and of the difference between the two
    static constexpr int kSlices = 80;                        // the last two second by second (a block belongs to the second it starts in; all past the 80th in the last)
    double outSl[kSlices] = {}, diffSl[kSlices] = {};
    double inSl[kSlices] = {};                                // (3.83.0: and what went in, for the log's second-by-second lines)
};

/** 4.5.1 (asked for on 29 December 2026, of clicks while an edit plays: "Build the late block thing too"): what the plug-ins of one mixer cost
    in the block being worked on - the time of all of them, and the one that took longest. The engine gives each mixer its own, on whichever
    thread runs that mixer (currentSlotTiming), and only inside the audio device's callback: an offline render and a slot run elsewhere time
    nothing. Two readings of the clock per plug-in per block; nothing allocated, nothing locked. */
struct SlotTiming
{
    juce::int64 sumTicks = 0, worstTicks = 0;      // juce::Time::getHighResolutionTicks
    const void* worstSlot = nullptr;               // the InsertSlot, as an address to compare - never to be followed
    void clear() noexcept { sumTicks = 0; worstTicks = 0; worstSlot = nullptr; }
};
inline SlotTiming*& currentSlotTiming() noexcept
{
    thread_local SlotTiming* t = nullptr;
    return t;
}

/** One insert slot. The audio thread only ever try-locks, so loading a plugin can never block audio. The message thread's own locks give up after
    two seconds (a plug-in stuck inside its process call would otherwise hang the program along with the audio): set / take / reprepare then do
    nothing and say so. */
class InsertSlot
{
public:
    static constexpr int kLockWaitMs = 2000;

    /** Puts p in the slot (prepared first, outside the lock). False if the slot could not be locked in time: p is dropped and the slot is unchanged.
        (The last argument is no longer used: a plug-in is prepared for the slot's own layout - see setLayout.) */
    bool set (std::unique_ptr<InsertProcessor> p, double sr, int maxBlock, int = 2) { return setKeeping (p, sr, maxBlock); }

    /** As set(), but a plug-in the slot could not take stays in p (so the caller can put it back where it came from) instead of being dropped. */
    bool setKeeping (std::unique_ptr<InsertProcessor>& p, double sr, int maxBlock, int = 2)
    {
        if (p != nullptr)
        {
            p->setKeyed (keyed);                                      // (4.9.0: a slot of an encoder bus)
            p->prepare (sr, maxBlock, layoutCode);
        }
        const int lat = p != nullptr ? juce::jmax (0, p->getLatencySamples()) : 0;
        std::unique_ptr<InsertProcessor> old;
        {
            TimedLock tl (lock);
            if (! tl.locked) { stuck(); return false; }
            old = std::move (proc);
            proc = std::move (p);
            latency.store (lat, std::memory_order_relaxed);
            loadedHint.store (proc != nullptr, std::memory_order_relaxed);
            savedDescription.clear();
            savedState.clear(); savedName.clear();
            scratchSize (proc != nullptr ? maxBlock : 0);
        }
        // 'old' is destroyed here, outside the lock
        return true;
    }

    bool clear (double sr, int maxBlock, int = 2) { return set (nullptr, sr, maxBlock); }

    /** Message thread: takes the plug-in out of the slot (keeping all its settings) so it can be put in another slot. The slot is left empty.
        Null (and the slot unchanged) if it could not be locked in time. */
    std::unique_ptr<InsertProcessor> take()
    {
        std::unique_ptr<InsertProcessor> p;
        {
            TimedLock tl (lock);
            if (! tl.locked) { stuck(); return nullptr; }
            p = std::move (proc);
            proc = nullptr;
            loadedHint.store (false, std::memory_order_relaxed);
            savedDescription.clear(); savedState.clear(); savedName.clear();
            latency.store (0, std::memory_order_relaxed);
        }
        return p;
    }

    /** The audio device (sample rate / buffer size) changed. Audio simply bypasses this slot meanwhile. */
    void reprepare (double sr, int maxBlock, int = 2)
    {
        TimedLock tl (lock);
        if (! tl.locked) { stuck(); return; }
        if (proc != nullptr) { proc->prepare (sr, maxBlock, layoutCode); latency.store (juce::jmax (0, proc->getLatencySamples()), std::memory_order_relaxed); scratchSize (maxBlock); }
    }

    /** Message thread (3.39.0): the channels this slot's plug-in is given (see InsertProcessor::prepare): 2 = stereo, or the format of the surround
        bus it sits on (or sends into). A plug-in already in the slot is prepared again for the new layout. False if the slot could not be locked in
        time (the layout is not changed then). Project::applySlotLayouts keeps every slot's layout right. */
    bool setLayout (int code, double sr, int maxBlock)
    {
        if (code == layoutCode) return true;
        if (proc == nullptr) { layoutCode = code; return true; }      // (nothing to prepare: only the message thread changes 'proc')
        TimedLock tl (lock);
        if (! tl.locked) { stuck(); return false; }
        layoutCode = code;
        proc->prepare (sr, maxBlock, layoutCode);
        latency.store (juce::jmax (0, proc->getLatencySamples()), std::memory_order_relaxed);
        scratchSize (maxBlock);
        return true;
    }
    int layout() const noexcept { return layoutCode; }        // message thread
    /** Message thread (4.9.0): whether this slot's plug-in is asked for its side-chain input (InsertProcessor::setKeyed) - the slots of an
        immersive mix's encoder bus are (Project::applySlotLayouts). A plug-in already in the slot is prepared again. */
    bool setKeyed (bool on, double sr, int maxBlock)
    {
        if (on == keyed) return true;
        if (proc == nullptr) { keyed = on; return true; }
        TimedLock tl (lock);
        if (! tl.locked) { stuck(); return false; }
        keyed = on;
        proc->setKeyed (on);
        proc->prepare (sr, maxBlock, layoutCode);
        latency.store (juce::jmax (0, proc->getLatencySamples()), std::memory_order_relaxed);
        scratchSize (maxBlock);
        return true;
    }
    bool isKeyed() const noexcept { return keyed; }           // message thread

    /** Message thread: asks the plug-in again how late it is (some change it while they work). Only the message thread ever changes 'proc', so no lock is needed. */
    void refreshLatency() noexcept
    {
        if (auto* q = proc.get()) latency.store (juce::jmax (0, q->getLatencySamples()), std::memory_order_relaxed);
        else latency.store (0, std::memory_order_relaxed);
    }
    /** How many samples this slot delays the signal right now: 0 when empty or bypassed. */
    int latencySamples() const noexcept { return (loadedHint.load (std::memory_order_relaxed) && ! bypass.get()) ? latency.load (std::memory_order_relaxed) : 0; }

    /** Audio thread. A bypassed plug-in still hears the music: it is run on a copy of the block and the copy thrown away, so its reverb, its
        look-ahead and its meters stay in step and switching it back in is clean (it used to be left out altogether while bypassed, so the first
        moment after Bypass was switched off played whatever had been sitting in it: a burst of old reverb). */
    void process (juce::AudioBuffer<float>& b) noexcept
    {
        const juce::SpinLock::ScopedTryLockType sl (lock);
        if (! sl.isLocked() || proc == nullptr) return;
        struct Timed                                                     // 4.5.1: how long the plug-in takes over this block, when someone is counting
        {
            SlotTiming* const tm; const void* const slot; const juce::int64 t0;
            explicit Timed (const void* s) noexcept : tm (currentSlotTiming()), slot (s), t0 (tm != nullptr ? juce::Time::getHighResolutionTicks() : 0) {}
            ~Timed() noexcept
            {
                if (tm == nullptr) return;
                const auto d = juce::Time::getHighResolutionTicks() - t0;
                tm->sumTicks += d;
                if (d > tm->worstTicks) { tm->worstTicks = d; tm->worstSlot = slot; }
            }
        } const timed (this);
        currentSlotLatency() = posLat.load (std::memory_order_relaxed);      // (3.39.0: the plug-in's play head takes it off the transport position)
        if (! bypass.get())
        {
            if (count == nullptr) { proc->process (b); return; }
            countIn (b); proc->process (b); countOut (b);                // (3.81.1: only ever in a render's copy)
            return;
        }
        const int nc = juce::jmin (b.getNumChannels(), scratch.getNumChannels()), n = b.getNumSamples();
        if (nc < 1 || n > scratch.getNumSamples()) return;              // (no room: the plug-in misses this block, as before)
        for (int c = 0; c < nc; ++c) scratch.copyFrom (c, 0, b, c, 0, n);
        juce::AudioBuffer<float> view (scratch.getArrayOfWritePointers(), nc, n);
        proc->process (view);
    }

    /** Audio thread: moves one plug-in parameter (0..1). Skipped if the slot is busy being changed: false then (the caller tries again), true when the
        plug-in was given the value. */
    bool setParamNorm (int index, float v) noexcept
    {
        const juce::SpinLock::ScopedTryLockType sl (lock);
        if (! sl.isLocked() || proc == nullptr || index >= proc->numParams()) return false;
        proc->setParamNorm (index, v);
        return true;
    }

    /** Message thread only (like getProcessorUnsafe): it is the only thread that ever changes 'proc', so no lock is taken. (These used to take the
        lock, and the mixer window asked every slot its name three times a second: each time the audio thread's try-lock met it, the plug-in was
        skipped for a block and the sound went past it dry.) */
    bool isLoaded() const noexcept        { return proc != nullptr; }
    /** Lock-free hint for the audio thread: true if something is (or is about to be) loaded in this slot. */
    bool mightBeLoaded() const noexcept { return loadedHint.load (std::memory_order_relaxed); }
    juce::String getName() const { return proc != nullptr ? proc->getName() : juce::String(); }

    /** Message thread only. */
    InsertProcessor* getProcessorUnsafe() const noexcept { return proc.get(); }

    Flag bypass;
    /** How late (samples) the sound coming INTO this slot is, counted from the timeline, because of plug-ins before it on its way (delay
        compensation): written by the engine each time it builds its plan, read by the automation so a parameter move lands on the music drawn
        under it (see AutomationPlan). */
    std::atomic<int> autoLat { 0 };
    /** 3.39.0: the same without the spot-mic alignment: what the plug-in in this slot is told as its play position is the transport's less this
        (see currentSlotLatency). Written by the engine with autoLat. */
    std::atomic<int> posLat { 0 };
    juce::String savedDescription, savedState;   // kept when a plugin could not be re-created
    juce::String savedName;                      // its name, for the slot to show as "<name> (not loaded)" (message thread; cleared with the two above)
    /** 3.81.1: from now on this slot counts what its plug-in does (RenderSums). For a render's copy of the project only, before the render
        runs: the live slots never count (their 'count' stays null, which is all the audio thread looks at). */
    void countRender (int maxBlock, double sampleRate)
    {
        count = std::make_unique<RenderCount>();
        count->in.setSize (2, juce::jmax (1, maxBlock));
        count->sliceLen = juce::jmax ((juce::int64) 1, (juce::int64) std::llround (sampleRate));
    }
    juce::int64 countSliceLength() const noexcept { return count != nullptr ? count->sliceLen : 1; }
    bool isCounting() const noexcept { return count != nullptr; }
    /** The render's own thread, between blocks: what was counted since countRestart; the counting begun again; what was counted kept as "the
        start" (for renderStart). */
    RenderSums renderSums() const noexcept   { return count != nullptr ? count->now : RenderSums(); }
    RenderSums renderStart() const noexcept  { return count != nullptr ? count->start : RenderSums(); }
    void countRestart() noexcept             { if (count != nullptr) count->now = RenderSums(); }
    void countMarkStart() noexcept           { if (count != nullptr) count->start = count->now; }
    /** How many times a message-thread lock gave up because the audio thread never let go (a plug-in stuck in its process call). */
    static std::atomic<int>& stuckCount() noexcept { static std::atomic<int> n { 0 }; return n; }
private:
    /** The message thread's lock: waits up to kLockWaitMs for the audio thread's try-lock to let go. */
    struct TimedLock
    {
        explicit TimedLock (juce::SpinLock& l) : lk (l)
        {
            const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) kLockWaitMs;
            while (! (locked = lk.tryEnter()) && juce::Time::getMillisecondCounter() < until) juce::Thread::sleep (1);
        }
        ~TimedLock() { if (locked) lk.exit(); }
        juce::SpinLock& lk; bool locked = false;
    };
    void stuck() { stuckCount().fetch_add (1); juce::Logger::writeToLog ("A plug-in did not let go of its insert slot for " + juce::String (kLockWaitMs) + " ms (stuck in its process call?): the slot was left as it was"); }
    void scratchSize (int maxBlock) { if (maxBlock <= 0) scratch.setSize (0, 0); else if (scratch.getNumChannels() < kMaxBusChannels || scratch.getNumSamples() < maxBlock) scratch.setSize (kMaxBusChannels, maxBlock, false, false, true); }
    struct RenderCount { RenderSums now, start; juce::AudioBuffer<float> in; juce::int64 sliceLen = 48000; };
    std::unique_ptr<RenderCount> count;           // (3.81.1) null except in a render's copy: see countRender
    void countIn (const juce::AudioBuffer<float>& b) noexcept
    {
        auto& c = *count;
        const int nc = juce::jmin (2, b.getNumChannels()), n = juce::jmin (b.getNumSamples(), c.in.getNumSamples());
        double i2 = 0.0;
        for (int ch = 0; ch < nc; ++ch)
        {
            c.in.copyFrom (ch, 0, b, ch, 0, n);
            const float* x = b.getReadPointer (ch);
            for (int i = 0; i < n; ++i)
            {
                const float a = std::abs (x[i]);
                if (a > c.now.peakIn) c.now.peakIn = a;
                if (a > 1.0e-4f && c.now.firstIn < 0) c.now.firstIn = c.now.samples + i;
                i2 += (double) x[i] * x[i];
            }
        }
        c.now.inSq += i2;
        c.now.inSl[(int) juce::jmin ((juce::int64) RenderSums::kSlices - 1, c.now.samples / c.sliceLen)] += i2;
    }
    void countOut (const juce::AudioBuffer<float>& b) noexcept
    {
        auto& c = *count;
        const int nc = juce::jmin (2, b.getNumChannels()), n = juce::jmin (b.getNumSamples(), c.in.getNumSamples());
        double o2 = 0.0, d2 = 0.0;
        for (int ch = 0; ch < nc; ++ch)
        {
            const float* y = b.getReadPointer (ch); const float* x = c.in.getReadPointer (ch);
            for (int i = 0; i < n; ++i)
            {
                const float a = std::abs (y[i]);
                if (a > c.now.peakOut) c.now.peakOut = a;
                if (a > 1.0e-4f && c.now.firstOut < 0) c.now.firstOut = c.now.samples + i;
                o2 += (double) y[i] * y[i];
                const double d = (double) y[i] - x[i];
                d2 += d * d;
            }
        }
        const int sl = (int) juce::jmin ((juce::int64) RenderSums::kSlices - 1, c.now.samples / c.sliceLen);
        c.now.outSq += o2; c.now.diffSq += d2; c.now.outSl[sl] += o2; c.now.diffSl[sl] += d2;
        c.now.samples += n;
    }
    mutable juce::SpinLock lock;
    std::unique_ptr<InsertProcessor> proc;
    juce::AudioBuffer<float> scratch;             // the copy a bypassed plug-in is run on (sized on the message thread, in set / reprepare)
    int layoutCode = 2;                           // message thread: see setLayout
    bool keyed = false;                           // message thread: see setKeyed (4.9.0)
    std::atomic<bool> loadedHint { false };
    std::atomic<int> latency { 0 };
};

/** A slot that holds something: a plug-in, or one kept with its settings that could not be started. Message thread. */
inline bool slotInUse (const InsertSlot& s) { return s.isLoaded() || s.savedDescription.isNotEmpty(); }

/** One send: a copy of a channel's signal going to another channel of the same mixer (an audio track, an internal bus or an external bus).
    Turned by a dial on the strip; can be taken before or after the fader and can have up to two VST3 inserts in its own path
    (they never touch the signal that goes through the channel itself). */
struct SendState
{
    juce::Uuid dest;                  // the audio track / bus it goes to (message thread)
    Param gainDb { -100.0f };         // <= kSendOffDb means off
    Flag  pre;                        // true: taken before the channel fader
    Flag  followMute { true };        // true: muting the channel mutes this send too (pre or post fader); false: the send carries on when the channel is muted
    Flag  mute;                       // the send's own MUTE (in its panel): silences this send only, whatever its level; the level is kept
    InsertSlot slots[kSendSlots];
    float lastGain = 0.0f;            // audio thread only
    float lastFeed = 0.0f;            // audio thread only: the gain of a send that does not follow mute, before its own level (fader or 1), last block
    std::atomic<int> autoLat { 0 };   // how late the sound is where this send's level is applied (after its own inserts and delay line): see InsertSlot::autoLat
    /** An edit's automation moves this send's level while it plays: it is kept in the engine's plan even while its level is off, so the automation
        can bring it in (a send was only connected when it was on as the plan was built, so one faded up from off by a lane was never heard).
        Set and cleared by AutomationPlan::begin / end, message thread. */
    std::atomic<bool> autoHeld { false };
    /** 3.39.0: where a mono or stereo source lands in a surround bus (see surround::PanPos and pointGains). Only used when this send (or this
        output) goes into a surround bus from a mono / stereo channel; saved with the send once it differs from the defaults (front, ear level,
        following the channel's own pan). */
    Param panX { 0.0f }, panY { 1.0f }, panZ { 0.0f }, panWidth { 1.0f }, panSpread { 0.0f }, panCentre { 1.0f };
    Flag  panFollow { true };
    /** 4.3.0 (the immersive mix: docs/IMMERSIVE.md; asked for on 29 December 2026: "each strip or channel should be an object or a bed, not
        both"): this source goes into the BED of the Dolby Atmos mix (panned into a 7.1.2 bed) instead of being an object of its own. Only means
        something on an output or a send that goes straight into the encoder bus of an immersive mix. Read when the engine's plan is built. */
    Flag  bed { false };
    /** 4.4.0 (the immersive mix, build 2): Dolby's BINAURAL RENDER MODE of this source when it is an OBJECT of the Dolby Atmos mix - how far
        away it is heard on headphones: binaural::Off (no head model: plain left and right), Near, Mid (Dolby's default) or Far. Like 'bed' it
        only means something on an output or a send that goes straight into the encoder bus. (A bed source and a surround bus follow the
        bed's own modes, one per speaker: MixerState::dolby.) The engine reads it every block while the mix is heard on headphones; it will
        go into the file with the object. Dolby's renderer cannot automate it, so there is no lane for it. */
    std::atomic<int> binMode { binaural::kDefaultMode };
    surround::PanPos panPos() const noexcept
    {
        surround::PanPos p;
        p.x = panX.get(); p.y = panY.get(); p.z = panZ.get(); p.width = panWidth.get(); p.spread = panSpread.get(); p.centre = panCentre.get(); p.followPan = panFollow.get();
        return p;
    }
    void setPanPos (const surround::PanPos& p) noexcept
    {
        panX.set (p.x); panY.set (p.y); panZ.set (p.z); panWidth.set (p.width); panSpread.set (p.spread); panCentre.set (p.centre); panFollow.set (p.followPan);
    }
    bool panIsDefault() const noexcept
    {
        const surround::PanPos d;
        return panX.get() == d.x && panY.get() == d.y && panZ.get() == d.z && panWidth.get() == d.width && panSpread.get() == d.spread && panCentre.get() == d.centre && panFollow.get() == d.followPan;
    }
    bool active() const noexcept      { return gainDb.get() > kSendOffDb; }
    bool inPlan() const noexcept      { return active() || autoHeld.load (std::memory_order_relaxed); }
};

/** The sends of one channel, by destination. Entries are never removed while the project is open, so the audio thread can hold raw pointers. */
struct SendList
{
    std::vector<std::unique_ptr<SendState>> pool;
    SendState* find (const juce::Uuid& dest) const
    {
        for (auto& s : pool) if (s->dest == dest) return s.get();
        return nullptr;
    }
    SendState* get (const juce::Uuid& dest)
    {
        if (auto* s = find (dest)) return s;
        pool.push_back (std::make_unique<SendState>());
        pool.back()->dest = dest;
        return pool.back().get();
    }
};

/** An Audio Track as it appears in one mixer. */
struct StripState
{
    juce::Uuid trackId;
    Param inGainDb { 0.0f };          // the level going into the strip, before the inserts and the fader (automatable as "gain")
    Param gainDb { 0.0f };
    Param pan { 0.0f };               // mono strips: -1 (left) .. +1 (right)
    Param panL { -1.0f }, panR { 1.0f };   // stereo strips: where the left and the right channel of the track are placed, each -1 .. +1
    Flag  mute, solo;
    Flag  outOn { false };             // the strip's output (after the fader) is connected to outDest
    juce::Uuid outDest = juce::Uuid::null();               // an Int Bus or Ext Bus of this mixer; null = the mixer's main Ext Bus
    SendState outSend;                // how the output is carried (always at unity, after the fader)
    SendList sends;
    LowCut lowCut;                    // the LC key: a high-pass before the inserts (zero latency; linear phase when asked for - see LowCut.h)
    Flag  polarity { false };         // 3.31.0: the polarity key (Ø): every channel of the strip inverted, just after the low cut (saved as "polarity" when on)
    float lastPol = 1.0f;             // audio thread only: the polarity of the previous block (+1 / -1: a change is ramped through zero over one block)
    InsertSlot slots[kChanSlots];     // [0 .. kNumSlots - 1] before the fader; [kPostSlot] after it (3.40.0: run only while the project's post-fader switch is on)
    Param meterL, meterR;             // peak since last read (UI resets)
    Param rmsL, rmsR;                 // RMS level (linear, about 300 ms window), updated every block
    std::atomic<juce::uint32> vcaMask { 0 };   // bit n set: this strip is controlled by VCA number n+1 (of this mixer)
    Param livePkL, livePkR;           // peak since the edit window last looked (the edit window's own meters: quick, like the mixer's, and independent of them)
    float lastGain = 0.0f, lastPre = 0.0f, msL = 0.0f, msR = 0.0f;   // audio thread only
    float lastIn = 1.0f;              // audio thread only: the input gain of the previous block (for a smooth change)
    std::atomic<int> autoLatIn { 0 }, autoLatOut { 0 };    // how late the sound is before its inserts (input gain) and after them (pan, fader): see InsertSlot::autoLat
    /** While an edit's automation drives a VCA that controls this strip: the VCA's level as it should be for THIS strip's sound (read at this
        strip's own lateness: see AutomationPlan), used instead of the VCA's own fader for the VCAs whose bit is in vcaAutoMask. */
    Param vcaAutoDb[kMaxVcas];
    std::atomic<juce::uint32> vcaAutoMask { 0 };
    StripState() { outSend.gainDb.set (0.0f); }
};

/** An Int Bus or an Ext Bus as it appears in one mixer. */
struct BusState
{
    juce::Uuid busId;
    Param inGainDb { 0.0f };          // the level going into the bus, before its inserts and fader (automatable "gain")
    Param pan { 0.0f };               // balance of the bus's stereo pair: -1 (left) .. +1 (right); 0 = untouched (automatable "pan")
    float lastIn = 1.0f;              // audio thread only
    Param gainDb { 0.0f };
    Flag  mute, solo;                 // solo: Int Bus only (soloing a bus keeps everything that feeds it open)
    std::atomic<int> outFirst { -1 }; // Ext Bus only: first driver output of its stereo pair (-1 = goes nowhere); a surround Ext Bus: of its speaker channels, one output each, in order (3.39.0)
    std::atomic<int> hpFirst { -1 };  // Ext Bus in a monitor format (9.1.6 + headphones ...) only: first driver output of its headphone pair (-1 = goes nowhere)
    /** 4.3.0 (the immersive mix): this bus's format in THIS mixer, as a BusFormat value; 0 = the project's (BusDef::format), as every bus was.
        An immersive mix has surround buses of its own - its main output (the encoder bus), and any Int Bus converted for it - while the same
        buses stay stereo in every other mixer. Read through Project::busFormat (mixer, id). Message thread; the engine reads it when it plans. */
    std::atomic<int> fmt { 0 };
    /** 4.3.0: the encoder bus only - the speaker layout it is HEARD in, as a BusFormat value; 0 = its own format (the room's). See
        immersive::monitorFormat. Changing it rebuilds the engine's plan. */
    std::atomic<int> monitor { 0 };
    Flag  isMain { false };           // Ext Bus only: one of this mixer's MAIN outputs. Strips whose output is 'Main' go to every Ext Bus ticked so (several may be),
                                      // which also play whatever is sent to them. None ticked: 'Main' goes nowhere.
    Flag  outOn { false };             // Int Bus only: its output (after the fader) is connected to outDest
    juce::Uuid outDest = juce::Uuid::null();               // Int Bus only: an Int Bus or Ext Bus of this mixer; null = the mixer's main Ext Bus
    SendState outSend;
    SendList sends;                   // Int Bus only
    LowCut lowCut;                    // Int Bus only: the LC key, before the inserts
    Flag  polarity { false };         // Int Bus only (3.31.0): the polarity key, just after the low cut
    float lastPol = 1.0f;             // audio thread only (see StripState)
    InsertSlot slots[kChanSlots];     // as StripState's: kPostSlot is the post-fader one (3.40.0)
    Param meterL, meterR;
    Param rmsL, rmsR;
    Param remotePkL, remotePkR;       // Ext Bus: peak since the control port (Stream Deck dials) last looked - its own meter, independent of the mixer window's
    /** 3.39.0: the meter of each channel of a surround bus (fermata's channel order: Surround.h), peak since the mixer window last read and RMS, as
        meterL / rmsL are for a stereo bus. For a surround bus meterL / meterR (and the remote ones) carry the loudest channel of each side (the centre
        and LFE count for both), for everything that shows only two. */
    Param chPeak[kMaxBusChannels];
    Param chRms[kMaxBusChannels];
    float chMs[kMaxBusChannels] {};            // audio thread only: the mean square behind chRms
    std::atomic<juce::uint32> vcaMask { 0 };   // Int Bus: bit n set = controlled by VCA number n+1 (an Ext Bus is never controlled)
    float lastGain = 0.0f, lastPre = 0.0f, msL = 0.0f, msR = 0.0f;
    std::atomic<int> autoLatIn { 0 }, autoLatOut { 0 };    // see StripState
    Param vcaAutoDb[kMaxVcas];                // see StripState
    std::atomic<juce::uint32> vcaAutoMask { 0 };
    BusState() { outSend.gainDb.set (0.0f); }
};

/** A VCA fader as it appears in one mixer: it carries no audio. Its fader (the only automatable thing) adds its gain to every strip it controls
    (the strips keep their own faders), its mute silences them and its solo keeps them open like a solo on each of them. Which strips it controls is in their vcaMask. */
struct VcaState
{
    Param gainDb { 0.0f };
    Flag  mute, solo;
    std::atomic<int> autoLat { 0 };   // the latest of the channels it controls, at their faders (what its own fader shows while automated; each channel gets its own value: StripState::vcaAutoDb)
};

/** One of the project's independent mixers. All solo/mute/level/routing state lives here, so
    nothing done on one mixer can ever affect another. */
struct MixerState
{
    juce::Uuid id;
    juce::String name { "Mixer" };
    juce::Uuid editId = juce::Uuid::null();                // set: this is the mixer of one Edit (it plays only that Edit, and is made, named and removed with it)
    juce::Uuid mainBus = juce::Uuid::null();               // (projects before 2.65 only: the one main Ext Bus, null = the first; now each BusState has isMain)
    Flag followProcessing { false };                       // a cue mixer only: its own mix rests (kept as it is) and its Ext buses play the processing mixer's main output
    std::atomic<bool> monoCheck { false };                 // audition switch (not saved): the Ext bus outputs carry (L+R)/2 on both sides, to hear mono-compatibility problems
    std::atomic<int> ditherBits { 24 };                    // dither on this mixer's driver outputs: 0 = off, 24 or 16 bit TPDF (what the converter / next device keeps)
    /** 4.2.26 (asked for on 19 December 2026, of a project with many tracks, plug-ins on each and many Edits: "I think fermata is loading all the
        plugins as soon as the project is loaded, making the loading time be quite long ... each time a mixer is called on for the first time, is
        when the mixer is loaded, rather than all of them at the beginning of opening the session"): this mixer's plug-ins have NOT been started
        yet. Every slot that has one holds it as it was saved (InsertSlot::savedDescription / savedState - the way a plug-in that could not be
        started is held), so the mixer is written back exactly as it was read, and a render copy starts its own from that as it always did.
        Only an Edit's mixer is ever read asleep (Project::lazyEditMixers): the processing mixer and the cue mixers play all the time.
        Project::wakeMixer starts them; nothing may PLAY a mixer that is asleep (the program wakes it first - an edit window or a mixer window
        opened, an edit played). A slot given a running plug-in while its mixer sleeps simply runs: asleep only says some may be waiting.
        Message thread only. */
    bool asleep = false;
    /** 4.3.0 (docs/IMMERSIVE.md; asked for on 29 December 2026: "a button ... 'Generate Immersive Mixer' ... creates a 'New' mixer for that Edit
        window. It's fed by the same tracks as the stereo version but the main out becomes not a stereo bus, but surround bus"): an Edit's mixer
        holds ONE of its two mixes - the stereo one, or the immersive one (immersive = true) - and the other rests beside it as data
        (restingMix: Project::wholeMix - its strips, its buses with their outputs and formats, its VCAs, every plug-in with its settings; void
        when the Edit has no immersive mix yet). Project::setImmersive swaps them; Project::generateImmersiveMix makes the immersive one.
        Message thread; the engine reads 'immersive' when it plans. */
    bool immersive = false;
    juce::var restingMix;
    /** 4.4.0: Dolby's own settings of the IMMERSIVE mix (whichever mix is loaded): the 5.1 and stereo downmixes, the trims, the binaural
        render mode of each channel of the bed (Immersive.h). All at Dolby's defaults until changed; saved with the mixer once they differ.
        Message thread; the engine reads them when it plans (Project::setDolby rebuilds nothing itself: the caller rebuilds the plan). */
    td::immersive::DolbySettings dolby;

    // Pools are never shrunk while the project is open, so the audio thread can hold raw pointers.
    std::vector<std::unique_ptr<StripState>> stripPool;
    std::vector<std::unique_ptr<BusState>>    busPool;
    VcaState vcas[kMaxVcas];                                // by VCA number - 1
    std::atomic<juce::uint32> vcaShown { 0 };               // bit n set: the strip of VCA number n+1 is in this mixer (the processing mixer gets the VCAs of the design, other mixers add them with their + button)
    /** Audio tracks taken out of THIS mixer (right-click a strip's name plate: Hide): no strip in its window, and nothing of the track reaches this
        mixer's buses or outputs (the engine leaves its output and sends out of the plan). Its levels and plug-ins are kept for when it is shown
        again (the + button). Message thread only. */
    std::vector<juce::Uuid> hiddenStrips;
    bool isStripHidden (const juce::Uuid& trackId) const { return std::find (hiddenStrips.begin(), hiddenStrips.end(), trackId) != hiddenStrips.end(); }
    /** 3.58.0: Int Buses, Ext Buses (not a main output) and VCAs moved sideways among the strips of THIS mixer's window: each sits right after the
        strip 'after' (an audio track, a bus or a VCA; null = before all of them). One with no entry is in its usual place (Int Buses after the
        audio tracks, then Ext Buses, then VCAs). Only where the window shows them: the sound does not change. See StripOrder.h. Message thread only. */
    struct StripPlace { juce::Uuid strip = juce::Uuid::null(), after = juce::Uuid::null(); };
    std::vector<StripPlace> stripPlaces;
    /** 4.2.14 (asked for on 9 December 2026: "I'd like to be able to choose any strip and pin it to the left or right of the mixer ... Then what
        ever is left in the middle ... has it's own scroll bar"): the strips of THIS mixer's window that are pinned - shown in an area of their
        own at the left or the right of the window, which stays in sight while the strips in the middle scroll. Any strip: an audio track, an Int
        Bus, an Ext Bus (the main output too), a VCA. Within an area the strips keep the order they have among themselves in the mixer. The widths
        (pixels) are what the user dragged an area to; 0 = as wide as its strips. Only where the window shows them: the sound does not change.
        Message thread only. */
    std::vector<juce::Uuid> pinnedLeft, pinnedRight;
    int pinLeftWidth = 0, pinRightWidth = 0;
    /** 4.2.14 (asked for on 9 December 2026: "when copying mixers to other mixers, the layout should change with it. It should look exactly the
        same at the other mixer (specifically I noticed that the order of the strips wasn't updated...)"): how this mixer's window lays its strips
        out - the buses and VCAs moved among the strips, the pinned strips and their areas' widths - as one thing, to give to another mixer.
        Not the hidden strips: those change what the mixer plays. */
    struct WindowLayout
    {
        std::vector<StripPlace> places; std::vector<juce::Uuid> pinnedLeft, pinnedRight; int pinLeftWidth = 0, pinRightWidth = 0;
    };
    WindowLayout windowLayout() const { return { stripPlaces, pinnedLeft, pinnedRight, pinLeftWidth, pinRightWidth }; }
    void setWindowLayout (const WindowLayout& l)
    {
        stripPlaces = l.places; pinnedLeft = l.pinnedLeft; pinnedRight = l.pinnedRight;
        pinLeftWidth = pinnedLeft.empty() ? 0 : l.pinLeftWidth; pinRightWidth = pinnedRight.empty() ? 0 : l.pinRightWidth;
    }
    /** Where a strip is pinned: 0 = not (the middle), 1 = left, 2 = right. */
    int pinOf (const juce::Uuid& strip) const
    {
        if (std::find (pinnedLeft.begin(), pinnedLeft.end(), strip) != pinnedLeft.end()) return 1;
        if (std::find (pinnedRight.begin(), pinnedRight.end(), strip) != pinnedRight.end()) return 2;
        return 0;
    }
    /** Pins a strip left (1) or right (2), or lets it go (0). True: something changed. An area left empty forgets its width. */
    bool setPin (const juce::Uuid& strip, int where)
    {
        if (strip.isNull() || where < 0 || where > 2 || pinOf (strip) == where) return false;
        pinnedLeft.erase (std::remove (pinnedLeft.begin(), pinnedLeft.end(), strip), pinnedLeft.end());
        pinnedRight.erase (std::remove (pinnedRight.begin(), pinnedRight.end(), strip), pinnedRight.end());
        if (where == 1) pinnedLeft.push_back (strip);
        if (where == 2) pinnedRight.push_back (strip);
        if (pinnedLeft.empty()) pinLeftWidth = 0;
        if (pinnedRight.empty()) pinRightWidth = 0;
        return true;
    }

    /** Audio thread: what the VCAs in 'mask' do to a strip: their gains multiplied together, or 0 when one of them is muted. For the VCAs in
        'ownMask' the strip's own automated value (own[i]) is used instead of the VCA's fader. */
    float vcaGain (juce::uint32 mask, const Param* own = nullptr, juce::uint32 ownMask = 0) const noexcept
    {
        if (mask == 0) return 1.0f;
        float g = 1.0f;
        for (int i = 0; i < kMaxVcas; ++i)
            if (mask & (1u << i))
            {
                if (vcas[i].mute.get()) return 0.0f;
                g *= dbToGain ((own != nullptr && (ownMask & (1u << i)) != 0) ? own[i].get() : vcas[i].gainDb.get());
            }
        return g;
    }
    /** Audio thread: the VCAs that are soloed, as bits. */
    juce::uint32 vcaSoloMask() const noexcept
    {
        juce::uint32 m = 0;
        for (int i = 0; i < kMaxVcas; ++i) if (vcas[i].solo.get()) m |= 1u << i;
        return m;
    }

    StripState* stripFor (const juce::Uuid& trackId)
    {
        for (auto& s : stripPool) if (s->trackId == trackId) return s.get();
        stripPool.push_back (std::make_unique<StripState>());
        stripPool.back()->trackId = trackId;
        return stripPool.back().get();
    }
    BusState* busFor (const juce::Uuid& busId)
    {
        for (auto& f : busPool) if (f->busId == busId) return f.get();
        busPool.push_back (std::make_unique<BusState>());
        busPool.back()->busId = busId;
        return busPool.back().get();
    }
};
} // namespace td
