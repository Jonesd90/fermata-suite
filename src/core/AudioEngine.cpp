#include "AudioEngine.h"
#include "Immersive.h"
#include "CrashReport.h"
#ifndef FERMATA_VERSION_STRING
 #define FERMATA_VERSION_STRING "dev"      // (the program gets its number from CMakeLists.txt; the tests build without it)
#endif
#include "CoreReservation.h"
#include "Workers.h"
#include <algorithm>
#include <cstring>

namespace td
{
/** Frees playback sessions that have been stopped (2.102). A session can only be freed once the audio thread has certainly left it (two blocks
    later), and freeing it means stopping its disk reader - which may be in the middle of opening or reading a file - and handing back its
    buffers. At every Stop that used to be done on the message thread, waiting for all of it; now Stop takes the session out of the audio thread's
    hands and gives it to this thread, which does the waiting. If the audio thread stops coming round altogether (a driver that hangs), the session
    is left alone rather than freed under it, as before (see audioThreadNeverStalled). */
struct AudioEngine::Retirer : juce::Thread
{
    Retirer (const std::atomic<juce::uint64>& blocks, const std::atomic<bool>& isRunning, std::atomic<bool>& stallFlag)
        : juce::Thread ("Playback tidy-up"), blockCounter (blocks), running (isRunning), neverStalled (stallFlag) {}
    ~Retirer() override
    {
        signalThreadShouldExit(); notify(); stopThread (10000);
        tidy (true);
    }
    void add (std::unique_ptr<PlaybackSession> s)
    {
        { const juce::ScopedLock sl (lock); items.push_back ({ std::move (s), blockCounter.load(), juce::Time::getMillisecondCounter() }); }
        if (! isThreadRunning()) startThread (juce::Thread::Priority::low);
        notify();
    }
    int waiting() const { const juce::ScopedLock sl (lock); return (int) items.size(); }

private:
    struct Item { std::unique_ptr<PlaybackSession> session; juce::uint64 block0 = 0; juce::uint32 since = 0; };
    void run() override
    {
        td::crashreport::nameThisThread (getThreadName());                // (3.17.0: named for the log)
        while (! threadShouldExit())
        {
            tidy (false);
            wait (waiting() == 0 ? -1 : 2);
        }
    }
    void tidy (bool closing)
    {
        std::vector<std::unique_ptr<PlaybackSession>> done;
        {
            const juce::ScopedLock sl (lock);
            for (size_t i = 0; i < items.size();)
            {
                auto& it = items[i];
                const bool left = blockCounter.load() >= it.block0 + 2 || ! running.load();
                if (left) { done.push_back (std::move (it.session)); items.erase (items.begin() + (std::ptrdiff_t) i); continue; }
                if (closing || juce::Time::getMillisecondCounter() - it.since > 5000)
                {
                    (void) it.session.release();             // the audio thread has not come round for 5 s: never free what it may still be reading
                    neverStalled.store (false, std::memory_order_relaxed);
                    juce::Logger::writeToLog ("Playback: the audio thread did not come round after Stop - the stopped play's memory is left alone");
                    items.erase (items.begin() + (std::ptrdiff_t) i);
                    continue;
                }
                ++i;
            }
        }
        done.clear();                                        // (stops each reader and frees its buffers, outside the lock)
    }
    const std::atomic<juce::uint64>& blockCounter;
    const std::atomic<bool>& running;
    std::atomic<bool>& neverStalled;
    juce::CriticalSection lock;
    std::vector<Item> items;
};

AudioEngine::AudioEngine (Project& p) : project (p)
{
    for (auto& x : inputPeak) x.store (0.0f);
    for (auto& x : outputPeak) x.store (0.0f);
    for (auto& x : stageL) x.store (1.0f);
    for (auto& x : stageR) x.store (1.0f);
    for (auto& x : stagePrevL) x = 1.0f;
    for (auto& x : stagePrevR) x = 1.0f;
    writerThread.startThread (juce::Thread::Priority::high);
    finisher.startThread (juce::Thread::Priority::high);
    ringBuilder.startThread (juce::Thread::Priority::normal);
    // (the disk writer is NOT put on the reserved cores: they are kept for the work with a deadline every block - the audio callback and the mixer
    // helpers. The writer has seconds of buffer in hand, so it runs on the other cores, at high priority, out of their way.)
    // helpers for running the mixers side by side: one fewer than the physical cores the audio can use, leaving a core or two for everything else
    mixerWorkers.start (juce::jlimit (0, 6, juce::SystemStats::getNumPhysicalCpus() - 2));
}

AudioEngine::~AudioEngine()
{
    destroying = true;
    mixerWorkers.stop();
    if (isRecording()) stopRecording();
    waitForFinishedTakes (60000);                    // (closing the program: every file is finished first)
    stopThreadOrLog (finisher, 20000);               // (a close still going after that minute is on a drive that is barely answering: a kill mid-flush would cost the take's last moments: 3.1.2, was 5 s)
    for (auto& f : finishing) if (f->rs != nullptr) for (auto& rt : f->rs->tracks) rt.writer.reset();     // (any the finisher did not get to)
    finishing.clear();
    {   // 3.27.1: the second drive's copies of the last take get their last chunk and their finished header (quitting right after Stop used to cut them
        // off with the header copied at the start); bounded, and said in the log when the drive does not keep up
        const auto t0 = juce::Time::getMillisecondCounter();
        while (backupCopier.busy() > 0 && juce::Time::getMillisecondCounter() - t0 < 10000) juce::Thread::sleep (20);
        if (backupCopier.busy() > 0) juce::Logger::writeToLog ("Second recording drive: " + juce::String (backupCopier.busy()) + " copies were still being written when Fermata closed");
    }
    ringBuilder.stopThread (4000);
    stopPlayback();
    running = false;
    retirer.reset();                                 // (the sessions it still holds are freed: nothing plays any more)
    delete plan.exchange (nullptr);
    delete preRollPtr.exchange (nullptr);
    stopThreadOrLog (writerThread, 20000);           // (idle by now: every take has been finished; the long wait is for a last write to a slow drive: 3.1.2, was 3 s)
}

// ------------------------------------------------------------------ device
void AudioEngine::audioDeviceAboutToStart (juce::AudioIODevice* d)
{
    callClockReset.store (true);                                 // (4.11.0: the first call of a device that starts has no call before it)
    deviceInputs  = d->getActiveInputChannels().countNumberOfSetBits();
    deviceOutputs = d->getActiveOutputChannels().countNumberOfSetBits();
    juce::Logger::writeToLog ("Engine: device starting - " + d->getTypeName() + " / " + d->getName() + ", "
                              + juce::String (d->getCurrentSampleRate()) + " Hz, buffer " + juce::String (d->getCurrentBufferSizeSamples())
                              + ", in " + juce::String (deviceInputs) + ", out " + juce::String (deviceOutputs));
    // The device stopped and is starting again in the middle of a take (the driver's control panel, a clock change, the interface unplugged and
    // back). The take used to go on as if nothing had happened: at the same rate that only means the sound is missing for as long as the device
    // was down, but at a new rate the rest of the take would be written into files whose headers say the old rate - unplayable at the right
    // speed from there on. So the take is ended when the rate changed, and either way the person is told (3.1.5).
    if (session != nullptr)
    {
        const double newRate = d->getCurrentSampleRate();
        if (juce::MessageManager::getInstance()->isThisTheMessageThread()) deviceRestartedWhileRecording (newRate);
        else juce::MessageManager::callAsync ([this, newRate] { deviceRestartedWhileRecording (newRate); });     // (JUCE restarts a device on the message thread; this is only in case)
    }
    {   // 3.67.0: the driver's own latencies, for placing timecode that comes and goes as MIDI against the audio (see process())
        const double r = d->getCurrentSampleRate();
        const int li = d->getInputLatencyInSamples(), lo = d->getOutputLatencyInSamples();
        setDeviceLatencies (r > 0.0 ? li / r : 0.0, r > 0.0 ? lo / r : 0.0);
        juce::Logger::writeToLog ("Engine: the driver gives its latency as " + juce::String (li) + " samples in, " + juce::String (lo) + " out");
    }
    startForDevice (d->getCurrentSampleRate(), juce::jmax (64, d->getCurrentBufferSizeSamples()), deviceInputs, deviceOutputs);
    running = true;
    juce::Logger::writeToLog ("Engine: device started OK");
}

double AudioEngine::rateFor (double devRate) const noexcept
{
    const double pr = projectRate.load();
    if (pr <= 0.0 || devRate <= 0.0 || std::abs (pr - devRate) <= 0.5) return devRate;
    return RateConverter::canConvert (pr, devRate) && RateConverter::canConvert (devRate, pr) ? pr : devRate;
}

void AudioEngine::startForDevice (double devRate, int devBlock, int ins, int outs)
{
    // 3.8.0: the engine runs at the project's rate. When the device runs at another (a laptop's own sound at 48 kHz, a 96 kHz project), the converter
    // goes between them: the engine is prepared for the project's rate and the blocks it will be asked for, the device gets the converted sound.
    deviceInputs = ins; deviceOutputs = outs;
    deviceRateNow.store (devRate);
    bridge.reset(); converting = false; converterMs = 0.0;
    const double want = rateFor (devRate);
    preparingForDevice = true;
    if (std::abs (want - devRate) > 0.5)
    {
        auto b = std::make_unique<RateBridge>();
        if (b->prepare (want, devRate, ins, outs, devBlock))
        {
            prepare (want, b->engineBlock());
            converterMs = 1000.0 * b->outputDelaySeconds();
            juce::Logger::writeToLog ("Engine: the project is " + juce::String (want, 0) + " Hz and the device runs at " + juce::String (devRate, 0)
                                      + " Hz - the engine runs at " + juce::String (want, 0) + " Hz (blocks of up to " + juce::String (b->engineBlock())
                                      + ") and the sound is converted live to the device's rate (" + juce::String (converterMs.load(), 2) + " ms later); recording is not possible like this");
            bridge = std::move (b);
            converting = true;
            preparingForDevice = false;
            return;
        }
        juce::Logger::writeToLog ("Engine: cannot convert between " + juce::String (want, 0) + " Hz and " + juce::String (devRate, 0) + " Hz - the engine runs at the device's rate");
    }
    prepare (devRate, devBlock);
    preparingForDevice = false;
}

void AudioEngine::deviceBlock (const float* const* in, int numIn, float* const* out, int numOut, int numSamples)
{
    auto* b = bridge.get();
    if (b == nullptr) { process (in, numIn, out, numOut, numSamples); return; }
    // the input meters: what the device delivered, every input (process() is only given the inputs that are converted)
    for (int c = 0; c < numIn && c < kMaxInputs; ++c)
    {
        if (in[c] == nullptr) continue;
        const auto mag = juce::FloatVectorOperations::findMinAndMax (in[c], numSamples);
        const float pk = juce::jmax (std::abs (mag.getStart()), std::abs (mag.getEnd()));
        if (pk > inputPeak[c].load (std::memory_order_relaxed)) inputPeak[c].store (pk, std::memory_order_relaxed);
    }
    // the inputs the engine listens to (only those are converted): the tracks' inputs, the CR mic's, the LTC input. (The plan read here is not freed
    // under this block: a replaced plan waits for two of process()'s blocks, and this block's comes after this.)
    wantIn.fill (false);
    if (const auto* pl = plan.load (std::memory_order_acquire))
        for (auto& tp : pl->tracks)
            for (int c = 0; c < tp.numCh && c < kMaxTrackChannels; ++c)
                if (tp.inputs[c] >= 0 && tp.inputs[c] < kMaxInputs) wantIn[(size_t) tp.inputs[c]] = true;
    for (int c = 0; c < kMaxInputs; ++c) if (crSel[(size_t) c].load (std::memory_order_relaxed)) wantIn[(size_t) c] = true;
    if (const int lc = ltcInCh.load (std::memory_order_relaxed); lc >= 0 && lc < kMaxInputs) wantIn[(size_t) lc] = true;
    if (const int cc = ltcCmp.input(); cc >= 0 && cc < kMaxInputs) wantIn[(size_t) cc] = true;      // (3.67.0: the input MIDI timecode is being measured against)
    bridgedBlock = true;
    b->run (in, numIn, out, numOut, numSamples, wantIn.data(),
            [this] (const float* const* i, int ni, float* const* o, int no, int n) { process (i, ni, o, no, n); });
    bridgedBlock = false;
}

void AudioEngine::deviceRestartedWhileRecording (double newRate)
{
    if (session == nullptr) return;
    const double secondsSoFar = sampleRate > 0.0 ? (double) session->samples.load() / sampleRate : 0.0;
    if (std::abs (newRate - sampleRate) > 0.5)
    {
        // the files were made for the old rate: finished here with what they hold (the device is stopped, so the audio thread is not in the session)
        deviceNote = "THE AUDIO DEVICE CAME BACK AT " + juce::String (newRate, 0) + " Hz (the take was at " + juce::String (sampleRate, 0) + " Hz), so the take was ended with the "
                     + juce::String (secondsSoFar, 1) + " s recorded. Press Record to go on at the new rate.";
        juce::Logger::writeToLog ("Recording: " + deviceNote);
        stopRecording();
        return;
    }
    deviceNote = "THE AUDIO DEVICE STOPPED AND STARTED AGAIN DURING THE TAKE (" + juce::String (secondsSoFar, 1) + " s recorded so far). The take goes on. "
                 "The time it was stopped is in the take as silence when it is short enough to write at once; a marker on the take shows where it happened and how long for.";
    juce::Logger::writeToLog ("Recording: " + deviceNote);
}

void AudioEngine::audioDeviceStopped()
{
    juce::Logger::writeToLog (session != nullptr ? juce::String ("Engine: device stopped WHILE RECORDING (the take gets no sound until it starts again)") : juce::String ("Engine: device stopped"));
    running = false;
    if (session != nullptr) recGapPending.store (true, std::memory_order_release);      // (3.53.0: the take's next block measures how long it was away: fillDeviceGap)
}

void AudioEngine::audioDeviceIOCallbackWithContext (const float* const* in, int numIn, float* const* out, int numOut,
                                                    int numSamples, const juce::AudioIODeviceCallbackContext&)
{
    static thread_local bool named = false;                    // 3.17.0: the driver's thread named for the log, once (nothing allocated)
    if (! named) { named = true; td::crashreport::nameThisThreadW (L"Audio callback (the driver's thread)"); }
    auto& cores = CoreReservation::get();
    cores.audioThreadCheck();                                  // first block on this thread, or the reserved cores just changed: move this thread to them
    // with cores reserved, no more helpers than the reserved processors can run beside this thread (two audio threads on one processor would wait for each other)
    const int reserved = cores.reservedLogicalProcessors();
    mixerWorkers.setLimit (reserved > 0 ? reserved - 1 : 1 << 20);
    juce::ScopedNoDenormals noDenormals;
    blk = BlockTimes();                                        // 4.5.1: where this block's time goes (see LateBlock)
    timingBlock.store (true, std::memory_order_relaxed);
    const auto t0 = juce::Time::getHighResolutionTicks();
    // 4.11.0: when the driver called last (for "late calls": LateBlock::kLateCall)
    const auto prevCall = callClockReset.exchange (false, std::memory_order_relaxed) || lastCallSamples != numSamples ? (juce::int64) 0 : lastCallTicks;
    const float prevBusyMs = lastBusyMs;
    lastCallTicks = t0; lastCallSamples = numSamples;
    deviceBlock (in, numIn, out, numOut, numSamples);
    timingBlock.store (false, std::memory_order_relaxed);
    // the load meter: time spent here as a share of how long the block lasts (at the device's rate: with the converter the engine's blocks are longer)
    const double busy = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0);
    const double devRate = deviceRateNow.load (std::memory_order_relaxed);
    const double span = devRate > 0.0 ? (double) numSamples / devRate : 0.0;
    lastBusyMs = (float) (busy * 1000.0);
    if (span > 0.0)
    {
        const float pct = (float) (100.0 * busy / span);
        loadBusy.store (loadBusy.load (std::memory_order_relaxed) + busy, std::memory_order_relaxed);      // (only this thread adds; the reader exchanges)
        loadSpan.store (loadSpan.load (std::memory_order_relaxed) + span, std::memory_order_relaxed);
        if (pct > loadPeakPct.load (std::memory_order_relaxed)) loadPeakPct.store (pct, std::memory_order_relaxed);
        loadBlocks.fetch_add (1, std::memory_order_relaxed);
        const auto second = juce::Time::getHighResolutionTicksPerSecond();
        // 4.11.0: the driver's call itself - how long after the one before. Counted every time; said (a record for the log) once a second at
        // most, or when it is worse than the last one said by a tenth of a block.
        if (prevCall != 0)
        {
            const double gap = juce::Time::highResolutionTicksToSeconds (t0 - prevCall);
            const float gapPct = (float) (100.0 * gap / span);
            if (gapPct > loadGapPct.load (std::memory_order_relaxed)) loadGapPct.store (gapPct, std::memory_order_relaxed);
            if (gap > span * kLateCall)
            {
                loadLateCalls.fetch_add (1, std::memory_order_relaxed);
                if (t0 - lastLateCallTicks > second || gapPct > lastLateCallPct + 10.0f)
                {
                    lastLateCallTicks = t0; lastLateCallPct = gapPct;
                    recordBlock (LateBlock::kLateCall, t0, busy, span, gap, prevBusyMs, reserved);
                }
            }
        }
        if (busy > span)
        {
            loadLate.fetch_add (1, std::memory_order_relaxed); noteLateBlock();
            recordBlock (LateBlock::kLate, t0, busy, span, 0.0, prevBusyMs, reserved);       // 4.5.1: and why - kept for the log (takeLateBlocks)
        }
        else if (busy > span * kSlowBlock)                                                   // 4.11.0: near enough - counted, and said like a late call
        {
            loadSlow.fetch_add (1, std::memory_order_relaxed);
            if (t0 - lastSlowTicks > second || pct > lastSlowPct + 10.0f)
            {
                lastSlowTicks = t0; lastSlowPct = pct;
                recordBlock (LateBlock::kSlow, t0, busy, span, 0.0, prevBusyMs, reserved);
            }
        }
    }
}

/** A record of this block for the log (takeLateBlocks): where its time went (blk) and what it had for company. The audio thread: nothing here
    allocates or locks. */
void AudioEngine::recordBlock (int kind, juce::int64 t0, double busy, double span, double gap, float prevBusyMs, int reserved) noexcept
{
    int s1, z1, s2, z2;
    lateFifo.prepareToWrite (1, s1, z1, s2, z2);
    if (z1 < 1) { if (kind == LateBlock::kLate) lateDropped.fetch_add (1, std::memory_order_relaxed); return; }
    const double perTick = 1000.0 / (double) juce::Time::getHighResolutionTicksPerSecond();
    auto& r = lateRecs[s1];
    r.ticks = t0;
    auto* p = playback.load (std::memory_order_relaxed);
    r.playSeconds = p != nullptr ? p->getPositionSeconds() : -1.0;
    r.busy = (float) (busy * 1000.0); r.span = (float) (span * 1000.0);
    r.pull = (float) ((double) blk.pull * perTick); r.mix = (float) ((double) blk.mix * perTick); r.wait = (float) ((double) blk.wait * perTick);
    r.slowMix = (float) ((double) blk.slowMix * perTick); r.plug = (float) ((double) blk.plug * perTick); r.worst = (float) ((double) blk.worst * perTick);
    r.jobs = blk.jobs; r.sideBySide = blk.sideBySide; r.slowMixer = blk.slowMixer; r.worstSlot = blk.worstSlot;
    r.workThreads = workers::busyThreads(); r.workWhat = workers::busyWhat();              // (4.10.0: atomics, nothing else)
    r.keptProcessors = reserved; r.role = (int) CoreReservation::get().role();
    r.kind = kind; r.gap = (float) (gap * 1000.0); r.prevBusy = prevBusyMs;
    lateFifo.finishedWrite (1);
}

juce::String AudioEngine::describeLateBlock (const LateBlock& b, const juce::String& when, const juce::String& mixerName, const juce::String& plugName)
{
    auto ms = [] (float v) { return juce::String (v, 1) + " ms"; };
    const auto company = [&b] () -> juce::String                 // 4.10.0: what else of Fermata's was at work, and the cores
    {
        if (b.keptProcessors < 0) return {};
        juce::String c = " Fermata's own background work then: ";
        if (b.workThreads > 0) c << (b.workWhat != nullptr ? b.workWhat : "a fix tool's work") << ", on " << b.workThreads << (b.workThreads == 1 ? " thread" : " threads");
        else c << "none";
        c << ". CPU cores: " << (b.keptProcessors > 0 ? juce::String (b.keptProcessors) + " processors kept for the audio" : juce::String ("none kept for the audio"))
          << " (" << (b.role == (int) CoreRole::recording ? "recording" : b.role == (int) CoreRole::playing ? "playing" : "editing") << ").";
        return c;
    };
    juce::String t = (b.kind == LateBlock::kLateCall ? "Late call at " : b.kind == LateBlock::kSlow ? "Slow block at " : "Late block at ") + when;
    if (b.playSeconds >= 0.0)
    {
        const int whole = (int) b.playSeconds;
        t << " (" << whole / 60 << ":" << juce::String (whole % 60).paddedLeft ('0', 2) << "." << (int) ((b.playSeconds - (double) whole) * 10.0) << " into the playback)";
    }
    else t << " (nothing playing)";
    if (b.kind == LateBlock::kLateCall)                          // 4.11.0: the driver called late - nothing about where this block's time went
    {
        t << ": the driver called " << ms (b.gap) << " after its call before, where " << ms (b.span) << " is due (" << ms (b.gap - b.span) << " late). The block before it took " << ms (b.prevBusy) << ".";
        if (b.prevBusy > b.span) t << " -> That block was late itself: the driver could not call sooner.";
        else t << " -> Not for the length of Fermata's own block: the driver's thread was kept waiting before it called (by Windows, by another program, or by Fermata's other work), or the driver itself was late.";
        return t + company();
    }
    if (b.kind == LateBlock::kSlow) t << ": it took " << ms (b.busy) << " of the " << ms (b.span) << " it lasts (" << juce::roundToInt (100.0f * b.busy / juce::jmax (0.001f, b.span)) << "%) - not late, but near.";
    else t << ": it took " << ms (b.busy) << " and lasts " << ms (b.span) << ".";
    if (b.jobs > 0)
    {
        t << " The mixers " << ms (b.mix);
        if (b.jobs > 1)
        {
            t << " - " << b.jobs << (b.sideBySide ? " side by side" : " one after another") << ", the longest "
              << (mixerName.isNotEmpty() ? "\"" + mixerName + "\" " : juce::String()) << ms (b.slowMix);
            if (b.sideBySide) t << ", the audio thread waiting " << ms (b.wait) << " of that for a helper thread";
        }
        else if (mixerName.isNotEmpty()) t << " (\"" << mixerName << "\")";
        t << ". Plug-ins " << ms (b.plug) << " in all";
        if (b.worst > 0.0f) t << ", the slowest " << (plugName.isNotEmpty() ? plugName : juce::String ("one that is not in the mixers any more")) << " " << ms (b.worst);
        t << ".";
    }
    else t << " No mixer ran.";
    if (b.playSeconds >= 0.0) t << " Fetching the playback " << ms (b.pull) << ".";
    const float busy = juce::jmax (0.001f, b.busy);
    if (b.worst >= 0.5f * busy)                              t << " -> Most of it is ONE PLUG-IN" << (plugName.isNotEmpty() ? ": " + plugName : juce::String()) << ".";
    else if (juce::jmin (b.plug, b.mix) >= 0.6f * busy)      t << " -> Most of it is the plug-ins together; none stands out.";
    else if (b.mix >= 0.7f * busy)                           t << " -> The mixers took the time but their plug-ins did not: fermata's own mixing, or the thread running a mixer was held up (its processor given to something else for a moment).";
    else if (b.pull >= 0.5f * busy)                          t << " -> Most of it went on fetching the playback's audio.";
    else                                                     t << " -> Most of it is OUTSIDE the mixers and the playback: the audio thread itself was held up, or the work before the mixers (the inputs, a recording).";
    return t + company();
}

std::vector<AudioEngine::LateBlock> AudioEngine::takeLateBlocks (int* dropped)
{
    std::vector<LateBlock> v;
    int s1, z1, s2, z2;
    lateFifo.prepareToRead (lateFifo.getNumReady(), s1, z1, s2, z2);
    for (int i = 0; i < z1; ++i) v.push_back (lateRecs[s1 + i]);
    for (int i = 0; i < z2; ++i) v.push_back (lateRecs[s2 + i]);
    lateFifo.finishedRead (z1 + z2);
    if (dropped != nullptr) *dropped = lateDropped.exchange (0, std::memory_order_relaxed);
    return v;
}

// ---- 3.53.0: the take's events ----------------------------------------------------------------------------------------------------------------
void AudioEngine::pushRecEvent (int kind, juce::int64 at, juce::int64 amount) noexcept
{
    int s1, z1, s2, z2;
    recEventFifo.prepareToWrite (1, s1, z1, s2, z2);
    if (z1 < 1) return;                                        // (64 waiting and no one reading: the newest is dropped - the log has the counts)
    recEvents[s1].kind = kind; recEvents[s1].at = at; recEvents[s1].amount = amount;
    recEventFifo.finishedWrite (1);
}

std::vector<AudioEngine::RecEvent> AudioEngine::takeRecEvents()
{
    std::vector<RecEvent> out;
    int s1, z1, s2, z2;
    recEventFifo.prepareToRead (recEventFifo.getNumReady(), s1, z1, s2, z2);
    for (int i = 0; i < z1; ++i) out.push_back (recEvents[s1 + i]);
    for (int i = 0; i < z2; ++i) out.push_back (recEvents[s2 + i]);
    recEventFifo.finishedRead (z1 + z2);
    return out;
}

void AudioEngine::noteLateBlock() noexcept
{
    const auto at = lastRecAt.load (std::memory_order_relaxed);
    if (at < 0) return;                                        // this block was not part of a take
    if (lastLateAt >= 0 && at >= lastLateAt && at - lastLateAt < (juce::int64) (0.5 * sampleRate)) return;      // (a run of late blocks is one event)
    lastLateAt = at;
    pushRecEvent (RecEvent::lateBlock, at, 0);
}

/** The first block of the take after the device stopped and started again. The time between the take's last block and this one, less the block
    that was due anyway, is how long the device was away: that much silence goes into every file (and the live waveforms), so the take is as long as
    the time that passed and what follows is where it belongs against a clock, timecode or a second recorder. Only when it is short enough to write
    at once (gapFillMax); a longer stop is left out and said so. Measured with the computer's clock: right to a few milliseconds. */
void AudioEngine::fillDeviceGap (RecordingSession& rs, PreRoll* pr, juce::int64 ringPos, juce::int64 nowTicks)
{
    const auto last = lastRecTicks.load (std::memory_order_relaxed);
    if (last <= 0 || nowTicks <= last || sampleRate <= 0.0) return;                      // the take had no block before the stop: nothing to keep in time
    const double away = juce::Time::highResolutionTicksToSeconds (nowTicks - last) - (double) lastRecLen / sampleRate;
    const auto n = (juce::int64) std::llround (away * sampleRate);
    if (n <= 0) return;
    const bool ring = rs.useRing && pr != nullptr && pr == rs.ring;
    if (ring)
    {
        if (rs.startPos < 0) return;
        deliverFromRing (rs, rs.delivered, ringPos);                                     // everything from before the stop first: the silence goes after it
        rs.delivered = juce::jmax (rs.delivered, ringPos);
    }
    const juce::int64 at = ring ? rs.delivered - rs.first + rs.gapSamples : rs.samples.load (std::memory_order_relaxed);
    if (n > rs.gapFillMax) { pushRecEvent (RecEvent::gapNotFilled, at, n); return; }
    for (auto& rt : rs.tracks) { rt.writer->addSilence (n); rt.peaks->addSilence (n); if (rt.feed != nullptr) rt.feed->addSilence (n); }
    rs.gapSamples += n;
    if (! ring) rs.samples.fetch_add (n);
    pushRecEvent (RecEvent::gapFilled, at, n);
}

AudioEngine::LoadStats AudioEngine::takeLoadStats() noexcept
{
    LoadStats st;
    const double busy = loadBusy.exchange (0.0), span = loadSpan.exchange (0.0);
    st.average = span > 0.0 ? (float) (100.0 * busy / span) : 0.0f;
    st.peak = loadPeakPct.exchange (0.0f);
    st.blocks = loadBlocks.exchange (0); st.late = loadLate.exchange (0);
    st.slow = loadSlow.exchange (0); st.lateCalls = loadLateCalls.exchange (0); st.worstGap = loadGapPct.exchange (0.0f);      // (4.11.0)
    st.recordBufferPeak = recBufPeakPct.exchange (0.0f);
    return st;
}

void AudioEngine::prepare (double sr, int block)
{
    if (! preparingForDevice)                      // (prepared without a device - the tests, an offline render: no converter)
    {
        bridge.reset(); converting = false; converterMs = 0.0; deviceRateNow.store (sr);
        setDeviceLatencies (0.0, 0.0);
    }
    stopPlayback();
    lastPlanSeen.store (nullptr);                  // (the audio thread is not running here: the plan it last saw may already be gone)
    sampleRate = sr;
    maxBlock = juce::jmax (16, block);
    bandFilter.prepare (kMaxInputs);               // (4.2.25: Play band - a memory for every output there can be)
    // plug-ins that a project (re)load or a mix copy starts from now on are prepared for what the device really runs at, not 48 kHz / 512
    project.restoreSampleRate = sampleRate;
    project.restoreBlock = maxBlock;
    zeros.assign ((size_t) juce::jmax (maxBlock * 4, 8192), 0.0f);
    ltcIn.prepare (sr); ltcGen.prepare (sr); ltcSeenRestart = -1;
    mtcChase.prepare (sr); ltcMidiIn.assign (zeros.size(), 0.0f); ltcScratch.assign (zeros.size(), 0.0f);
    blockClock.reset(); ltcCmp.prepare (sr);
    aux.prepare (sr, juce::jmax (maxBlock * 4, 8192));
    tbTap.assign (zeros.size() * 2, 0.0f);   // also the silence for the pre-roll hand-over (4096 samples at a time)
    mainCap.assign (zeros.size() * 2, 0.0f);
    for (auto& m : project.mixers)                // plug-ins must know the new sample rate / block size
    {
        for (auto& st : m->stripPool) { for (auto& slot : st->slots) slot.reprepare (sampleRate, maxBlock, 2);
                                        for (auto& sd : st->sends.pool) for (auto& slot : sd->slots) slot.reprepare (sampleRate, maxBlock, 2);
                                        const auto* tr = project.findTrack (st->trackId);
                                        st->lowCut.prepare (sampleRate, maxBlock, tr != nullptr ? tr->channelCount() : 2); }
        for (auto& f : m->busPool)    { for (auto& slot : f->slots) slot.reprepare (sampleRate, maxBlock, 2);
                                        for (auto& sd : f->sends.pool) for (auto& slot : sd->slots) slot.reprepare (sampleRate, maxBlock, 2);
                                        f->lowCut.prepare (sampleRate, maxBlock, surround::channels (project.busFormat (*m, f->busId))); }      // (3.39.0: a surround bus: a filter per channel)
    }
    makeOfflinePrints();                           // (4.9.0: a render with feeds - the copies of the encoder buses' plug-ins, before the plan that uses them)
    rebuildPlan();
}

int AudioEngine::printLayout (int W, int F, std::vector<std::pair<int, int>>& map)
{
    const int lfe = immersive::DolbySettings::kBedLfe;
    std::vector<int> carriers;
    for (int c = 0; c < W; ++c) if (W <= lfe || c != lfe) carriers.push_back (c);
    const int C = juce::jmax (1, (int) carriers.size());
    map.clear();
    if (carriers.empty()) return 0;
    int k = 0;
    for (int f = 0; f < F; ++f)
    {
        if (f == lfe && W > lfe) { map.push_back ({ 0, lfe }); continue; }
        map.push_back ({ k / C, carriers[(size_t) (k % C)] }); ++k;
    }
    return juce::jmax (1, (k + C - 1) / C);
}

/** 4.9.0 (see PrintSet): message thread, from prepare(). Nothing unless this engine renders a mix's feeds (setOfflineFeeds). */
void AudioEngine::makeOfflinePrints()
{
    printSets.clear();
    if (! offlineFeeds || ! project.insertFactory) return;
    for (auto& m : project.mixers)
    {
        if (! m->immersive) continue;
        auto* enc = project.encoderBus (*m);
        if (enc == nullptr) continue;
        const int W = surround::channels (project.busFormat (*m, enc->busId)), lfe = immersive::DolbySettings::kBedLfe;
        std::vector<std::pair<int, int>> map;
        const int passes = printLayout (W, project.atmosLayout (*m).channels(), map);
        for (int i = 0; i < kChanSlots; ++i)
        {
            if (i == kPostSlot && ! project.postFaderSlots) continue;
            auto& sl = enc->slots[i];
            auto* real = sl.getProcessorUnsafe();
            if (real == nullptr || sl.bypass.get()) continue;         // (a render copy starts the plug-ins of the mixers it goes through only)
            auto set = std::make_shared<PrintSet>();
            for (int c = 0; c < W; ++c) if (W <= lfe || c != lfe) set->whole = set->whole && real->processesChannel (c);
            if (set->whole)
            {
                const auto desc = real->getDescription(), state = real->getStateBase64();
                for (int p = 0; p < passes; ++p)
                {
                    auto cp = project.insertFactory (desc, state);
                    if (cp == nullptr) break;
                    cp->setNonRealtime (true); cp->setKeyed (true);
                    cp->prepare (sampleRate, maxBlock, sl.layout());
                    set->copies.push_back (std::move (cp));
                }
                if ((int) set->copies.size() < passes) set->copies.clear();
                set->last.resize ((size_t) juce::jmax (0, real->numParams()));
                for (size_t j = 0; j < set->last.size(); ++j) set->last[j] = real->getParamNorm ((int) j);
            }
            printSets[&sl] = std::move (set);
        }
    }
}

// ------------------------------------------------------------------ plan
std::unique_ptr<AudioEngine::Plan> AudioEngine::buildPlan() const
{
    auto p = std::make_unique<Plan>();
    p->disk.assign (project.tracks.size(), nullptr);
    for (auto& t : project.tracks)
    {
        TrackPlan tp;
        tp.numCh = t.channelCount();
        for (int c = 0; c < tp.numCh; ++c) tp.inputs[c] = t.inputOf (c);
        tp.live = t.live;
        tp.alignSamples = juce::jlimit (0, (int) (0.25 * sampleRate), (int) std::lround (project.alignSamplesFor (t, sampleRate)));     // (the piece being played / recorded / worked on)
        p->tracks.push_back (tp);
    }
    for (auto& m : project.mixers)
    {
        auto mp = std::make_unique<MixerPlan>();
        mp->mixer = m.get();
        std::vector<std::unique_ptr<Node>> nodes;
        auto addNode = [&] (NodeKind k, StripState* st, BusState* bs, int ti)
        {
            auto nd = std::make_unique<Node>();
            nd->kind = k; nd->strip = st; nd->bus = bs; nd->trackIndex = ti;
            if (project.postFaderSlots)                              // 3.40.0: the post-fader slot runs only while the project's switch is on
                nd->post = st != nullptr ? &st->slots[kPostSlot] : bs != nullptr ? &bs->slots[kPostSlot] : nullptr;
            if (bs != nullptr)                                       // 3.39.0: a bus has its format's channels (a track: its stereo fold)
            {
                nd->format = project.busFormat (*m, bs->busId);            // (4.3.0: the mixer's own format for the bus, in an immersive mix)
                nd->width = surround::channels (nd->format);
                nd->speakerCh = surround::speakerChannels (nd->format);
                if (surround::isSurround (nd->format)) { nd->foldLoRo.assign ((size_t) nd->width * 2, 0.0f); surround::foldMatrix (nd->format, BusFormat::Stereo, nd->foldLoRo.data()); }
            }
            nodes.push_back (std::move (nd));
        };
        for (size_t i = 0; i < project.tracks.size(); ++i) addNode (NodeKind::Track, m->stripFor (project.tracks[i].id), nullptr, (int) i);
        for (auto& b : project.buses) if (! b.external) addNode (NodeKind::IntBus, nullptr, m->busFor (b.id), -1);
        for (auto& b : project.buses) if (b.external)   addNode (NodeKind::ExtBus, nullptr, m->busFor (b.id), -1);

        auto idOf = [&] (const Node& n) { return n.kind == NodeKind::Track ? n.strip->trackId : n.bus->busId; };
        auto indexOfId = [&] (const juce::Uuid& id) { for (size_t i = 0; i < nodes.size(); ++i) if (idOf (*nodes[i]) == id) return (int) i; return -1; };

        // the sends that are on, as edges: source -> destination
        struct Edge { int src, dst; SendState* st; };
        std::vector<Edge> edges, held;
        // an audio track taken out of this mixer (MixerState::hiddenStrips) reaches nothing in it: no sends, no output
        auto hidden = [&] (const Node& n) { return n.kind == NodeKind::Track && m->isStripHidden (n.strip->trackId); };
        for (size_t i = 0; i < nodes.size(); ++i)
        {
            SendList* list = nodes[i]->kind == NodeKind::Track ? &nodes[i]->strip->sends : nodes[i]->kind == NodeKind::IntBus ? &nodes[i]->bus->sends : nullptr;
            if (list == nullptr || hidden (*nodes[i])) continue;
            for (auto& s : list->pool)
            {
                const int d = indexOfId (s->dest);
                if (d < 0 || d == (int) i) continue;
                if (s->active()) edges.push_back ({ (int) i, d, s.get() });
                else if (s->inPlan()) held.push_back ({ (int) i, d, s.get() });     // off, but the edit's automation that is playing moves it: added below if it closes no loop
            }
        }
        // the outputs: every Audio Track / Int Bus whose output is on goes (after its fader, at unity) to its chosen bus, or - set to 'Main' - to EVERY Ext Bus
        // ticked as a main output of this mixer (none ticked: nowhere). A main Ext Bus also plays whatever is sent to it.
        {
            std::vector<int> mains;
            // (3.39.0: a surround Ext Bus is never a main output: Main and the talkback stay stereo. 4.3.0: but in an immersive mix, whose main
            //  output IS a surround bus - the encoder bus; the talkback and a cue mixer that follows take its Lo/Ro fold.)
            for (size_t i = 0; i < nodes.size(); ++i) if (nodes[i]->kind == NodeKind::ExtBus && nodes[i]->bus->isMain.get() && (m->immersive || ! surround::isSurround (nodes[i]->format))) mains.push_back ((int) i);
            if (! mains.empty())
            {
                auto& mainNode = *nodes[(size_t) mains.front()];
                mainNode.isMainOut = true;                                         // the first one is "the" main output (talkback playback, a cue mixer that follows)
                if (m->immersive && surround::isSurround (mainNode.format))
                {
                    mainNode.encoder = true;
                    const int heardAs = mainNode.bus->monitor.load (std::memory_order_relaxed);
                    mainNode.monitorFormat = immersive::monitorFormat (mainNode.format, heardAs);
                    if (immersive::monitorIsBinaural (heardAs) && offlineMixerId.isNull())       // (4.5.0: not in an offline render - nothing there is heard)
                    {
                        // 4.4.0: on headphones - the bus mixes for the room's own speakers (monitorFormat is the room's), and everything sent to
                        // it is gathered again by binaural mode for fermata's own headphone render (Headphones)
                        auto ph = std::make_unique<Headphones>();
                        const int w = mainNode.width;
                        ph->rate = sampleRate > 0.0 ? sampleRate : 48000.0;
                        ph->renderer.prepare (ph->rate, immersive::binauralSpeakers (mainNode.format));
                        ph->acc.setSize (binaural::kDistances * w + 2, maxBlock); ph->acc.clear();
                        ph->out.setSize (2, maxBlock); ph->out.clear();
                        immersive::bedRoomModes (mainNode.format, m->dolby, ph->chMode);
                        const auto& lay = surround::layout (surround::speakersOf (mainNode.format));
                        for (int c = 0; c < lay.count; ++c)                      // (an LFE goes to the renderer, which plays it to both ears with no model at any distance)
                            if (surround::info (lay.spk[c]).lfe) ph->chMode[c] = binaural::Mid;
                        mainNode.phones = std::move (ph);
                    }
                }
            }
            for (size_t i = 0; i < nodes.size(); ++i)
            {
                Flag* on = nullptr; const juce::Uuid* dest = nullptr; SendState* st = nullptr;
                if (nodes[i]->kind == NodeKind::Track)       { on = &nodes[i]->strip->outOn; dest = &nodes[i]->strip->outDest; st = &nodes[i]->strip->outSend; }
                else if (nodes[i]->kind == NodeKind::IntBus) { on = &nodes[i]->bus->outOn;   dest = &nodes[i]->bus->outDest;   st = &nodes[i]->bus->outSend; }
                if (on == nullptr || ! on->get() || hidden (*nodes[i])) continue;
                const int d = dest->isNull() ? -1 : indexOfId (*dest);
                if (d >= 0) { if (d != (int) i) edges.push_back ({ (int) i, d, st }); continue; }
                for (int mi : mains) if (mi != (int) i) edges.push_back ({ (int) i, mi, st });   // 'Main' (or the chosen bus is gone): every main output
            }
        }
        // the held sends (see SendState::autoHeld): only where they close no loop with what is really connected - the check that refuses a looping send
        // (Project::sendAllowed) only looks at sends that are on, and the order below would break a loop by cutting whichever path comes first
        for (auto& h : held)
        {
            std::vector<bool> seen (nodes.size(), false);
            std::vector<int> todo { h.dst };
            bool loops = false;
            while (! todo.empty() && ! loops)
            {
                const int n = todo.back(); todo.pop_back();
                if (n == h.src) { loops = true; break; }
                if (seen[(size_t) n]) continue;
                seen[(size_t) n] = true;
                for (auto& e : edges) if (e.src == n && ! seen[(size_t) e.dst]) todo.push_back (e.dst);
            }
            if (! loops) edges.push_back (h);
        }
        // put the channels in an order where every channel follows the ones that feed it (ties keep the list order)
        std::vector<int> pos (nodes.size(), -1), indeg (nodes.size(), 0);
        for (auto& e : edges) ++indeg[(size_t) e.dst];
        std::vector<int> ordered;
        std::vector<bool> done (nodes.size(), false);
        for (size_t round = 0; round < nodes.size(); ++round)
        {
            int pick = -1;
            for (size_t i = 0; i < nodes.size() && pick < 0; ++i) if (! done[i] && indeg[i] == 0) pick = (int) i;
            if (pick < 0) { for (size_t i = 0; i < nodes.size() && pick < 0; ++i) if (! done[i]) pick = (int) i; }   // a loop (cannot normally happen): break it
            done[(size_t) pick] = true; pos[(size_t) pick] = (int) ordered.size(); ordered.push_back (pick);
            for (auto& e : edges) if (e.src == pick) --indeg[(size_t) e.dst];
        }
        for (auto& e : edges)
            if (pos[(size_t) e.dst] > pos[(size_t) e.src])
            {
                SendPlan sp; sp.st = e.st; sp.dest = nodes[(size_t) e.dst].get();
                // 3.39.0: how the source's channels reach the destination's (see SendPlan)
                auto& src = *nodes[(size_t) e.src]; auto& dst = *sp.dest;
                const int trackCh = src.kind == NodeKind::Track ? p->tracks[(size_t) src.trackIndex].numCh : 0;
                sp.dstCh = dst.width; sp.dstFormat = dst.format;
                if (! surround::isSurround (dst.format))
                {
                    if (surround::isSurround (src.format)) { sp.kind = SendPlan::Kind::Fold; sp.srcCh = src.width; }     // a surround bus into a stereo channel: Lo/Ro
                    else                                   { sp.kind = SendPlan::Kind::Direct; sp.srcCh = 2; }
                }
                else if (src.kind == NodeKind::Track)
                {
                    if (trackCh <= 2) { sp.kind = SendPlan::Kind::Pan; sp.srcCh = juce::jmax (1, trackCh); sp.stripPans = true; }
                    else              { sp.kind = SendPlan::Kind::Across; sp.srcCh = trackCh; }
                }
                else if (! surround::isSurround (src.format)) { sp.kind = SendPlan::Kind::Pan; sp.srcCh = 2; sp.stripPans = false; }
                else if (src.format == dst.format && ! (dst.encoder && (dst.monitorFormat != dst.format || immersive::activeTrim (dst.monitorFormat, m->dolby) != nullptr || immersive::detail::fiveFamily (dst.monitorFormat) || offlineFeeds)))       // (4.5.0: or its channels are being captured for the file - a copy has none to give)
                                                              { sp.kind = SendPlan::Kind::Direct; sp.srcCh = src.width; }
                else                                          { sp.kind = SendPlan::Kind::Fold; sp.srcCh = src.width; }
                if (sp.kind == SendPlan::Kind::Fold)
                {
                    // 4.3.0: into an encoder bus heard in another layout - folded to that layout, and that placed on the room's speakers
                    // (4.4.0: under Dolby's downmix and trim settings)
                    if (dst.encoder && surround::isSurround (src.format)) sp.matrix = immersive::busPath (src.format, dst.format, dst.monitorFormat, m->dolby);
                    else { sp.matrix.assign ((size_t) sp.srcCh * (size_t) sp.dstCh, 0.0f); surround::foldMatrix (src.format, dst.format, sp.matrix.data()); }
                }
                if (sp.kind == SendPlan::Kind::Pan && dst.encoder)
                {
                    // 4.3.0: a mono / stereo source into the encoder bus - an object is panned for the layout that is heard, a bed source into
                    // the 7.1.2 bed; 'post' takes either to the room's speakers (empty: an object heard in the room's own layout, as before)
                    // (4.4.0: under Dolby's downmix and trim settings; an object's trims go by where it is, block by block)
                    auto path = immersive::panPath (dst.format, dst.monitorFormat, e.st->bed.get(), m->dolby);
                    sp.dstFormat = path.panFormat; sp.post = std::move (path.post);
                    sp.trimSurroundDb = path.trimSurroundDb; sp.trimHeightDb = path.trimHeightDb; sp.roomBalance = path.roomBalance;
                    sp.binObject = ! e.st->bed.get();
                }
                nodes[(size_t) e.src]->sends.push_back (std::move (sp));
                nodes[(size_t) e.dst]->receives = true;
            }
        for (int idx : ordered)
        {
            auto& nd = nodes[(size_t) idx];
            if (nd->receives) nd->incoming.setSize (nd->width, maxBlock);
            mp->order.push_back (std::move (nd));
        }
        for (auto& nd : mp->order)                             // 3.39.0: the mixer that holds the Dolby Atmos Composer always runs (see mixerHasOutput)
        {
            const InsertSlot* sl = nd->kind == NodeKind::Track ? nd->strip->slots : nd->bus->slots;
            for (int i = 0; i < kNumSlots + (nd->post != nullptr ? 1 : 0) && ! mp->keepRunning; ++i)       // (3.40.0: the post-fader slot too, while it runs)
                if (const auto* pr = sl[i].getProcessorUnsafe(); pr != nullptr && Project::atmosLinkOf (pr->getDescription()) == Project::AtmosLink::Composer) mp->keepRunning = true;
        }
        if (! offlineMixerId.isNull())                     // (every mixer gets its taps: a bounce can use a different mixer for each piece)
        {
            int next = 0;
            std::vector<int> idxOf (offlineTaps.size(), -1);
            for (size_t i = 0; i < offlineTaps.size(); ++i) idxOf[i] = next++;
            for (auto& nd : mp->order)
            {
                const auto id = nd->kind == NodeKind::Track ? nd->strip->trackId : nd->bus->busId;
                const auto it = std::find (offlineTaps.begin(), offlineTaps.end(), id);
                nd->tapIdx = it != offlineTaps.end() ? idxOf[(size_t) (it - offlineTaps.begin())] : -1;
                const auto ip = std::find (offlinePreTaps.begin(), offlinePreTaps.end(), id);
                nd->tapPreIdx = ip != offlinePreTaps.end() ? (int) offlineTaps.size() + (int) (ip - offlinePreTaps.begin()) : -1;
            }
            // 4.5.0 (the Dolby Atmos file): the feeds of an immersive mix's encoder bus, as the file holds them (Project::atmosLayout) - one
            // more capture after the taps. Every send into the encoder bus is told what it is there.
            // 4.9.0: the LFE's low-pass of the Dolby Atmos file (the Atmos tab's tick box), heard: on the encoder bus's LFE speaker
            if (m->immersive && project.mastering.atmos.lfeLowPass)
                for (auto& nd : mp->order)
                    if (nd->encoder && nd->width > immersive::DolbySettings::kBedLfe)
                    {
                        mp->lfeOn = true;
                        mp->lfeRoom.design ((double) juce::jlimit (AtmosExportSettings::kMinLfeHz, AtmosExportSettings::kMaxLfeHz, project.mastering.atmos.lfeHz), sampleRate);
                    }
            if (offlineFeeds && m->immersive)
            {
                Node* enc = nullptr;
                for (auto& nd : mp->order) if (nd->encoder) enc = nd.get();
                if (enc != nullptr)
                {
                    const auto lay = project.atmosLayout (*m);
                    mp->feedIdx = (int) offlineTaps.size() + (int) offlinePreTaps.size();
                    mp->feedChannels = lay.channels();
                    mp->capTmp.setSize (kMaxBusChannels, maxBlock);
                    for (auto& nd : mp->order)
                        for (auto& sp : nd->sends)
                        {
                            if (sp.dest != enc) continue;
                            const auto* f = lay.feedOf (sp.st);
                            if (f == nullptr) continue;
                            if (f->kind == Project::AtmosFeed::Kind::Object && sp.kind == SendPlan::Kind::Pan) { sp.capKind = 1; sp.capFirst = Project::AtmosLayout::kBedChannels + f->firstObject; }
                            else if (f->kind == Project::AtmosFeed::Kind::Bed && sp.kind == SendPlan::Kind::Pan) sp.capKind = 2;
                            else if (f->kind == Project::AtmosFeed::Kind::Bus && (sp.kind == SendPlan::Kind::Fold || sp.kind == SendPlan::Kind::Across)) { sp.capKind = 3; sp.capMap = f->channelMap; }
                        }
                    // 4.9.0: the print - the copies of the encoder bus's plug-ins for the feeds (MixerPlan::PrintSlot; made in prepare)
                    if (enc->bus != nullptr)
                    {
                        const int W = enc->width, lfe = immersive::DolbySettings::kBedLfe;
                        mp->printPasses = printLayout (W, mp->feedChannels, mp->printMap);
                        for (int i = 0; i < kChanSlots; ++i)
                        {
                            if (i == kPostSlot && ! project.postFaderSlots) continue;
                            auto* sl = &enc->bus->slots[i];
                            auto* real = sl->getProcessorUnsafe();
                            if (real == nullptr || sl->bypass.get()) continue;
                            const auto name = "\"" + real->getName() + "\" on the encoder bus";
                            const auto found = printSets.find (sl);
                            auto set = found != printSets.end() ? found->second : nullptr;
                            bool whole = set != nullptr ? set->whole : true;
                            if (set == nullptr) for (int c = 0; c < W; ++c) if (W <= lfe || c != lfe) whole = whole && real->processesChannel (c);
                            if (! whole) { mp->printNotes.add (name + " is NOT in the file: it does not work on every channel of the bus" + (real->layoutNote().isNotEmpty() ? " (" + real->layoutNote() + ")." : juce::String ("."))); continue; }
                            if (set == nullptr || (int) set->copies.size() < mp->printPasses) { mp->printNotes.add (name + " is NOT in the file: a copy of it could not be made."); continue; }
                            MixerPlan::PrintSlot ps; ps.slot = sl; ps.post = i == kPostSlot; ps.set = set;
                            const int lat = juce::jmax (0, set->copies.front()->getLatencySamples());
                            mp->printNotes.add (name + " is in the file: a copy of it works on every bed channel and object"
                                                + (set->copies.front()->hasKey() ? juce::String (", with the whole mix on its side-chain input (a compressor or limiter set to its external side chain treats the file as it treats the bus).")
                                                                                 : juce::String (". It has no side-chain input: an equaliser is in the file exactly as you hear it; a plug-in that reacts to level would act on each part alone."))
                                                + (lat != sl->latencySamples() ? " (Its copies report another delay than it does: check the file against the stereo master.)" : ""));
                            mp->printLat += lat;
                            mp->print.push_back (std::move (ps));
                        }
                        if (! mp->print.empty()) { mp->printBuf.setSize (kMaxBusChannels, maxBlock); mp->printKey.setSize (kMaxBusChannels, maxBlock); }
                    }
                }
            }
        }
        // ---- delay compensation: every path through the mixer is made equally long, so a plug-in that holds the sound back (look-ahead,
        // linear phase) on one channel does not put that channel out of time with the others.
        {
            auto chainLat = [] (const InsertSlot* sl, int count) { int t = 0; for (int i = 0; i < count; ++i) t += sl[i].latencySamples(); return t; };
            for (auto& nd : mp->order)
            {
                // a strip or Int Bus made after the device started (a new track, a new cue mixer) still has the default 48 kHz design: it is designed
                // for the rate the device runs at before it goes into the plan (an 80 Hz low cut cut at 160 Hz at 96 kHz until the device restarted)
                auto* lc = nd->kind == NodeKind::Track ? &nd->strip->lowCut : nd->kind == NodeKind::IntBus ? &nd->bus->lowCut : nullptr;
                if (lc == nullptr) continue;
                const int numCh = nd->kind == NodeKind::Track ? p->tracks[(size_t) nd->trackIndex].numCh : nd->width;
                if (sampleRate > 0.0 && lc->preparedRate() != sampleRate) lc->prepare (sampleRate, maxBlock, numCh);
                lc->ensureChannels (numCh);                                             // (a surround track or bus: a low cut per channel)
            }
            for (auto& nd : mp->order)                                       // nodes come after all the nodes that feed them
            {
                const int lc = nd->kind == NodeKind::Track ? nd->strip->lowCut.latencySamples() : nd->kind == NodeKind::IntBus ? nd->bus->lowCut.latencySamples() : 0;
                const int own = lc + (nd->kind == NodeKind::Track ? chainLat (nd->strip->slots, kNumSlots) : chainLat (nd->bus->slots, kNumSlots));
                nd->outLat = nd->inLat + own;                                // (after the inserts before the fader: where the fader and the pan act)
                nd->postLat = nd->post != nullptr ? nd->post->latencySamples() : 0;     // 3.40.0: the post-fader slot's own delay (see Node::takesPost)
                for (auto& sp : nd->sends)
                {
                    sp.viaPost = nd->takesPost (sp);                         // (decided here, once: the audio thread reads the flag)
                    sp.dest->inLat = juce::jmax (sp.dest->inLat, nd->sendLat (sp) + chainLat (sp.st->slots, kSendSlots));
                }
            }
            int longest = 0;
            int vcaLat[kMaxVcas] = {};
            for (auto& nd : mp->order)
            {
                // where each automatable control acts, how late the sound is there (the automation reads its lane that much earlier: see AutomationPlan).
                // A spot mic's alignment delay comes before every control of its track (input gain, low cut, inserts, fader, pan, sends) and is not
                // compensated - the track is heard later on purpose - so its controls are that much later too (a lane drawn under a note of the spot
                // landed early by the alignment, 5 - 30 ms). It is not in inLat / outLat, which line the paths up.
                {
                    const int align = nd->kind == NodeKind::Track ? juce::jmax (0, p->tracks[(size_t) nd->trackIndex].alignSamples) : 0;
                    InsertSlot* sl = nd->kind == NodeKind::Track ? nd->strip->slots : nd->bus->slots;
                    int at = align + nd->inLat + (nd->kind == NodeKind::Track ? nd->strip->lowCut.latencySamples() : nd->kind == NodeKind::IntBus ? nd->bus->lowCut.latencySamples() : 0);   // (the low cut sits before the inserts)
                    for (int i = 0; i < kNumSlots; ++i) { sl[i].autoLat.store (at, std::memory_order_relaxed); sl[i].posLat.store (at - align, std::memory_order_relaxed); at += sl[i].latencySamples(); }
                    sl[kPostSlot].autoLat.store (at, std::memory_order_relaxed); sl[kPostSlot].posLat.store (at - align, std::memory_order_relaxed);     // 3.40.0: after the fader = after the inserts (at == align + outLat)
                    // what a send (or the output) takes from this channel: after the post-fader slot or before it (Node::sendLat); a send that is not in
                    // the plan (off, not automated) as if it were a stereo one - turning it on rebuilds the plan
                    auto latOf = [&nd] (const SendState* s)
                    {
                        for (auto& sp : nd->sends) if (sp.st == s) return nd->sendLat (sp);
                        return nd->outLat + (nd->post != nullptr && ! s->pre.get() && s->followMute.get() ? nd->postLat : 0);
                    };
                    auto& latIn  = nd->kind == NodeKind::Track ? nd->strip->autoLatIn  : nd->bus->autoLatIn;
                    auto& latOut = nd->kind == NodeKind::Track ? nd->strip->autoLatOut : nd->bus->autoLatOut;
                    latIn.store (align + nd->inLat, std::memory_order_relaxed); latOut.store (align + nd->outLat, std::memory_order_relaxed);
                    if (SendList* list = nd->kind == NodeKind::Track ? &nd->strip->sends : nd->kind == NodeKind::IntBus ? &nd->bus->sends : nullptr)
                        for (auto& s : list->pool)                   // (a send not in the plan - off, and not automated - as if nothing held it back; turning it on rebuilds the plan)
                        {
                            int a = align + latOf (s.get());
                            for (auto& ss : s->slots) { ss.autoLat.store (a, std::memory_order_relaxed); ss.posLat.store (a - align, std::memory_order_relaxed); a += ss.latencySamples(); }
                            s->autoLat.store (a, std::memory_order_relaxed);
                        }
                    for (auto& sp : nd->sends) sp.st->autoLat.store (align + sp.dest->inLat, std::memory_order_relaxed);     // its level is applied after its inserts AND its delay line
                    {   // 3.39.0: the output's own inserts (never automated, but their plug-ins are told their play position too)
                        auto& os = nd->kind == NodeKind::Track ? nd->strip->outSend : nd->bus->outSend;
                        int a = align + latOf (&os);
                        for (auto& ss : os.slots) { ss.autoLat.store (a, std::memory_order_relaxed); ss.posLat.store (a - align, std::memory_order_relaxed); a += ss.latencySamples(); }
                    }
                    const juce::uint32 vm = nd->kind == NodeKind::Track ? nd->strip->vcaMask.load (std::memory_order_relaxed) : nd->kind == NodeKind::IntBus ? nd->bus->vcaMask.load (std::memory_order_relaxed) : 0u;
                    for (int v = 0; v < kMaxVcas; ++v) if (vm & (1u << v)) vcaLat[v] = juce::jmax (vcaLat[v], align + nd->outLat);
                }
                for (auto& sp : nd->sends)
                    sp.delay.init (sp.dest->inLat - (nd->sendLat (sp) + chainLat (sp.st->slots, kSendSlots)), sp.dstCh);     // (3.39.0: after the panning / fold: the destination's channels)
                if (nd->kind == NodeKind::Track && nd->inLat > 0)
                    nd->srcDelay.init (nd->inLat, juce::jlimit (1, (int) kMaxTrackChannels, p->tracks[(size_t) nd->trackIndex].numCh));
                if (nd->kind == NodeKind::Track && p->tracks[(size_t) nd->trackIndex].alignSamples > 0)     // spot-mic alignment: on purpose, so NOT compensated
                    nd->alignDelay.init (p->tracks[(size_t) nd->trackIndex].alignSamples, juce::jlimit (1, (int) kMaxTrackChannels, p->tracks[(size_t) nd->trackIndex].numCh));
                if (nd->kind == NodeKind::ExtBus) longest = juce::jmax (longest, nd->postOutLat());       // (3.40.0: an Ext Bus's outputs come after its post-fader slot)
            }
            for (auto& nd : mp->order) if (nd->kind == NodeKind::ExtBus) nd->outDelay.init (longest - nd->postOutLat(), nd->width);
            for (auto& nd : mp->order) if (nd->phones != nullptr) nd->phones->delay.init (longest - nd->inLat, 2);      // (4.4.0: the headphone pair leaves from the bus's input: no plug-in of the bus is in it)
            if (mp->mixer != nullptr) for (int v = 0; v < kMaxVcas; ++v) mp->mixer->vcas[v].autoLat.store (vcaLat[v], std::memory_order_relaxed);
            mp->latency = longest;
            int tapLongest = 0;
            for (auto& nd : mp->order)                                       // (3.40.0: the post-fader tap is after the post-fader slot, the pre-fader one before it)
            {
                if (nd->tapIdx >= 0)    tapLongest = juce::jmax (tapLongest, nd->postOutLat());
                if (nd->tapPreIdx >= 0) tapLongest = juce::jmax (tapLongest, nd->outLat);
            }
            if (mp->feedIdx >= 0) for (auto& nd : mp->order) if (nd->encoder) tapLongest = juce::jmax (tapLongest, nd->inLat + mp->printLat);       // (4.5.0: the feeds are taken where they arrive at the encoder bus; 4.9.0: and then go through the print)
            for (auto& nd : mp->order)
            {
                if (nd->tapIdx >= 0)    nd->tapDelay.init (tapLongest - nd->postOutLat(), nd->width);
                if (nd->tapPreIdx >= 0) nd->tapDelayPre.init (tapLongest - nd->outLat, nd->width);
                for (auto& sp : nd->sends)
                    if (sp.capKind != 0) sp.capDelay.init (sp.delay.len + tapLongest - sp.dest->inLat - mp->printLat, sp.capKind == 2 ? Project::AtmosLayout::kBedChannels : sp.srcCh);       // (4.9.0: the print's copies are as late as the plug-ins they copy)
                if (nd->encoder && ! mp->print.empty())
                {
                    // the key of each copied slot is held back as the feeds are - less what the bus's plug-ins before it that are NOT copied hold the bus back
                    int notCopied = 0;
                    auto copied = [&] (const InsertSlot* sl) { for (auto& ps : mp->print) if (ps.slot == sl) return true; return false; };
                    const int hold = tapLongest - nd->inLat - mp->printLat;
                    for (int i = 0; i < kChanSlots; ++i)
                    {
                        if (i == kPostSlot && ! project.postFaderSlots) continue;
                        auto* sl = &nd->bus->slots[i];
                        if (copied (sl)) { for (auto& ps : mp->print) if (ps.slot == sl) ps.keyDelay.init (juce::jmax (0, hold - notCopied), nd->width); }
                        else notCopied += sl->latencySamples();
                    }
                }
            }
            mp->tapLatency = tapLongest;
        }
        mp->chanBuf.setSize (kMaxTrackChannels, maxBlock);
        mp->pre.setSize (kMaxBusChannels, maxBlock); mp->post.setSize (kMaxBusChannels, maxBlock); mp->preSend.setSize (kMaxBusChannels, maxBlock);     // (3.39.0: as wide as the widest bus)
        mp->sendTmp.setSize (kMaxBusChannels, maxBlock);
        {   // for running side by side with the other mixers (see process)
            const int outs = juce::jmax (8, deviceOutputs);
            mp->outScratch.setSize (outs, maxBlock);
            mp->outPtrs.assign ((size_t) outs, nullptr);
            int extCh = 0;
            for (auto& nd : mp->order) if (nd->kind == NodeKind::ExtBus) extCh += nd->width;
            mp->touched.assign ((size_t) (extCh + 2), -1);
        }
        p->mixers.push_back (std::move (mp));
    }
    p->jobs.resize (p->mixers.size());
    p->followers.assign (p->mixers.size(), nullptr);
    p->outChannels = juce::jmax (8, deviceOutputs);
    return p;
}

void AudioEngine::rebuildPlan()
{
    const juce::ScopedLock sl (planLock);
    // mixers' strip pools must be complete before the audio thread can see them
    project.syncMixers();
    planLatencySig.store (latencySignature (true));
    auto fresh = buildPlan();
    auto* old = plan.exchange (fresh.release());
    if (! running.load()) lastPlanSeen.store (nullptr);       // no audio thread to pick it up: nothing to carry over into the new plan
    if (waitForAudioThread()) delete old;           // (if the audio thread stalled, the old plan is left in memory rather than freed under it)
                                                    // (the audio thread has moved the sound in the old plan's delay lines into the new one by now: see carryOver)
    ensurePreRoll();                                 // a track patched to a new input starts being kept for the pre-roll
}

juce::uint64 AudioEngine::latencySignature (bool refresh) const
{
    juce::uint64 sig = 17;                                  // (unsigned: the multiplication is meant to wrap)
    auto one = [&] (InsertSlot* sl, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            if (refresh) sl[i].refreshLatency();
            sig = sig * 1000003u + (juce::uint64) (sl[i].latencySamples() + (sl[i].mightBeLoaded() ? 5 : 3) + (sl[i].bypass.get() ? 11 : 0));
        }
    };
    // 3.40.0: while a post-fader slot delays its channel, which of its sends take their sound after it (Node::takesPost) changes their lateness: the
    // switches that decide it (PRE, follow mute) count then, so flipping one lines the paths up again (they are left out otherwise: nothing changes)
    auto postSends = [&] (const InsertSlot& post, const SendList& l)
    {
        if (! project.postFaderSlots || post.latencySamples() <= 0) return;
        for (auto& sd : l.pool) sig = sig * 1000003u + (juce::uint64) ((sd->pre.get() ? 2 : 1) + (sd->followMute.get() ? 4 : 0));
    };
    sig = sig * 1000003u + (project.postFaderSlots ? 19u : 13u);
    for (auto& m : project.mixers)
    {
        for (auto& st : m->stripPool) { one (st->slots, kChanSlots); for (auto& sd : st->sends.pool) one (sd->slots, kSendSlots); one (st->outSend.slots, kSendSlots);     // (3.40.0: the post-fader slot too)
                                        sig = sig * 1000003u + st->vcaMask.load (std::memory_order_relaxed);        // (which VCAs control it: a VCA lane's lateness follows its channels)
                                        sig = sig * 1000003u + (juce::uint64) (st->lowCut.latencySamples() + 7);
                                        postSends (st->slots[kPostSlot], st->sends); }
        for (auto& f : m->busPool)    { one (f->slots, kChanSlots); for (auto& sd : f->sends.pool) one (sd->slots, kSendSlots); one (f->outSend.slots, kSendSlots);
                                        sig = sig * 1000003u + f->vcaMask.load (std::memory_order_relaxed);
                                        sig = sig * 1000003u + (juce::uint64) (f->lowCut.latencySamples() + 7);
                                        postSends (f->slots[kPostSlot], f->sends); }
    }
    return sig;
}

void AudioEngine::checkLatency()
{
    if (sampleRate <= 0.0 || plan.load() == nullptr) return;
    if (latencySignature (true) != planLatencySig.load()) rebuildPlan();
}

int AudioEngine::mixerLatency (const MixerState* m) const
{
    if (auto* pl = plan.load (std::memory_order_acquire))
        for (auto& mp : pl->mixers) if (mp->mixer == m) return mp->latency;
    return 0;
}

void AudioEngine::setPlaybackMonitorGain (float gain) noexcept
{
    if (playSession != nullptr) playSession->monitorGain.store (juce::jlimit (0.0f, 4.0f, gain), std::memory_order_relaxed);
}

int AudioEngine::playMixerLatency (const juce::Uuid& editId) const
{
    if (auto* pl = plan.load (std::memory_order_acquire))
    {
        if (! editId.isNull()) for (auto& mp : pl->mixers) if (mp->mixer->editId == editId) return mp->latency;
        if (! pl->mixers.empty()) return pl->mixers.front()->latency;
    }
    return 0;
}

double AudioEngine::heardDelaySeconds (const juce::Uuid& editId) const
{
    const double sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    return (double) playMixerLatency (editId) / sr + devOutLatency.load (std::memory_order_relaxed) + 0.001 * converterMs.load (std::memory_order_relaxed);
}

int AudioEngine::offlineFeedChannels() const
{
    if (auto* pl = plan.load (std::memory_order_acquire))
        for (auto& mp : pl->mixers) if (mp->mixer->id == offlineMixerId) return mp->feedIdx >= 0 ? mp->feedChannels : 0;
    return 0;
}

juce::StringArray AudioEngine::offlinePrintNotes() const
{
    if (auto* pl = plan.load (std::memory_order_acquire))
        for (auto& mp : pl->mixers) if (mp->mixer->id == offlineMixerId) return mp->printNotes;
    return {};
}

int AudioEngine::offlineLatency() const
{
    if (auto* pl = plan.load (std::memory_order_acquire))
        for (auto& mp : pl->mixers) if (mp->mixer->id == offlineMixerId) return mp->tapLatency;
    return 0;
}

void AudioEngine::setSessionMode (bool on)
{
    sessionMode.store (on);
    const juce::ScopedLock sl (planLock);
    ensurePreRoll();
}

void AudioEngine::setPreRollSeconds (int seconds)
{
    seconds = juce::jlimit (kPreRollMin, kPreRollMax, seconds);
    if (seconds == preRollSeconds.load()) return;
    preRollSeconds.store (seconds);
    const juce::ScopedLock sl (planLock);
    ensurePreRoll();                                 // (does nothing while recording: Stop calls it again)
}

void AudioEngine::ensurePreRoll()
{
    const juce::ScopedLock sl (planLock);
    if (isRecording()) return;                       // the ring a recording is reading from must stay where it is
    auto* cur = preRollPtr.load();
    if (! sessionMode.load() || sampleRate <= 0.0)
    {
        wantedRingInputs.clear(); wantedRingCap = 0;
        delete ringBuilder.ready.exchange (nullptr);
        if (cur != nullptr) { preRollPtr.store (nullptr); if (waitForAudioThread()) delete cur; }
        return;
    }
    std::vector<int> used;
    for (auto& t : project.tracks)
        for (int c = 0; c < t.channelCount(); ++c)
        {
            const int idx = t.inputOf (c);
            if (idx >= 0 && idx < kMaxInputs && std::find (used.begin(), used.end(), idx) == used.end()) used.push_back (idx);
        }
    std::sort (used.begin(), used.end());
    const int preLen = (int) std::lround ((double) preRollSeconds.load() * sampleRate);
    const int cap = preLen + (int) std::lround (2.0 * sampleRate);       // two seconds of room while the pre-roll is handed to the files
    if (cur != nullptr && cur->inputs == used && cur->cap == cap) { wantedRingInputs = used; wantedRingCap = cap; return; }
    if (wantedRingCap == cap && wantedRingInputs == used) { servicePreRoll(); return; }     // already being made
    wantedRingInputs = used; wantedRingCap = cap;
    ringBuilder.request (used, cap, preLen);        // made in the background (it can be over 100 MB): servicePreRoll puts it in place
}

void AudioEngine::RingBuilder::run()
{
    td::crashreport::nameThisThread (getThreadName());                // (3.17.0: named for the log)
    while (! threadShouldExit())
    {
        std::vector<int> inputs; int cap = 0, preLen = 0;
        {
            const juce::ScopedLock sl (lock);
            if (pending) { inputs = wantInputs; cap = wantCap; preLen = wantPre; pending = false; }
        }
        if (cap <= 0) { wait (500); continue; }
        auto* fresh = new PreRoll();
        fresh->cap = cap; fresh->preLen = preLen; fresh->inputs = inputs;
        fresh->slotOf.assign ((size_t) kMaxInputs, -1);
        for (size_t i = 0; i < inputs.size(); ++i) fresh->slotOf[(size_t) inputs[i]] = (int) i;
        fresh->data.assign (inputs.size() * (size_t) cap, 0.0f);       // (the memory is touched here, not on the message or the audio thread)
        delete ready.exchange (fresh);                                   // (one made before it and never put in place is no longer wanted)
    }
}

void AudioEngine::servicePreRoll()
{
    const juce::ScopedLock sl (planLock);
    if (ringBuilder.ready.load() == nullptr || isRecording()) return;     // (while recording the ring in use stays: the new one goes in after Stop)
    auto* fresh = ringBuilder.ready.exchange (nullptr);
    if (! sessionMode.load() || fresh->inputs != wantedRingInputs || fresh->cap != wantedRingCap) { delete fresh; return; }      // asked for something else since
    auto* old = preRollPtr.exchange (fresh);
    if (old != nullptr && waitForAudioThread()) delete old;
}

bool AudioEngine::waitForPreRoll (int maxMs)
{
    const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) juce::jmax (0, maxMs);
    for (;;)
    {
        servicePreRoll();
        auto* cur = preRollPtr.load();
        if (wantedRingCap == 0 || (cur != nullptr && cur->inputs == wantedRingInputs && cur->cap == wantedRingCap)) return true;
        if (juce::Time::getMillisecondCounter() >= deadline) return false;
        juce::Thread::sleep (2);
    }
}

/** Hands the samples [from, to) of the ring to every file and live waveform of the session, in order, at most 4096 at a time. */
void AudioEngine::deliverFromRing (RecordingSession& rs, juce::int64 from, juce::int64 to)
{
    auto* pr = rs.ring;
    if (pr == nullptr) return;
    const float* ptrs[kMaxTrackChannels];
    while (from < to)
    {
        const int o = (int) (from % pr->cap);
        const int len = (int) juce::jmin<juce::int64> (to - from, juce::jmin (4096, pr->cap - o));
        for (auto& rt : rs.tracks)
        {
            for (int c = 0; c < rt.route.numCh; ++c)
            {
                const int idx = rt.route.inputs[c];
                const int slot = (idx >= 0 && idx < (int) pr->slotOf.size()) ? pr->slotOf[(size_t) idx] : -1;
                ptrs[c] = slot >= 0 ? pr->data.data() + (size_t) slot * (size_t) pr->cap + o : zeros.data();
            }
            if (! rt.writer->write (ptrs, len)) rs.overruns.fetch_add (1);
            rt.peaks->add (ptrs, rt.route.numCh, len);
            if (rt.feed != nullptr) rt.feed->add (ptrs, rt.route.numCh, len);         // 3.59.0: for its colours while it records
        }
        from += len;
    }
    writerThread.notify();                          // once for all the files (not once per file per block)
}

bool AudioEngine::waitForAudioThread()
{
    if (! running.load()) return true;
    const auto c0 = blockCounter.load();
    const auto deadline = juce::Time::getMillisecondCounter() + 500;
    while (blockCounter.load() < c0 + 2 && juce::Time::getMillisecondCounter() < deadline && running.load())
        juce::Thread::sleep (2);
    const bool ok = blockCounter.load() >= c0 + 2 || ! running.load();
    if (! ok) neverStalled.store (false, std::memory_order_relaxed);       // whatever the caller was taking away is leaked now, and may still be in use: see audioThreadNeverStalled
    return ok;
}

/** 4.9.0, the print (MixerPlan::PrintSlot): the feeds of this block through the copies of one plug-in of the encoder bus, keyed by the bus's
    own sound as that plug-in is about to get it. Audio thread of an offline render. */
void AudioEngine::printSlot (MixerPlan& mp, MixerPlan::PrintSlot& ps, juce::AudioBuffer<float>& busView, int n) noexcept
{
    auto& cap = (*captureBufs)[(size_t) mp.feedIdx];
    const int W = juce::jmin (busView.getNumChannels(), mp.printBuf.getNumChannels(), mp.printKey.getNumChannels());
    if (W < 1 || n > mp.printBuf.getNumSamples() || n > cap.getNumSamples() || ps.set == nullptr || ps.set->copies.empty()) return;
    auto& copies = ps.set->copies; auto& last = ps.set->last;
    for (int c = 0; c < W; ++c) mp.printKey.copyFrom (c, 0, busView, c, 0, n);
    if (ps.keyDelay.len > 0) ps.keyDelay.run (mp.printKey.getArrayOfWritePointers(), W, n);
    const juce::AudioBuffer<float> key (mp.printKey.getArrayOfWritePointers(), W, n);
    if (auto* real = ps.slot->getProcessorUnsafe())                        // the copies follow the plug-in's own settings (an automated one moves)
    {
        const int np = juce::jmin ((int) last.size(), real->numParams());
        for (int j = 0; j < np; ++j)
            if (const float v = real->getParamNorm (j); v != last[(size_t) j]) { last[(size_t) j] = v; for (auto& cp : copies) cp->setParamNorm (j, v); }
    }
    const int F = juce::jmin ((int) mp.printMap.size(), cap.getNumChannels());
    for (int p = 0; p < (int) copies.size(); ++p)
    {
        juce::AudioBuffer<float> buf (mp.printBuf.getArrayOfWritePointers(), W, n);
        buf.clear();
        bool any = false;
        for (int f = 0; f < F; ++f)
            if (mp.printMap[(size_t) f].first == p && mp.printMap[(size_t) f].second < W) { buf.copyFrom (mp.printMap[(size_t) f].second, 0, cap, f, 0, n); any = true; }
        if (! any) continue;
        copies[(size_t) p]->processKeyed (buf, key);
        for (int f = 0; f < F; ++f)
            if (mp.printMap[(size_t) f].first == p && mp.printMap[(size_t) f].second < W) cap.copyFrom (f, 0, buf, mp.printMap[(size_t) f].second, 0, n);
    }
}

void AudioEngine::setOfflineTarget (const juce::Uuid& mixerId, std::vector<juce::Uuid> tapIds, std::vector<juce::Uuid> preFaderIds)
{
    offlineMixerId = mixerId; offlineTaps = std::move (tapIds); offlinePreTaps = std::move (preFaderIds);
}

void AudioEngine::renderOffline (const std::vector<juce::AudioBuffer<float>>& trackAudio, int n, std::vector<juce::AudioBuffer<float>>& captures)
{
    auto* pl = plan.load (std::memory_order_acquire);
    for (auto& c : captures) c.clear();
    if (pl == nullptr || captures.empty()) return;
    n = juce::jmin (n, maxBlock, captures[0].getNumSamples());
    for (size_t i = 0; i < pl->disk.size(); ++i) pl->disk[i] = i < trackAudio.size() ? &trackAudio[i] : nullptr;
    captureBufs = &captures;
    transport.playing = true; transport.recording = false; transport.samplePos = offlinePos; transport.sampleRate = sampleRate > 0.0 ? sampleRate : 48000.0;
    offlinePos += n;
    for (auto& mp : pl->mixers)
        if (mp->mixer->id == offlineMixerId)
            processMixer (*pl, *mp, nullptr, 0, 0, n, nullptr, 0, true, false, -1);
    captureBufs = nullptr;
}

// ------------------------------------------------------------------ audio thread
/** An Edit mixer runs only while its own Edit plays; the processing mixer (isFront) rests while an Edit that has a mixer of its own plays. */
bool AudioEngine::mixerHasOutput (const MixerPlan& mp) noexcept
{
    if (mp.keepRunning) return true;                                  // (3.39.0: the Dolby Atmos Composer's mixer: the Composer may be monitoring on its own)
    for (auto& nd : mp.order)
        if (nd->kind == NodeKind::ExtBus && (nd->bus->outFirst.load (std::memory_order_relaxed) >= 0
                                             || (surround::isMonitorFormat (nd->format) && nd->bus->hpFirst.load (std::memory_order_relaxed) >= 0))) return true;
    return false;
}

void AudioEngine::runMixerJob (void* engine, int index) noexcept
{
    auto& e = *static_cast<AudioEngine*> (engine);
    const auto& b = e.blockJobs;
    const auto& job = b.plan->jobs[(size_t) index];
    auto& mp = *job.mp;
    // the driver outputs this mixer can write in this block: its Ext buses' pairs (unless they are silenced for an audition) and the audition pair
    mp.numTouched = 0;
    auto addCh = [&] (int ch)
    {
        if (ch < 0 || ch >= b.numOut || b.out[ch] == nullptr) return;
        for (int k = 0; k < mp.numTouched; ++k) if (mp.touched[(size_t) k] == ch) return;
        if (mp.numTouched < (int) mp.touched.size()) mp.touched[(size_t) mp.numTouched++] = ch;
    };
    for (auto& nd : mp.order)
        if (nd->kind == NodeKind::ExtBus && ! job.silenceOwnOutput)
        {
            const int f = nd->bus->outFirst.load (std::memory_order_relaxed);
            if (f >= 0) for (int c = 0; c < nd->speakerCh; ++c) addCh (f + c);                     // (3.39.0: a surround Ext Bus: one output per speaker)
            if (surround::isMonitorFormat (nd->format))
                if (const int h = nd->bus->hpFirst.load (std::memory_order_relaxed); h >= 0) { addCh (h); addCh (h + 1); }
        }
    if (job.alsoToFirst >= 0) { addCh (job.alsoToFirst); addCh (job.alsoToFirst + 1); }
    for (int k = 0; k < mp.numTouched; ++k) juce::FloatVectorOperations::clear (mp.outScratch.getWritePointer (mp.touched[(size_t) k]), b.n);
    for (int c = 0; c < b.numOut && c < (int) mp.outPtrs.size(); ++c) mp.outPtrs[(size_t) c] = b.out[c] != nullptr ? mp.outScratch.getWritePointer (c) : nullptr;
    e.processMixer (*b.plan, mp, b.in, b.numIn, 0, b.n, mp.outPtrs.data(), b.numOut, b.playing, job.silenceOwnOutput, job.alsoToFirst,
                    job.strict, job.strict ? b.tapL : nullptr, job.strict ? b.tapR : nullptr, job.capMain ? b.mainL : nullptr, job.capMain ? b.mainR : nullptr);
}

/** Moves a delay line's contents across when both plans have the same delay there (a changed delay starts empty: it cannot be helped). */
static void takeDelay (PathDelay& to, PathDelay& from) noexcept
{
    if (to.len > 0 && to.len == from.len && to.ch == from.ch && to.data.size() == from.data.size()) { std::swap (to.data, from.data); to.pos = from.pos; }
}

void AudioEngine::carryOver (Plan& from, Plan& to) noexcept
{
    for (auto& tm : to.mixers)
    {
        MixerPlan* fm = nullptr;
        for (auto& m : from.mixers) if (m->mixer == tm->mixer) { fm = m.get(); break; }
        if (fm == nullptr) continue;
        tm->wasPlaying = fm->wasPlaying;
        tm->ranLive = fm->ranLive; tm->tailLeft = fm->tailLeft; tm->quietFor = fm->quietFor;
        auto same = [] (const Node& a, const Node& b) { return a.kind == b.kind && a.strip == b.strip && a.bus == b.bus; };
        for (size_t i = 0; i < tm->order.size(); ++i)
        {
            Node& tn = *tm->order[i];
            Node* fn = (i < fm->order.size() && same (*fm->order[i], tn)) ? fm->order[i].get() : nullptr;
            if (fn == nullptr) for (auto& x : fm->order) if (same (*x, tn)) { fn = x.get(); break; }
            if (fn == nullptr) continue;
            takeDelay (tn.srcDelay, fn->srcDelay);
            takeDelay (tn.alignDelay, fn->alignDelay);
            takeDelay (tn.outDelay, fn->outDelay);
            if (tn.phones != nullptr && fn->phones != nullptr && tn.phones->rate == fn->phones->rate
                && tn.phones->renderer.numSpeakers() == fn->phones->renderer.numSpeakers() && tn.format == fn->format)
            {   // 4.4.0: the headphone render goes on from where it was (its echoes, its tails)
                std::swap (tn.phones->renderer, fn->phones->renderer);
                takeDelay (tn.phones->delay, fn->phones->delay);
            }
            for (auto& sp : tn.sends)
                for (auto& fsp : fn->sends)
                    if (fsp.st == sp.st)
                    {
                        takeDelay (sp.delay, fsp.delay);
                        sp.lastBinMode = fsp.lastBinMode;
                        if (sp.kind == SendPlan::Kind::Pan && fsp.kind == sp.kind && fsp.srcCh == sp.srcCh && fsp.dstCh == sp.dstCh && fsp.hasLast)     // (3.39.0: the panner's last gains go on being crossfaded from)
                        { std::copy (fsp.lastM, fsp.lastM + 2 * kMaxBusChannels, sp.lastM); sp.hasLast = true; }
                        break;
                    }
        }
    }
}

static bool mixerIsLive (const MixerState& m, bool isFront, const PlaybackSession* ps, bool editMixerPlays) noexcept
{
    if (! m.editId.isNull()) return ps != nullptr && ps->editId == m.editId;
    return ! (isFront && editMixerPlays);
}

void AudioEngine::process (const float* const* in, int numIn, float* const* out, int numOut, int numSamples)
{
    auto* pl = plan.load (std::memory_order_acquire);
    auto* rs = rec.load (std::memory_order_acquire);
    // 3.56.0: when this block is being worked on, for MIDI timecode in and out. (3.67.0: steadied by the audio's own clock - see mtc::BlockClock.)
    const double blockTime = blockClock.tick (mtc::now(), numSamples, sampleRate);
    // 3.56.0: timecode coming in as MIDI is made into LTC here and handed on as one more input (kLtcFromMidi), which the LTC track records, the
    // pre-roll keeps and the lamp reads, as any input.
    // 3.67.0: the block's first sample is as old as the driver says its input latency is (that is what an ASIO driver's figure means; it was
    // taken as one block, which leaves out the driver's and the network's own buffers) - and never less than the block's own length. What is
    // then left, the time the MIDI takes to arrive, is the offset (setLtcMidiInOffset).
    if (ltcInCh.load (std::memory_order_relaxed) == kLtcFromMidi && mtcIn.isOpen() && numSamples <= (int) ltcMidiIn.size() && sampleRate > 0.0)
    {
        const double heardAgo = juce::jmax (devInLatency.load (std::memory_order_relaxed), (double) numSamples / sampleRate);
        mtcChase.fill (mtcIn.reader(), blockTime - heardAgo, ltcMidiIn.data(), numSamples, mtcInOffset.load (std::memory_order_relaxed));
        // (measuring the offset: the LTC on an audio input against the LTC just made)
        if (const int cc = ltcCmp.input(); cc >= 0 && cc < numIn && in[cc] != nullptr) ltcCmp.block (in[cc], numSamples, mtcChase.isRunning(), mtcChase.positionAtBlockStart(), mtcChase.formatCode());
        else ltcCmp.idle();
        const int n = juce::jmin (numIn, kLtcFromMidi);
        for (int c = 0; c < n; ++c) inWithLtc[(size_t) c] = in[c];
        for (int c = n; c < kLtcFromMidi; ++c) inWithLtc[(size_t) c] = nullptr;
        inWithLtc[(size_t) kLtcFromMidi] = ltcMidiIn.data();
        in = inWithLtc.data(); numIn = kMaxInputs;
    }
    if (auto* prev = lastPlanSeen.load (std::memory_order_relaxed); prev != pl)        // a new plan: what is on its way through the old one carries on
    {
        if (prev != nullptr && pl != nullptr) carryOver (*prev, *pl);
        lastPlanSeen.store (pl, std::memory_order_relaxed);
    }

    for (int c = 0; c < numOut; ++c)
        if (out[c] != nullptr) juce::FloatVectorOperations::clear (out[c], numSamples);

    // input meters (with the converter they were read from the device's own inputs: see deviceBlock)
    for (int c = 0; c < numIn && c < kMaxInputs && ! bridgedBlock; ++c)
    {
        if (in[c] == nullptr) continue;
        const auto mag = juce::FloatVectorOperations::findMinAndMax (in[c], numSamples);
        const float pk = juce::jmax (std::abs (mag.getStart()), std::abs (mag.getEnd()));
        if (pk > inputPeak[c].load (std::memory_order_relaxed)) inputPeak[c].store (pk, std::memory_order_relaxed);
    }

    // LTC coming in on the chosen input channel (for the lamp in the top bar)
    {
        const int lc = ltcInCh.load (std::memory_order_relaxed);
        if (lc >= 0 && lc < numIn && in[lc] != nullptr) ltcIn.feed (in[lc], numSamples); else ltcIn.feedNothing (numSamples);
    }

    // session mode: keep the last seconds of every patched input
    auto* pr = preRollPtr.load (std::memory_order_acquire);
    const juce::int64 wp = pr != nullptr ? pr->writePos.load (std::memory_order_relaxed) : 0;
    // (3.46.1: a block of ANY size is written. A block bigger than the engine was prepared for used to be left out while the ring's position still
    // moved on by it - so a take being recorded from the ring was handed whatever the ring held there, sound from some seconds before, in place of
    // that block. An input that is missing is written as silence; of a block longer than the ring itself, the last part is kept.)
    if (pr != nullptr && pr->cap > 0)
        for (size_t s = 0; s < pr->inputs.size(); ++s)
        {
            const int idx = pr->inputs[s];
            const float* src = (idx >= 0 && idx < numIn && in[idx] != nullptr) ? in[idx] : nullptr;      // (nullptr: silence)
            float* dst = pr->data.data() + s * (size_t) pr->cap;
            int n = numSamples; juce::int64 at = wp;
            if (n > pr->cap) { const int skip = n - pr->cap; at += skip; if (src != nullptr) src += skip; n = pr->cap; }
            const int o = (int) (at % pr->cap);
            const int first = juce::jmin (n, pr->cap - o);
            if (src != nullptr)
            {
                std::memcpy (dst + o, src, sizeof (float) * (size_t) first);
                if (first < n) std::memcpy (dst, src + first, sizeof (float) * (size_t) (n - first));
            }
            else
            {
                std::memset (dst + o, 0, sizeof (float) * (size_t) first);
                if (first < n) std::memset (dst, 0, sizeof (float) * (size_t) (n - first));
            }
        }

    // recording
    if (rs != nullptr)
    {
        // 3.53.0: when each block of the take arrived and where in the take it begins (a late block is marked there; a device that stops and
        // starts again is measured from the last of them)
        const auto nowTicks = juce::Time::getHighResolutionTicks();
        if (recGapPending.exchange (false, std::memory_order_acq_rel)) fillDeviceGap (*rs, pr, wp, nowTicks);
        lastRecTicks.store (nowTicks, std::memory_order_relaxed); lastRecLen = numSamples;
        lastRecAt.store (rs->samples.load (std::memory_order_relaxed), std::memory_order_relaxed);
    }
    else lastRecAt.store (-1, std::memory_order_relaxed);
    if (rs != nullptr && rs->useRing && pr != nullptr && pr == rs->ring)
    {
        // the files are fed from the ring: first the seconds before Record was pressed, then everything since, always in order
        const juce::int64 end = wp + numSamples;
        if (rs->startPos < 0) { rs->startPos = wp; rs->first = juce::jmax<juce::int64> (0, wp - pr->preLen); rs->delivered = rs->first; }
        const juce::int64 limit = juce::jmin (end, rs->delivered + numSamples + 4096);
        deliverFromRing (*rs, rs->delivered, limit);
        rs->delivered = limit;
        rs->livePos.store (end, std::memory_order_release);
        rs->samples.store (rs->delivered - rs->first + rs->gapSamples);
    }
    else if (rs != nullptr)
    {
        const float* ptrs[kMaxTrackChannels];
        const float* silence = zeros.data();
        const bool silenceOk = numSamples <= (int) zeros.size();
        for (auto& rt : rs->tracks)
        {
            for (int c = 0; c < rt.route.numCh; ++c)
            {
                const int idx = rt.route.inputs[c];
                ptrs[c] = (idx >= 0 && idx < numIn && in[idx] != nullptr) ? in[idx] : silence;
            }
            if (! silenceOk) rt.writer->skip (numSamples);                 // (a block far bigger than the device said: its time is kept as silence)
            else if (! rt.writer->write (ptrs, numSamples))
                rs->overruns.fetch_add (1);
            if (silenceOk)
            {
                rt.peaks->add (ptrs, rt.route.numCh, numSamples);
                if (rt.feed != nullptr) rt.feed->add (ptrs, rt.route.numCh, numSamples);          // 3.59.0: for its colours while it records
            }
            else                                                            // 3.59.0: the live waveform and the feed keep in time with the file (they lost this time)
            {
                rt.peaks->addSilence (numSamples);
                if (rt.feed != nullptr) rt.feed->addSilence (numSamples);
            }
        }
        if (! silenceOk) rs->overruns.fetch_add (1);
        rs->samples.fetch_add (numSamples);
        writerThread.notify();                                              // once for all the files
    }
    if (rs != nullptr)                                                      // how full the recording buffers are (the timing log)
    {
        float fill = 0.0f;
        for (auto& rt : rs->tracks) fill = juce::jmax (fill, rt.writer->fillPercent());
        if (fill > recBufPeakPct.load (std::memory_order_relaxed)) recBufPeakPct.store (fill, std::memory_order_relaxed);
    }
    if (pr != nullptr) pr->writePos.store (wp + numSamples, std::memory_order_release);

    // mixers (in chunks no larger than the scratch buffers)
    auto* ps = playback.load (std::memory_order_acquire);
    if (ps != nullptr && rs == nullptr && quickStop.load (std::memory_order_relaxed)) ps = nullptr;      // 4.2.23: askQuickStop - as if it had been stopped (never while a take records)
    // Talkback playback: only while something is playing back. The processing mixer is then run with every live input OFF, so what it
    // produces can only be recorded audio, and its main output is copied aside for the TB pair.
    const bool tbPlayNow = ps != nullptr && tbPlay.load (std::memory_order_relaxed) && tbAny.load (std::memory_order_relaxed)
                           && (size_t) numSamples <= zeros.size() && tbTap.size() >= zeros.size() * 2;
    float* const tapL = tbTap.data();
    float* const tapR = tbTap.data() + zeros.size();
    if (tbPlayNow) { juce::FloatVectorOperations::clear (tapL, numSamples); juce::FloatVectorOperations::clear (tapR, numSamples); }
    // An Edit plays through its own mixer and no other Edit's. The processing mixer rests meanwhile (it would play the same thing twice on the same outputs).
    const MixerPlan* editPlan = nullptr;
    if (pl != nullptr && ps != nullptr && ! ps->editId.isNull())
        for (auto& mp : pl->mixers) if (mp->mixer->editId == ps->editId) editPlan = mp.get();
    const bool editMixerPlays = editPlan != nullptr;
    if (pl != nullptr)
        for (int offset = 0; offset < numSamples; offset += maxBlock)
        {
            const int n = juce::jmin (maxBlock, numSamples - offset);
            if (ps != nullptr) if (auto* ap = ps->autoNow.load (std::memory_order_acquire)) ap->apply (ps->getTimelinePosition(), ps);     // an edit's automation moves the faders (each read as early as the plug-ins before it delay the sound; 3.26.0: the newest plan)
            // what the plug-ins are told: playing while something plays back or records; the place on the timeline (stays put when stopped)
            transport.playing = ps != nullptr || rs != nullptr;
            transport.recording = rs != nullptr;
            if (ps != nullptr) transport.samplePos = ps->getTimelinePosition();
            else if (rs != nullptr) transport.samplePos = rs->samples.load (std::memory_order_relaxed) + offset;
            transport.sampleRate = sampleRate > 0.0 ? sampleRate : 48000.0;
            const bool timing = timingBlock.load (std::memory_order_relaxed);         // (4.5.1: see LateBlock)
            if (ps != nullptr)                        // disk audio replaces the live inputs while playing
            {
                const auto p0 = timing ? juce::Time::getHighResolutionTicks() : 0;
                ps->pull (n);
                if (timing) blk.pull += juce::Time::getHighResolutionTicks() - p0;
            }
            const bool direct = ps != nullptr && ps->directOut >= 0;      // a finished stereo mix: straight to the outputs, the mixers do not touch it
            for (size_t i = 0; i < pl->disk.size(); ++i) pl->disk[i] = (ps != nullptr && ! direct && (int) i < ps->numTracks()) ? &ps->trackBuffer ((int) i) : nullptr;
            // engineer audition: mixer 0 is the engineer's. While a cue mixer is audited, the engineer's own Ext buses go quiet and
            // everything the cue mixer sends to its Ext buses is also heard on the first output pair of the engineer's mixer.
            const MixerState* aud = auditionMixer.load (std::memory_order_relaxed);
            const MixerState* eng = pl->mixers.empty() ? nullptr : pl->mixers.front()->mixer;
            bool audActive = false;
            int monitorOut = -1;
            if (aud != nullptr && aud != eng && ! pl->mixers.empty())      // (3.46.1: never with a plan that has no mixers - mixers.front() below)
            {
                for (auto& mp : pl->mixers) audActive = audActive || mp->mixer == aud;
                for (auto& nd : pl->mixers.front()->order)
                    if (nd->kind == NodeKind::ExtBus && nd->bus->outFirst.load (std::memory_order_relaxed) >= 0)
                    { monitorOut = nd->bus->outFirst.load (std::memory_order_relaxed); break; }
                if (monitorOut < 0) audActive = false;          // the engineer has nowhere to hear it: leave everything as it is
            }
            // cue mixers that follow the processing mixer: their own mix rests; each of their Ext buses plays the main output of the processing mixer
            // (or of the Edit mixer that plays instead of it), copied aside as that mixer runs
            const MixerPlan* srcPlan = editMixerPlays ? editPlan : (pl->mixers.empty() ? nullptr : pl->mixers.front().get());
            int nFollow = 0;
            const bool canFollow = srcPlan != nullptr && (size_t) numSamples <= zeros.size() && mainCap.size() >= zeros.size() * 2;
            float* const mainL = mainCap.data();
            float* const mainR = mainCap.data() + zeros.size();
            if (canFollow)
                for (auto& mp : pl->mixers)
                {
                    if (mp.get() == pl->mixers.front().get() || ! mp->mixer->editId.isNull() || ! mp->mixer->followProcessing.get()) continue;
                    if (! mixerIsLive (*mp->mixer, false, ps, editMixerPlays)) continue;
                    const bool audited = audActive && mp->mixer == aud;
                    if (! audited && ! mixerHasOutput (*mp)) continue;
                    if (nFollow < (int) pl->followers.size()) pl->followers[(size_t) nFollow++] = mp.get();
                }
            if (nFollow > 0) { juce::FloatVectorOperations::clear (mainL + offset, n); juce::FloatVectorOperations::clear (mainR + offset, n); }
            // the mixers that run in this block: an Edit mixer sleeps unless its own Edit plays, and a mixer whose Ext buses go to no driver output
            // is not run at all (nothing of it could be heard), unless it is being auditioned or feeds the talkback playback
            int nJobs = 0;
            for (auto& mp : pl->mixers)
            {
                bool following = false;
                for (int f = 0; f < nFollow; ++f) following = following || pl->followers[(size_t) f] == mp.get();
                if (following) { mp->resumeClear = true; continue; }     // (its outputs are filled below from the processing mixer's)
                if (mixerIsLive (*mp->mixer, mp.get() == pl->mixers.front().get(), ps, editMixerPlays))
                {
                    mp->ranLive = true; mp->tailNow = false; mp->tailLeft = 0;
                }
                else
                {   // it has just stopped (its edit stopped playing): it goes on a while for the tail of its reverbs
                    if (mp->ranLive) { mp->tailLeft = (int) juce::jmin (30.0 * sampleRate, 1.0e9); mp->quietFor = 0; }
                    mp->ranLive = false;
                    if (mp->tailLeft <= 0) { mp->tailNow = false; continue; }
                    mp->tailNow = true;
                }
                const bool strict = tbPlayNow && mp.get() == (editMixerPlays ? editPlan : pl->mixers.front().get());       // the processing mixer (or the playing Edit's mixer)
                const bool audited = audActive && mp->mixer == aud;
                const bool capMain = nFollow > 0 && mp.get() == srcPlan;
                if (! strict && ! audited && ! capMain && ! mixerHasOutput (*mp)) continue;
                if (nJobs >= (int) pl->jobs.size()) break;
                pl->jobs[(size_t) nJobs++] = { mp.get(), audActive && mp->mixer == eng, audited ? monitorOut : -1, strict, capMain };
            }
            // A mixer that is not running in this block (playback has stopped and its tail has died away, or it rests) keeps no RMS: the RMS of a strip is only worked
            // out while its mixer runs, so what it was when the mixer stopped would stay on the meters for ever. It is set back to nothing once (the meters then fall at their own rate).
            for (auto& mp : pl->mixers)
            {
                bool runs = false;
                for (int j = 0; j < nJobs && ! runs; ++j) runs = pl->jobs[(size_t) j].mp == mp.get();
                if (runs) { mp->rmsIdle = false; continue; }
                if (mp->rmsIdle) continue;
                mp->rmsIdle = true;
                for (auto& nd : mp->order)
                {
                    float* msL = nullptr; float* msR = nullptr; Param* rl = nullptr; Param* rr = nullptr;
                    if (nd->kind == NodeKind::Track && nd->strip != nullptr) { msL = &nd->strip->msL; msR = &nd->strip->msR; rl = &nd->strip->rmsL; rr = &nd->strip->rmsR; }
                    else if (nd->kind != NodeKind::Track && nd->bus != nullptr) { msL = &nd->bus->msL; msR = &nd->bus->msR; rl = &nd->bus->rmsL; rr = &nd->bus->rmsR; }
                    if (msL == nullptr) continue;
                    *msL = 0.0f; *msR = 0.0f; rl->set (0.0f); rr->set (0.0f);
                }
            }
            const bool playingNow = ps != nullptr && ! direct;
            for (int j = 0; j < nJobs; ++j) pl->jobs[(size_t) j].mp->outPeak = 0.0f;
            // Two or more mixers: they run side by side on the helper threads, each into its own outputs, which are then added up here in the usual
            // order (so the result is exactly what running them one after another gives).
            const auto mix0 = timing ? juce::Time::getHighResolutionTicks() : 0;
            if (nJobs >= 2 && mixerWorkers.size() > 0 && offset == 0 && n == numSamples && numOut <= pl->outChannels)
            {
                blockJobs = { pl, in, numIn, out, numOut, n, playingNow, tapL, tapR, mainL, mainR };
                mixerWorkers.run (nJobs, &AudioEngine::runMixerJob, this);
                parallelBlocks.fetch_add (1, std::memory_order_relaxed);
                if (timing) { blk.wait += mixerWorkers.lastWaitTicks(); blk.sideBySide = true; }
                for (int j = 0; j < nJobs; ++j)
                {
                    const auto& mp = *pl->jobs[(size_t) j].mp;
                    for (int k = 0; k < mp.numTouched; ++k)
                    {
                        const int ch = mp.touched[(size_t) k];
                        juce::FloatVectorOperations::add (out[ch], mp.outScratch.getReadPointer (ch), n);
                    }
                }
            }
            else
                for (int j = 0; j < nJobs; ++j)
                {
                    const auto& job = pl->jobs[(size_t) j];
                    processMixer (*pl, *job.mp, in, numIn, offset, n, out, numOut, playingNow, job.silenceOwnOutput, job.alsoToFirst,
                                  job.strict, job.strict ? tapL : nullptr, job.strict ? tapR : nullptr, job.capMain ? mainL : nullptr, job.capMain ? mainR : nullptr);
                }
            if (timing)                                          // 4.5.1: what the mixers took, and which of them and which plug-in the most
            {
                blk.mix += juce::Time::getHighResolutionTicks() - mix0;
                blk.jobs = juce::jmax (blk.jobs, nJobs);
                for (int j = 0; j < nJobs; ++j)
                {
                    const auto& mp = *pl->jobs[(size_t) j].mp;
                    blk.plug += mp.timing.sumTicks;
                    if (mp.timing.worstTicks > blk.worst) { blk.worst = mp.timing.worstTicks; blk.worstSlot = mp.timing.worstSlot; }
                    if (mp.jobTicks > blk.slowMix) { blk.slowMix = mp.jobTicks; blk.slowMixer = mp.mixer; }
                }
            }
            for (int f = 0; f < nFollow; ++f)                    // the following cue mixers: the main output on each of their Ext buses' driver outputs
            {
                const auto& fp = *pl->followers[(size_t) f];
                const bool audited = audActive && fp.mixer == aud;
                float pk[2] = { 0.0f, 0.0f };
                for (int c = 0; c < 2; ++c) { const auto mm = juce::FloatVectorOperations::findMinAndMax ((c == 0 ? mainL : mainR) + offset, n); pk[c] = juce::jmax (std::abs (mm.getStart()), std::abs (mm.getEnd())); }
                auto addPair = [&] (int first)
                {
                    for (int c = 0; c < 2; ++c)
                        if (first >= 0 && first + c < numOut && out[first + c] != nullptr)
                            juce::FloatVectorOperations::add (out[first + c] + offset, (c == 0 ? mainL : mainR) + offset, n);
                };
                for (auto& nd : fp.order)
                    if (nd->kind == NodeKind::ExtBus)
                    {
                        addPair (nd->bus->outFirst.load (std::memory_order_relaxed));
                        if (pk[0] > nd->bus->meterL.get()) nd->bus->meterL.set (pk[0]);
                        if (pk[1] > nd->bus->meterR.get()) nd->bus->meterR.set (pk[1]);
                        if (pk[0] > nd->bus->remotePkL.get()) nd->bus->remotePkL.set (pk[0]);     // (the Stream Deck's dial reads its own peak)
                        if (pk[1] > nd->bus->remotePkR.get()) nd->bus->remotePkR.set (pk[1]);
                    }
                if (audited) addPair (monitorOut);              // auditioned by the engineer: heard on the engineer's pair too
            }
            for (int j = 0; j < nJobs; ++j)                     // the tails: stop once the outputs have stayed below -90 dB for half a second (or after 30 s)
            {
                auto& mp = *pl->jobs[(size_t) j].mp;
                if (! mp.tailNow) continue;
                mp.quietFor = mp.outPeak < 3.2e-5f ? mp.quietFor + n : 0;
                mp.tailLeft -= n;
                if (mp.quietFor >= (int) (0.5 * sampleRate)) mp.tailLeft = 0;
            }
            if (direct && ps->numTracks() > 0)
            {
                const auto& mix = ps->trackBuffer (0);
                for (int c = 0; c < 2 && c < mix.getNumChannels(); ++c)
                {
                    const int ch = ps->directOut + c;
                    if (ch < numOut && out[ch] != nullptr) juce::FloatVectorOperations::add (out[ch] + offset, mix.getReadPointer (c), n);
                }
            }
            // 3.68.0: the camera's sound of the edit's video (the session's monitor track): onto the first two outputs the edit is heard on - the
            // first Ext Bus of the mixer it plays through - after the mixers, so nothing of it is in any mix. A change of its gain (the video
            // lane's Sound key) glides over this stretch.
            if (ps != nullptr && ! direct && ps->monitorTrack >= 0 && ps->monitorTrack < ps->numTracks())
            {
                const float g0 = ps->monitorGainNow, g1 = ps->monitorGain.load (std::memory_order_relaxed);
                ps->monitorGainNow = g1;
                const MixerPlan* heard = editMixerPlays ? editPlan : (pl->mixers.empty() ? nullptr : pl->mixers.front().get());
                int first = -1;
                if (heard != nullptr && (g0 > 0.0f || g1 > 0.0f))
                    for (auto& nd : heard->order)
                        if (nd->kind == NodeKind::ExtBus && nd->bus->outFirst.load (std::memory_order_relaxed) >= 0)
                        { first = nd->bus->outFirst.load (std::memory_order_relaxed); break; }
                if (first >= 0)
                {
                    const auto& cam = ps->trackBuffer (ps->monitorTrack);
                    const float st = (g1 - g0) / (float) n;
                    for (int c = 0; c < 2 && c < cam.getNumChannels(); ++c)
                    {
                        const int ch = first + c;
                        if (ch >= numOut || out[ch] == nullptr) continue;
                        const float* src = cam.getReadPointer (c);
                        float* dst = out[ch] + offset;
                        if (g0 == g1) juce::FloatVectorOperations::addWithMultiply (dst, src, g1, n);
                        else for (int i = 0; i < n; ++i) dst[i] += src[i] * (g0 + st * (float) (i + 1));
                    }
                }
            }
        }

    // Mono check: a listening aid. The mixer's driver outputs carry (L+R)/2 on both sides; dither (below) is added after it.
    if (const auto* mc = plan.load (std::memory_order_acquire))
    {
        const int nch = juce::jmin (numOut, kMaxInputs);
        for (auto& mp : mc->mixers)
        {
            if (! mp->mixer->monoCheck.load (std::memory_order_relaxed) || ! mixerIsLive (*mp->mixer, mp.get() == mc->mixers.front().get(), ps, editMixerPlays)) continue;
            for (auto& nd : mp->order)
            {
                if (nd->kind != NodeKind::ExtBus || nd->width != 2) continue;                       // (3.39.0: a surround bus has no stereo pair to check)
                const int first = nd->bus->outFirst.load (std::memory_order_relaxed);
                if (first < 0 || first + 1 >= nch || out[first] == nullptr || out[first + 1] == nullptr) continue;
                float* L = out[first]; float* R = out[first + 1];
                for (int i = 0; i < numSamples; ++i) { const float m = 0.5f * (L[i] + R[i]); L[i] = m; R[i] = m; }
            }
        }
    }

    // 4.2.25: Play band, a listening aid (setNextPlayBand): while the play that asked for it lasts, every output is heard through its band. Never
    // while anything is being recorded (an overdub plays while it records: that is heard whole). Before the dither, the talkback, the timecode and
    // the pitch pipe, which are added below and are not part of what is being listened to.
    {
        const float lo = bandLo.load (std::memory_order_relaxed), hi = bandHi.load (std::memory_order_relaxed);
        if (ps != nullptr && rs == nullptr && PlayBand::isBand (lo, hi, sampleRate))
        {
            bandFilter.use (lo, hi, sampleRate);
            for (int c = 0; c < numOut && c < bandFilter.channels(); ++c) if (out[c] != nullptr) bandFilter.process (out[c], numSamples, c);
        }
        else bandFilter.idle();
    }

    // Output dither. Each mixer can dither its driver outputs to 24 or 16 bit (TPDF, +-1 LSB) so the converter, or whatever is
    // fed after it, rounds noise instead of distortion. The offline render (bounce / mastering) never goes through here:
    // those files are dithered once, when they are written.
    if (const auto* dp = plan.load (std::memory_order_acquire))
    {
        const int nch = juce::jmin (numOut, kMaxInputs);
        for (int c = 0; c < nch; ++c) outDitherBits[c] = 0;
        bool any = false;
        for (auto& mp : dp->mixers)
        {
            const int bits = mp->mixer->ditherBits.load (std::memory_order_relaxed);
            if (bits != 16 && bits != 24) continue;
            if (! mixerIsLive (*mp->mixer, mp.get() == dp->mixers.front().get(), ps, editMixerPlays)) continue;
            for (auto& nd : mp->order)
            {
                if (nd->kind != NodeKind::ExtBus) continue;
                const int first = nd->bus->outFirst.load (std::memory_order_relaxed);
                auto mark = [&] (int ch) { if (ch < 0 || ch >= nch) return; outDitherBits[ch] = outDitherBits[ch] == 0 ? bits : juce::jmin (outDitherBits[ch], bits); any = true; };
                if (first >= 0) for (int k = 0; k < nd->speakerCh; ++k) mark (first + k);          // (3.39.0: every speaker output, and the headphone pair)
                if (surround::isMonitorFormat (nd->format))
                    if (const int h = nd->bus->hpFirst.load (std::memory_order_relaxed); h >= 0) { mark (h); mark (h + 1); }
            }
        }
        if (any)
            for (int c = 0; c < nch; ++c)
            {
                if (outDitherBits[c] == 0 || out[c] == nullptr) continue;
                const auto mm = juce::FloatVectorOperations::findMinAndMax (out[c], numSamples);
                if (mm.getStart() == 0.0f && mm.getEnd() == 0.0f) continue;      // digital silence stays silence
                dither::reduceInPlace (out[c], numSamples, outDitherBits[c], outDither.state[c & 255]);
            }
    }

    // the pitch pipe and the click: this block of both is made now, so the talkback pair below can carry them (To talkback); they go onto their own
    // outputs (Plays to) further down, where they always did
    aux.render (numSamples);

    // The talkback outputs (any number of pairs). Whatever the mixers' routing put on them is thrown away: they only ever carry what is allowed below.
    {
        bool anyTb = false;
        for (int o = 0; o < numOut && o < kMaxInputs; ++o) if (tbMask[(size_t) o].load (std::memory_order_relaxed) != 0 && out[o] != nullptr) { anyTb = true; break; }
        if (anyTb)
        {
            bool anySel = false;
            for (int ci = 0; ci < numIn && ci < kMaxInputs && ! anySel; ++ci) anySel = crSel[(size_t) ci].load (std::memory_order_relaxed) && in[ci] != nullptr;
            const float target = (crOn.load (std::memory_order_relaxed) && anySel) ? 1.0f : 0.0f;
            const float g0 = crGain;
            const float pbT = stagePb.load (std::memory_order_relaxed), outT = stageOut.load (std::memory_order_relaxed);
            const float* auxMix = aux.talkbackMix (numSamples);               // the click / pitch pipe whose To talkback button is on, at their levels (mono), or nullptr
            const float invN = 1.0f / (float) juce::jmax (1, numSamples);
            for (int o = 0; o < numOut && o < kMaxInputs; ++o)
            {
                const int mask = tbMask[(size_t) o].load (std::memory_order_relaxed);
                if (mask == 0 || out[o] == nullptr) continue;
                float* L = out[o];
                juce::FloatVectorOperations::clear (L, numSamples);
                auto addRamp = [&] (const float* src, float a0, float a1)
                {
                    if (a0 == a1) { juce::FloatVectorOperations::addWithMultiply (L, src, a0, numSamples); return; }
                    const float st = (a1 - a0) * invN;
                    for (int i = 0; i < numSamples; ++i) L[i] += src[i] * (a0 + st * (float) (i + 1));
                };
                if (tbPlayNow)                                                   // recorded audio only (see above)
                {
                    if (mask & 1) addRamp (tapL, stagePrevPb, pbT);
                    if (mask & 2) addRamp (tapR, stagePrevPb, pbT);
                }
                if (auxMix != nullptr)                                           // the click and the pitch pipe (made here, never a microphone): the same on both sides
                {
                    if (mask & 1) juce::FloatVectorOperations::add (L, auxMix, numSamples);
                    if (mask & 2) juce::FloatVectorOperations::add (L, auxMix, numSamples);
                }
                if (target > 0.0f || crGain > 0.0f)
                    for (int ci = 0; ci < numIn && ci < kMaxInputs; ++ci)        // every selected input is added (the fade is the same for all)
                    {
                        if (! crSel[(size_t) ci].load (std::memory_order_relaxed) || in[ci] == nullptr) continue;
                        const float tl = stageL[(size_t) ci].load (std::memory_order_relaxed), tr = stageR[(size_t) ci].load (std::memory_order_relaxed);
                        const float a0 = g0 * (((mask & 1) ? stagePrevL[ci] : 0.0f) + ((mask & 2) ? stagePrevR[ci] : 0.0f));
                        const float a1 = target * (((mask & 1) ? tl : 0.0f) + ((mask & 2) ? tr : 0.0f));
                        addRamp (in[ci], a0, a1);
                    }
                if (outT != 1.0f || stagePrevOut != 1.0f)                        // the output fader of the stage speaker mixer
                {
                    const float st = (outT - stagePrevOut) * invN;
                    for (int i = 0; i < numSamples; ++i) L[i] *= stagePrevOut + st * (float) (i + 1);
                }
                {
                    const auto mm = juce::FloatVectorOperations::findMinAndMax (L, numSamples);
                    const float pk = juce::jmax (std::abs (mm.getStart()), std::abs (mm.getEnd()));
                    if (pk > stagePeakSeen.load (std::memory_order_relaxed)) stagePeakSeen.store (pk, std::memory_order_relaxed);
                }
            }
            for (int ci = 0; ci < kMaxInputs; ++ci) { stagePrevL[ci] = stageL[(size_t) ci].load (std::memory_order_relaxed); stagePrevR[ci] = stageR[(size_t) ci].load (std::memory_order_relaxed); }
            stagePrevPb = pbT; stagePrevOut = outT;
            crGain = target;
        }
        else crGain = 0.0f;
    }

    // LTC going out on the chosen output channel (replaces whatever was on that channel)
    {
        // (3.56.0: and/or as MIDI timecode on a MIDI port - then the generator runs even with no output channel, and where it is goes to mtcOut)
        const int oc = ltcOutCh.load (std::memory_order_relaxed);
        const bool toChannel = oc >= 0 && oc < numOut && out[oc] != nullptr;
        const bool toMidi = ltcOutOnA.load (std::memory_order_relaxed) && mtcOut.isOpen() && numSamples <= (int) ltcScratch.size();
        if (toChannel || toMidi)
        {
            const int rq = ltcOutRestart.load (std::memory_order_relaxed);
            if (rq != ltcSeenRestart || ! ltcGen.isRunning()) { ltcSeenRestart = rq; ltcGen.start (ltcOutFormat.load (std::memory_order_relaxed), ltcOutStart.load (std::memory_order_relaxed)); }
            // (3.67.0: stamped with when this block's first sample is HEARD - the driver's output latency on, and the converter's delay when
            // there is one - so the MIDI timecode and the LTC on an output channel say the same time at the same moment)
            if (toMidi) mtcOut.stamp (true, ltcGen.positionSeconds(), blockTime + devOutLatency.load (std::memory_order_relaxed) + 0.001 * converterMs.load (std::memory_order_relaxed), ltcGen.formatCode());
            ltcGen.fill (toChannel ? out[oc] : ltcScratch.data(), numSamples);
            ltcOutRunning.store (true, std::memory_order_relaxed);
        }
        else { if (ltcGen.isRunning()) ltcGen.stop(); ltcOutRunning.store (false, std::memory_order_relaxed); }
        if (! toMidi) mtcOut.stamp (false, 0.0, blockTime, 1);
    }

    // the pitch pipe and the click, on the outputs chosen for them (after everything else: heard, never recorded; made above, before the talkback pair)
    aux.addToOutputs (out, numOut, numSamples);

    // output meters
    for (int c = 0; c < numOut && c < kMaxInputs; ++c)
    {
        if (out[c] == nullptr) continue;
        const auto mag = juce::FloatVectorOperations::findMinAndMax (out[c], numSamples);
        const float pk = juce::jmax (std::abs (mag.getStart()), std::abs (mag.getEnd()));
        if (pk > outputPeak[c].load (std::memory_order_relaxed)) outputPeak[c].store (pk, std::memory_order_relaxed);
    }

    samplePosition.fetch_add (numSamples);
    blockCounter.fetch_add (1);
}

static void panGains (float pan, bool stereoSource, float& gL, float& gR) noexcept
{
    pan = juce::jlimit (-1.0f, 1.0f, pan);
    (void) stereoSource;        // every channel is panned on its own: constant power, -3 dB at centre, unity at the extremes
    const float a = (pan + 1.0f) * juce::MathConstants<float>::pi * 0.25f;
    gL = std::cos (a);
    gR = std::sin (a);
}

void AudioEngine::processMixer (const Plan& pl, MixerPlan& mp, const float* const* in, int numIn, int offset, int n,
                                float* const* out, int numOut, bool playing, bool silenceOwnOutput, int alsoToFirst,
                                bool playbackOnly, float* tapL, float* tapR, float* mainL, float* mainR)
{
    // 4.5.1: inside the device's callback this mixer times itself and its plug-ins (InsertSlot::process reads currentSlotTiming), for the report
    // of a late block. Not in an offline render, nor anywhere else process() is called from.
    struct TimedJob
    {
        MixerPlan& mp; const bool on; const juce::int64 t0;
        TimedJob (MixerPlan& m, bool timing) noexcept : mp (m), on (timing), t0 (timing ? juce::Time::getHighResolutionTicks() : 0)
        {
            mp.timing.clear(); mp.jobTicks = 0;
            currentSlotTiming() = on ? &mp.timing : nullptr;
        }
        ~TimedJob() noexcept
        {
            currentSlotTiming() = nullptr;
            if (on) mp.jobTicks = juce::Time::getHighResolutionTicks() - t0;
        }
    } const timedJob (mp, timingBlock.load (std::memory_order_relaxed));
    currentHostTransport() = &transport;                    // the plug-ins in this mixer read the transport from here (on whichever thread runs it)
    bool anySolo = false;
    const juce::uint32 vcaSolo = mp.mixer != nullptr ? mp.mixer->vcaSoloMask() : 0u;      // a soloed VCA keeps every strip it controls open
    for (auto& nd : mp.order)
    {
        const juce::uint32 vm = nd->kind == NodeKind::Track ? nd->strip->vcaMask.load (std::memory_order_relaxed) : nd->kind == NodeKind::IntBus ? nd->bus->vcaMask.load (std::memory_order_relaxed) : 0u;
        const bool me = (nd->kind == NodeKind::Track && nd->strip->solo.get()) || (nd->kind == NodeKind::IntBus && nd->bus->solo.get()) || (vm & vcaSolo) != 0;
        nd->soloSelf = me; nd->soloAfter = me; nd->soloHeard = false;
        anySolo = anySolo || me;
    }
    // 3.58.0 (asked for on 22 November 2026: "if I solo that int bus, the main output of those audio tracks are muted and only the track send to that
    // solod int bus is kept active"): what is heard while something is soloed. A soloed channel, and whatever it feeds (a soloed track's reverb bus,
    // the bus after a soloed bus), plays on every path ('after'). A channel that feeds a soloed one ('heard') plays only on the paths that lead to it:
    // a track sent to a soloed Int Bus is heard through that bus, not also on its own way to the main output, nor through any other bus. Anything else
    // is silent. (Before, a channel feeding a soloed one was opened whole: its main output and its other sends were heard as well.)
    auto sendOn = [] (const SendPlan& sp) { return (sp.st->active() && ! sp.st->mute.get()) || sp.st->lastGain > 0.0f; };   // (a send held in the plan while off, or muted, keeps nothing open)
    if (anySolo)
    {
        for (size_t k = mp.order.size(); k-- > 0;)         // backwards (every channel comes after the ones that feed it): what feeds a soloed channel, through faders or sends
        {
            auto& nd = *mp.order[k];
            for (auto& sp : nd.sends) if (sendOn (sp) && (sp.dest->soloSelf || sp.dest->soloHeard)) { nd.soloHeard = true; break; }
        }
        for (auto& ndp : mp.order)                          // forwards: what a soloed channel feeds
            if (ndp->soloAfter) for (auto& sp : ndp->sends) if (sendOn (sp)) sp.dest->soloAfter = true;
    }

    for (auto& nd : mp.order) if (nd->receives) nd->incoming.clear (0, n);
    for (auto& nd : mp.order) if (nd->phones != nullptr) nd->phones->acc.clear (0, n);            // 4.4.0
    const bool playingForDelays = playing && ! mp.tailNow;
    if (playingForDelays != mp.wasPlaying || mp.resumeClear)    // playing starts (or jumps): old audio must not come out of the delay lines. When it stops they are
    {                                                      // left alone, so what is on its way through (a reverb's input, say) still comes out: the tail
        const bool starts = playingForDelays || mp.resumeClear;     // (or the mixer rested while it followed the processing mixer: what is in them is old)
        mp.wasPlaying = playingForDelays; mp.resumeClear = false;
        if (starts)
        for (auto& nd : mp.order)
        {
            nd->srcDelay.clear(); nd->alignDelay.clear(); nd->outDelay.clear(); nd->tapDelay.clear(); nd->tapDelayPre.clear();
            if (nd->phones != nullptr) { nd->phones->renderer.reset(); nd->phones->delay.clear(); }
            for (auto& sp : nd->sends) { sp.delay.clear(); sp.capDelay.clear(); }
        }
    }

    auto* plan_ = &pl;                                  // the plan that this block was started with (a rebuild during the block must not mix two plans)
    const bool recordingNow = rec.load (std::memory_order_relaxed) != nullptr;

    for (auto& ndp : mp.order)
    {
        Node& nd = *ndp;
        const int W = nd.width;                       // 3.39.0: the channels from the inserts on (2: a track's stereo fold, a stereo bus; a surround bus: its format's)
        float* L = mp.pre.getWritePointer (0);
        float* R = mp.pre.getWritePointer (1);
        bool audible = true, soloOk = true;           // soloOk: not silenced by someone else's solo (the mute button left out)
        float faderGain = 1.0f;
        float* lastGain = nullptr; float* lastPre = nullptr;
        float busIn0 = 1.0f, busIn1 = 1.0f;          // (4.4.0) a bus: its input gain at the start and the end of this block
        Param *meterL = nullptr, *meterR = nullptr;
        int srcCh = 2;                                // the channels a send's panner takes from this node (a track: its own, before the fold; a bus: its width)

        if (nd.kind == NodeKind::Track)
        {
            auto* st = nd.strip;
            const auto& route = plan_->tracks[(size_t) nd.trackIndex];
            const int nc = route.numCh;
            srcCh = nc;

            // which sources reach this strip (see Monitor): the recording played from disk, and/or the live input
            const juce::AudioBuffer<float>* diskBuf = mp.tailNow ? nullptr : plan_->disk[(size_t) nd.trackIndex];      // (a tail: silence goes in)
            const bool fromDisk = diskBuf != nullptr;
            bool liveOn = true;
            if (route.live != nullptr)
                switch (route.live->getMonitor())
                {
                    case Monitor::Edit:        liveOn = route.live->armed.get() && ! playing; break;
                    case Monitor::Session:     liveOn = ! playing; break;
                    case Monitor::SessionLive: liveOn = true; break;
                    case Monitor::Talkback:    liveOn = ! recordingNow; break;
                }
            if (playbackOnly || mp.tailNow) liveOn = false;     // talkback playback: this pass may only contain recorded audio; a tail: nothing new goes in
            for (int c = 0; c < nc; ++c)
            {
                auto* dst = mp.chanBuf.getWritePointer (c);
                if (fromDisk && c < diskBuf->getNumChannels())
                    juce::FloatVectorOperations::copy (dst, diskBuf->getReadPointer (c), n);
                else
                    juce::FloatVectorOperations::clear (dst, n);
                const int idx = route.inputs[c];
                if (liveOn && idx >= 0 && idx < numIn && in[idx] != nullptr)
                    juce::FloatVectorOperations::add (dst, in[idx] + offset, n);
            }
            if (nd.alignDelay.len > 0)                          // spot-mic alignment: this track is heard later, so it lines up with the main pair
            {
                float* chp[kMaxTrackChannels];
                for (int c = 0; c < nc; ++c) chp[c] = mp.chanBuf.getWritePointer (c);
                nd.alignDelay.run (chp, nc, n);
            }
            if (nd.srcDelay.len > 0)                            // other channels send here through plug-ins that delay them: the track's own sound waits for them
            {
                float* chp[kMaxTrackChannels];
                for (int c = 0; c < nc; ++c) chp[c] = mp.chanBuf.getWritePointer (c);
                nd.srcDelay.run (chp, nc, n);
            }
            if (nd.receives)                                    // what other channels send to this track joins its own signal
            {
                if (nc == 1)
                {
                    juce::FloatVectorOperations::addWithMultiply (mp.chanBuf.getWritePointer (0), nd.incoming.getReadPointer (0), 0.5f, n);
                    juce::FloatVectorOperations::addWithMultiply (mp.chanBuf.getWritePointer (0), nd.incoming.getReadPointer (1), 0.5f, n);
                }
                else
                {
                    juce::FloatVectorOperations::add (mp.chanBuf.getWritePointer (0), nd.incoming.getReadPointer (0), n);
                    juce::FloatVectorOperations::add (mp.chanBuf.getWritePointer (1), nd.incoming.getReadPointer (1), n);
                }
            }

            juce::AudioBuffer<float> view (mp.chanBuf.getArrayOfWritePointers(), nc, n);
            {   // the strip's input gain (automatable "gain"): before the inserts and the fader
                const float gIn = dbToGain (st->inGainDb.get());
                if (gIn != 1.0f || st->lastIn != 1.0f) { view.applyGainRamp (0, n, st->lastIn, gIn); st->lastIn = gIn; }
            }
            st->lowCut.process (view);                                  // the LC key: before the inserts
            {   // 3.31.0: the polarity key - every channel inverted; a change is ramped through zero over this block (no click)
                const float pol = st->polarity.get() ? -1.0f : 1.0f;
                if (pol != 1.0f || st->lastPol != 1.0f) { view.applyGainRamp (0, n, st->lastPol, pol); st->lastPol = pol; }
            }
            for (int i = 0; i < kNumSlots; ++i) st->slots[i].process (view);      // the inserts before the fader (3.40.0: slots[kPostSlot] runs after it - see below)

            // fold to stereo (before the fader, so sends can be taken before or after it). The track's own channels stay in chanBuf: a send into
            // a surround bus places them with its panner (3.39.0)
            float gL = 1, gR = 1;
            if (nc == 1)
            {
                panGains (st->pan.get(), false, gL, gR);
                juce::FloatVectorOperations::copyWithMultiply (L, view.getReadPointer (0), gL, n);
                juce::FloatVectorOperations::copyWithMultiply (R, view.getReadPointer (0), gR, n);
            }
            else if (nc == 2)
            {
                // each channel of a stereo track has its own pan (e.g. left channel placed right, right channel left)
                float aL = 1, aR = 0, bL = 0, bR = 1;
                panGains (st->panL.get(), false, aL, aR);
                panGains (st->panR.get(), false, bL, bR);
                juce::FloatVectorOperations::copyWithMultiply (L, view.getReadPointer (0), aL, n);
                juce::FloatVectorOperations::addWithMultiply  (L, view.getReadPointer (1), bL, n);
                juce::FloatVectorOperations::copyWithMultiply (R, view.getReadPointer (0), aR, n);
                juce::FloatVectorOperations::addWithMultiply  (R, view.getReadPointer (1), bR, n);
            }
            else   // surround: simple monitor fold-down (even channels left, odd right) - placeholder
            {
                const float k = 1.0f / std::sqrt ((float) ((nc + 1) / 2));
                juce::FloatVectorOperations::clear (L, n); juce::FloatVectorOperations::clear (R, n);
                for (int c = 0; c < nc; ++c)
                    juce::FloatVectorOperations::addWithMultiply ((c & 1) ? R : L, view.getReadPointer (c), k, n);
            }
            soloOk = ! anySolo || st->solo.get() || nd.soloSelf || nd.soloAfter || nd.soloHeard;      // (3.58.0: which of its paths are heard: see pathOpen below)
            audible = ! st->mute.get() && soloOk;
            faderGain = dbToGain (st->gainDb.get());
            if (const auto vm = st->vcaMask.load (std::memory_order_relaxed); vm != 0 && mp.mixer != nullptr) faderGain *= mp.mixer->vcaGain (vm, st->vcaAutoDb, st->vcaAutoMask.load (std::memory_order_relaxed));      // the VCAs of this strip add their gain
            lastGain = &st->lastGain; lastPre = &st->lastPre; meterL = &st->meterL; meterR = &st->meterR;
        }
        else   // Int Bus or Ext Bus: what is sent to it, through its inserts (3.39.0: on all W of its channels)
        {
            auto* b = nd.bus;
            srcCh = W;
            if (nd.receives) for (int c = 0; c < W; ++c) mp.pre.copyFrom (c, 0, nd.incoming, c, 0, n);
            else for (int c = 0; c < W; ++c) juce::FloatVectorOperations::clear (mp.pre.getWritePointer (c), n);
            juce::AudioBuffer<float> view (mp.pre.getArrayOfWritePointers(), W, n);
            {   // the bus's input gain (automatable "gain"): before the inserts and the fader
                const float gIn = dbToGain (b->inGainDb.get());
                busIn0 = b->lastIn; busIn1 = gIn;                           // (4.4.0: the headphone pair of an encoder bus gets the same)
                if (gIn != 1.0f || b->lastIn != 1.0f) { view.applyGainRamp (0, n, b->lastIn, gIn); b->lastIn = gIn; }
            }
            if (nd.kind == NodeKind::IntBus)
            {
                b->lowCut.process (view);                               // the LC key (Int Buses only): before the inserts
                const float pol = b->polarity.get() ? -1.0f : 1.0f;     // 3.31.0: the polarity key, after it (a change ramped over this block)
                if (pol != 1.0f || b->lastPol != 1.0f) { view.applyGainRamp (0, n, b->lastPol, pol); b->lastPol = pol; }
            }
            const bool feedsHere = nd.encoder && captureBufs != nullptr && mp.feedIdx >= 0 && mp.feedIdx < (int) captureBufs->size();
            if (nd.encoder && mp.lfeOn && W > immersive::DolbySettings::kBedLfe)        // 4.9.0: the LFE's low-pass, heard (the file's own is put on by the export)
                mp.lfeRoom.process (view.getWritePointer (immersive::DolbySettings::kBedLfe), n);
            for (int i = 0; i < kNumSlots; ++i)                                         // (3.40.0: the post-fader slot runs after the fader)
            {
                if (feedsHere) for (auto& ps : mp.print) if (ps.slot == &b->slots[i]) printSlot (mp, ps, view, n);       // (4.9.0: the print - the feeds through a copy of this plug-in)
                b->slots[i].process (view);
            }
            if (W == 2)                                                 // (a surround bus has no balance: its sends' panners place the sound)
                if (const float pn = juce::jlimit (-1.0f, 1.0f, b->pan.get()); pn != 0.0f)          // balance: the side away from the pan is turned down (cos), the other stays
                {
                    const float k = std::cos (std::abs (pn) * juce::MathConstants<float>::halfPi);
                    juce::FloatVectorOperations::multiply (pn > 0.0f ? L : R, k, n);
                }
            audible = ! b->mute.get();
            faderGain = dbToGain (b->gainDb.get());
            if (const auto vm = b->vcaMask.load (std::memory_order_relaxed); vm != 0 && mp.mixer != nullptr) faderGain *= mp.mixer->vcaGain (vm, b->vcaAutoDb, b->vcaAutoMask.load (std::memory_order_relaxed));
            lastGain = &b->lastGain; lastPre = &b->lastPre; meterL = &b->meterL; meterR = &b->meterR;
        }

        if (nd.tapPreIdx >= 0 && captureBufs != nullptr && nd.tapPreIdx < (int) captureBufs->size())   // offline render: the same channel taken before its fader
        {
            auto& cap = (*captureBufs)[(size_t) nd.tapPreIdx];
            const int cc = juce::jmin (W, cap.getNumChannels());
            const juce::AudioBuffer<float>* capSrc = &mp.pre;
            if (nd.tapDelayPre.len > 0)
            {
                float* chp[kMaxBusChannels];
                for (int c = 0; c < W; ++c) { mp.sendTmp.copyFrom (c, 0, mp.pre, c, 0, n); chp[c] = mp.sendTmp.getWritePointer (c); }
                nd.tapDelayPre.run (chp, W, n);
                capSrc = &mp.sendTmp;
            }
            for (int c = 0; c < cc; ++c) cap.addFrom (c, 0, *capSrc, c, 0, n);
        }

        // the fader: post = pre * gain (smoothed)
        const float target = audible ? faderGain : 0.0f;
        const float g0 = *lastGain;
        *lastGain = target;
        for (int c = 0; c < W; ++c) mp.post.copyFromWithRamp (c, 0, mp.pre.getReadPointer (c), n, g0, target);

        // 4.4.0 (the immersive mix, build 2): an encoder bus heard on headphones - everything that was sent to it, gathered by binaural mode
        // (Headphones::acc), through fermata's own headphone render; then the bus's input gain, fader and mute, and the wait that keeps it
        // in step with the speaker outputs
        if (nd.phones != nullptr)
        {
            auto& ph = *nd.phones;
            const int pw = ph.renderer.numSpeakers();
            const float* in[binaural::kDistances * kMaxBusChannels];
            for (int i = 0; i < binaural::kDistances * pw; ++i) in[i] = ph.acc.getReadPointer (i);
            ph.renderer.process (in, ph.acc.getReadPointer (binaural::kDistances * pw), ph.acc.getReadPointer (binaural::kDistances * pw + 1),
                                 ph.out.getWritePointer (0), ph.out.getWritePointer (1), n);
            ph.out.applyGainRamp (0, n, busIn0 * g0, busIn1 * target);
            if (ph.delay.len > 0) { float* chp[2] = { ph.out.getWritePointer (0), ph.out.getWritePointer (1) }; ph.delay.run (chp, 2, n); }
        }

        // 3.40.0: the post-fader slot (the project's switch on): after the fader and the mute, on all the channel's W channels - a track's stereo fold,
        // a bus's every channel. The meters, the post-fader tap, the output, the post-fader sends that follow mute and an Ext Bus's driver outputs all
        // take what comes out of it (Node::takesPost).
        if (nd.post != nullptr)
        {
            juce::AudioBuffer<float> pv (mp.post.getArrayOfWritePointers(), W, n);
            if (nd.encoder && captureBufs != nullptr && mp.feedIdx >= 0 && mp.feedIdx < (int) captureBufs->size())
                for (auto& ps : mp.print) if (ps.post && ps.slot == nd.post) printSlot (mp, ps, pv, n);               // (4.9.0: the print)
            nd.post->process (pv);
        }

        // meter (post-fader)
        if (W == 2)
            for (int c = 0; c < 2; ++c)
            {
                const auto mm = mp.post.findMinMax (c, 0, n);
                const float pk = juce::jmax (std::abs (mm.getStart()), std::abs (mm.getEnd()));
                auto* meter = c == 0 ? meterL : meterR;
                if (pk > meter->get()) meter->set (pk);
                if (nd.kind == NodeKind::Track) { auto& lp = c == 0 ? nd.strip->livePkL : nd.strip->livePkR; if (pk > lp.get()) lp.set (pk); }
                if (nd.kind == NodeKind::ExtBus) { auto& rp = c == 0 ? nd.bus->remotePkL : nd.bus->remotePkR; if (pk > rp.get()) rp.set (pk); }
                if (nd.kind == NodeKind::ExtBus && pk > mp.outPeak) mp.outPeak = pk;
            }
        else
        {   // 3.39.0: a surround bus - a meter per channel; the two-sided meters (and the Stream Deck's) show the loudest channel of each side (C and LFE on both)
            float sidePk[2] = { 0.0f, 0.0f };
            for (int c = 0; c < W; ++c)
            {
                const auto mm = mp.post.findMinMax (c, 0, n);
                const float pk = juce::jmax (std::abs (mm.getStart()), std::abs (mm.getEnd()));
                if (pk > nd.bus->chPeak[c].get()) nd.bus->chPeak[c].set (pk);
                const int sd = surround::side (nd.format, c);
                if (sd <= 0) sidePk[0] = juce::jmax (sidePk[0], pk);
                if (sd >= 0) sidePk[1] = juce::jmax (sidePk[1], pk);
            }
            for (int c = 0; c < 2; ++c)
            {
                auto* meter = c == 0 ? meterL : meterR;
                if (sidePk[c] > meter->get()) meter->set (sidePk[c]);
                if (nd.kind == NodeKind::ExtBus) { auto& rp = c == 0 ? nd.bus->remotePkL : nd.bus->remotePkR; if (sidePk[c] > rp.get()) rp.set (sidePk[c]); }
                if (nd.kind == NodeKind::ExtBus && sidePk[c] > mp.outPeak) mp.outPeak = sidePk[c];
            }
        }
        {   // RMS (about 300 ms), for the meter settings
            float& ms0 = nd.kind == NodeKind::Track ? nd.strip->msL : nd.bus->msL;
            float& ms1 = nd.kind == NodeKind::Track ? nd.strip->msR : nd.bus->msR;
            const float k = 1.0f - std::exp (-(float) n / (0.3f * (float) sampleRate));
            if (W == 2)
            {
                const float a = mp.post.getRMSLevel (0, 0, n), b = mp.post.getRMSLevel (1, 0, n);
                ms0 += (a * a - ms0) * k; ms1 += (b * b - ms1) * k;
            }
            else
            {   // 3.39.0: each channel's own; the two-sided ones carry the loudest channel of each side
                float side[2] = { 0.0f, 0.0f };
                for (int c = 0; c < W; ++c)
                {
                    const float a = mp.post.getRMSLevel (c, 0, n);
                    float& ms = nd.bus->chMs[c];
                    ms += (a * a - ms) * k;
                    nd.bus->chRms[c].set (std::sqrt (ms));
                    const int sd = surround::side (nd.format, c);
                    if (sd <= 0) side[0] = juce::jmax (side[0], ms);
                    if (sd >= 0) side[1] = juce::jmax (side[1], ms);
                }
                ms0 = side[0]; ms1 = side[1];
            }
            (nd.kind == NodeKind::Track ? nd.strip->rmsL : nd.bus->rmsL).set (std::sqrt (ms0));
            (nd.kind == NodeKind::Track ? nd.strip->rmsR : nd.bus->rmsR).set (std::sqrt (ms1));
        }
        if (const void* sc = scopeSource.load (std::memory_order_relaxed))
            if (sc == (nd.kind == NodeKind::Track ? (const void*) nd.strip : (const void*) nd.bus))
            {
                auto w = scopeWrite.load (std::memory_order_relaxed);
                if (W == 2)
                {
                    const float* pl = mp.post.getReadPointer (0); const float* pr = mp.post.getReadPointer (1);
                    for (int i = 0; i < n; ++i)
                    {
                        const auto idx = (size_t) (w % kScopeFrames);
                        scopeRing[idx * 2] = pl[i]; scopeRing[idx * 2 + 1] = pr[i];
                        ++w;
                    }
                }
                else                                                // 3.39.0: a surround bus on the phase scope: its Lo/Ro fold (what a stereo listener would get)
                    for (int i = 0; i < n; ++i)
                    {
                        float l = 0.0f, r = 0.0f;
                        for (int c = 0; c < W; ++c)
                        {
                            const float x = mp.post.getSample (c, i);
                            l += x * nd.foldLoRo[(size_t) c * 2]; r += x * nd.foldLoRo[(size_t) c * 2 + 1];
                        }
                        const auto idx = (size_t) (w % kScopeFrames);
                        scopeRing[idx * 2] = l; scopeRing[idx * 2 + 1] = r;
                        ++w;
                    }
                scopeWrite.store (w, std::memory_order_release);
            }

        if (nd.tapIdx >= 0 && captureBufs != nullptr && nd.tapIdx < (int) captureBufs->size())   // offline render: this channel is one of the outputs being captured
        {
            auto& cap = (*captureBufs)[(size_t) nd.tapIdx];
            const int cc = juce::jmin (W, cap.getNumChannels());
            const juce::AudioBuffer<float>* capSrc = &mp.post;
            if (nd.tapDelay.len > 0)
            {
                float* chp[kMaxBusChannels];
                for (int c = 0; c < W; ++c) { mp.sendTmp.copyFrom (c, 0, mp.post, c, 0, n); chp[c] = mp.sendTmp.getWritePointer (c); }
                nd.tapDelay.run (chp, W, n);
                capSrc = &mp.sendTmp;
            }
            for (int c = 0; c < cc; ++c) cap.addFrom (c, 0, *capSrc, c, 0, n);
        }

        // sends (pre-fader ones still obey mute / solo, but not the fader; a send whose "follow mute" is off ignores the mute button, still obeys solo)
        bool needPre = false;
        for (auto& sp : nd.sends) needPre = needPre || (sp.st->pre.get() && sp.st->followMute.get() && (sp.st->active() || sp.st->lastGain > 0.0f));
        const float preTarget = audible ? 1.0f : 0.0f;
        const float pre0 = *lastPre;                                 // (the ramp a pre-fader send following mute gets: see below)
        if (needPre)
        {
            for (int c = 0; c < W; ++c) mp.preSend.copyFromWithRamp (c, 0, mp.pre.getReadPointer (c), n, *lastPre, preTarget);
        }
        *lastPre = preTarget;
        for (auto& sp : nd.sends)
        {
            auto* sd = sp.st;
            // 3.58.0: under a solo, a path is heard only out of a channel that is soloed (or fed by one), or into a channel on the way to a soloed one
            const bool pathOpen = ! anySolo || nd.soloAfter || sp.dest->soloSelf || sp.dest->soloHeard;
            const float st1 = pathOpen && sd->active() && ! sd->mute.get() ? dbToGain (sd->gainDb.get()) : 0.0f;     // (its own MUTE: faded out like a level change; the level is kept)
            if (st1 == 0.0f && sd->lastGain == 0.0f) continue;
            const int dc = sp.dstCh;                                 // the destination's channels: the send's inserts, delay line and level work on these
            const juce::AudioBuffer<float>* src = nullptr;
            if (sp.kind == SendPlan::Kind::Direct)                   // the same width, channel for channel (as every send was)
            {
                src = sd->pre.get() ? &mp.preSend : &mp.post;
                if (! sd->followMute.get())                           // carries on when the channel is muted: its own copy, before (1) or after (the fader) the fader
                {
                    const float feed = soloOk ? (sd->pre.get() ? 1.0f : faderGain) : 0.0f;
                    for (int c = 0; c < dc; ++c) mp.sendTmp.copyFromWithRamp (c, 0, mp.pre.getReadPointer (c), n, sd->lastFeed, feed);
                    sd->lastFeed = feed;
                    src = &mp.sendTmp;
                }
                else sd->lastFeed = audible ? (sd->pre.get() ? 1.0f : faderGain) : 0.0f;     // (so switching "follow mute" off does not jump)
            }
            else
            {   // 3.39.0: into a surround bus (or out of one): the source's own channels - a track's, after its inserts (chanBuf); a bus's (pre) - through the
                // send's panner, the fold matrix, or straight across, with the same gain ramp the Direct path applies (the fader's, the mute's, or the feed's)
                float a0, a1;
                if (! sd->followMute.get()) { const float feed = soloOk ? (sd->pre.get() ? 1.0f : faderGain) : 0.0f; a0 = sd->lastFeed; a1 = feed; sd->lastFeed = feed; }
                else { if (sd->pre.get()) { a0 = pre0; a1 = preTarget; } else { a0 = g0; a1 = target; } sd->lastFeed = audible ? (sd->pre.get() ? 1.0f : faderGain) : 0.0f; }
                // 3.40.0: a bus's post-fader send that follows mute, while the post-fader slot runs, takes 'post' - the fader (and mute) are in it already,
                // and so is what the post-fader slot did (Node::takesPost); every other one takes the source's own channels with the gain ramp above
                const bool viaPost = sp.viaPost;
                if (viaPost) { a0 = 1.0f; a1 = 1.0f; }
                const int sc = juce::jmin (sp.srcCh, srcCh);
                const float* sp_[kMaxBusChannels];
                for (int c = 0; c < sc; ++c) sp_[c] = viaPost ? mp.post.getReadPointer (c) : nd.kind == NodeKind::Track ? mp.chanBuf.getReadPointer (c) : mp.pre.getReadPointer (c);
                for (int j = 0; j < dc; ++j) juce::FloatVectorOperations::clear (mp.sendTmp.getWritePointer (j), n);
                const float invN = 1.0f / (float) juce::jmax (1, n);
                if (sp.kind == SendPlan::Kind::Pan)
                {
                    float xs[2] = { 0.0f, 0.0f }, m1[2 * kMaxBusChannels] = {};
                    const auto pos = sd->panPos();
                    if (sp.stripPans) surround::sourceXs (pos, sc, nd.strip->pan.get(), nd.strip->panL.get(), nd.strip->panR.get(), xs);
                    else              surround::sourceXs (pos, sc, 0.0f, -1.0f, 1.0f, xs);
                    auto panAt = pos;                                 // (4.4.0: "Direct render with room balance" - the back half of the room is the surrounds alone)
                    if (sp.roomBalance) panAt.y = immersive::roomBalanceY (pos.y);
                    if (sp.post.empty()) surround::sourceMatrix (sp.dstFormat, sc, xs, panAt, m1);
                    else
                    {   // 4.3.0: panned in the layout that is heard (or the bed), then taken to the bus's own channels (SendPlan::post)
                        float mp_[2 * kMaxBusChannels] = {};
                        surround::sourceMatrix (sp.dstFormat, sc, xs, panAt, mp_);
                        immersive::multiply (mp_, sc, surround::channels (sp.dstFormat), sp.post.data(), dc, m1);
                    }
                    if (sp.trimSurroundDb != 0.0f || sp.trimHeightDb != 0.0f)        // 4.4.0: an object's trims, by where it is now
                    {
                        const float tg = immersive::trimGain (pos.y, pos.z, sp.trimSurroundDb, sp.trimHeightDb);
                        for (int k = 0; k < sc * dc; ++k) m1[k] *= tg;
                    }
                    const float* m0 = sp.hasLast ? sp.lastM : m1;
                    for (int c = 0; c < sc; ++c)
                        for (int j = 0; j < dc; ++j)
                        {
                            const float g0m = m0[c * dc + j], g1m = m1[c * dc + j];
                            if (g0m == 0.0f && g1m == 0.0f) continue;
                            const float* x = sp_[c]; float* y = mp.sendTmp.getWritePointer (j);
                            const float dm = g1m - g0m, da = a1 - a0;
                            for (int i = 0; i < n; ++i) { const float t = (float) (i + 1) * invN; y[i] += x[i] * (a0 + da * t) * (g0m + dm * t); }
                        }
                    std::copy (m1, m1 + sc * dc, sp.lastM); sp.hasLast = true;
                }
                else if (sp.kind == SendPlan::Kind::Fold)
                {
                    for (int c = 0; c < sc; ++c)
                        for (int j = 0; j < dc; ++j)
                        {
                            const float g = sp.matrix[(size_t) c * (size_t) dc + (size_t) j];
                            if (g == 0.0f) continue;
                            const float* x = sp_[c]; float* y = mp.sendTmp.getWritePointer (j);
                            const float da = a1 - a0;
                            for (int i = 0; i < n; ++i) y[i] += x[i] * g * (a0 + da * (float) (i + 1) * invN);
                        }
                }
                else                                                 // Across: channel for channel, as far as both go
                    for (int c = 0; c < juce::jmin (sc, dc); ++c) mp.sendTmp.copyFromWithRamp (c, 0, sp_[c], n, a0, a1);
                // 4.5.0 (the Dolby Atmos file; an offline render only: AudioEngine::setOfflineFeeds): this source as the file holds it - an
                // object's own channels, a bed source panned into the 7.1.2 bed, a surround bus channel by channel - with the source's own
                // level (the ramp above), the send's, and the encoder bus's input gain, fader and mute; then held back like the send itself,
                // so every feed and every other capture are in step.
                if (sp.capKind != 0 && captureBufs != nullptr && mp.feedIdx >= 0 && mp.feedIdx < (int) captureBufs->size())
                {
                    auto& cap = (*captureBufs)[(size_t) mp.feedIdx];
                    const auto* eb = sp.dest->bus;
                    const float e1 = eb == nullptr ? 1.0f : eb->mute.get() ? 0.0f : dbToGain (eb->gainDb.get()) * dbToGain (eb->inGainDb.get());
                    const float e0 = sp.capEncSet ? sp.capLastEnc : e1;
                    sp.capLastEnc = e1; sp.capEncSet = true;
                    const float s0 = sd->lastGain, s1 = st1;
                    const int cw = juce::jmin ((int) kMaxBusChannels, sp.capKind == 2 ? (int) Project::AtmosLayout::kBedChannels : sc);
                    float* tp[kMaxBusChannels];
                    for (int j = 0; j < cw; ++j) { tp[j] = mp.capTmp.getWritePointer (j); juce::FloatVectorOperations::clear (tp[j], n); }
                    auto level = [&] (int i) { const float t = (float) (i + 1) * invN; return (a0 + (a1 - a0) * t) * (s0 + (s1 - s0) * t) * (e0 + (e1 - e0) * t); };
                    if (sp.capKind == 2)
                    {
                        float xs2[2] = { 0.0f, 0.0f }, mb[2 * kMaxBusChannels] = {};
                        const auto pos2 = sd->panPos();
                        if (sp.stripPans) surround::sourceXs (pos2, sc, nd.strip->pan.get(), nd.strip->panL.get(), nd.strip->panR.get(), xs2);
                        else              surround::sourceXs (pos2, sc, 0.0f, -1.0f, 1.0f, xs2);
                        surround::sourceMatrix (immersive::kBedFormat, sc, xs2, pos2, mb);
                        const float* mb0 = sp.capHasLast ? sp.capLastM : mb;
                        for (int c = 0; c < juce::jmin (sc, 2); ++c)
                            for (int j = 0; j < cw; ++j)
                            {
                                const float g0b = mb0[c * cw + j], g1b = mb[c * cw + j];
                                if (g0b == 0.0f && g1b == 0.0f) continue;
                                const float* x = sp_[c];
                                for (int i = 0; i < n; ++i) tp[j][i] += x[i] * level (i) * (g0b + (g1b - g0b) * (float) (i + 1) * invN);
                            }
                        std::copy (mb, mb + 2 * cw, sp.capLastM); sp.capHasLast = true;
                    }
                    else
                        for (int c = 0; c < cw; ++c) { const float* x = sp_[c]; for (int i = 0; i < n; ++i) tp[c][i] = x[i] * level (i); }
                    if (sp.capDelay.len > 0) sp.capDelay.run (tp, cw, n);
                    for (int c = 0; c < cw; ++c)
                    {
                        const int to = sp.capKind == 1 ? sp.capFirst + c : sp.capKind == 2 ? c : c < (int) sp.capMap.size() ? sp.capMap[(size_t) c] : -1;
                        if (to >= 0 && to < cap.getNumChannels()) cap.addFrom (to, 0, tp[c], n);
                    }
                }
                src = &mp.sendTmp;
            }
            bool hasInserts = false;
            for (auto& slot : sd->slots) hasInserts = hasInserts || slot.mightBeLoaded();
            if (hasInserts)                                       // the send's own inserts: these never touch the channel's own signal
            {
                if (src != &mp.sendTmp) for (int c = 0; c < dc; ++c) mp.sendTmp.copyFrom (c, 0, *src, c, 0, n);
                juce::AudioBuffer<float> view (mp.sendTmp.getArrayOfWritePointers(), dc, n);
                for (auto& slot : sd->slots) slot.process (view);
                src = &mp.sendTmp;
            }
            if (sp.delay.len > 0)                                 // this path is shorter than the longest one into the same channel: hold it back
            {
                float* chp[kMaxBusChannels];
                for (int c = 0; c < dc; ++c) { if (src != &mp.sendTmp) mp.sendTmp.copyFrom (c, 0, *src, c, 0, n); chp[c] = mp.sendTmp.getWritePointer (c); }
                sp.delay.run (chp, dc, n);
                src = &mp.sendTmp;
            }
            for (int c = 0; c < dc; ++c) sp.dest->incoming.addFromWithRamp (c, 0, src->getReadPointer (c), n, sd->lastGain, st1);
            if (auto* ph = sp.dest->phones.get())
            {   // 4.4.0: the same signal once more for the headphone render, by binaural mode - an object in its own (a change of mode is
                // crossfaded over this block), everything else speaker by speaker in the bed's; Off: its plain left and right (the Lo/Ro fold)
                const int pw = ph->renderer.numSpeakers();
                const auto& fold = sp.dest->foldLoRo;
                auto put = [&] (int mode, int c, float from, float to)
                {
                    if (from == 0.0f && to == 0.0f) return;
                    if (mode == binaural::Off)
                    {
                        if (fold.size() < (size_t) (c + 1) * 2) return;
                        for (int side = 0; side < 2; ++side)
                            if (const float k = fold[(size_t) c * 2 + (size_t) side]; k != 0.0f)
                                ph->acc.addFromWithRamp (binaural::kDistances * pw + side, 0, src->getReadPointer (c), n, from * k, to * k);
                    }
                    else ph->acc.addFromWithRamp ((mode - 1) * pw + c, 0, src->getReadPointer (c), n, from, to);
                };
                const int cc = juce::jmin (dc, pw);
                if (sp.binObject)
                {
                    const int mode = binaural::cleanMode (sd->binMode.load (std::memory_order_relaxed));
                    const int was = sp.lastBinMode < 0 ? mode : sp.lastBinMode;
                    for (int c = 0; c < cc; ++c)
                    {
                        if (was != mode) { put (was, c, sd->lastGain, 0.0f); put (mode, c, 0.0f, st1); }
                        else put (mode, c, sd->lastGain, st1);
                    }
                    sp.lastBinMode = mode;
                }
                else for (int c = 0; c < cc; ++c) put (ph->chMode[c], c, sd->lastGain, st1);
            }
            sd->lastGain = st1;
        }

        // where it goes: an Ext Bus writes to its own driver outputs (nothing else ever reaches the driver)
        if (nd.kind == NodeKind::ExtBus)
        {
            const int first = nd.bus->outFirst.load (std::memory_order_relaxed);
            const juce::AudioBuffer<float>* outBuf = &mp.post;                     // (all Ext Buses of the mixer come out together: the shorter ones wait)
            if (nd.outDelay.len > 0)
            {
                float* chp[kMaxBusChannels];
                for (int c = 0; c < W; ++c) { mp.sendTmp.copyFrom (c, 0, mp.post, c, 0, n); chp[c] = mp.sendTmp.getWritePointer (c); }
                nd.outDelay.run (chp, W, n);
                outBuf = &mp.sendTmp;
            }
            // (4.3.0: an encoder bus - a surround main output - gives the two below its Lo/Ro fold; a stereo one its two channels, as ever)
            auto stereoOf = [&] (float* l, float* r)
            {
                if (nd.foldLoRo.empty())
                {
                    juce::FloatVectorOperations::copy (l, outBuf->getReadPointer (0), n);
                    juce::FloatVectorOperations::copy (r, outBuf->getReadPointer (1), n);
                    return;
                }
                juce::FloatVectorOperations::clear (l, n); juce::FloatVectorOperations::clear (r, n);
                for (int c = 0; c < W; ++c)
                {
                    const float gl = nd.foldLoRo[(size_t) c * 2], gr = nd.foldLoRo[(size_t) c * 2 + 1];
                    if (gl != 0.0f) juce::FloatVectorOperations::addWithMultiply (l, outBuf->getReadPointer (c), gl, n);
                    if (gr != 0.0f) juce::FloatVectorOperations::addWithMultiply (r, outBuf->getReadPointer (c), gr, n);
                }
            };
            if (tapL != nullptr && nd.isMainOut) stereoOf (tapL + offset, tapR + offset);      // talkback playback: the processing mixer's main output, for the TB pair
            if (mainL != nullptr && nd.isMainOut) stereoOf (mainL + offset, mainR + offset);   // the main output, for the cue mixers that follow this mixer
            // 4.4.0: an encoder bus heard on headphones plays its headphone pair on the room's left and right outputs, and nothing else
            const juce::AudioBuffer<float>* heardBuf = nd.phones != nullptr ? &nd.phones->out : outBuf;
            for (int c = 0; c < (nd.phones != nullptr ? 2 : nd.speakerCh); ++c)   // 3.39.0: one driver output per speaker channel, from the first one chosen
                if (first >= 0 && ! silenceOwnOutput && first + c < numOut && out[first + c] != nullptr)
                    juce::FloatVectorOperations::add (out[first + c] + offset, heardBuf->getReadPointer (c), n);
            if (surround::isMonitorFormat (nd.format))                            // ... and the headphone pair after them (the Dolby Atmos Composer's binaural output)
            {
                const int h = nd.bus->hpFirst.load (std::memory_order_relaxed);
                for (int c = 0; c < 2; ++c)
                    if (h >= 0 && ! silenceOwnOutput && h + c < numOut && out[h + c] != nullptr)
                        juce::FloatVectorOperations::add (out[h + c] + offset, outBuf->getReadPointer (nd.speakerCh + c), n);
            }
            for (int c = 0; c < 2; ++c)
            {
                const int ac = alsoToFirst + c;                          // the audited cue mixer is also heard on the engineer's output pair (a surround bus: its L and R)
                if (alsoToFirst >= 0 && ac != first + c && ac < numOut && out[ac] != nullptr)
                    juce::FloatVectorOperations::add (out[ac] + offset, heardBuf->getReadPointer (c), n);
            }
        }
    }
}

// ------------------------------------------------------------------ playback
int AudioEngine::sessionsWaitingToBeFreed() const { return retirer != nullptr ? retirer->waiting() : 0; }

bool AudioEngine::waitForStoppedPlays (int ms)
{
    if (retirer == nullptr) return true;
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) juce::jmax (0, ms);
    while (retirer->waiting() > 0)
    {
        if (juce::Time::getMillisecondCounter() >= until) return false;
        juce::Thread::sleep (1);
    }
    return true;
}

juce::String AudioEngine::startPlayback (std::unique_ptr<PlaybackSession> s, bool waitForPreload)
{
    if (isRecording()) return "Stop recording before playing back";
    if (zeros.empty()) return "The audio device has not been started";
    {   // the last take's files are still being closed: wait only when this play uses one of them (3.27.1: every play used to wait, up to 15 s on a struggling drive)
        bool usesFinishing = false;
        for (auto& f : finishing)
            if (! f->done.load (std::memory_order_acquire))
                for (auto& ff : f->files) for (auto& seg : s->getSegments()) usesFinishing = usesFinishing || seg.file == ff;
        if (usesFinishing && ! waitForFinishedTakes (15000)) return "The last take's files are still being written to the disk: try again in a moment";
    }
    stopPlayback();
    if (std::abs (s->getSampleRate() - sampleRate) > 0.5)
        return converting.load() ? "The take was recorded at " + juce::String (s->getSampleRate(), 0) + " Hz but this project plays at " + juce::String (sampleRate, 0) + " Hz (the rate of most of its takes)"
                                 : "The take was recorded at " + juce::String (s->getSampleRate(), 0) + " Hz but the audio device runs at " + juce::String (sampleRate, 0) + " Hz";
    auto err = s->open();
    if (err.isNotEmpty()) return err;
    if (s->automation != nullptr && s->automation->begin()) rebuildPlan();      // sends the automation moves are put in the plan (see SendState::autoHeld)
    if (s->automation != nullptr)
    {
        // Every automated control takes the value its lane has at the place the play starts, before the first sound (not when the first point is reached): a plug-in
        // left bypassed by an earlier play is switched back in at once. (The audio thread does the same in each of the first blocks, see AutomationPlan::apply.)
        s->automation->apply (s->getTimelinePosition(), s.get());
        for (auto& it : s->automation->items)
            if (it.slot != nullptr && ! it.lane.pts.empty())
                if (auto* pr = it.slot->getProcessorUnsafe(); pr != nullptr && it.paramIndex < pr->numParams())
                    juce::Logger::writeToLog ("Automation: play starts at " + juce::String ((double) s->getTimelinePosition() / juce::jmax (1.0, s->getSampleRate()), 2) + " s, "
                                              + pr->getName() + " / " + pr->paramName (it.paramIndex) + " set to " + juce::String (it.lastSent, 3)
                                              + (it.steps >= 2 ? " (" + juce::String (it.steps) + " positions)" : juce::String()));
    }
    s->autoNow.store (s->automation.get(), std::memory_order_release);
    s->start (waitForPreload);
    // 4.2.25: Play band - this play takes the band that was asked for it (before the audio thread sees the session), and the asking is used up
    bandLo.store (bandNextLo.exchange (0.0f, std::memory_order_relaxed), std::memory_order_relaxed);
    bandHi.store (bandNextHi.exchange (0.0f, std::memory_order_relaxed), std::memory_order_relaxed);
    playSession = std::move (s);
    quickStop.store (false, std::memory_order_release);                     // (4.2.23: a quick stop asked for after the last play had gone)
    playStartedMs.store (juce::Time::getMillisecondCounter(), std::memory_order_relaxed);
    playback.store (playSession.get(), std::memory_order_release);
    return {};
}

/** 3.26.0: 'old' was replaced by 'now' (null: no automation any more) while playing, and the audio thread has left it: what it drove that 'now' does not is
    handed back. A send it held (kept in the mixer plan while off, see SendState::autoHeld) is let go of - true: the plan must be rebuilt; a channel it put
    under a VCA lane (vcaAutoMask) goes back to that VCA's own fader. What 'now' drives too stays as it is, so nothing it plays is interrupted. */
static bool handBackAutomation (const AutomationPlan& old, const AutomationPlan* now) noexcept
{
    bool replan = false;
    for (auto& it : old.items)
    {
        if (it.send != nullptr)
        {
            bool kept = false;
            if (now != nullptr) for (auto& n : now->items) if (n.send == it.send && ! n.lane.pts.empty()) kept = true;
            if (! kept && it.send->autoHeld.exchange (false)) replan = true;
        }
        if (it.vcaBit != 0)
            for (auto& mb : it.members)
            {
                bool kept = false;
                if (now != nullptr)
                    for (auto& n : now->items)
                        if (n.vcaBit == it.vcaBit && ! n.lane.pts.empty())
                            for (auto& nm : n.members) if (nm.mask == mb.mask) kept = true;
                if (! kept) mb.mask->fetch_and (~it.vcaBit, std::memory_order_relaxed);
            }
    }
    return replan;
}

bool AudioEngine::replaceAutomation (const juce::Uuid& editId, std::shared_ptr<AutomationPlan> next)
{
    if (! followsAutomationOf (editId)) return false;
    if (next != nullptr)
    {
        // the sends 'next' moves are held in the mixer plan (so a send its lane brings in from off can be heard); one that was not held yet needs the plan
        // rebuilt before 'next' plays
        std::vector<const SendState*> heldBefore;
        for (auto& it : next->items) if (it.send != nullptr && it.send->autoHeld.load()) heldBefore.push_back (it.send);
        next->begin();
        bool replan = false;
        for (auto& it : next->items)
            if (it.send != nullptr && ! it.lane.pts.empty() && std::find (heldBefore.begin(), heldBefore.end(), it.send) == heldBefore.end()) replan = true;
        if (replan && ! destroying) rebuildPlan();
    }
    std::shared_ptr<const AutomationPlan> prev = std::move (playSession->automation);
    playSession->automation = next;
    playSession->autoNow.store (next.get(), std::memory_order_release);      // the next block applies 'next'
    if (prev != nullptr) replacedPlans.push_back ({ std::move (prev), blockCounter.load() });
    serviceReplacedAutomation();
    return true;
}

bool AudioEngine::automationDrives (const AutomationPlan::Item& it) const noexcept
{
    if (playback.load() == nullptr || playSession == nullptr) return false;
    auto drivenBy = [&it] (const AutomationPlan& plan)
    {
        for (auto& o : plan.items)
        {
            if (it.target != nullptr && (o.target == it.target || std::any_of (o.members.begin(), o.members.end(), [&it] (const AutomationPlan::VcaMember& m) { return m.db == it.target; }))) return true;
            if (it.slot != nullptr && o.slot == it.slot && o.paramIndex == it.paramIndex) return true;
        }
        return false;
    };
    if (auto* now = playSession->autoNow.load (std::memory_order_acquire)) if (drivenBy (*now)) return true;
    for (auto& rp : replacedPlans) if (rp.plan != nullptr && drivenBy (*rp.plan)) return true;
    return false;
}

void AudioEngine::serviceReplacedAutomation()
{
    if (replacedPlans.empty()) return;
    const AutomationPlan* now = playSession != nullptr ? playSession->automation.get() : nullptr;
    bool replan = false;
    for (auto it = replacedPlans.begin(); it != replacedPlans.end();)
    {
        if (running.load() && blockCounter.load() < it->block0 + 2) { ++it; continue; }       // the audio thread may still be in it
        replan = handBackAutomation (*it->plan, now) || replan;
        it = replacedPlans.erase (it);
    }
    if (replan && ! destroying) rebuildPlan();
}

void AudioEngine::stopPlayback (bool handOff)
{
    bandLo.store (0.0f, std::memory_order_relaxed); bandHi.store (0.0f, std::memory_order_relaxed);      // (4.2.25: Play band lasts as long as its play)
    if (playSession == nullptr) { quickStop.store (false, std::memory_order_release); if (! handOff && ! destroying) waitForStoppedPlays (3000); return; }
    playback.store (nullptr, std::memory_order_release);
    quickStop.store (false, std::memory_order_release);                     // (4.2.23: after the session has gone - the audio thread never sees it back)
    if (handOff && playSession->automation == nullptr && replacedPlans.empty() && running.load() && ! destroying)
    {
        // a transport press: nothing to put back on this thread (automation hands its controls back here, once the audio thread has left it),
        // so the rest is the tidy-up thread's (see Retirer)
        if (retirer == nullptr) retirer = std::make_unique<Retirer> (blockCounter, running, neverStalled);
        retirer->add (std::move (playSession));
        return;
    }
    const bool left = waitForAudioThread();
    bool replan = false;
    if (playSession->automation != nullptr) replan = playSession->automation->end();      // the VCAs go back to their own faders; held sends leave the plan
    for (auto& r : replacedPlans) replan = r.plan->end() || replan;                      // (3.26.0: and what plans replaced while it played still held)
    if (left) { playSession.reset(); replacedPlans.clear(); }
    else
    {
        (void) playSession.release();               // the audio thread stalled: do not free what it may still be reading
        static std::vector<std::shared_ptr<const AutomationPlan>> leaked;      // (nor a plan it may still be applying)
        for (auto& r : replacedPlans) leaked.push_back (std::move (r.plan));
        replacedPlans.clear();
    }
    if (replan && ! destroying) rebuildPlan();
    if (! destroying) waitForStoppedPlays (3000);    // (and what a transport press handed off before: no file that played is open any more)
}

// ------------------------------------------------------------------ recording
juce::String AudioEngine::startRecording (TakeWindowDef& window)
{
    if (isRecording()) return "Already recording";
    if (zeros.empty()) return "The audio device has not been started";
    {
        auto khz = [] (double r) { return juce::String (r / 1000.0, std::fmod (r, 1000.0) == 0.0 ? 0 : 1) + " kHz"; };
        if (converting.load())                     // 3.8.0: a take is always recorded at the device's own rate, and the engine is at the project's
            return "This project is " + khz (sampleRate) + " but the audio device runs at " + khz (deviceRateNow.load()) + ". Fermata converts the sound so that you "
                   "can listen, but it cannot record like this. To record into this project, set the device to " + khz (sampleRate) + " (Audio settings).";
        // 3.9.0: the project has a rate of its own, and the device runs at another that the converter cannot bridge - a take at the device's rate would
        // not belong in this project
        if (const double pr = projectRate.load(); pr > 0.0 && std::abs (pr - sampleRate) > 0.5)
            return "This project is " + khz (pr) + " but the audio device runs at " + khz (sampleRate) + ". To record into this project, set the device to "
                   + khz (pr) + " (Audio settings).";
    }

    std::vector<const TrackDef*> armed;
    for (auto& t : project.tracks) if (t.isArmed()) armed.push_back (&t);
    if (armed.empty()) return "No tracks are record-armed";
    for (auto* t : armed) window.unhide (t->id);          // a track you removed from this window comes back when you record it again

    auto folder = project.takeFolder (window);
    if (! folder.createDirectory()) return "Cannot create folder " + folder.getFullPathName();
    if (folder.getBytesFreeOnVolume() < 500LL * 1024 * 1024) return "Less than 500 MB free on the recording drive";

    auto rs = std::make_unique<RecordingSession>();
    auto* ringNow = sessionMode.load() ? preRollPtr.load() : nullptr;     // session mode: this take starts with the last few seconds
    rs->useRing = ringNow != nullptr; rs->ring = ringNow;
    TakeGroup group;
    group.number = window.nextNumber;
    group.sampleRate = sampleRate;
    group.recordedAt = juce::Time::getCurrentTime();
    const auto label = window.labelFor (group);
    const auto now = juce::Time::getCurrentTime();
    // BWF time reference: the first sample's time of day, in samples since midnight (a take with pre-roll starts that much before Record was pressed),
    // so other programs (Pyramix, Pro Tools, RX ...) can put the file at its place in the day
    juce::int64 timeReference = 0;
    {
        const double pre = ringNow != nullptr && sampleRate > 0.0 ? (double) ringNow->preLen / sampleRate : 0.0;
        double tod = now.getHours() * 3600.0 + now.getMinutes() * 60.0 + now.getSeconds() + now.getMilliseconds() / 1000.0 - pre;
        if (tod < 0.0) tod += 86400.0;
        timeReference = (juce::int64) std::llround (tod * sampleRate);
    }
    double bytesPerSecond = 0.0;
    // A track whose file cannot be made stops the take before it starts. The files already made for the tracks before it (a header, no audio:
    // nothing the project knows about) and their second-drive copies go again, so nothing is left behind and the next take gets its proper names
    // (3.1.3: they stayed, and their copies were reported 20 s later as "could not keep up").
    auto giveUp = [&] (const juce::String& why)
    {
        for (auto& rt : rs->tracks) { BackupCopier::cancel (rt.backup); rt.writer.reset(); rt.info.file.deleteFile(); }     // (the copy is called off before its source goes)
        juce::Logger::writeToLog ("Recording did not start: " + why);
        return why;
    };

    for (auto* t : armed)
    {
        RecTrack rt;
        rt.info.trackId = t->id;
        rt.info.trackName = t->name;
        rt.info.numChannels = t->channelCount();
        rt.route.numCh = rt.info.numChannels;
        for (int c = 0; c < rt.route.numCh; ++c) rt.route.inputs[c] = t->inputOf (c);
        rt.peaks = std::make_unique<LivePeaks>();
        rt.peaks->prepare (sampleRate, rt.info.numChannels);

        auto file = folder.getChildFile (TakeWindowDef::fileNameFor (group.number, label, t->name));
        for (int dup = 2; file.existsAsFile(); ++dup)   // never overwrite an existing recording
            file = folder.getChildFile (TakeWindowDef::fileNameFor (group.number, label, t->name + " (" + juce::String (dup) + ")"));
        rt.info.file = file;
        if (liveFeedsOn) { rt.feed = std::make_shared<LiveFeed>(); rt.feed->prepare (sampleRate, file); }      // 3.59.0: coloured while it records

        auto opts = juce::AudioFormatWriterOptions()
                        .withSampleRate (sampleRate)
                        .withNumChannels (rt.info.numChannels)
                        .withBitsPerSample (24)
                        .withMetadata (juce::WavAudioFormat::bwavDescription, window.name + " / " + window.displayName (group) + " / " + t->name)
                        .withMetadata (juce::WavAudioFormat::bwavOriginator, "Fermata")
                        .withMetadata (juce::WavAudioFormat::bwavOriginationDate, now.formatted ("%Y-%m-%d"))
                        .withMetadata (juce::WavAudioFormat::bwavOriginationTime, now.formatted ("%H:%M:%S"))
                        // (the description above is what re-linking reads: keep its form "<window> / <take> / <track>")
                        .withMetadata (juce::WavAudioFormat::bwavTimeReference, juce::String (timeReference))
                        .withMetadata (juce::WavAudioFormat::bwavOriginatorRef, ("FERMATA" + pad3 (group.number) + group.recordedAt.formatted ("%H%M%S")).substring (0, 32))
                        .withMetadata (juce::WavAudioFormat::bwavCodingHistory, "A=PCM,F=" + juce::String ((int) std::lround (sampleRate)) + ",W=24,M="
                                                                                + (rt.info.numChannels == 1 ? juce::String ("mono") : rt.info.numChannels == 2 ? juce::String ("stereo") : juce::String ("multitrack"))
                                                                                + ",T=Fermata " + juce::String (FERMATA_VERSION_STRING) + "\r\n")
                        // RIFF INFO: what Explorer, players and most editors show
                        .withMetadata (juce::WavAudioFormat::riffInfoTitle, window.displayName (group) + " - " + t->name)
                        .withMetadata (juce::WavAudioFormat::riffInfoProductName, project.name)
                        .withMetadata (juce::WavAudioFormat::riffInfoComment, "Take " + juce::String (group.number) + " of \"" + window.name + "\", track \"" + t->name + "\"")
                        .withMetadata (juce::WavAudioFormat::riffInfoDateCreated, now.formatted ("%Y-%m-%d"))
                        .withMetadata (juce::WavAudioFormat::riffInfoSoftware, "Fermata " + juce::String (FERMATA_VERSION_STRING));

        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (file, 1024);     // (a small buffer: see TakeWriter)
        if (static_cast<juce::FileOutputStream*> (stream.get())->failedToOpen()) return giveUp ("Cannot create " + file.getFullPathName());
        auto w = wav.createWriterFor (stream, opts);
        if (w == nullptr) { stream.reset(); file.deleteFile(); return giveUp ("Cannot create a 24-bit WAV writer for " + t->name); }
        // the buffer holds kRecordBufferSeconds of audio whatever the sample rate (the disk may stall that long); session mode hands the pre-roll over
        // faster than real time, so it gets more room. The header is written again every 10 s, so a file cut short by a crash is readable as it is.
        const int bufFrames = (int) std::lround (kRecordBufferSeconds * sampleRate * (ringNow != nullptr ? 1.5 : 1.0));
        // written to the disk in pieces of about half a second (at most 65536 frames): few, big writes keep any drive well ahead (see TakeWriter)
        rt.writer = std::make_unique<TakeWriter> (std::move (w), writerThread, bufFrames, (int) std::lround (10.0 * sampleRate), (int) std::lround (0.5 * sampleRate));
        bytesPerSecond += sampleRate * 3.0 * (double) rt.info.numChannels;
        if (backupRoot != juce::File())                    // the second drive: the same file, in a folder named after the project (copied while it records)
        {
            const auto projFolder = project.projectFolder();
            const auto rel = (projFolder != juce::File() && file.isAChildOf (projFolder)) ? file.getRelativePathFrom (projFolder) : file.getFileName();
            const auto name = projFolder != juce::File() ? projFolder.getFileName() : project.name;
            rt.backup = backupCopier.add (file, backupRoot.getChildFile (juce::File::createLegalFileName (name)).getChildFile (rel),
                                          sampleRate * (double) rt.info.numChannels * 3.0);
        }
        group.files.push_back (rt.info);
        rs->tracks.push_back (std::move (rt));
    }

    group.id = juce::Uuid();
    group.startSeconds = window.groups.empty() ? 0.0 : window.endSeconds() + 2.0;
    rs->windowId = window.id;
    rs->groupId = group.id;
    currentGroupId = group.id;
    // A take is not an undo step (3.1.4: it was, and undoing it set the take counter back, so the next take got the same number): what the person
    // changed before Record becomes a step of its own first, then the window with its new take is the state the history goes on from.
    project.undoTick (false, true);
    window.groups.push_back (group);
    window.nextNumber++;
    project.undoAbsorb (window.id);

    // 3.53.0: how much silence one stop of the device may put into the files (see RecordingSession::gapFillMax): what a slow drive (100 MB a second)
    // writes in half the time the files' buffers hold, between 2 seconds and 10 minutes. 8 mono tracks at 48 kHz: nearly 6 minutes; 40 at 96 kHz: 35 s.
    rs->gapFillMax = (juce::int64) std::llround (sampleRate * juce::jlimit (2.0, 600.0, 0.5 * kRecordBufferSeconds * 100.0e6 / juce::jmax (1.0, bytesPerSecond)));
    (void) takeRecEvents();                                    // (nothing of the take before)
    recGapPending.store (false); lastRecTicks.store (0); lastRecAt.store (-1); lastLateAt = -1;
    session = std::move (rs);
    recFolder = folder;
    recBytesPerSecond.store (bytesPerSecond, std::memory_order_relaxed);
    rec.store (session.get(), std::memory_order_release);
    project.changed();
    return {};
}

juce::Uuid AudioEngine::stopRecording()
{
    if (session == nullptr) return juce::Uuid::null();
    rec.store (nullptr, std::memory_order_release);
    const double recBytesPerSecondAtStop = recBytesPerSecond.exchange (0.0, std::memory_order_relaxed);
    if (! waitForAudioThread())
    {   // the audio callback has not moved for half a second (a plug-in hung it?): it may still be inside the session, so the session is left in
        // memory rather than freed under it. The files keep their data; their headers are mended when the project is next opened.
        const auto gid = session->groupId;
        if (auto* w = project.findTakeWindow (session->windowId))
            if (auto* g = w->findGroup (gid)) g->lengthSamples = session->samples.load();
        for (auto& rt : session->tracks) BackupCopier::finish (rt.backup);     // (the second drive's copies take what the files hold; their headers are mended with the files' on reopening: 3.1.3)
        deviceNote = "THE AUDIO DEVICE WAS NOT ANSWERING WHEN THE TAKE STOPPED (the audio thread has stalled - a plug-in stuck?). The take's files keep what was recorded ("
                     + juce::String (sampleRate > 0.0 ? (double) session->samples.load() / sampleRate : 0.0, 1) + " s); their headers are put right the next time the project opens. Save, and restart Fermata before the next take.";
        juce::Logger::writeToLog ("Recording: " + deviceNote);           // (this path used to leave no trace in the log: 3.1.5)
        (void) session.release();
        project.changed();
        return gid;
    }

    if (session->useRing && session->startPos >= 0)                    // hand over whatever the audio thread had not delivered yet
    {
        deliverFromRing (*session, session->delivered, session->livePos.load());
        session->delivered = session->livePos.load();
        session->samples.store (session->delivered - session->first + session->gapSamples);
    }
    for (auto& rt : session->tracks)                                   // 3.59.0: nothing more comes into the feeds - their colours can finish (a file that lost
        if (rt.feed != nullptr)                                         // sound to an overrun has silence where the feed had it: its colours are not handed to it)
        {
            if (rt.writer->samplesLost() > 0) { const std::lock_guard<std::mutex> g (rt.feed->lock); rt.feed->gap = true; }
            rt.feed->ended.store (true, std::memory_order_release);
        }
    const auto length = session->samples.load();
    const auto gid = session->groupId;
    auto fin = std::make_unique<Finishing>();
    fin->rate = sampleRate;
    int overrunTotal = session->overruns.load(); juce::int64 lost = 0; bool anyFailed = false;
    double longestWriteMs = 0.0, firstOverrunAt = -1.0; float bufPeak = 0.0f;
    for (auto& rt : session->tracks)
    {
        if (rt.backup != nullptr) fin->copies.push_back (rt.backup);
        fin->files.push_back (rt.info.file);
        lost = juce::jmax (lost, rt.writer->samplesLost()); anyFailed = anyFailed || rt.writer->failed();
        longestWriteMs = juce::jmax (longestWriteMs, rt.writer->longestWriteMs());
        bufPeak = juce::jmax (bufPeak, rt.writer->peakFillPercent());
        if (const auto at = rt.writer->firstOverrunAt(); at >= 0 && (firstOverrunAt < 0 || at < firstOverrunAt)) firstOverrunAt = (double) at;
    }
    if (auto* w = project.findTakeWindow (session->windowId))
        if (auto* g = w->findGroup (gid))
        {
            g->lengthSamples = length;
            g->overruns = overrunTotal; g->lostSamples = lost; g->writeFailed = anyFailed;
        }
    {   // the take's line in the log: where it went and how the drive kept up
        const auto folder = recFolder;
        juce::String kind = folder.isOnCDRomDrive() ? "optical" : folder.isOnRemovableDrive() ? "removable drive" : folder.isOnHardDisk() ? "fixed drive" : "network / other";
        juce::String& r = fin->report;
        r << "Take stopped: " << juce::String (sampleRate > 0 ? (double) length / sampleRate : 0.0, 1) << " s, " << (int) session->tracks.size() << " files, "
          << juce::String (recBytesPerSecondAtStop / 1.0e6, 2) << " MB/s, to " << folder.getFullPathName() << " (" << kind << ", "
          << juce::String ((double) folder.getBytesFreeOnVolume() / 1.0e9, 1) << " GB free); longest single disk write " << juce::String (longestWriteMs, 1)
          << " ms, buffer peak " << juce::String (bufPeak, 1) << "% of " << juce::String (kRecordBufferSeconds, 0) << " s";
        if (overrunTotal > 0) r << "; " << overrunTotal << " OVERRUNS, " << juce::String (sampleRate > 0 ? (double) lost / sampleRate : 0.0, 2) << " s lost, the first at "
                               << juce::String (sampleRate > 0 ? firstOverrunAt / sampleRate : 0.0, 1) << " s";
        if (anyFailed) r << "; A FILE STOPPED TAKING DATA";
        if (backupRoot != juce::File()) r << "; second drive " << backupRoot.getFullPathName();
    }
    // The files are finished on the finisher thread: whatever is still in their buffers is written there and their headers last, so Stop never waits
    // for the disk (it used to, on this thread: with the drive behind, the program hung for seconds after Stop).
    fin->rs = std::move (session);
    auto* raw = fin.get();
    finishing.push_back (std::move (fin));
    finisher.add (raw);
    ensurePreRoll();                                  // session mode was switched off (or the patching changed) while recording
    project.changed();
    return gid;
}

void AudioEngine::Finisher::run()
{
    td::crashreport::nameThisThread (getThreadName());                // (3.17.0: named for the log)
    while (! threadShouldExit())
    {
        Finishing* f = nullptr;
        { const juce::ScopedLock sl (lock); if (! queue.empty()) { f = queue.front(); queue.erase (queue.begin()); } }
        if (f == nullptr) { wait (1000); continue; }                  // (3.18.2: add() wakes it; it used to look five times a second for nothing)
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (auto& rt : f->rs->tracks)                              // writes what is left in the buffer, then the header (the length)
        {
            bool ok = rt.writer == nullptr || rt.writer->finish();
            const juce::int64 wrote = rt.writer != nullptr ? rt.writer->samplesWritten() : 0;
            rt.writer.reset();
            // 4.2.33: the file is closed - is what was written really in it? (wavrepair::checkFinished: a stream that fails while it is closed
            // says nothing, so until now the last of a take and its final header were taken on trust.) Before the second drive's copy is
            // told to finish, so that a header mended here is the one it copies.
            if (ok && wrote > 0)
            {
                const auto c = wavrepair::checkFinished (rt.info.file, wrote);
                const auto secs = [f] (juce::int64 n) { return juce::String (f->rate > 0 ? (double) n / f->rate : 0.0, 2) + " s"; };
                if (c.held == wavrepair::Finished::mended)
                    f->endNote << "; " << rt.info.file.getFileName() << ": its final header had not reached the disk and was put right (nothing is missing)";
                else if (c.held == wavrepair::Finished::cutShort)
                    { ok = false; f->endNote << "; " << rt.info.file.getFileName() << " HOLDS " << secs (c.frames) << " OF THE " << secs (wrote) << " THAT WERE WRITTEN"; }
                else if (c.held == wavrepair::Finished::unreadable)
                    { ok = false; f->endNote << "; " << rt.info.file.getFileName() << " COULD NOT BE READ BACK when it was finished (has the drive gone?)"; }
            }
            if (! ok) f->failedAtEnd.store (true, std::memory_order_relaxed);
            if (rt.feed != nullptr)                                     // 3.59.0: its colours may now be handed to the file - not when the file lost its end
            {
                if (! ok) { const std::lock_guard<std::mutex> g (rt.feed->lock); rt.feed->gap = true; }
                rt.feed->fileDone.store (true, std::memory_order_release);
            }
        }
        for (auto& c : f->copies) BackupCopier::finish (c);         // now the second drive's copies can take the finished files
        juce::Logger::writeToLog (f->report + "; files finished " + juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t0)) + " ms after Stop"
                                  + (f->failedAtEnd.load() ? "; A FILE STOPPED TAKING DATA WHILE IT WAS FINISHED (the end of that track is missing)" : "") + f->endNote);
        f->done.store (true, std::memory_order_release);
    }
}

bool AudioEngine::isFinishing (const juce::Uuid& groupId) const
{
    for (auto& f : finishing) if (f->rs != nullptr && f->rs->groupId == groupId && ! f->done.load (std::memory_order_acquire)) return true;
    return false;
}

bool AudioEngine::anyFinishing() const
{
    for (auto& f : finishing) if (! f->done.load (std::memory_order_acquire)) return true;
    return false;
}

bool AudioEngine::waitForFinishedTakes (int maxMs)
{
    const auto deadline = juce::Time::getMillisecondCounter() + (juce::uint32) juce::jmax (0, maxMs);
    while (anyFinishing())
    {
        if (! finisher.isThreadRunning() || juce::Time::getMillisecondCounter() >= deadline) return false;
        juce::Thread::sleep (2);
    }
    return true;
}

std::vector<juce::File> AudioEngine::reapFinishedTakes()
{
    std::vector<juce::File> files;
    for (size_t i = finishing.size(); i-- > 0;)
        if (finishing[i]->done.load (std::memory_order_acquire))
        {
            files.insert (files.end(), finishing[i]->files.begin(), finishing[i]->files.end());
            if (finishing[i]->failedAtEnd.load() && finishing[i]->rs != nullptr) finishFailures.push_back ({ finishing[i]->rs->windowId, finishing[i]->rs->groupId });
            finishing.erase (finishing.begin() + (std::ptrdiff_t) i);
        }
    return files;
}

double AudioEngine::recordedSeconds() const
{
    auto* s = rec.load();
    return s != nullptr && sampleRate > 0 ? (double) s->samples.load() / sampleRate : 0.0;
}

int AudioEngine::overruns() const
{
    auto* s = rec.load();
    return s != nullptr ? s->overruns.load() : 0;
}

juce::int64 AudioEngine::samplesLost() const
{
    juce::int64 lost = 0;
    if (auto* s = rec.load())
        for (auto& rt : s->tracks) lost = juce::jmax (lost, rt.writer->samplesLost());
    return lost;
}

juce::String AudioEngine::recordingProblem() const
{
    auto* s = rec.load (std::memory_order_acquire);
    if (s == nullptr) return {};
    int bad = 0;
    for (auto& rt : s->tracks) if (rt.writer->failed()) ++bad;
    if (bad == 0) return {};
    return juce::String (bad) + (bad == 1 ? " file has" : " files have") + " stopped taking data: the recording drive is full, or has gone";
}

void AudioEngine::LivePeaks::closeBin() noexcept
{
    const int cap = kBinsPerSecond * kMaxSeconds;
    const int b = bins.load (std::memory_order_relaxed);
    if (b < cap)
    {
        for (int c = 0; c < numCh; ++c)
        {
            const auto i = ((size_t) b * (size_t) numCh + (size_t) c) * 2;
            data[i]     = (juce::int16) juce::jlimit (-32767, 32767, (int) std::lround (curMin[c] * 32767.0f));
            data[i + 1] = (juce::int16) juce::jlimit (-32767, 32767, (int) std::lround (curMax[c] * 32767.0f));
        }
        bins.store (b + 1, std::memory_order_release);
    }
    count = 0;
}

void AudioEngine::LivePeaks::add (const float* const* chans, int numChans, int n) noexcept
{
    int done = 0;
    const int nc = juce::jmin (numChans, numCh);
    while (done < n)
    {
        const int take = juce::jmin (n - done, binSamples - count);
        for (int c = 0; c < nc; ++c)
        {
            const auto mm = juce::FloatVectorOperations::findMinAndMax (chans[c] + done, take);
            if (count == 0) { curMin[c] = mm.getStart(); curMax[c] = mm.getEnd(); }
            else { curMin[c] = juce::jmin (curMin[c], mm.getStart()); curMax[c] = juce::jmax (curMax[c], mm.getEnd()); }
        }
        count += take; done += take;
        if (count >= binSamples) closeBin();
    }
}

void AudioEngine::LivePeaks::addSilence (juce::int64 n) noexcept
{
    while (n > 0)
    {
        const int take = (int) juce::jmin<juce::int64> (n, binSamples - count);
        for (int c = 0; c < numCh; ++c)
        {
            if (count == 0) curMin[c] = curMax[c] = 0.0f;
            else { curMin[c] = juce::jmin (curMin[c], 0.0f); curMax[c] = juce::jmax (curMax[c], 0.0f); }
        }
        count += take; n -= take;
        if (count >= binSamples) closeBin();
    }
}

void AudioEngine::LiveFeed::prepare (double sr, const juce::File& takeFile)
{
    sampleRate = sr > 0.0 ? sr : 48000.0;
    file = takeFile;
    cap = juce::jmax (4, (int) std::ceil (1.5 * sampleRate / (double) kBlock)) * kBlock;     // about 1.5 s, in whole blocks
    ring.reset (new std::atomic<float>[(size_t) cap]);
    for (int i = 0; i < cap; ++i) ring[(size_t) i].store (0.0f, std::memory_order_relaxed);
}

void AudioEngine::LiveFeed::add (const float* const* chans, int numChans, int n) noexcept
{
    if (cap <= 0 || n <= 0 || numChans < 1) return;
    const auto w = count.load (std::memory_order_relaxed);
    begun.store (w + n, std::memory_order_relaxed);
    std::atomic_thread_fence (std::memory_order_release);              // (a reader that sees any of what follows sees 'begun' too: see read)
    const float* a = chans[0];
    const float* b = numChans > 1 ? chans[1] : nullptr;                // (WaveColour takes the mean of the first two channels)
    int pos = (int) (w % cap);
    for (int i = 0; i < n; ++i)
    {
        ring[(size_t) pos].store (b != nullptr ? 0.5f * (a[i] + b[i]) : a[i], std::memory_order_relaxed);
        if (++pos == cap) pos = 0;
    }
    count.store (w + n, std::memory_order_release);
}

void AudioEngine::LiveFeed::addSilence (juce::int64 n) noexcept
{
    if (cap <= 0 || n <= 0) return;
    const auto w = count.load (std::memory_order_relaxed);
    begun.store (w + n, std::memory_order_relaxed);
    std::atomic_thread_fence (std::memory_order_release);
    const auto z = juce::jmin<juce::int64> (n, cap);                   // (longer than the ring: only its last ring's worth is there to be read)
    int pos = (int) ((w + n - z) % cap);
    for (juce::int64 i = 0; i < z; ++i)
    {
        ring[(size_t) pos].store (0.0f, std::memory_order_relaxed);
        if (++pos == cap) pos = 0;
    }
    count.store (w + n, std::memory_order_release);
}

bool AudioEngine::LiveFeed::read (juce::int64 from, float* dest, int n) const noexcept
{
    if (cap <= 0 || n <= 0 || n > cap || from < 0) return false;
    const auto w = count.load (std::memory_order_acquire);
    if (from + n > w || from < w - cap) return false;
    int pos = (int) (from % cap);
    for (int i = 0; i < n; ++i)
    {
        dest[i] = ring[(size_t) pos].load (std::memory_order_relaxed);
        if (++pos == cap) pos = 0;
    }
    std::atomic_thread_fence (std::memory_order_acquire);
    return from >= begun.load (std::memory_order_relaxed) - cap;       // (the writer had started to write over some of it: not good)
}

std::shared_ptr<AudioEngine::LiveFeed> AudioEngine::getLiveFeed (const juce::Uuid& trackId, const juce::Uuid& groupId) const
{
    const RecordingSession* rsn = groupId.isNull() || (session != nullptr && session->groupId == groupId) ? session.get() : nullptr;
    if (rsn == nullptr && ! groupId.isNull())
        for (auto& f : finishing) if (f->rs != nullptr && f->rs->groupId == groupId) rsn = f->rs.get();
    if (rsn != nullptr)
        for (auto& rt : rsn->tracks) if (rt.info.trackId == trackId) return rt.feed;
    return nullptr;
}

std::vector<std::shared_ptr<AudioEngine::LiveFeed>> AudioEngine::liveFeeds() const
{
    std::vector<std::shared_ptr<LiveFeed>> v;
    if (session != nullptr) for (auto& rt : session->tracks) if (rt.feed != nullptr) v.push_back (rt.feed);
    for (auto& f : finishing) if (f->rs != nullptr) for (auto& rt : f->rs->tracks) if (rt.feed != nullptr) v.push_back (rt.feed);
    return v;
}

bool AudioEngine::getLivePeaks (const juce::Uuid& trackId, const juce::int16*& data, int& bins, int& binSamples, int* numChannels, const juce::Uuid& groupId) const
{
    const RecordingSession* rsn = groupId.isNull() || (session != nullptr && session->groupId == groupId) ? session.get() : nullptr;
    if (rsn == nullptr && ! groupId.isNull())
        for (auto& f : finishing) if (f->rs != nullptr && f->rs->groupId == groupId) rsn = f->rs.get();     // (the finisher only touches the writers, never the peaks)
    if (rsn == nullptr) return false;
    for (auto& rt : rsn->tracks)
        if (rt.info.trackId == trackId && rt.peaks != nullptr)
        {
            bins = rt.peaks->bins.load (std::memory_order_acquire);
            binSamples = rt.peaks->binSamples;
            data = rt.peaks->data.data();
            if (numChannels != nullptr) *numChannels = rt.peaks->numCh;
            return true;
        }
    return false;
}

int AudioEngine::readScope (float* l, float* r, int maxFrames) const noexcept
{
    const auto w = scopeWrite.load (std::memory_order_acquire);
    const int n = (int) juce::jmin<juce::int64> ((juce::int64) juce::jmin (maxFrames, kScopeFrames - 2048), w);
    for (int i = 0; i < n; ++i)
    {
        const auto idx = (size_t) ((w - n + i) % kScopeFrames);
        l[i] = scopeRing[idx * 2]; r[i] = scopeRing[idx * 2 + 1];
    }
    return n;
}

float AudioEngine::takeInputPeak (int inputIndex) noexcept
{
    if (inputIndex < 0 || inputIndex >= kMaxInputs) return 0.0f;
    return inputPeak[inputIndex].exchange (0.0f);
}

float AudioEngine::takeOutputPeak (int outputIndex) noexcept
{
    if (outputIndex < 0 || outputIndex >= kMaxInputs) return 0.0f;
    return outputPeak[outputIndex].exchange (0.0f);
}
} // namespace td
