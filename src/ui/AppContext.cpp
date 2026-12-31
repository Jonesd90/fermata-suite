#include "AppContext.h"
#include "../core/FileSync.h"
#include "../core/EditVersions.h"
#include "../core/Ravenna.h"
#include "TakeDisplay.h"
#include "BusyWindow.h"
#include "Video.h"
#include "TimeReadout.h"
#include "ProjectRateDialog.h"
#include "FixTools.h"
#include "KeyMap.h"

namespace td
{
AppContext::AppContext()
{
    musicFind.onFound = [this] { ++musicGen; };                                              // (4.2.0: a take's music was found: the take windows draw again)
    // 4.2.9: the "already used" overlay - its setting, the "other versions" setting it shares, and take matching switched on where it is needed
    usedParts.isOn = [this] { return usedOverlayOn(); };
    usedParts.includeNoBars = [this] { auto* st = props.getUserSettings(); return st == nullptr || st->getBoolValue ("versionsIncludeNoBars", true); };
    usedParts.wantMatching = [this] (const juce::Uuid& id)
    {
        if (auto* w = project.findTakeWindow (id); w != nullptr && ! w->takeMatching)
        {
            juce::Logger::writeToLog ("Already-used overlay: take matching switched on for the take window \"" + w->name + "\" (its takes are compared with what is in the edit)");
            setTakeMatching (id, true);
        }
    };
    waveColors.folder = [this] { return project.projectFolder().getChildFile ("Waveforms"); };
    waveColors.onReady = [this] { coloursArrived = true; };                                // a file's colours are ready: drawn soon (4.2.23: showArrivedColours - not once for every file)
    // 3.58.0: several files at once (a take window of an orchestral session asks for hundreds), leaving two cores free; none while recording
    waveColors.setWorkers (juce::SystemStats::getNumCpus() - 2);
    // (3.67.0: or is being finished on the disk - takesBusy, kept by the watcher below: a file is not read in the moment between Stop and its header)
    waveColors.holdOff = [this] { return engine.isRecording() || takesBusy.load (std::memory_order_acquire); };
    liveColours.onFileColoured = [this] (const juce::File& f, std::shared_ptr<WaveColorData> d) { waveColors.put (f, std::move (d)); };     // 3.59.0
    tuningStore.holdOff = [this] { return engine.isRecording() || takesBusy.load (std::memory_order_acquire); };      // 3.63.0: the tuning line - no take files read while a take records (3.67.0: or is finished)
    liveTuning.onTakeDone = [this] (const juce::Uuid& id, std::shared_ptr<const tuning::Line> l, const juce::String& key)
    {
        tuningStore.put (id, std::move (l), key);                                   // (a take measured while it recorded: kept, not measured again)
        project.sendChangeMessage();
    };
    remoteCrKey.holdMs = 1000;                     // the remote Talk key: under 1 second latches, longer is momentary
    project.newStripsToMain = true;
    juce::PropertiesFile::Options o;
    // the program used to be called TakeDAW: carry its saved settings (audio device, plug-in list, last project...) over to the new name, once
    {
        const auto appData = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
        const auto oldDir = appData.getChildFile ("TakeDAW"), newDir = appData.getChildFile ("Fermata");
        if (oldDir.isDirectory() && ! newDir.exists() && oldDir.copyDirectoryTo (newDir))
        {
            const auto oldSettings = newDir.getChildFile ("TakeDAW.settings");
            if (oldSettings.existsAsFile()) oldSettings.moveFileTo (newDir.getChildFile ("Fermata.settings"));
        }
    }
    o.applicationName = "Fermata";
    o.filenameSuffix = ".settings";
    o.folderName = "Fermata";
    o.osxLibrarySubFolder = "Application Support";
    props.setStorageParameters (o);

    project.insertFactory = plugins.makeFactory ([this] { return engine.getSampleRate(); }, [this] { return engine.getMaxBlock(); });
    project.lazyEditMixers = true;                    // 4.2.26: an Edit's mixer starts its plug-ins the first time it is called on (wakeMixer), not as the project is read
    saver = std::make_unique<BackgroundSaver> ([this, alive = saverAlive]
    {
        juce::MessageManager::callAsync ([this, alive] { if (*alive && saver != nullptr) saver->drain(); });     // (what it wrote is taken in on this thread)
    });
    project.settleBackgroundSaves = [this] { waitForSaves(); };
    project.beforeInsertsReplaced = [this] (MixerState& m) { closeEditorsOfMixer (m); };
    stallWatch = std::make_unique<StallWatch>();
    messageThreadId = (unsigned long) (juce::pointer_sized_int) juce::Thread::getCurrentThreadId();
    timereadout::shared().fromString (props.getUserSettings()->getValue ("timeReadout"));       // how the time readouts write the time (remembered on this computer)
    timereadout::shared().addChangeListener (this);
    project.structure.addChangeListener (this);
    devices.addChangeListener (this);
    // 3.31.0: fermata never changes the audio device by itself (DeviceGuard.h)
    deviceGuard = std::make_unique<DeviceGuard> (devices);
    {
        auto& h = deviceGuard->hooks;
        h.recording = [this] { return engine.isRecording(); };
        h.playing = [this] { return engine.isPlaying(); };
        h.stopPlayback = [this] { stopPlayback(); };
        h.afterChange = [this] { applyAudioSettings(); matchEngineRate(); };
        h.openAudioSettings = [this] { if (showAudioSettings) showAudioSettings(); };
        h.savedSetup = [this] { return std::unique_ptr<juce::XmlElement> (props.getUserSettings()->getXmlValue ("audioDevice")); };
        h.projectRate = [this] { return project.audioRate(); };
        h.notice = [this] (const juce::String& t) { setNotice (t); };
        h.ask = [] (const juce::String& title, const juce::String& message, const juce::StringArray& buttons, std::function<void (int)> answer)
        {
            // (the first button is also Escape and the window's close: it is always the one that changes nothing)
            auto* aw = new juce::AlertWindow (title, message, juce::MessageBoxIconType::QuestionIcon, place::anchor());
            for (int i = 0; i < buttons.size(); ++i)
                aw->addButton (buttons[i], i + 1, i == 0 ? juce::KeyPress (juce::KeyPress::escapeKey) : juce::KeyPress());
            aw->enterModalState (true, juce::ModalCallbackFunction::create ([answer] (int r) { if (answer) answer (juce::jmax (0, r - 1)); }), true);
        };
    }
    startTimer (4000);
    project.onNewWindow = [this] { juce::MessageManager::callAsync ([this] { if (saveHold == 0 && project.dirty.load() && project.projectFile != juce::File() && ! engine.isRecording()) saveNow (true); }); };      // a new edit / take window / mixer gets its file at once
    watcher.fn = [this]
    {
        updateCoreHold();                                                    // (4.2.18: the cores kept for the audio only while they are needed)
        showArrivedColours();                                                // (4.2.23)
        tickRecordMonitor();
        if (engine.playbackFinished()) stopPlayback (true);                  // tidy up when a play-through reaches its end
        else if (! engine.isPlaying() && playInfo.kind != PlayInfo::Kind::None) stopPlayback (true);     // the engine stopped on its own (the device restarted: AudioEngine::prepare): the windows are told the same way (3.1.5)
        engine.servicePreRoll();                                             // Pre-Rec's memory, made in the background, goes in place
        takeInFinishedTakes (true);                                          // a stopped take's files are finished on the disk: draw their real waveforms
        // 3.67.0: for the background readers of take files (the tuning line's, the waveform colours'): true from the first look while a take
        // records until its files have been finished and taken in. They held off only while it recorded, and so could open a take's files in
        // the moment after Stop, before the last of the sound and the header were written.
        takesBusy.store (engine.isRecording() || engine.anyFinishing(), std::memory_order_release);
        if (++alignTicks % 3 == 0 && ! engine.isPlaying() && ! engine.isRecording())   // idle: the live inputs are aligned for the piece being worked on
            setAlignOwner (currentAlignOwner());
    };
    watcher.startTimer (100);
    liveAutoTicker.fn = [this] { followAutomation(); };
    liveAutoTicker.startTimer (50);
    loadTicker.fn = [this] { tickLoad(); matchEngineRate(); tellPluginsTheirChannels(); };
    // 3.53.0: the plug-in windows' Bypass key works on the slot the plug-in sits in
    plugins.slotOf = [this] (InsertProcessor* p) -> InsertSlot*
    {
        InsertSlot* found = nullptr;
        if (p != nullptr) forEachInsertSlot ([&] (InsertSlot& s, const juce::String&, const MixerState&, juce::uint32) { if (s.getProcessorUnsafe() == p) found = &s; return found != nullptr; });
        return found;
    };
    plugins.slotChanged = [this] { project.markDirty(); engine.checkLatency(); };
    loadTicker.startTimer (1000);
    undoTicker.fn = [this] { if (undoHold <= 0) { BusyLabel busy ("making an undo step"); anchorEdits(); project.undoTick (engine.isRecording()); } };
    undoTicker.startTimer (250);
    peakPoller.fn = [this]
    {
        inPeaks.resize (project.inputs.size());   outPeaks.resize (project.outputs.size());
        for (size_t i = 0; i < inPeaks.size(); ++i)  inPeaks[i]  = engine.takeInputPeak ((int) i);     // reading resets, so it is done once, here
        inHeld.resize (inPeaks.size(), 0.0f);
        for (size_t i = 0; i < inPeaks.size(); ++i)  inHeld[i]  = juce::jmax (inHeld[i], inPeaks[i]);  // (3.70.0: the peak held until reset - the headroom)
        for (size_t i = 0; i < outPeaks.size(); ++i) outPeaks[i] = engine.takeOutputPeak ((int) i);
        peakListeners.call ([] (PeakListener& l) { l.peaksUpdated(); });
    };
    peakPoller.startTimerHz (30);
    talkbackPoller.fn = [this]
    {
        // The two keypad keys are read straight from the keyboard, whichever of our windows has the focus (only while this program is in front).
        // The main keyboard's + and - are different keys and do nothing here.
        const bool fg = juce::Process::isForegroundProcess();
        const bool plus  = fg && juce::KeyPress::isKeyCurrentlyDown (juce::KeyPress::numberPadAdd);
        const bool minus = fg && juce::KeyPress::isKeyCurrentlyDown (juce::KeyPress::numberPadSubtract);
        const bool cr = crKey.update (plus, juce::Time::getMillisecondCounter());
        if (minus && ! minusWasDown) tbWanted = ! tbWanted;
        minusWasDown = minus;
        const bool remoteCr = remoteCrKey.update (remoteCrDown, juce::Time::getMillisecondCounter());
        crWanted = cr || remoteCr || crClickLatch;
        applyTalkback();
        pollTransportKeys();
    };
    spaceBelongsToRecordingHook() = [this] { return spacePressSkipped(); };      // (4.2.23: a recording's Space as before - and one press is one action)
    keyWatch.onPress = [this] (juce::uint32 at) { watchedSpacePressed (at); };
    keyWatch.active = [this] { return engine.isPlaying(); };                     // (4.2.32: it rests while nothing plays - watchedSpacePressed does nothing then)
    keyWatch.start();
    talkbackPoller.startTimerHz (60);
    preampTicker.fn = [this] { preampMemoryTick(); };
    preampTicker.startTimer (1000);
    if (auto* st = props.getUserSettings())
    {
        playheadFollows = st->getBoolValue ("playheadFollows", true);
        for (int k = 0; k < 3; ++k)                                                                       // 3.27.0; 3.90.0: one for each kind of window (the old shared one until it is changed)
        {
            static const char* const names[3] = { "Take", "Edit", "Trim" };
            waveCompress[k] = juce::jlimit (0, 3, st->getIntValue (juce::String ("waveCompress") + names[k], st->getIntValue ("waveCompress", 0)));
            waveCompressLast[k] = juce::jlimit (1, 3, st->getIntValue (juce::String ("waveCompressLast") + names[k], st->getIntValue ("waveCompressLast", 2)));
        }
        waveKnock = juce::jlimit (0, 3, st->getIntValue ("waveKnock", 0));                                 // 3.61.0
        knockweight::level().store (waveKnock);
        tuningShow = st->getBoolValue ("tuningShow", false);                                               // 3.63.0
        engine.setLiveFeeds (waveColour || tuningShow);
        trimWaveZoom = juce::jlimit (0.25f, 40.0f, (float) st->getDoubleValue ("trimWaveZoom", 1.0));
        trimSlipLeft = st->getBoolValue ("trimSlipLeft", true);
        trimSlipRight = st->getBoolValue ("trimSlipRight", true);
        showInsertFlag = st->getBoolValue ("showInsertFlag", true);
        takeDisplay.line = st->getValue ("tdLine");
        takeDisplay.logoMode = st->getIntValue ("tdLogoMode", 0);
        takeDisplay.logoPath = st->getValue ("tdLogoPath");
        takeDisplay.timerMode = st->getIntValue ("tdTimerMode", 0);
        takeDisplay.endAtText = st->getValue ("tdEndAt", "17:00");
        takeDisplay.lengthText = st->getValue ("tdLength", "03:00");
        takeDisplay.endMs = st->getValue ("tdEndMs", "0").getLargeIntValue();
    }
}

AppContext::~AppContext()
{
    *watchAlive = false; keyWatch.stop();            // 4.2.23: the key watcher's thread, before anything it looks at goes
    liveColours.stop();                              // 3.59.0: the colours of a take being recorded (its thread)
    liveTuning.stop(); tuningStore.stop();           // 3.63.0: the tuning line's threads
    video::shutdown();                                // 3.68.0: the video lane's small pictures' thread
    waveColors.stop();                               // 3.18.2: first - a colouring job still queued would ask the project for its folder after the project has gone
    project.settleBackgroundSaves = nullptr;
    *saverAlive = false;                             // (what it finishes from here on is not taken in: the program is closing, and shutdown() saved)
    saver.reset();                                   // (waits until everything handed to it is written)
    closing::step ("background saves finished");
    stallWatch.reset();
    spaceBelongsToRecordingHook() = nullptr;
    timereadout::shared().removeChangeListener (this);
    *anemanAlive = false;
    preampTicker.stopTimer();
    talkbackPoller.stopTimer();
    engine.setCrMic (false); engine.setTalkbackPlayback (false);
    takeDisplayHub.reset();
    project.structure.removeChangeListener (this);
    devices.removeChangeListener (this);
    closing::step ("timers and listeners stopped");
}

void AppContext::takeInFinishedTakes (bool tellPerson)
{
    const auto done = engine.reapFinishedTakes();
    if (done.empty()) return;
    forgetWaveforms (done);
    liveColours.handOver (done);                                         // 3.59.0: the colours worked out while they recorded are theirs (after the forget above)
    for (auto& [wid, gid] : engine.takeFinishFailures())              // 3.27.1: a file that refused the end of the take while it was finished: the take is marked cut short, and the person told
        if (auto* w = project.findTakeWindow (wid))
            if (auto* g = w->findGroup (gid))
            {
                g->writeFailed = true; project.markDirty();
                const auto text = "FILE STOPPED TAKING DATA while " + w->labelFor (*g) + " " + juce::String (g->number) + " was finished: the end of a track is missing (the drive is full, or has gone).";
                if (recordMonitor.events.size() >= RecordMonitor::kMaxEvents) recordMonitor.events.erase (recordMonitor.events.begin());
                recordMonitor.events.push_back ({ juce::Time::getCurrentTime().formatted ("%H:%M:%S"), text, true });
                recordMonitor.writeFailed = true;
                if (! tellPerson) { juce::Logger::writeToLog ("Recording: " + text); continue; }      // (closing: no box can be shown - the take is marked, and it is in the log)
                setNotice (text);
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Recording", text, {}, place::anchor());
            }
    project.sendChangeMessage();
}

void AppContext::finishTakesBeforeClosing()
{
    // 3.46.1: a take stopped a moment before closing (or by it) is finished on the disk HERE - what is still in its files' buffers, then their headers,
    // then the last of the second drive's copies. The engine waits for these itself when it is deleted (up to a minute for a drive that is behind), but
    // that comes after the closing safety net has started, and the safety net ends the program 15 s later whatever is still being written: the end of
    // the take could be cut off though it was in memory. So it is waited for before the safety net starts, with the same limits. The main thread means
    // to wait here, and tells the stall watch so (it is not a freeze).
    if (engine.anyFinishing() || engine.backupCopiesGoing() > 0)
    {
        BusyLabel busy ("finishing the last take's files before closing");
        const auto t0 = juce::Time::getMillisecondCounter();
        auto elapsed = [t0] { return (int) (juce::Time::getMillisecondCounter() - t0); };
        auto beat = [this] { if (stallWatch != nullptr) stallWatch->touch(); };
        bool filesDone = false;
        while (elapsed() < 60000)
        {
            const int before = elapsed();
            if (engine.waitForFinishedTakes (40)) { filesDone = true; break; }
            beat();
            if (elapsed() - before < 20) break;                              // (it came straight back: the finisher thread is not running, so nothing more will be finished)
        }
        const int filesMs = elapsed();
        while (engine.backupCopiesGoing() > 0 && elapsed() - filesMs < 10000) { juce::Thread::sleep (20); beat(); }
        juce::Logger::writeToLog ("Closing: the last take's files " + juce::String (filesDone ? "were finished" : "were NOT finished") + " after " + juce::String (filesMs) + " ms"
                                  + (engine.backupCopiesGoing() > 0 ? "; " + juce::String (engine.backupCopiesGoing()) + " copies on the second drive were still being written"
                                                                    : juce::String ("; the second drive's copies are complete (or there is no second drive)")));
    }
    takeInFinishedTakes (false);                                             // (a file that refused the end of the take: the take is marked cut short before the last save)
}

void AppContext::setCrMicInput (int i, bool on)
{
    if (i < 0 || i >= (int) project.inputs.size() || project.isCrMic (i) == on) return;
    auto& v = project.crMicInputs;
    if (on) { v.push_back (i); std::sort (v.begin(), v.end()); }
    else v.erase (std::remove (v.begin(), v.end(), i), v.end());
    project.markDirty(); applyTalkback(); project.sendChangeMessage();
}

void AppContext::setTbPair (int first, bool on)
{
    auto& v = project.tbOutputs;
    const bool has = std::find (v.begin(), v.end(), first) != v.end();
    if (on == has || first < 0 || first >= (int) project.outputs.size()) return;
    if (on) { v.push_back (first); std::sort (v.begin(), v.end()); }
    else v.erase (std::remove (v.begin(), v.end(), first), v.end());
    project.markDirty(); applyTalkback(); project.sendChangeMessage();
}

void AppContext::applyLtc (bool restartOutput)
{
    // 3.56.0: the MIDI timecode ports (a port that is not there now - rtpMIDI not running yet - is tried again each time this runs; the lamps say)
    engine.setLtcMidiInput (project.ltcInput == AudioEngine::kLtcFromMidi ? project.ltcInPort : juce::String());
    engine.setLtcMidiOutput (project.ltcOutPort);
    engine.setLtcMidiInOffset (0.001 * mtcInOffsetMs());         // (3.67.0)
    engine.setLtcInput (project.ltcInput);
    const auto now = juce::Time::getCurrentTime();
    const double tod = now.getHours() * 3600.0 + now.getMinutes() * 60.0 + now.getSeconds() + now.getMilliseconds() / 1000.0;
    engine.setLtcOutput (project.ltcOutput, project.ltcOutOn, project.ltcOutFormat, project.ltcOutStartMode == 0 ? tod : project.ltcOutStartSeconds, restartOutput);
}

double AppContext::mtcInOffsetMs()
{
    auto* st = props.getUserSettings();
    return st != nullptr ? juce::jlimit (-500.0, 500.0, st->getDoubleValue ("mtcInOffsetMs", 0.0)) : 0.0;
}

void AppContext::setMtcInOffsetMs (double ms)
{
    ms = juce::jlimit (-500.0, 500.0, ms);
    if (auto* st = props.getUserSettings()) { st->setValue ("mtcInOffsetMs", ms); props.saveIfNeeded(); }
    engine.setLtcMidiInOffset (0.001 * ms);
    juce::Logger::writeToLog ("MIDI timecode in: the offset is now " + juce::String (ms, 2) + " ms");
}

TrackDef* AppContext::ltcTrack()
{
    for (auto& t : project.tracks) if (t.isLtc) return &t;
    return nullptr;
}

void AppContext::setLtcInput (int ch)
{
    project.ltcInput = ch;
    auto* t = ltcTrack();
    if (ch >= 0 && t == nullptr)
    {
        auto& nt = project.addTrack ("LTC", TrackFormat::Mono, ch);
        nt.isLtc = true; nt.colour = 0xff8a8f98; nt.setArmed (true);
        t = &nt;
    }
    if (t != nullptr && ch == AudioEngine::kLtcFromMidi) { t->inputs.fill (-1); t->inputs[0] = ch; }      // (3.56.0: the LTC made from MIDI timecode)
    else if (t != nullptr && ch >= 0) { project.assignInputsFrom (*t, ch); }
    else if (t != nullptr) t->inputs.fill (-1);
    applyLtc();
    project.markDirty();
    project.structureChanged();
}

void AppContext::applyAux()
{
    auto& aux = engine.auxSounds();
    const auto& pp = project.pitchPipe;
    const auto& ck = project.click;
    aux.setPipeOutputs (pp.outputs); aux.pipe.setLevelDb (pp.levelDb); aux.pipe.setTone (pp.tone); aux.pipe.setKeyboard (pp.keyboard);
    aux.setClickOutputs (ck.outputs); aux.click.setLevelDb (ck.levelDb);
    aux.setPipeToTalkback (pp.toTalkback); aux.setClickToTalkback (ck.toTalkback);          // (their To talkback buttons: at the stage speaker mixer's Click and Pitch pipe boxes)
    aux.click.setTempo (ck.bpm); aux.click.setBeatsPerBar (ck.beatsPerBar); aux.click.setAccent (ck.accent); aux.click.setSound (ck.sound);
    aux.click.setBeatUnit (ck.beatUnit); aux.click.setQuaverTicks (ck.quaverTicks); aux.click.setTickDb (ck.tickDb);
    if (! hasProject()) { aux.click.setRunning (false); aux.pipe.allOff(); aux.mapClick.stop(); }
}

void AppContext::setAlignOwner (const juce::String& owner)
{
    if (owner == project.alignActive) return;
    project.alignActive = owner;
    engine.rebuildPlan();                                                    // (at once: playback may be about to start)
    project.sendChangeMessage();                                             // the mixer strips show the delays now in force
}

juce::String AppContext::currentAlignOwner()
{
    if (engine.isRecording()) return project.alignOwnerFor (false, recordTarget);
    if (engine.isPlaying())
    {
        if (playInfo.kind == PlayInfo::Kind::Take) return project.alignOwnerFor (false, playInfo.windowId);
        if (playInfo.kind == PlayInfo::Kind::Edit) return project.alignOwnerFor (true, playInfo.id);
        return project.alignActive;
    }
    const auto key = lastWorkWindowKey ? lastWorkWindowKey() : juce::String();
    const juce::Uuid id (key.fromFirstOccurrenceOf (":", false, false));
    if (key.startsWith ("take:")) return project.alignOwnerFor (false, id);
    if (key.startsWith ("edit:")) return project.alignOwnerFor (true, id);
    return project.alignActive;
}

void AppContext::applyTalkback()
{
    applyLtc();
    applyAux();
    engine.setTalkbackRouting (project.crMicInputs, project.tbOutputs);
    engine.setStageMix (project.stageGainDb, project.stagePan, project.stagePlaybackDb, project.stageOutputDb, project.stageClickDb, project.stagePipeDb);
    engine.setCrMic (crMicOpen());
    engine.setTalkbackPlayback (tbPlaybackOn());
    // (the coloured borders that used to flash round the screen are gone: Pre-Rec, C-R and P-B are shown as squares in the menu bar)
}

void AppContext::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &timereadout::shared())       // a time readout's mode / frame rate / start timecode changed: remember it
    {
        props.getUserSettings()->setValue ("timeReadout", timereadout::shared().toString());
        props.saveIfNeeded();
        return;
    }
    if (source == &devices)     // remember the audio device choice for next launch
    {
        juce::Logger::writeToLog ("Audio device setup changed");
        syncWithDevice();
        if (auto xml = devices.createStateXml()) props.getUserSettings()->setValue ("audioDevice", xml.get());
        props.saveIfNeeded();
        return;
    }
    if (! auditionId.isNull() && (findMixer (auditionId) == nullptr || isEngineerMixer (auditionId))) setAudition (juce::Uuid::null());
    engine.rebuildPlan();
    freeRetiredMixersSoon();
    applyTalkback();
    if (refreshTitles) refreshTitles();
}

void AppContext::freeRetiredMixersSoon()
{
    const size_t count = project.retiredMixers.size();
    if (count == 0 || ! engine.audioThreadNeverStalled()) return;      // (a stalled audio thread may still be inside the old plan: those mixers stay, as they always did)
    juce::MessageManager::callAsync ([this, count]
    {
        // (by now the structure change that retired them has been handled: the windows have let go of them and the plan was rebuilt without them)
        if (! engine.audioThreadNeverStalled()) return;
        if (engine.isPlaying()) return;                                   // an edit's automation may be moving their faders: stopPlayback calls here again
        for (size_t i = 0; i < count && i < project.retiredMixers.size(); ++i)      // their plug-ins' windows first: a window must never outlive its plug-in
            closeEditorsOfMixer (*project.retiredMixers[i]);
        project.freeRetiredMixers (count);
    });
}

void AppContext::closeEditorsOfMixer (MixerState& m)
{
    auto slots = [this] (InsertSlot* sl, int n) { for (int k = 0; k < n; ++k) plugins.closeEditorsFor (sl[k].getProcessorUnsafe()); };
    for (auto& st : m.stripPool) { slots (st->slots, kChanSlots); for (auto& sd : st->sends.pool) slots (sd->slots, kSendSlots); slots (st->outSend.slots, kSendSlots); }     // (3.40.0: the post-fader slot too)
    for (auto& b : m.busPool)    { slots (b->slots, kChanSlots); for (auto& sd : b->sends.pool) slots (sd->slots, kSendSlots); slots (b->outSend.slots, kSendSlots); }
}

MixerState* AppContext::findMixer (const juce::Uuid& id) const
{
    for (auto& m : project.mixers) if (m->id == id) return m.get();
    return nullptr;
}

SendResult AppContext::setSendLevel (MixerState& m, const juce::Uuid& src, const juce::Uuid& dest, float db)
{
    const auto r = project.setSendLevel (m, src, dest, db);
    if (r == SendResult::RoutingChanged) engine.rebuildPlan();
    return r;
}

void AppContext::setAudition (const juce::Uuid& id)
{
    auto* m = (id.isNull() || isEngineerMixer (id)) ? nullptr : findMixer (id);
    if (m != nullptr && ! m->editId.isNull()) m = nullptr;                          // an Edit's mixer is not a cue mixer
    auditionId = m != nullptr && auditionId != id ? id : juce::Uuid::null();     // pressing the active one again switches it off
    engine.setAuditionMixer (auditionId.isNull() ? nullptr : m);
    project.structure.sendChangeMessage();                                          // windows update their buttons
}

bool AppContext::deleteMixer (const juce::Uuid& id)
{
    if (isEngineerMixer (id)) return false;                       // the processing mixer stays
    for (int i = 1; i < project.cueEnd(); ++i)                    // (an Edit's mixer is only removed together with its Edit)
        if (project.mixers[(size_t) i]->id == id)
        {
            if (auditionId == id) { auditionId = juce::Uuid::null(); engine.setAuditionMixer (nullptr); }
            project.removeMixer (i);
            return true;
        }
    return false;
}

// ---- 4.3.0: the immersive mix (docs/IMMERSIVE.md) ------------------------------------------------------------------------------------------
namespace
{
/** Why an edit's two mixes cannot be touched right now ("" = they can). */
juce::String mixesBusy (AppContext& app, const juce::Uuid& editId)
{
    if (app.engine.isRecording()) return "Not while recording.";
    if (app.engine.isPlaying()) return "Stop playing first: the mix that is playing would change under the music.";
    if (const int v = app.shownMixer (editId); v != 0)
        return "This edit's mixer is showing the settings of Edit " + juce::String (v) + " for now: go back to the working mixer first (the Edit keys in the edit window).";
    return {};
}
}

juce::String AppContext::generateImmersiveMix (const juce::Uuid& editId, BusFormat room, bool* ok)
{
    if (ok != nullptr) *ok = false;
    if (const auto busy = mixesBusy (*this, editId); busy.isNotEmpty()) return busy;
    if (const auto why = project.generateImmersiveMix (editId, room); why.isNotEmpty()) return why;
    auto* m = project.mixerOfEdit (editId);
    juce::String note = "The immersive mix is made: a copy of the stereo mix, which rests untouched.";
    if (m != nullptr)
        if (auto* enc = project.encoderBus (*m))
        {
            // the encoder bus needs a driver output for every speaker. Where the project has too few, the mix is heard in stereo for now (on the
            // two outputs it always had) - nothing in the mix is different for that - and the status line says what is missing.
            const int first = enc->outFirst.load(), need = surround::speakerChannels (room), have = (int) project.outputs.size();
            note << " Its main output, " << project.nodeName (enc->busId) << ", is a " << surround::name (room) << " bus here";
            if (first < 0) note << " (it goes to no driver output yet).";
            else if (first + need > have)
            {
                enc->monitor.store ((int) BusFormat::Stereo);
                note << ": " << need << " driver outputs from output " << (first + 1) << ", and the project has " << have
                     << ". Until there are more (Project Designer) it is heard in stereo - change 'heard as' on its strip when they are there.";
            }
            else note << ": driver outputs " << (first + 1) << " to " << (first + need) << ".";
        }
    engine.rebuildPlan(); engine.checkLatency();
    if (ok != nullptr) *ok = true;
    return note;
}

juce::String AppContext::setImmersive (const juce::Uuid& editId, bool on, bool* ok)
{
    if (ok != nullptr) *ok = false;
    if (project.isImmersive (editId) == on) { if (ok != nullptr) *ok = true; return {}; }
    if (const auto busy = mixesBusy (*this, editId); busy.isNotEmpty()) return busy;
    if (const auto why = project.setImmersive (editId, on); why.isNotEmpty()) return why;
    engine.rebuildPlan(); engine.checkLatency();
    if (ok != nullptr) *ok = true;
    return on ? "The immersive mix is loaded (the stereo mix rests as it was left)." : "The stereo mix is loaded (the immersive mix rests as it was left).";
}

juce::String AppContext::removeImmersiveMix (const juce::Uuid& editId, bool* ok)
{
    if (ok != nullptr) *ok = false;
    if (const auto busy = mixesBusy (*this, editId); busy.isNotEmpty()) return busy;
    if (const auto why = project.removeImmersiveMix (editId); why.isNotEmpty()) return why;
    engine.rebuildPlan(); engine.checkLatency();
    if (ok != nullptr) *ok = true;
    return "The immersive mix is removed. The stereo mix is as it was.";
}

juce::String AppContext::setMixBusFormat (const juce::Uuid& mixerId, const juce::Uuid& bus, BusFormat f, bool* ok)
{
    if (ok != nullptr) *ok = false;
    auto* m = findMixer (mixerId);
    if (m == nullptr) return "That mixer no longer exists.";
    if (engine.isRecording()) return "A bus's format cannot be changed while recording.";
    if (! project.setMixBusFormat (*m, bus, f)) return "That format does not suit this bus here.";
    engine.rebuildPlan(); engine.checkLatency();
    if (ok != nullptr) *ok = true;
    // which of the bus's plug-ins could not take the new layout (each says so itself: InsertProcessor::layoutNote)
    juce::StringArray notes;
    for (auto& slot : m->busFor (bus)->slots)
        if (auto* proc = slot.getProcessorUnsafe())
            if (const auto n = proc->layoutNote(); n.isNotEmpty()) notes.add (proc->getName() + " (" + n + ")");
    juce::String s = "'" + project.nodeName (bus) + "' is " + surround::name (f) + " in this mix";
    if (surround::isSurround (f))
        s << (notes.isEmpty() ? ". Its plug-ins keep their settings and run in that layout." : ". Its plug-ins keep their settings; not in that layout: " + notes.joinIntoString ("; ") + ".");
    else s << " again.";
    return s;
}

juce::String AppContext::copyMix (const juce::Uuid& fromId, const juce::Uuid& toId, const Project::MixParts& parts)
{
    auto* from = findMixer (fromId);
    if (from == nullptr) return "No such mixer.";
    if (! (parts.faders || parts.sends || parts.pan || parts.inserts)) return "Tick at least one box to copy.";
    mixClipboard = project.mixSnapshot (*from, true); mixClipParts = parts; mixClipName = from->name; mixClipFrom = fromId;
    mixClipLayout = from->windowLayout();                                           // 4.2.14: the order of its strips and the pinned ones go with it
    return pasteMix (toId);
}

juce::String AppContext::copyMixToClipboard (const juce::Uuid& fromId, const Project::MixParts& parts)
{
    auto* from = findMixer (fromId);
    if (from == nullptr) return "No such mixer.";
    mixClipboard = project.mixSnapshot (*from, true); mixClipParts = parts; mixClipName = from->name; mixClipFrom = fromId;
    mixClipLayout = from->windowLayout();                                           // 4.2.14: the order of its strips and the pinned ones go with it
    project.structure.sendChangeMessage();                                          // the Paste buttons appear
    return "Copied \"" + from->name + "\". Press Paste in another mixer.";
}

juce::String AppContext::pasteMix (const juce::Uuid& toId)
{
    if (mixClipName.isEmpty()) return "Nothing has been copied yet.";
    const auto parts = mixClipParts; const bool withInserts = true;
    auto* from = findMixer (mixClipFrom);
    const double sr = engine.getSampleRate() > 0.0 ? engine.getSampleRate() : 48000.0;      // (the engine's rate and blocks: with the converter on, not the device's)
    const int block = engine.getMaxBlock();
    const auto snap = mixClipboard;
    std::vector<std::pair<juce::Uuid, juce::var>> undo;
    std::vector<std::pair<juce::Uuid, MixerState::WindowLayout>> layoutUndo;
    juce::StringArray names;
    for (auto& m : project.mixers)
    {
        if (m.get() == from || (! toId.isNull() && m->id != toId)) continue;
        undo.push_back ({ m->id, project.mixSnapshot (*m, withInserts) });
        layoutUndo.push_back ({ m->id, m->windowLayout() });
        project.applyMix (*m, snap, sr, block, parts);
        m->setWindowLayout (mixClipLayout);                                         // 4.2.14: it looks the same there - the strips in the same order, the same ones pinned
        names.add (m->name);
    }
    if (undo.empty()) return "Nothing to copy to.";
    mixUndo = std::move (undo); mixLayoutUndo = std::move (layoutUndo);
    project.markDirty();
    project.structure.sendChangeMessage();                                          // strips redraw with the new values
    juce::StringArray what;
    if (parts.faders) what.add ("faders");
    if (parts.sends) what.add ("sends");
    if (parts.pan) what.add ("pans");
    if (parts.inserts) what.add ("inserts");
    return "Copied the " + what.joinIntoString (", ") + " and the layout of \"" + mixClipName + "\" onto " + names.joinIntoString (", ") + ".";
}

juce::String AppContext::undoCopyMix()
{
    if (mixUndo.empty()) return "Nothing to undo.";
    const double sr = engine.getSampleRate() > 0.0 ? engine.getSampleRate() : 48000.0;
    const int block = engine.getMaxBlock();
    juce::StringArray names;
    MixParts all; all.clearEmptySlots = true;                                        // (3.27.1: a plug-in the paste added into an empty slot goes again)
    for (auto& [id, snap] : mixUndo)
        if (auto* m = findMixer (id)) { project.applyMix (*m, snap, sr, block, all); names.add (m->name); }
    for (auto& [id, layout] : mixLayoutUndo) if (auto* m = findMixer (id)) m->setWindowLayout (layout);      // 4.2.14
    mixUndo.clear(); mixLayoutUndo.clear();
    project.structure.sendChangeMessage();
    return "Restored " + names.joinIntoString (", ") + " to how it was before the copy.";
}

void AppContext::syncWithDevice()
{
    auto* dev = devices.getCurrentAudioDevice();
    if (dev == nullptr) return;
    auto ins = dev->getInputChannelNames(), outs = dev->getOutputChannelNames();

    // the DAW always uses every channel the driver offers, so input N here is channel N of the driver
    auto setup = devices.getAudioDeviceSetup();
    juce::BigInteger allIn, allOut;
    allIn.setRange (0, ins.size(), true); allOut.setRange (0, outs.size(), true);
    const bool short_ = setup.useDefaultInputChannels || setup.useDefaultOutputChannels || setup.inputChannels != allIn || setup.outputChannels != allOut;
    // 3.78.1: ask for them ONCE for this device at this rate. Reported on 28 November 2026 (fermata froze opening a 96 kHz project with the device
    // at 48 kHz): the Merging driver names 288 channels at 48 kHz and opens only 144 at 96 kHz, but after the change of rate it still NAMED 288 -
    // so "all of them" was asked for, the device opened again with 144, that change called here again, and so on, 1300 times in four minutes
    // with the main window never free. When the same request has been made and the driver gave fewer, those are what is used.
    const auto askKey = dev->getName() + "|" + juce::String (setup.sampleRate, 0) + "|" + juce::String (ins.size()) + "|" + juce::String (outs.size());
    if (! short_) channelsAskedFor.clear();
    else if (askKey == channelsAskedFor)
    {
        const int nIn = dev->getActiveInputChannels().getHighestBit() + 1, nOut = dev->getActiveOutputChannels().getHighestBit() + 1;
        if (channelsGivenNoted != askKey)
        {
            channelsGivenNoted = askKey;
            juce::Logger::writeToLog ("The driver names " + juce::String (ins.size()) + " inputs and " + juce::String (outs.size()) + " outputs but opened "
                                      + juce::String (nIn) + " and " + juce::String (nOut) + " at " + juce::String (setup.sampleRate, 0) + " Hz: those are used");
        }
        if (nIn > 0 && nIn < ins.size()) ins.removeRange (nIn, ins.size() - nIn);
        if (nOut > 0 && nOut < outs.size()) outs.removeRange (nOut, outs.size() - nOut);
        project.syncWithDevice (ins, outs);
        return;
    }
    if (short_)
    {
        channelsAskedFor = askKey;
        setup.useDefaultInputChannels = false; setup.useDefaultOutputChannels = false;
        setup.inputChannels = allIn; setup.outputChannels = allOut;
        juce::Logger::writeToLog ("Enabling all " + juce::String (ins.size()) + " inputs and " + juce::String (outs.size()) + " outputs of the driver");
        auto err = devices.setAudioDeviceSetup (setup, true);
        if (err.isEmpty()) return;     // the device restarts, which calls us again
        juce::Logger::writeToLog ("Could not enable all channels: " + err);
        if (channelsErrorShownFor != dev->getName())             // said once per device (this runs again at every device restart), not only logged
        {
            channelsErrorShownFor = dev->getName();
            showError ("Audio device", "Not all of the driver's channels could be switched on, so some inputs or outputs may be missing:\n\n" + err
                                       + "\n\nThe device is used with the channels the driver allows. The log has the details.");
        }
        // (no restart is coming: the project's lists are brought up to date with this device's channels here - they used to keep the previous device's: 3.1.5)
    }
    project.syncWithDevice (ins, outs);
}

void AppContext::applyAudioSettings()
{
    juce::Logger::writeToLog ("Audio settings applied");
    syncWithDevice();
    if (auto xml = devices.createStateXml()) props.getUserSettings()->setValue ("audioDevice", xml.get());
    props.saveIfNeeded();
    engine.rebuildPlan();
    if (refreshTitles) refreshTitles();
}

static juce::String kHzText (double r) { return juce::String (r / 1000.0, std::fmod (r, 1000.0) == 0.0 ? 0 : 1) + " kHz"; }

juce::String AppContext::converterNote() const
{
    if (! engine.isConverting()) return {};
    const double pr = engine.getSampleRate();
    return "This project is " + kHzText (pr) + " and the audio device runs at " + kHzText (engine.getDeviceRate()) + ": Fermata plays, mixes and runs the plug-ins at "
           + kHzText (pr) + " and converts what you hear to " + kHzText (engine.getDeviceRate()) + " on its way out (" + juce::String (engine.converterDelayMs(), 1)
           + " ms later). Recording needs the device at " + kHzText (pr) + ".";
}

void AppContext::matchEngineRate()
{
    engine.setProjectRate (project.audioRate());
    auto* dev = devices.getCurrentAudioDevice();
    if (dev != nullptr && engine.isRunning() && ! engine.isRecording() && ! engine.isPlaying() && ! engine.anyFinishing()
        && std::abs (engine.rateFor (dev->getCurrentSampleRate()) - engine.getSampleRate()) > 0.5)
    {
        // the engine is at the wrong rate for this project on this device: started again on the device (JUCE stops it, then starts it, which prepares
        // the engine - and every plug-in - for the new rate: see AudioEngine::startForDevice)
        juce::Logger::writeToLog ("Engine: the project's audio is " + juce::String (engine.getProjectRate(), 0) + " Hz (0 = none yet), the device runs at "
                                  + juce::String (dev->getCurrentSampleRate(), 0) + " Hz, the engine at " + juce::String (engine.getSampleRate(), 0) + " Hz - starting it again");
        devices.removeAudioCallback (&engine);
        devices.addAudioCallback (&engine);
    }
    const bool conv = engine.isConverting();
    if (conv != wasConverting)
    {
        wasConverting = conv;
        if (conv) setNotice ("RATE CONVERTER ON: the project is " + kHzText (engine.getSampleRate()) + ", the device " + kHzText (engine.getDeviceRate())
                             + " - what you hear is converted live. Recording needs the device at " + kHzText (engine.getSampleRate()) + ".");
        juce::Logger::writeToLog (conv ? "Rate converter on: " + converterNote() : juce::String ("Rate converter off: the engine runs at the device's rate"));
        if (refreshTitles) refreshTitles();
    }
}

void AppContext::askProjectRate (const juce::String& why, bool fromMenu)
{
    if (! hasProject()) return;
    if (project.hasTakes())
    {
        const double r = project.audioRate();
        showError ("Project sample rate", "This project is " + kHzText (r) + " and already has takes, so its rate stays as it is. (To work at another rate, convert "
                                          "the audio into a new project made at that rate.)");
        return;
    }
    const double now = project.sampleRate;
    chooseProjectRate (*this, "Sample rate for \"" + project.name + "\"", why, fromMenu ? now : 0.0, "Use this rate", true,
                       [this] (double rate)
    {
        if (rate <= 0.0 || ! hasProject() || project.hasTakes()) return;
        const bool changed = std::abs (rate - project.sampleRate) > 0.5;
        project.sampleRate = rate;
        if (changed)
        {
            project.markDirty();
            saveNow (true);
            juce::Logger::writeToLog ("Project sample rate set to " + juce::String (rate, 0) + " Hz");
        }
        matchEngineRate();
        offerDeviceRate();
        if (refreshTitles) refreshTitles();
    });
}

void AppContext::offerDeviceRate()
{
    const double want = project.audioRate();
    auto* dev = devices.getCurrentAudioDevice();
    if (want <= 0.0 || dev == nullptr || ! hasProject() || engine.isRecording()) return;
    const double have = dev->getCurrentSampleRate();
    if (std::abs (want - have) < 0.5) return;
    bool offered = false;
    juce::StringArray rates;
    for (auto r : dev->getAvailableSampleRates()) { rates.add (kHzText (r)); offered = offered || std::abs (r - want) < 0.5; }
    const auto devName = dev->getName();
    if (! offered)
    {   // (a laptop's own sound at 48 kHz only: said once per session for this device and rate; the project plays through the converter)
        const auto key = devName + "|" + juce::String (want, 0);
        if (rateToldCannot.contains (key)) return;
        rateToldCannot.add (key);
        juce::Logger::writeToLog ("Sample rate: " + devName + " cannot run at " + juce::String (want, 0) + " Hz (it offers " + rates.joinIntoString (", ") + ")");
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::InfoIcon).withTitle ("Sample rate")
                                          .withMessage (devName + " cannot run at " + kHzText (want) + " (it offers " + rates.joinIntoString (", ") + ").\n\nThis "
                                                        + kHzText (want) + " project plays through Fermata's rate converter - what you hear is converted to "
                                                        + kHzText (have) + " - and it cannot record on this device. To record, use an audio device that runs at "
                                                        + kHzText (want) + ".")
                                          .withButton ("OK"), nullptr);
        return;
    }
    const double rate = want;
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle ("Sample rate")
                                      .withMessage ("The audio device (" + devName + ") is running at " + kHzText (have) + ", and this project is " + kHzText (want)
                                                    + ".\n\nSwitch the device to " + kHzText (want) + "? (If not, the project plays through the rate converter and "
                                                    "cannot record until the device runs at " + kHzText (want) + ".)")
                                      .withButton ("Switch to " + kHzText (want)).withButton ("Leave it at " + kHzText (have)),
                                  [this, rate] (int r)
    {
        if (r == 1) switchDeviceRate (rate);
        else juce::Logger::writeToLog ("Sample rate: the device was left at its own rate (the project plays through the converter)");
    });
}

juce::String AppContext::switchDeviceRate (double rate)
{
    if (engine.isRecording()) return "Stop recording first.";
    stopPlayback();
    auto setup = devices.getAudioDeviceSetup();
    setup.sampleRate = rate;
    auto err = devices.setAudioDeviceSetup (setup, true);
    auto* dev = devices.getCurrentAudioDevice();
    if (err.isEmpty() && dev == nullptr) err = "the device did not start again";
    if (err.isEmpty() && std::abs (dev->getCurrentSampleRate() - rate) > 0.5) err = "the driver stayed at " + kHzText (dev->getCurrentSampleRate());
    if (err.isNotEmpty())
    {
        juce::Logger::writeToLog ("Sample rate: could not switch the device to " + juce::String (rate, 0) + " Hz: " + err);
        showError ("Sample rate", "The audio device could not be switched to " + kHzText (rate) + ": " + err + ".\n\nThe project plays through the rate converter. "
                                  "To record, set the device to " + kHzText (rate) + " in its own control panel (MADPanel, say) or in Project > Audio settings.");
        matchEngineRate();
        return err;
    }
    juce::Logger::writeToLog ("Sample rate: the audio device now runs at " + juce::String (rate, 0) + " Hz, the project's rate");
    applyAudioSettings();                                                   // (the channels follow, and the device's setup is remembered)
    matchEngineRate();
    setNotice ("The audio device now runs at " + kHzText (rate) + ", the project's rate.");
    return {};
}

void AppContext::timerCallback()
{ BusyLabel busyLabelHere ("the program keeping up (its main timer)");
    engine.checkLatency();
    {   // 4.0.0: a recording that has stopped - however it was stopped - stops the tempo map click with it
        static bool wasRecording = false;
        const bool rec = engine.isRecording();
        if (wasRecording && ! rec) stopTempoClick();
        wasRecording = rec;
    }
    autosaveIfIdle();
}

void AppContext::autosaveIfIdle()
{
    // The automatic save, only when nothing is going on (2.102): every press of Space or Stop must be answered at once, so saving gives way to
    // everything else. Saving less often was the price, and it is a small one: the snapshot takes a few tens of milliseconds and the writing
    // happens on a thread of its own, so a save never holds anything up now - this only keeps even the snapshot out of the way.
    if (saveHold > 0) return;                                               // (a preview's files are in the take's file list: not what the project file should say)
    if (skipFinalSave || closingProgram) return;                              // (3.91.0: nothing more goes into the backup once the program is closing)
    if (! project.backupDirty.load() || project.projectFile == juce::File() || backupAwaitsAnswer()) return;     // (3.91.0: the automatic save is the backup's; not while the question about an older backup is open)
    if (engine.isRecording()) return;                                    // never while recording (Record and Stop save at once)
    if (saver != nullptr && saver->isBusy()) return;
    const auto now = juce::Time::getMillisecondCounter();
    const auto sinceSave = now - lastAutosaveMs;
    if (engine.isPlaying() && sinceSave < kAutosaveLatestMs) return;      // while it plays, only once 5 minutes have gone by (a long mixing session is never left unsaved)
    if (sinceSave < kAutosaveGapMs) return;             // at most every 30 seconds
    if (juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()) return;     // not while something is being dragged
    if (sinceSave < kAutosaveLatestMs)                                      // (after 5 minutes it saves at the next quiet tick, whatever)
    {
        if (now - lastTransportMs < 3000) return;               // not just after Play / Stop: the next press may be coming
        if (now - project.undoDirtyAt < 2000) return;              // not in the middle of making changes
    }
    saveNow (true);
}

// ---- the recording monitor (3.2.0) ------------------------------------------------------------------------------------------------------------
void AppContext::tickRecordMonitor()
{
    auto& m = recordMonitor;
    auto clockNow = [] { return juce::Time::getCurrentTime().formatted ("%H:%M:%S"); };
    auto event = [&] (const juce::String& text, bool bad)
    {
        if (m.events.size() >= RecordMonitor::kMaxEvents) m.events.erase (m.events.begin());
        m.events.push_back ({ clockNow(), text, bad });
    };
    const bool rec = engine.isRecording();
    // 3.53.0: Windows is asked to stay awake, with the screen on, for as long as a take records (an ASIO driver does not keep it awake by itself)
    if (CoreReservation::keepAwake (rec))
        juce::Logger::writeToLog (rec ? "Recording: Windows is asked not to sleep or switch the screen off until the take stops" : "Recording: Windows may sleep again");
    if (rec && ! m.recording)                                                  // a take has just started: the monitor starts afresh for it
    {
        takeMatch.recordingStarted();                                          // (any take analysis stops: the disk is the recording's)
        m = RecordMonitor();
        m.recording = true; m.everRecorded = true; m.startedMs = juce::Time::getMillisecondCounter();
        for (auto& w : project.takeWindows)
            if (auto* g = w->findGroup (engine.currentTakeId())) { m.windowId = w->id; m.takeId = g->id; m.takeName = w->labelFor (*g) + " " + juce::String (g->number) + " - " + w->name; }
        if (m.takeName.isEmpty()) m.takeName = "Take";
        project.forgetTakeNotes (m.takeId);                                    // (the takes before this one ended as they should: the project has all of theirs)
        event ("Recording started: " + m.takeName + (engine.getBackupFolder() != juce::File() ? "  (second drive on)" : "  (no second drive)"), false);
    }
    // the main drive: overruns, lost time, a file that stopped taking data
    if (rec)
    {
        const int ov = engine.overruns();
        if (ov > m.overruns)
        {
            m.lostSamples = engine.samplesLost();
            event ("DISK OVERRUN: " + juce::String (ov) + (ov == 1 ? " block" : " blocks") + " did not reach the disk buffer in time, " + lostText (m.lostSamples, engine.getSampleRate()) + " of audio lost (silence in its place)", true);
            m.overruns = ov;
        }
        if (const auto problem = engine.recordingProblem(); problem.isNotEmpty() && ! m.writeFailed)
        {
            m.writeFailed = true;
            event ("FILE STOPPED TAKING DATA: " + problem, true);
        }
        // 3.53.0: dropouts and device stops, each said here and marked on the take at the place it happened, so it can be listened to afterwards
        {
            const double rate = engine.getSampleRate();
            auto clockAt = [] (double s) { const int mins = (int) (s / 60.0); return juce::String (mins) + ":" + juce::String (s - 60.0 * mins, 1).paddedLeft ('0', 4); };
            auto markTake = [&] (double seconds, const juce::String& name)
            {
                if (m.takeMarks >= RecordMonitor::kMaxTakeMarks) return;
                if (auto* w = project.findTakeWindow (m.windowId))
                    if (auto* g = w->findGroup (m.takeId))
                    {
                        Marker mk; mk.id = juce::Uuid(); mk.seconds = g->startSeconds + juce::jmax (0.0, seconds);
                        mk.name = ++m.takeMarks == RecordMonitor::kMaxTakeMarks ? juce::String ("More dropouts: see the Recording monitor") : name;
                        w->markers.push_back (mk);
                        project.markDirty();
                    }
            };
            for (auto& ev : engine.takeRecEvents())
            {
                const double at = rate > 0.0 ? (double) ev.at / rate : 0.0;
                if (ev.kind == AudioEngine::RecEvent::lateBlock)
                {
                    ++m.dropouts;
                    event ("LATE BLOCK at " + clockAt (at) + " of the take: the audio thread took longer than a block lasts, so a dropout is likely there (marked on the take)", true);
                    markTake (at, "Dropout? (late block)");
                }
                else if (ev.kind == AudioEngine::RecEvent::gapFilled)
                {
                    event ("THE DEVICE WAS STOPPED FOR " + lostText (ev.amount, rate) + " at " + clockAt (at) + " of the take: that time is in the take as silence, so the take is still in real time (marked on the take)", true);
                    markTake (at, "Device stopped: " + lostText (ev.amount, rate) + " of silence");
                }
                else if (ev.kind == AudioEngine::RecEvent::gapNotFilled)
                {
                    event ("THE DEVICE WAS STOPPED FOR " + lostText (ev.amount, rate) + " at " + clockAt (at) + " of the take: too long to put in as silence, so that time is MISSING from the take there (marked on the take)", true);
                    markTake (at, "Device stopped: " + lostText (ev.amount, rate) + " missing here");
                }
            }
            if (auto* dev = devices.getCurrentAudioDevice())
            {
                const int x = dev->getXRunCount();                              // (ASIO: the driver's own "overload" reports; -1 or 0 from a driver that reports none)
                if (m.driverXruns < 0 || x < m.driverXruns) m.driverXruns = x;      // the first look, or the device started again and counts from 0
                else if (x > m.driverXruns)
                {
                    const int n = x - m.driverXruns; m.driverXruns = x; m.dropouts += n;
                    const double at = juce::jmax (0.0, engine.recordedSeconds() - 0.1);
                    event ("DRIVER DROPOUT at about " + clockAt (at) + " of the take: the audio driver reported " + (n == 1 ? juce::String ("one") : juce::String (n)) + " (marked on the take)", true);
                    markTake (at, "Dropout? (driver)");
                }
            }
            // what is written on the take while it records, kept safe every three seconds (when it changed): see Project::saveTakeNotes
            if (++m.notesTick >= 30)
            {
                m.notesTick = 0;
                if (auto* w = project.findTakeWindow (m.windowId)) if (auto* g = w->findGroup (m.takeId)) project.saveTakeNotes (*w, *g);
            }
        }
        // the device: stopped, or running but delivering nothing (see MainWindow's status line for the same test)
        const bool down = ! engine.isRunning(), quiet = engine.isRunning() && quietSeconds >= 2;
        if (down && ! m.deviceDown) { ++m.deviceStops; event ("AUDIO DEVICE STOPPED: no sound is reaching the take", true); }
        if (quiet && ! m.deviceQuiet) event ("AUDIO DEVICE NOT DELIVERING: running, but no sound has arrived for two seconds (the driver has stalled?)", true);
        if (! down && m.deviceDown) event ("The audio device is running again", false);
        m.deviceDown = down; m.deviceQuiet = quiet;
        m.worstLagSeconds = juce::jmax (m.worstLagSeconds, engine.backupWorstLagSeconds());
    }
    // the second recording drive: a copy thrown away (or kept as it is) is said here, as the main window used to say it (3.1.3 wording kept)
    const auto problems = engine.takeBackupProblems();
    for (auto& pr : problems)
    {
        juce::Logger::writeToLog ("Second recording drive: " + pr);
        const bool kept = pr.contains ("was kept as it is");
        if (kept) m.copyKept = true; else ++m.copiesBinned;
        event ("Second drive: " + pr, ! kept);
    }
    if (! problems.isEmpty())
        setNotice ("Second drive: " + problems[0] + (problems.size() > 1 ? "  (and " + juce::String (problems.size() - 1) + " more files of this take)" : juce::String()) + ".");
    // the device stopped and started again during a take, or came back at another rate (the take ended): said once, and kept in the list
    if (const auto note = engine.takeDeviceNote(); note.isNotEmpty())
    {
        setNotice (note);
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Recording", note, {}, place::anchor());
        event (note, true);
    }
    if (! rec && m.recording)                                                  // the take has stopped: its outcome stays on the lamps until the next one
    {
        m.recording = false;
        if (! m.takeId.isNull()) takeMatch.takeFinished (m.takeId);            // its fingerprint, for "the same place in another take" (3.4.0)
        double secs = 0.0;
        if (auto* w = project.findTakeWindow (m.windowId)) if (auto* g = w->findGroup (m.takeId); g != nullptr && g->sampleRate > 0.0) secs = (double) g->lengthSamples / g->sampleRate;
        event ("Recording stopped" + (secs > 0.0 ? " after " + juce::String (secs, 1) + " s" : juce::String())
               + (m.overruns == 0 && ! m.writeFailed && m.deviceStops == 0 && m.copiesBinned == 0 && m.dropouts == 0 ? ": no problems" : "")
               + (m.dropouts > 0 ? ": " + juce::String (m.dropouts) + (m.dropouts == 1 ? " likely dropout, marked on the take" : " likely dropouts, marked on the take") : juce::String()), false);
    }
}

AppContext::Lamp AppContext::mainDriveLamp() const
{
    Lamp l;
    const auto& m = recordMonitor;
    const auto folder = engine.isRecording() ? engine.recordingFolder() : project.audioFolder();
    // (3.27.1: the volume is asked at most once a second - every take window's lamps ask five times a second, and a network or sleeping drive answers slowly)
    const auto nowMs = juce::Time::getMillisecondCounter();
    if (folder != freeSpaceFolder || nowMs - freeSpaceAtMs > 1000 || freeSpaceAtMs == 0)
    {
        freeSpaceFolder = folder; freeSpaceAtMs = nowMs;
        freeSpaceGb = folder != juce::File() ? (double) folder.getBytesFreeOnVolume() / 1.0e9 : -1.0;
    }
    const double gb = freeSpaceGb;
    const juce::String free = gb < 0.0 ? juce::String() : gb >= 1000.0 ? juce::String (gb / 1024.0, 1) + " TB free" : juce::String (juce::roundToInt (gb)) + " GB free";
    if (m.writeFailed) { l.level = 2; l.word = "FAILED"; l.detail = "A file stopped taking data: the recording drive is full, or has gone. " + free; return l; }
    if (m.overruns > 0) { l.level = m.recording ? 2 : 1; l.word = juce::String (m.overruns) + (m.overruns == 1 ? " OVERRUN" : " OVERRUNS"); l.detail = lostText (m.lostSamples, engine.getSampleRate()) + " of audio lost to the disk (silence in its place). " + free; return l; }
    if (m.recording)
    {
        juce::String left;
        if (const double bps = engine.recordingBytesPerSecond(); bps > 0.0 && gb >= 0.0)
        {
            const int mins = (int) (gb * 1.0e9 / bps / 60.0);
            left = mins >= 60 ? juce::String (mins / 60) + " h " + juce::String (mins % 60).paddedLeft ('0', 2) + " min left" : juce::String (mins) + " min left";
            if (mins < 5) { l.level = 2; l.word = "DISK FULL SOON"; l.detail = left + " at this rate. " + free; return l; }
            if (mins < 15) { l.level = 1; l.word = left.toUpperCase(); l.detail = "The drive fills up in " + left + " at this rate. " + free; return l; }
        }
        l.level = 0; l.word = "OK"; l.detail = "Every file is taking data. " + (left.isNotEmpty() ? left + ". " : juce::String()) + free; return l;
    }
    l.level = m.everRecorded ? 0 : -1; l.word = m.everRecorded ? "OK" : "IDLE";
    l.detail = (m.everRecorded ? "The last take recorded without a problem on the main drive. " : "Not recording. ") + free + (gb >= 0.0 && gb < 10.0 ? " - nearly full" : "");
    if (gb >= 0.0 && gb < 10.0) l.level = 1;
    return l;
}

AppContext::Lamp AppContext::secondDriveLamp() const
{
    Lamp l;
    const auto& m = recordMonitor;
    if (engine.getBackupFolder() == juce::File()) { l.level = -1; l.word = "OFF"; l.detail = "No second recording drive is set (Project menu)."; return l; }
    if (m.copiesBinned > 0) { l.level = 2; l.word = juce::String (m.copiesBinned) + (m.copiesBinned == 1 ? " COPY LOST" : " COPIES LOST"); l.detail = "The second drive could not keep up, or could not be written: that many files of this take have no copy. The main recording is not affected."; return l; }
    if (m.copyKept) { l.level = 1; l.word = "COPY KEPT"; l.detail = "The main recording could not be read back at the end: the second drive's copy was kept as it is (see the event)."; return l; }
    if (m.recording)
    {
        const double lag = engine.backupWorstLagSeconds();
        if (lag > 5.0) { l.level = 1; l.word = juce::String (lag, 0) + " S BEHIND"; l.detail = "The second drive is " + juce::String (lag, 1) + " s behind the recording (thrown away at 20 s)."; return l; }
        l.level = 0; l.word = engine.backupCopiesGoing() > 0 ? "COPYING" : "OK"; l.detail = "Every file of the take is being copied to " + engine.getBackupFolder().getFullPathName() + (lag > 0.5 ? ", " + juce::String (lag, 1) + " s behind" : ", keeping up") + "."; return l;
    }
    if (engine.backupCopiesGoing() > 0) { l.level = 0; l.word = "FINISHING"; l.detail = "The last take's copies are being finished on the second drive."; return l; }
    l.level = m.everRecorded ? 0 : -1; l.word = m.everRecorded ? "OK" : "READY";
    l.detail = juce::String (m.everRecorded ? "The last take's files were all copied to " : "Copies will go to ") + engine.getBackupFolder().getFullPathName() + (m.worstLagSeconds > 0.5 ? " (at worst " + juce::String (m.worstLagSeconds, 1) + " s behind)" : juce::String()) + ".";
    return l;
}

AppContext::Lamp AppContext::deviceLamp() const
{
    Lamp l;
    const auto& m = recordMonitor;
    auto* dev = devices.getCurrentAudioDevice();
    if (dev == nullptr) { l.level = 2; l.word = "NO DEVICE"; l.detail = "No audio device is open: Project > Audio settings."; return l; }
    const juce::String name = dev->getName() + ", " + juce::String (dev->getCurrentSampleRate(), 0) + " Hz, buffer " + juce::String (dev->getCurrentBufferSizeSamples());
    if (! engine.isRunning()) { l.level = 2; l.word = "STOPPED"; l.detail = "The audio device has stopped: no sound is reaching Fermata. " + name; return l; }
    if (quietSeconds >= 2) { l.level = 2; l.word = "NOT DELIVERING"; l.detail = "The device says it is running but has delivered no sound for " + juce::String (quietSeconds) + " s (the driver has stalled?). " + name; return l; }
    if (m.recording && m.deviceStops > 0) { l.level = 1; l.word = juce::String (m.deviceStops) + (m.deviceStops == 1 ? " RESTART" : " RESTARTS"); l.detail = "The device stopped and started again during this take: a marker on the take shows where, and how long for. " + name; return l; }
    if (m.dropouts > 0 && (m.recording || m.everRecorded))                     // 3.53.0
    {
        l.level = 1; l.word = juce::String (m.dropouts) + (m.dropouts == 1 ? " DROPOUT?" : " DROPOUTS?");
        l.detail = juce::String (m.recording ? "This take" : "The last take") + " has " + juce::String (m.dropouts) + (m.dropouts == 1 ? " likely dropout" : " likely dropouts")
                   + " (a late block, or one the driver reported): each is marked on the take. " + name;
        return l;
    }
    if (! m.recording && m.everRecorded && m.deviceStops > 0) { l.level = 1; l.word = "RESTARTED"; l.detail = "The device stopped and started again during the last take. " + name; return l; }
    if (engine.isConverting()) { l.level = 1; l.word = "CONVERTING"; l.detail = "Running: " + name + ". " + converterNote(); return l; }      // (3.8.0: it plays, but cannot record)
    l.level = 0; l.word = juce::String (dev->getCurrentSampleRate() / 1000.0, dev->getCurrentSampleRate() == std::floor (dev->getCurrentSampleRate() / 1000.0) * 1000.0 ? 0 : 1) + " KHZ";
    l.detail = "Running: " + name + (lastLoad.late > 0 ? ". " + juce::String (lastLoad.late) + " late blocks in the last second" : juce::String()) + ".";
    return l;
}

void AppContext::forEachInsertSlot (const std::function<bool (InsertSlot&, const juce::String&, const MixerState&, juce::uint32)>& fn)
{
    for (auto& m : project.mixers)
    {
        if (m == nullptr) continue;
        for (auto& s : m->stripPool)
            if (auto* t = project.findTrack (s->trackId))                    // (a strip whose track is gone stays in the pool: it is nobody's channel)
                for (auto& slot : s->slots) if (fn (slot, t->name, *m, t->colour)) return;
        for (auto& b : m->busPool)
            if (auto* d = project.findBus (b->busId))
                for (auto& slot : b->slots) if (fn (slot, d->name, *m, d->colour)) return;
    }
}

bool AppContext::wakeMixerOfEdit (const juce::Uuid& editId)
{
    if (auto* m = project.mixerOfEdit (editId)) return wakeMixer (m->id);
    return true;
}

bool AppContext::wakeMixer (const juce::Uuid& mixerId)
{
    auto* m = findMixer (mixerId);
    if (m == nullptr || ! m->asleep) return true;
    if (engine.isRecording())
    {
        setNotice ("The plug-ins of " + m->name + "'s mixer have not been started yet: starting them now would hold the program up during the take. "
                   "They start at your next click in its window, or when you play the edit, once the recording has stopped.");
        return false;
    }
    const int total = project.waitingPlugins (*m);
    const auto name = m->name;
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    const BusyLabel busyLabelHere ("starting a mixer's plug-ins");            // (the stall watch: this is waited for, not a freeze)
    const busy::Scope showing ("Starting the plug-ins of " + name, juce::String (total) + (total == 1 ? " plug-in" : " plug-ins"));
    const auto realFactory = project.insertFactory;
    struct Restore { Project& p; InsertFactory f; ~Restore() { p.insertFactory = f; } } restore { project, realFactory };
    auto notStarted = std::make_shared<juce::StringArray>();
    if (realFactory)
    {
        auto count = std::make_shared<int> (0);
        project.insertFactory = [this, realFactory, count, notStarted, total] (const juce::String& desc, const juce::String& state) -> std::unique_ptr<InsertProcessor>
        {
            juce::String nm, pluginFile;
            if (auto xml = juce::XmlDocument::parse (desc)) { nm = xml->getStringAttribute ("name"); pluginFile = xml->getStringAttribute ("file"); }
            if (pluginFile.isNotEmpty() && plugins.isIgnored (pluginFile))          // on the list of ignored plug-ins: not started (the slot keeps it, with its settings)
            {
                juce::Logger::writeToLog ("Plug-in not loaded: " + (nm.isNotEmpty() ? nm : pluginFile) + " is on the list of ignored plug-ins (Audio settings > Plug-ins...)");
                return nullptr;
            }
            const int k = ++*count;
            busy::step ("Plug-in " + juce::String (k) + " of " + juce::String (total) + (nm.isNotEmpty() ? ":  " + nm : juce::String()), total > 0 ? (double) (k - 1) / (double) total : -1.0);
            auto p = realFactory (desc, state);
            if (p == nullptr) notStarted->add ((nm.isNotEmpty() ? nm : juce::String ("A plug-in")) + ":  " + plugins.lastFactoryError);
            return p;
        };
    }
    const auto w = project.wakeMixer (*m);
    project.insertFactory = realFactory;
    engine.rebuildPlan();                                                     // (their delays are part of the plan)
    tellPluginsTheirChannels();
    project.structure.sendChangeMessage();                                    // (a window that shows this mixer draws its slots again; nothing of the project has changed)
    juce::Logger::writeToLog ("Mixer plug-ins started on first use: " + juce::String (w.started) + " of " + juce::String (total) + " in the mixer of an edit, in "
                              + juce::String (juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - t0)) + " ms"
                              + (w.failed > 0 ? " (" + juce::String (w.failed) + " not started: kept as saved)" : juce::String()));
    if (! notStarted->isEmpty())
    {
        juce::String text = juce::String (notStarted->size()) + (notStarted->size() == 1 ? " plug-in of " : " plug-ins of ") + name + "'s mixer could not be started, so its mix plays without "
                            + (notStarted->size() == 1 ? "it" : "them") + " for now:\n\n";
        for (auto& l : *notStarted) text << "   " << l << "\n";
        text << "\nThe slots keep " << (notStarted->size() == 1 ? "it" : "them") << " with all the settings (shown as \"not loaded\"): they are saved with the project as before and come back "
                "the next time the mixer is started with the plug-in working. Choosing another plug-in for such a slot replaces it. The log has the details.";
        juce::MessageManager::callAsync ([text] { juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon).withTitle ("Plug-ins").withMessage (text).withButton ("OK"), nullptr); });
    }
    return true;
}

void AppContext::tellPluginsTheirChannels()
{
    forEachInsertSlot ([this] (InsertSlot& s, const juce::String& channel, const MixerState& m, juce::uint32 argb)
    {
        if (auto* p = s.getProcessorUnsafe()) plugins.setTrackName (p, channel + " - " + m.name, argb);
        return false;
    });
}

void AppContext::tickLoad()
{
    lastLoad = engine.takeLoadStats();
    lateSession += lastLoad.late;                                                  // (4.10.0: for the CPU cores window)
    lateRecent[lateRecentAt = (lateRecentAt + 1) % 60] = lastLoad.late;
    lateCallsSession += lastLoad.lateCalls;                                        // (4.11.0: late calls, slow blocks, the last ten seconds' peak - for the monitor)
    lateCallsRecent[lateRecentAt] = lastLoad.lateCalls; slowRecent[lateRecentAt] = lastLoad.slow;
    peakRecent[peakRecentAt = (peakRecentAt + 1) % 10] = lastLoad.peak;
    // 4.5.1 (asked for on 29 December 2026): every late block, and where its time went, as a line of its own - at most ten a minute, the rest counted
    {
        int dropped = 0;
        const auto late = engine.takeLateBlocks (&dropped);
        lateUnlisted += dropped;
        const auto nowTicks = juce::Time::getHighResolutionTicks(); const auto now = juce::Time::getCurrentTime();
        for (auto& b : late)
        {
            // (4.11.0: slow blocks and late calls are lines too - four and six a minute at most; the minute's line has their numbers)
            if (b.kind == AudioEngine::LateBlock::kSlow)     { if (slowListed >= 4) continue; ++slowListed; }
            else if (b.kind == AudioEngine::LateBlock::kLateCall) { if (callsListed >= 6) continue; ++callsListed; }
            else { if (lateListed >= 10) { ++lateUnlisted; continue; } ++lateListed; }
            const auto when = now - juce::RelativeTime (juce::Time::highResolutionTicksToSeconds (nowTicks - b.ticks));
            juce::String mixerName, plugName;
            for (auto& m : project.mixers) if (m != nullptr && (const void*) m.get() == b.slowMixer) mixerName = m->name;
            if (b.worstSlot != nullptr)
                forEachInsertSlot ([&] (InsertSlot& s, const juce::String& channel, const MixerState& m, juce::uint32)
                {
                    if ((const void*) &s != b.worstSlot) return false;
                    plugName = "\"" + s.getName() + "\" on " + channel + " (" + m.name + ")";
                    return true;
                });
            const auto line = AudioEngine::describeLateBlock (b, when.formatted ("%H:%M:%S"), mixerName, plugName);
            if (b.kind == AudioEngine::LateBlock::kLate) lastLateLine = line;      // (4.10.0: kept for the CPU cores window)
            juce::Logger::writeToLog (line);
        }
    }
    quietSeconds = engine.isRunning() && lastLoad.blocks == 0 ? quietSeconds + 1 : 0;      // (the main window's status line says so while recording: 3.1.5)
    if (! engine.isRunning() || lastLoad.blocks == 0) { minuteSeconds = 0; minuteLoad = {}; lateListed = 0; lateUnlisted = 0; slowListed = 0; callsListed = 0; return; }
    // gather the minute: the average is weighted by blocks, the peaks are the highest
    const int nb = minuteLoad.blocks + lastLoad.blocks;
    minuteLoad.average = nb > 0 ? (minuteLoad.average * (float) minuteLoad.blocks + lastLoad.average * (float) lastLoad.blocks) / (float) nb : 0.0f;
    minuteLoad.blocks = nb;
    minuteLoad.peak = juce::jmax (minuteLoad.peak, lastLoad.peak);
    minuteLoad.late += lastLoad.late;
    minuteLoad.slow += lastLoad.slow; minuteLoad.lateCalls += lastLoad.lateCalls; minuteLoad.worstGap = juce::jmax (minuteLoad.worstGap, lastLoad.worstGap);      // (4.11.0)
    minuteLoad.recordBufferPeak = juce::jmax (minuteLoad.recordBufferPeak, lastLoad.recordBufferPeak);
    const bool rec = engine.isRecording();
    const bool takeEnded = loadWasRecording && ! rec;
    loadWasRecording = rec;
    if (minuteSeconds == 0) minuteSys = SystemLoad::take (true);                  // (3.13.0: the PC's load over the same minute)
    if (++minuteSeconds >= 60 || takeEnded)
    {
        auto* dev = devices.getCurrentAudioDevice();
        juce::String line;
        line << "Timing (last " << minuteSeconds << " s" << (takeEnded ? ", to the end of the take" : "") << "): audio thread load average "
             << juce::String (minuteLoad.average, 1) << "%, peak " << juce::String (minuteLoad.peak, 1) << "%, "
             << minuteLoad.late << " of " << minuteLoad.blocks << " blocks late";
        if (dev != nullptr) line << ", buffer " << dev->getCurrentBufferSizeSamples() << " at " << juce::String (dev->getCurrentSampleRate(), 0) << " Hz, driver xruns " << dev->getXRunCount();
        if (engine.isConverting()) line << ", converted live from the project's " << juce::String (engine.getSampleRate(), 0) << " Hz";
        line << ", mixer helpers " << engine.mixerThreads();
        if (minuteLoad.recordBufferPeak > 0.0f || rec || takeEnded) line << ", recording buffer peak " << juce::String (minuteLoad.recordBufferPeak, 1) << "% full";
        if (engine.isPlaying()) line << ", playback underruns " << engine.playbackUnderruns();
        if (lateUnlisted > 0) line << " (" << lateUnlisted << " more late blocks not listed above)";
        lateListed = 0; lateUnlisted = 0; slowListed = 0; callsListed = 0;
        // 4.11.0: the blocks that came near, the driver's calls (how many came late, and the longest wait between two as a share of a block's
        // length - 100% is exactly on time), and the spectrogram pictures made in the minute
        line << ", " << minuteLoad.slow << " over " << juce::roundToInt (100.0 * AudioEngine::kSlowBlock) << "%, driver calls late " << minuteLoad.lateCalls
             << " (the longest gap " << juce::roundToInt (minuteLoad.worstGap) << "% of a block)";
        if (const auto ps = workers::takePictureStats(); ps.made > 0)
            line << ", " << ps.made << (ps.made == 1 ? " picture made" : " pictures made") << " (on up to " << ps.mostThreads << " threads, the longest " << ps.longestMs << " ms)";
        if (heldRole != kHoldNone) line << ", role held: " << (heldRole == (int) CoreRole::recording ? "recording" : heldRole == (int) CoreRole::playing ? "playing" : "editing");
        if (CoreReservation::get().active()) line << ", " << CoreReservation::get().reservedLogicalProcessors() << " reserved processors";
        const auto sysNow = SystemLoad::take (true);
        if (const auto sys = SystemLoad::describe (minuteSys, sysNow, false); sys.isNotEmpty()) line << "; " << sys;
        juce::Logger::writeToLog (line);
        // 3.17.0: a thread that has kept a whole core busy for three minutes running is shown where it is (twice a session at most)
        double share = 0.0;
        const auto busiest = SystemLoad::busiestThread (minuteSys, sysNow, share);
        if (busiest != 0 && share >= 90.0) { busyMinutes = busiest == busyThreadId ? busyMinutes + 1 : 1; busyThreadId = busiest; }
        else { busyMinutes = 0; busyThreadId = 0; }
        if (busyMinutes >= 3 && busyTraces < 2)
        {
            ++busyTraces; busyMinutes = 0;
            const auto where = crashreport::describeThreads (messageThreadId, 24, 40, busiest);
            if (where.isNotEmpty())
                juce::Logger::writeToLog ("Timing: one thread has kept a whole processor core busy for three minutes. Where it is:\n" + where.trimEnd());
        }
        minuteSeconds = 0; minuteLoad = {};
    }
}

void AppContext::armFixUndo (const juce::String& label, std::function<void()> fn, bool isEdit, const juce::Uuid& id, const juce::Uuid& takeGroup)
{
    fixUndoLabel = label; fixUndo = std::move (fn); fixUndoIsEdit = isEdit; fixUndoId = id; fixUndoGroup = takeGroup; fixUndoHash = 0;
    // the edit as it stands once the handler that made the fix has finished with it (its last changes come after this call)
    juce::MessageManager::callAsync ([this, alive = saverAlive, isEdit, id, takeGroup] { if (*alive && fixUndo && fixUndoId == id) fixUndoHash = fixUndoHashNow (isEdit, id, takeGroup); });
}

juce::uint64 AppContext::fixUndoHashNow (bool isEdit, const juce::Uuid& id, const juce::Uuid& takeGroup)
{
    if (isEdit) { if (auto* e = project.findEdit (id)) return Project::undoHash (*e); return 0; }
    auto* w = project.findTakeWindow (id);
    if (w == nullptr) return 0;
    if (takeGroup.isNull()) return Project::undoHash (*w);
    auto* g = w->findGroup (takeGroup);                                 // a take's fix: only that take counts (another take recorded since is no change to it)
    if (g == nullptr) return 0;
    TakeWindowDef one; one.groups.push_back (*g);
    return Project::undoHash (one);
}

bool AppContext::fixUndoStillValid()
{
    return fixUndo != nullptr && fixUndoHash != 0 && fixUndoHashNow (fixUndoIsEdit, fixUndoId, fixUndoGroup) == fixUndoHash;
}

void AppContext::setWaveCompress (WaveWin win, int strength)
{
    static const char* const names[3] = { "Take", "Edit", "Trim" };
    waveCompress[win] = juce::jlimit (0, 3, strength);
    if (waveCompress[win] > 0) waveCompressLast[win] = waveCompress[win];
    if (auto* st = props.getUserSettings()) { st->setValue (juce::String ("waveCompress") + names[win], waveCompress[win]); st->setValue (juce::String ("waveCompressLast") + names[win], waveCompressLast[win]); props.saveIfNeeded(); }
    project.sendChangeMessage();                                          // (the take and edit windows draw again)
    trimWaveZoomChanged.sendChangeMessage();                              // (and the Trim windows)
}

void AppContext::setWaveKnock (int weight)
{
    waveKnock = juce::jlimit (0, 3, weight);
    knockweight::level().store (waveKnock);
    if (auto* st = props.getUserSettings()) { st->setValue ("waveKnock", waveKnock); props.saveIfNeeded(); }
    project.sendChangeMessage();                                          // (the take and edit windows draw again: nothing is worked out again)
    trimWaveZoomChanged.sendChangeMessage();                              // (and the Trim windows)
}

void AppContext::showWaveColourMenu (juce::Component* target, const juce::Uuid& windowId)
{
    juce::PopupMenu m;
    m.addSectionHeader (knockweight::menuHeading());
    for (int k = 0; k <= 3; ++k) m.addItem (k + 1, knockweight::menuItem (k), true, waveKnock == k);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [this, windowId] (int r)
    {
        if (r <= 0) return;
        setWaveKnock (r - 1);
        if (! windowId.isNull() && ! waveColourOn (windowId)) setWaveColourOn (windowId, true);      // (a weighting chosen: the colours are wanted - 4.2.23: in the window it was chosen in)
    });
}

// ---------------------------------------------------------------------------------------------------- 4.2.23: WaveColour is each window's own
void AppContext::setWaveColourOn (const juce::Uuid& windowId, bool on)
{
    if (windowId.isNull()) return;
    if (on) project.windowBounds[waveColourKey (windowId)] = "1"; else project.windowBounds.erase (waveColourKey (windowId));      // (as a window's place is kept: not a change, not an undo step)
    refreshAnyWaveColour();
    project.sendChangeMessage();
}

void AppContext::refreshAnyWaveColour()
{
    bool any = false;
    for (auto& kv : project.windowBounds)
        if (kv.first.startsWith ("wavecolour:"))
        {
            const juce::Uuid id (kv.first.fromFirstOccurrenceOf (":", false, false));
            if (project.findTakeWindow (id) != nullptr || project.findEdit (id) != nullptr) { any = true; break; }      // (a window that has gone left its line behind)
        }
    waveColour = any;
    engine.setLiveFeeds (waveColour || tuningShow);                       // (takes started from now on are coloured while they record, if a window shows colours)
}

void AppContext::showArrivedColours()
{
    if (! coloursArrived) return;
    const auto now = juce::Time::getMillisecondCounter();
    if (now - coloursShownAt < (waveColors.waiting() > 0 ? 1000u : 500u)) return;      // (more on their way: once a second; the last ones within half a second)
    coloursArrived = false; coloursShownAt = now;
    if (waveColour) project.sendChangeMessage();
}

// ---------------------------------------------------------------------------------------------------- 3.63.0: the tuning line
void AppContext::setTuningShow (bool on)
{
    tuningShow = on;
    engine.setLiveFeeds (waveColour || tuningShow);                       // (the takes started from now on are measured while they record)
    if (auto* st = props.getUserSettings()) { st->setValue ("tuningShow", tuningShow); props.saveIfNeeded(); }
    project.sendChangeMessage();
}

void AppContext::setTuningSettings (const tuning::Settings& s)
{
    const bool fromChanged = s.from != tuningSet.from;
    tuningSet = s;
    if (project.projectFile != juce::File())
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("mode", s.mode == tuning::Mode::absolute ? 1 : 0);
        o->setProperty ("a", s.aHz);
        o->setProperty ("scale", tuning::validScale (s.scale));          // 3.79.0
        juce::Array<juce::var> from; for (auto& u : s.from) from.add (u.toString());
        o->setProperty ("from", from);
        const auto f = project.projectFolder().getChildFile ("Analysis").getChildFile ("Tuning.settings");
        f.getParentDirectory().createDirectory();
        f.replaceWithText (juce::JSON::toString (juce::var (o)));
    }
    if (fromChanged) ++tuningStore.generation;                            // (the lines are asked for again: measured from the tracks now chosen)
    if (! tuningShow) setTuningShow (true);                               // (a setting chosen: the line is wanted)
    project.sendChangeMessage();
}

void AppContext::showTuningMenu (juce::Component* target, bool editWindow)
{
    juce::PopupMenu m;
    m.addSectionHeader ("Tuning line: the ensemble's pitch across each take");
    m.addItem (1, "Show the tuning line", true, tuningShow);
    m.addSeparator();
    m.addSectionHeader ("Measured against");
    m.addItem (2, editWindow ? "Relative: from where the edit starts (in a take window: where each take starts)"
                             : "Relative: from where each take starts (in an edit window: where the edit starts)", true, tuningSet.mode == tuning::Mode::relative);
    m.addItem (3, "Absolute: from A = " + juce::String (tuningSet.aHz, tuningSet.aHz == std::floor (tuningSet.aHz) ? 0 : 1) + " Hz", true, tuningSet.mode == tuning::Mode::absolute);
    m.addItem (4, "Set A for Absolute...");
    m.addSeparator();
    {   // 3.79.0 (asked for on 28 November 2026): how far the lane reaches above and below its middle line
        juce::PopupMenu sc;
        for (int c : { 25, 50, 75, 100 })
            sc.addItem (10 + c / 25, juce::String (juce::CharPointer_UTF8 ("\xc2\xb1")) + juce::String (c) + " cents" + (c == 25 ? "  (the default)" : ""), true, tuning::validScale (tuningSet.scale) == c);
        m.addSubMenu ("Scale: " + juce::String (juce::CharPointer_UTF8 ("\xc2\xb1")) + juce::String (tuning::validScale (tuningSet.scale)) + " cents", sc);
    }
    juce::PopupMenu from;
    from.addItem (100, "The loudest channels at each moment (the default)", true, tuningSet.from.empty());
    from.addSeparator();
    for (size_t i = 0; i < project.tracks.size(); ++i)
        if (! project.tracks[i].isLtc)
            from.addItem (200 + (int) i, project.tracks[i].name, true, std::find (tuningSet.from.begin(), tuningSet.from.end(), project.tracks[i].id) != tuningSet.from.end());
    m.addSubMenu ("Measure from", from);
    m.addItem (5, "Measure every take again");
    const auto opts = target != nullptr ? juce::PopupMenu::Options().withTargetComponent (target) : juce::PopupMenu::Options().withMousePosition();
    m.showMenuAsync (opts, [this, target = juce::Component::SafePointer<juce::Component> (target)] (int r)
    {
        if (r <= 0) return;
        auto s = tuningSet;
        if (r == 1) { setTuningShow (! tuningShow); return; }
        if (r == 2) { s.mode = tuning::Mode::relative; setTuningSettings (s); return; }
        if (r == 3) { s.mode = tuning::Mode::absolute; setTuningSettings (s); return; }
        if (r == 5) { tuningStore.measureAgain(); project.sendChangeMessage(); return; }
        if (r >= 11 && r <= 14) { s.scale = (r - 10) * 25; setTuningSettings (s); return; }     // 3.79.0: the lane's scale
        if (r == 100) { s.from.clear(); setTuningSettings (s); return; }
        if (r >= 200 && r - 200 < (int) project.tracks.size())
        {
            const auto id = project.tracks[(size_t) (r - 200)].id;
            auto it = std::find (s.from.begin(), s.from.end(), id);
            if (it == s.from.end()) s.from.push_back (id); else s.from.erase (it);
            setTuningSettings (s);
            return;
        }
        if (r == 4)
        {
            auto* aw = new juce::AlertWindow ("Absolute tuning", "The pitch of A the tuning line is measured against, in Hz (440, 442, 415 ...).", juce::MessageBoxIconType::QuestionIcon,
                                              place::anchor (target.getComponent()));
            aw->addTextEditor ("a", juce::String (tuningSet.aHz, tuningSet.aHz == std::floor (tuningSet.aHz) ? 0 : 1), "A =");
            aw->addButton ("Use it", 1, juce::KeyPress (juce::KeyPress::returnKey));
            aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            aw->enterModalState (true, juce::ModalCallbackFunction::create ([this, aw] (int res)
            {
                const auto t = aw->getTextEditorContents ("a").trim();
                delete aw;
                if (res != 1) return;
                const double a = t.getDoubleValue();
                if (a < 300.0 || a > 600.0) { juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Absolute tuning", "Please give A between 300 and 600 Hz.", {}, place::anchor()); return; }
                auto s2 = tuningSet; s2.aHz = a; s2.mode = tuning::Mode::absolute;
                setTuningSettings (s2);
            }));
        }
    });
}

void AppContext::watchTuning (const TakeGroup& recording)
{
    if (! tuningShow || liveTuning.watching (recording.id)) return;          // (3.67.0: asked every tick of the take window's timer - nothing to work out once it is watched)
    const auto src = tuning::sourceOf (recording, tuningSet);
    std::vector<std::shared_ptr<AudioEngine::LiveFeed>> feeds;
    const auto all = engine.liveFeeds();
    for (auto& [file, ch] : src.files)
    {
        juce::ignoreUnused (ch);
        for (auto& f : all) if (f != nullptr && f->file == file) { feeds.push_back (f); break; }
    }
    if (feeds.size() == src.files.size()) liveTuning.watch (recording.id, feeds, src.key);    // (all of them, or not yet: they come as the take starts)
}

void AppContext::showWaveCompressMenu (WaveWin win, juce::Component* target)
{
    juce::PopupMenu m;
    m.addSectionHeader (juce::String ("Compressed waveforms in the ") + (win == waveTake ? "take windows" : win == waveEdit ? "edit windows" : "trim window") + " (the picture only, never the sound)");
    for (int k = 0; k <= 3; ++k) m.addItem (k + 1, waveshape::nameOf (k), true, waveCompress[win] == k);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), [this, win] (int r) { if (r > 0) setWaveCompress (win, r - 1); });
}

/** 4.2.24: Ctrl+Z / Ctrl+Y while a Trim window is open. The one in front takes it for its own steps (what was adjusted in it, never the
    project's history: nothing of it is in the project before Write Back To Clip). From any other window the project's history is held - an
    undo there could change the edit under the Trim window's copy - and a notice says so. */
bool AppContext::trimUndo (bool redo)
{
    if (trimHolds.empty()) return false;
    for (auto* h : trimHolds)
        if (h != nullptr && h->inFront && h->inFront() && h->step) { h->step (redo); return true; }
    setNotice (juce::String (redo ? "Ctrl+Y" : "Ctrl+Z") + " is held while a Trim window is open: in the Trim window it undoes and redoes what you adjusted there. "
               "Write Back To Clip or close the Trim window to undo anything else.");
    return true;
}

/** 4.2.35 (the whole-program check, undo): Ctrl+Z / Ctrl+Y wait while a mouse button is held, or while a window is trying something out.
    A drag works from how the edit stood when it began (the pieces as they lay, a point's place in its line): an undo in the middle of it put
    another state under the drag, and the drag then wrote its positions onto that - pieces of one layout at the places of another, made into an
    undo step when the mouse was let go. The automatic save, the start-at-0:00 rule and the link to another program already wait for the mouse
    in the same way. A window that is trying something out (undoHold) shows its own dialog and takes the keys, so the second half should not
    happen at all: it is refused here so that it cannot. */
bool AppContext::undoMustWait (bool redo)
{
    const juce::String key (redo ? "Ctrl+Y" : "Ctrl+Z");
    if (juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown())
    {
        setNotice (key + ": let go of the mouse first (nothing was " + (redo ? "redone" : "undone") + ").");
        return true;
    }
    if (undoHold > 0)
    {
        setNotice (key + " waits while a window is trying something out: write it back or close it first.");
        return true;
    }
    return false;
}

void AppContext::undoStep()
{
    if (trimUndo (false)) return;
    if (undoMustWait (false)) return;
    const auto live = engine.isRecording() ? engine.currentTakeId() : juce::Uuid::null();
    if (project.undo (live)) setNotice (juce::String (project.lastStepWasMarks ? "Undone: marks 1 / 2 (" : "Undone (") + juce::String (project.undoDepth()) + " more step" + (project.undoDepth() == 1 ? "" : "s") + " back; Ctrl+Y puts it back)");
    else setNotice ("Nothing to undo");
    if (refreshTitles) refreshTitles();
}

void AppContext::redoStep()
{
    if (trimUndo (true)) return;
    if (undoMustWait (true)) return;
    const auto live = engine.isRecording() ? engine.currentTakeId() : juce::Uuid::null();
    if (project.redo (live)) setNotice (juce::String (project.lastStepWasMarks ? "Redone: marks 1 / 2 (" : "Redone (") + juce::String (project.redoDepth()) + " more to redo)");
    else setNotice ("Nothing to redo");
    if (refreshTitles) refreshTitles();
}

bool AppContext::saveNow (bool quick, juce::String* errorOut, bool keepAll)
{
    if (quick && saveHold > 0) return true;              // (a preview's files are in a take's file list: the project file must not say so; the save comes once they are out)
    if (saveHold > 0)                                    // 3.27.1: nor may a save the person asks for write the preview (Save, Save this window, Save as, the quit box)
    {
        if (errorOut != nullptr) *errorOut = "A ReTouch or Pitch window is still trying something out. Write it back or close it first.";
        return false;
    }
    if (project.projectFile == juce::File()) return true;
    // 4.2.33 (the whole-program check, saving): NO automatic save while the question about a newer backup is still open. The first automatic
    // save of a session clears what the session before left in the backup folder and writes the project as it is now (Project::
    // prepareBackupSave) - and while that question is unanswered, the backup folder holds the only copy of everything done since the last
    // save. The 30-second autosave has waited for the answer since 3.91.0; the automatic saves that come "at once" did not: the one after a take
    // (recorded from a remote or a controller while the question was on the screen), after the project's sample rate is chosen (asked at the
    // same moment as the backup question, and answered first), after a new window is made. Any of them left "Open the backup" opening the
    // last save. The save is not lost: the project stays marked, and the autosave writes it once the question has been answered.
    if (quick && backupAwaitsAnswer())
    {
        if (! backupHoldLogged) { backupHoldLogged = true; juce::Logger::writeToLog ("Automatic save held back: the question about the newer backup has not been answered yet"); }
        return true;
    }
    lastAutosaveMs = juce::Time::getMillisecondCounter();
    if (saver != nullptr) saver->drain();                // (what the saver has finished is taken in first: a failed save is written again)
    bool ok = true;
    if (quick)
    {
        // 3.91.0: an automatic save goes into the backup folder, never to the project's own files (Project::prepareBackupSave). The snapshot here, the
        // writing on the saver's thread - one at a time, so that a save which fails is known about (and its windows written again) before the next
        // snapshot is taken: one asked for meanwhile is taken once the one being written is done. Without a saver it is written here.
        if (saver != nullptr && saver->isBusy()) { quickSaveWanted = true; return true; }
        saveTempoMaps (true);                            // (4.0.0: a tempo map's unsaved changes, beside the maps)
        BusyLabel busy ("taking the snapshot for an automatic save");
        if (auto job = project.prepareBackupSave())
        {
            if (job->prepareMs > 60.0)
                juce::Logger::writeToLog ("Automatic save: the snapshot took " + juce::String (juce::roundToInt (job->prepareMs)) + " ms (" + juce::String ((int) job->windows.size())
                                          + " window files to write)");
            const int gen = saveGeneration;
            if (saver != nullptr) saver->write (std::move (job), [this, gen] (BackgroundSaver::Result& r) { savedInBackground (r, gen, 0); });
            else if (juce::String err; ! Project::writeSave (*job, err)) { project.saveFailed (*job); juce::Logger::writeToLog ("Automatic save (backup) failed: " + err); ok = false; }
        }
        return ok;
    }
    else
    {
        BusyLabel busy ("saving the project");
        juce::String err;
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        const int snap = onceSaved.snapshot();
        saveTempoMaps (false);                           // (4.0.0: the tempo maps with changes are saved with the project - before it, as a map named here is then the take window's)
        ok = project.save (err, quick);                  // (waits for the saver first: Project::settleBackgroundSaves)
        const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
        if (ms > 250.0) juce::Logger::writeToLog ("Saved the project in " + juce::String (juce::roundToInt (ms)) + " ms (written there and then)");
        if (ok) { wholeSaveNext = false; lastFailedJob.reset(); savedWithout (snap); if (! quick && keepAll) project.keepAllWindows(); project.forgetBackup(); takesSinceSave = 0; }     // (3.91.0: the backup says nothing more than the project now)     // (3.19.0: a save the person asked for keeps every window as it is)
        else
        {
            // every save that fails is in the log (a message box that the person is not there to see, or that cannot be shown while the program closes, is not enough)
            juce::Logger::writeToLog ((quick ? juce::String ("Automatic save failed (written there and then): ") : juce::String ("Could not save the project: ")) + err);
            if (errorOut != nullptr) *errorOut = err;
            else showSaveError (err, quick);
        }
    }
    props.getUserSettings()->setValue ("lastProject", project.projectFile.getFullPathName());
    props.saveIfNeeded();
    return ok;
}

/** 3.91.0: lets go of everything since the last save - every window that changed goes back to what was kept then (as the unticked windows of the
    quit box do: the way undo restores, so takes recorded since stay, and they are then saved into the project: a recording is never let go of).
    The project's own files are not written at all when nothing was recorded. */
bool AppContext::goBackToLastSave()
{
    if (project.projectFile == juce::File() || saveHold > 0 || engine.isRecording()) return false;
    stopPlayback();
    waitForSaves();
    int n = 0;
    for (const auto& c : project.windowsChangedSinceKept()) if (revertWindow (c.id)) ++n;
    bool ok = true;
    if (takesSinceSave > 0) { juce::String err; ok = saveNow (false, &err, true); if (! ok) juce::Logger::writeToLog ("Going back to the last save: the new takes could not be saved into the project: " + err); }
    else { project.dirty = false; project.forgetBackup(); }
    juce::Logger::writeToLog ("Went back to the last save: " + juce::String (n) + " windows put back" + (takesSinceSave > 0 ? ", the takes recorded since kept" : juce::String()));
    project.sendChangeMessage();
    return ok;
}

bool AppContext::askBeforeLeaving (const juce::String& title, std::function<void()> again)
{
    if (project.projectFile == juce::File() || ! project.dirty.load() || leaveDecision != 0) return true;
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle (title)
                                      .withMessage ("Do you want to save \"" + project.name + "\" first?\n\n\"Don't save\" lets go of everything since your last save (new recordings are always kept).")
                                      .withButton ("Save").withButton ("Don't save").withButton ("Cancel"),
                                  [this, again, alive = saverAlive] (int r)
                                  {
                                      if (! *alive || (r != 1 && r != 2)) return;
                                      leaveDecision = r; again(); leaveDecision = 0;
                                  });
    return false;
}

bool AppContext::revertWindow (const juce::Uuid& id)
{
    const bool isMixer = project.mixerById (id) != nullptr;
    const double sr = engine.getSampleRate() > 0.0 ? engine.getSampleRate() : 48000.0;      // (as pasteMix: the engine's rate and blocks)
    if (! project.revertWindowToKept (id, engine.isRecording() ? engine.currentTakeId() : juce::Uuid::null(), sr, engine.getMaxBlock())) return false;
    if (isMixer) project.structure.sendChangeMessage();                                 // (strips redraw with the values that came back)
    return true;
}

void AppContext::waitForSaves()
{
    if (saver == nullptr) return;
    if (saver->isBusy())
    {
        BusyLabel busy ("waiting for the automatic save to be written");
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        for (int waited = 10; ! saver->waitUntilIdle (10000); waited += 10)       // (as long as it takes, as a save written here would: never two writes of the same files at once)
            juce::Logger::writeToLog ("Still waiting for the automatic save to be written (" + juce::String (waited) + " s): the drive is not answering");
        const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
        if (ms > 100.0) juce::Logger::writeToLog ("Waited " + juce::String (juce::roundToInt (ms)) + " ms for the automatic save to be written");
    }
    saver->drain();
}

void AppContext::deleteOnceSaved (const std::vector<juce::File>& files)
{
    if (project.projectFile == juce::File()) { for (auto& f : files) f.deleteFile(); return; }      // (no project file: nothing on the disk names them)
    onceSaved.add (files);
}

bool AppContext::projectNamesFile (const juce::File& f) const
{
    auto inEdit = [&f] (const EditDef& e)
    {
        for (auto* list : { &e.regions, &e.overdubs }) for (auto& r : *list) for (auto& rf : r.files) if (rf.file == f) return true;
        return false;
    };
    for (auto& e : project.edits)
    {
        if (inEdit (*e)) return true;
        for (auto& v : e->versions) if (v.edit != nullptr && inEdit (*v.edit)) return true;
    }
    for (auto& w : project.takeWindows) for (auto& g : w->groups) for (auto& tf : g.files) if (tf.file == f) return true;
    return false;
}

void AppContext::savedWithout (int snapshot)
{
    // (a file that is in the project again - nothing does that today - is no longer this list's to delete)
    for (auto& f : onceSaved.saved (snapshot)) if (! projectNamesFile (f)) f.deleteFile();
}

void AppContext::savedInBackground (BackgroundSaver::Result& r, int generation, int snapshot)
{
    if (generation != saveGeneration || r.job == nullptr) return;          // (another project since: not this one's)
    if (quickSaveWanted)                                                    // a save was asked for while this one was being written: now it can be
    {
        quickSaveWanted = false;
        juce::MessageManager::callAsync ([this, alive = saverAlive] { if (*alive && ! closingProgram && project.backupDirty.load()) saveNow (true); });
    }
    if (r.job->backup)                                                      // 3.91.0: a backup save - nothing of the project's own files changed
    {
        if (r.ok) return;
        project.saveFailed (*r.job);
        juce::Logger::writeToLog ("Automatic save (backup) failed: " + r.error);
        juce::MessageManager::callAsync ([this, alive = saverAlive, err = r.error] { if (*alive && ! closingProgram && project.backupDirty.load()) showSaveError (err, true); });
        return;
    }
    if (r.ok)
    {
        lastFailedJob.reset();
        savedWithout (snapshot);                         // 3.46.1
        if (r.job->writeMs > 2000.0)
            juce::Logger::writeToLog ("Automatic save: writing took " + juce::String (juce::roundToInt (r.job->writeMs)) + " ms (on its own thread: nothing waited for it)");
        return;
    }
    project.saveFailed (*r.job);                         // (unsaved again: the next save writes it all again)
    wholeSaveNext = wholeSaveNext || r.windowsFailed;
    juce::Logger::writeToLog ("Automatic save failed: " + r.error);
    lastFailedJob = std::move (r.job);                   // (written again when the project is closed without saving: see retryFailedSave)
    // said a moment later, and only if the project is still unsaved then (a Save that was waiting for this has written everything meanwhile)
    juce::MessageManager::callAsync ([this, alive = saverAlive, err = r.error] { if (*alive && ! closingProgram && project.dirty.load()) showSaveError (err, true); });
}

void AppContext::retryFailedSave()
{
    if (lastFailedJob == nullptr) return;
    juce::String err;
    const bool ok = Project::writeSave (*lastFailedJob, err);
    juce::Logger::writeToLog (ok ? juce::String ("The automatic save that had failed was written when closing")
                                 : "The automatic save that had failed could not be written when closing either: " + err);
    if (! ok && ! closingProgram) showError ("Could not save project", "The last automatic save could not be written:\n\n" + err);
    lastFailedJob.reset();
}

void AppContext::showSaveError (const juce::String& err, bool automatic)
{
    const auto now = juce::Time::getMillisecondCounter();
    if (automatic && lastSaveErrorMs != 0 && now - lastSaveErrorMs < 120000)     // (an automatic save that keeps failing says so every two minutes, not every time)
    {
        juce::Logger::writeToLog ("Could not save project (said less than two minutes ago, not shown again): " + err);
        return;
    }
    lastSaveErrorMs = now;
    showError ("Could not save project", err);
}

void AppContext::askIgnoreMissingAudio()
{
    if (! hasProject()) return;
    const int n = project.missingAudioCount();                             // (every file asked about: the ones the quick check trusted too)
    if (n == 0) return;
    const auto list = project.missingAudioList (12);
    juce::String text = "Fermata will stop looking for " + (n == 1 ? juce::String ("this missing file") : "these " + juce::String (n) + " missing files")
                        + " every time the project opens:\n\n";
    for (auto& l : list) text << "   " << l << "\n";
    text << "\nThe places that use them stay as they are and play silence there. Only do this for files you deleted on purpose - not for recordings that "
            "may be on a drive that is not plugged in. (To look for them again later: Project menu > Look for the ignored missing files again.)";
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle ("Ignore missing files permanently")
                                      .withMessage (text).withButton ("Confirm").withButton ("Cancel"),
                                  [this] (int r)
                                  {
                                      if (r != 1 || ! hasProject()) return;
                                      const int added = project.ignoreMissingAudio();
                                      juce::Logger::writeToLog ("Missing audio files: " + juce::String (added) + " now ignored for good (" + juce::String ((int) project.ignoredMissing.size()) + " in all)");
                                      saveNow();
                                  });
}

void AppContext::askUnignoreMissingAudio()
{
    const int n = (int) project.ignoredMissing.size();
    if (! hasProject() || n == 0) return;
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle ("Ignored missing files")
                                      .withMessage (juce::String (n) + (n == 1 ? " missing audio file is" : " missing audio files are") + " being ignored. Look for "
                                                    + (n == 1 ? "it" : "them") + " again? Fermata then reports " + (n == 1 ? "it" : "them")
                                                    + " when the project opens and in Find missing audio files, as before.")
                                      .withButton ("Look for them again").withButton ("Cancel"),
                                  [this] (int r)
                                  {
                                      if (r != 1 || ! hasProject()) return;
                                      project.ignoredMissing.clear();
                                      project.markDirty();
                                      juce::Logger::writeToLog ("Missing audio files: no longer ignored");
                                      saveNow();
                                  });
}

void AppContext::anchorEdits (bool always)
{
    if (! always)
    {
        if (juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown() || isPlaying()) return;
        if (auto* mcm = juce::ModalComponentManager::getInstanceWithoutCreating(); mcm != nullptr && mcm->getNumModalComponents() > 0) return;
    }
    bool moved = false;
    for (auto& e : project.edits)
    {
        if (! always && windowIsOpen && windowIsOpen ("trim:" + e->id.toString())) continue;
        if (e->anchorStart()) moved = true;
    }
    if (moved) project.changed();
}

void AppContext::undoStepNow (bool anchor)
{
    if (undoHold > 0) return;
    if (anchor) anchorEdits (true);
    project.undoTick (engine.isRecording(), true);
}

void AppContext::afterProjectReplaced()
{
    ++saveGeneration;                                  // (what a save handed over before this did is not this project's)
    refreshAnyWaveColour();                            // (4.2.23: which windows show colours is the project's)
    takeMatch.projectReplaced();                       // (the takes' fingerprints were the old project's; the new one's are found by its sweep)
    musicFind.projectReplaced();                       // (4.2.0)
    usedParts.projectReplaced();                       // (4.2.9)
    takeSearches.clear(); ++takeSearchGen;             // (4.2.7: the old project's searches for other versions)
    waveColors.clear();                                // (3.18.2: and so were the waveform colours - they were kept for the whole run)
    tuningStore.setFolder (project.projectFile == juce::File() ? juce::File() : project.projectFolder().getChildFile ("Analysis"));     // 3.63.0
    {
        tuning::Settings ts;                           // 3.63.0: the project's own tuning settings (Analysis/Tuning.settings)
        const auto f = project.projectFile == juce::File() ? juce::File() : project.projectFolder().getChildFile ("Analysis").getChildFile ("Tuning.settings");
        if (f.existsAsFile())
        {
            const auto v = juce::JSON::parse (f.loadFileAsString());
            ts.mode = (int) v.getProperty ("mode", 0) == 1 ? tuning::Mode::absolute : tuning::Mode::relative;
            ts.aHz = juce::jlimit (300.0, 600.0, (double) v.getProperty ("a", 440.0));
            ts.scale = tuning::validScale ((int) v.getProperty ("scale", 25));      // 3.79.0 (older files: 25)
            if (auto* arr = v.getProperty ("from", juce::var()).getArray()) for (auto& x : *arr) { juce::Uuid u (x.toString()); if (! u.isNull()) ts.from.push_back (u); }
        }
        tuningSet = ts;
    }
    wholeSaveNext = false; quickSaveWanted = false; lastFailedJob.reset();
    onceSaved.forget();                                // (3.46.1: what the project before did not get saved without stays on the disk - its file may name it)
    fixUndo = nullptr; fixUndoLabel.clear(); fixUndoHash = 0;      // (the last fix was in the project that was open before: 3.1.4)
    lastAutosaveMs = juce::Time::getMillisecondCounter();
    openStep ("take matching told of the new project");
    syncWithDevice();
    openStep ("the project's inputs and outputs matched to the audio device");
    engine.rebuildPlan();
    openStep ("the audio engine's plan rebuilt");
    matchEngineRate();                                 // 3.8.0: the engine at this project's rate (the converter on or off for this device)
    openStep ("the engine's sample rate matched");
    freeRetiredMixersSoon();                           // the mixers (and plug-ins) of the project that was open before
    recordTarget = project.takeWindows.empty() ? juce::Uuid::null() : project.takeWindows.front()->id;
    if (project.preampDevices.empty())                 // a new project: use the devices of the rig, as last set up
    {
        auto v = juce::JSON::parse (props.getUserSettings()->getValue ("preampDevices"));
        if (auto* a = v.getArray())
            for (auto& d : *a) project.preampDevices.push_back (PreampDeviceCfg::fromVar (d));
    }
    anchorEdits (true);                                // 3.16.0: every edit begins at 0:00 (or its lead-in) before the undo history starts
    openStep ("edits anchored at 0:00");
    project.undoReset();
    project.keepAllWindows();                          // 3.19.0: what was loaded is what the person has kept of every window
    openStep ("undo history started");
    rebuildPreampDriver();
    openStep ("preamp connections restarted");
    refreshPreampsFromAneman();
    openStep ("ANEMAN asked about the preamps (in the background)");
    preampChecked = false; preampAsking = false; preampWaitTicks = 0; haveWrittenPreamps = false;     // compare with the stored state once the devices have answered
    if (closeWindowByKey) { closeWindowByKey ("pitchpipe"); closeWindowByKey ("click"); }   // (their settings are the project's: they showed the old project's while the new one's sounded)
    if (refreshTitles) refreshTitles();
    openStep ("windows told of the new project");
}

juce::File AppContext::preampMemoryFile() const
{
    if (project.projectFile == juce::File()) return {};
    return project.projectFile.getSiblingFile (project.projectFile.getFileNameWithoutExtension() + " - preamp memory.json");
}

void AppContext::preampMemoryTick()
{
    auto* d = dynamic_cast<RavennaPreampDriver*> (project.preampDriver.get());
    const auto file = preampMemoryFile();
    if (d == nullptr || file == juce::File() || preampAsking) return;

    if (! preampChecked)
    {
        // wait (up to about 12 s) for the devices to be read before comparing
        bool all = true;
        for (auto& inf : d->info()) all = all && inf.connected;
        if (! all && ++preampWaitTicks < 12) return;
        preampChecked = true;
        PreampMemory stored;
        if (PreampMemory::load (file, stored) && ! stored.inputs.empty())
        {
            std::vector<int> differing;
            for (auto& [i, s] : stored.inputs) { PreampSettings cur; if (d->read (i, cur) && ! PreampMemory::same (cur, s)) differing.push_back (i); }
            if (! differing.empty()) { askRestorePreamps (stored, differing); return; }
        }
    }

    // the current full state of every preamp the devices can report (an input that cannot be read keeps its old entry)
    PreampMemory now = haveWrittenPreamps ? lastWrittenPreamps : PreampMemory();
    if (! haveWrittenPreamps) PreampMemory::load (file, now);
    bool any = false;
    for (int i = 0; i < (int) project.inputs.size(); ++i) { PreampSettings s; if (d->read (i, s)) { now.inputs[i] = s; any = true; } }
    if (! any) return;
    bool changed = ! haveWrittenPreamps || now.inputs.size() != lastWrittenPreamps.inputs.size() || ! file.existsAsFile();
    if (! changed) for (auto& [i, s] : now.inputs) { auto it = lastWrittenPreamps.inputs.find (i); if (it == lastWrittenPreamps.inputs.end() || ! PreampMemory::same (it->second, s)) { changed = true; break; } }
    if (changed && now.save (file)) { lastWrittenPreamps = now; haveWrittenPreamps = true; }
    else if (! changed) { lastWrittenPreamps = now; haveWrittenPreamps = true; }
}

void AppContext::askRestorePreamps (const PreampMemory& stored, const std::vector<int>& differing)
{
    preampAsking = true;                                   // nothing is written until the choice has been made, so the stored state is not lost
    auto* w = new juce::AlertWindow ("Preamp settings",
                                     "Keep preamp settings or load stored preamp settings from last time this project was used?\n\n(" + juce::String ((int) differing.size())
                                         + (differing.size() == 1 ? " input differs.)" : " inputs differ.)"),
                                     juce::MessageBoxIconType::QuestionIcon, place::anchor());
    w->addComboBox ("choice", { "Keep the preamp settings as they are now", "Load the stored preamp settings from last time this project was used" });
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton ("Close (keep as they are)", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<juce::AlertWindow> safe (w);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, safe, stored, differing] (int result)
    {
        const bool load = result == 1 && safe != nullptr && safe->getComboBoxComponent ("choice") != nullptr && safe->getComboBoxComponent ("choice")->getSelectedItemIndex() == 1;
        if (load)
            for (int i : differing) { auto it = stored.inputs.find (i); if (it != stored.inputs.end()) project.setPreamp (i, it->second); }
        preampAsking = false; haveWrittenPreamps = false;
    }), true);
}

void AppContext::rebuildPreampDriver()
{
    project.preampDriver = std::make_shared<NullPreampDriver>();      // stops the old connections first
    if (project.preampDevices.empty()) return;
    auto d = std::make_shared<RavennaPreampDriver> (project.preampDevices);
    d->onHardware = [this] (int input, const PreampSettings& s) { project.adoptPreamp (input, s); };
    project.preampDriver = d;
}

void AppContext::setPreampDevices (const std::vector<PreampDeviceCfg>& devs, bool chosenByUser)
{
    project.preampDevices = devs;
    juce::Array<juce::var> arr;
    for (auto& d : devs)
    {
        arr.add (d.toVar());
    }
    props.getUserSettings()->setValue ("preampDevices", juce::JSON::toString (juce::var (arr), true));
    props.saveIfNeeded();
    project.changed();
    rebuildPreampDriver();
    if (chosenByUser) preampChecked = true;                // the devices were just chosen by the user: nothing to compare with
}

void AppContext::refreshPreampsFromAneman()
{
    auto alive = anemanAlive;
    const auto preferred = props.getUserSettings()->getValue ("anemanHost");
    juce::Thread::launch ([this, alive, preferred]
    {
        auto plan = fetchAnemanPlan (preferred);
        if (! plan.ok) return;
        juce::MessageManager::callAsync ([this, alive, plan]
        {
            if (! *alive) return;
            props.getUserSettings()->setValue ("anemanHost", plan.source); props.saveIfNeeded();
            if (plan.devices != project.preampDevices) setPreampDevices (plan.devices, false);
        });
    });
}

juce::String AppContext::newProjectProblem (const juce::File& file)
{
    // 3.46.1: never over a project that is already there. The file chooser's own "replace it?" question looks at the name typed, not at the project
    // file inside the folder that is made for it - so a second project of the same name in the same place ("New project" accepted twice) quietly
    // put an empty project in place of the first one's project file, and the save after that did the same to its .bak.
    for (const auto& f : { file, file.withFileExtension ("fermata"), file.withFileExtension ("takedaw") })
        if (f.existsAsFile() || filesync::backupOf (f).existsAsFile())
            return "There is already a project called \"" + f.getFileNameWithoutExtension() + "\" there (" + f.getFullPathName() + ").\n\n"
                   "Give the new project another name, or put it in another place - or use Open project to open the one that is there. Nothing was changed.";
    return {};
}

bool AppContext::newProject (const juce::File& file, double rate)
{
    if (engine.isRecording()) { showError ("Recording", "Stop recording first."); return false; }
    if (saveHold > 0) { showError ("A fix is being tried out", "A ReTouch or Pitch window is still trying something out. Write it back or close it first."); return false; }   // (3.27.1: a preview must not be saved as the project)
    if (const auto problem = newProjectProblem (file); problem.isNotEmpty()) { showError ("New project", problem); return false; }
    if (! askBeforeLeaving ("New project", [this, file, rate] { newProject (file, rate); })) return false;     // (3.91.0: the open project is no longer saved without asking)
    stopPlayback();
    endVersionViews();                               // (3.54.0: the old project is saved with its working mixers)
    engine.auxSounds().click.setRunning (false); engine.auxSounds().pipe.allOff();     // (the click and the pitch pipe belong to the old project's outputs)
    plugins.closeAllEditors();                       // (the old project's plug-ins go with it)
    // the project that is open is saved first; if that fails nothing is changed (its unsaved changes would be lost with it: the person saves it
    // elsewhere, frees the drive, or closes it without saving first)
    if (leaveDecision == 2) goBackToLastSave();      // (3.91.0: "Don't save" was answered)
    else if (juce::String serr; ! saveNow (false, &serr)) { showError ("New project", "The project that is open could not be saved first, so nothing was changed.\n\n" + serr); return false; }
    takesSinceSave = 0;
    settleTempoMaps();                               // (4.0.0)
    auto insertFactory = project.insertFactory;
    project.createDefaultDesign();
    project.addDefaultMainBus();                     // an Ext Bus "Main" on outputs 1-2, so a new project is heard at once
    project.name = file.getFileNameWithoutExtension();
    project.projectFile = file;
    project.sampleRate = rate > 0.0 ? rate : 0.0;    // (3.9.0: chosen on purpose in the sample-rate box; 0 = asked for before the first take)
    juce::String err;
    if (! project.save (err))
    {
        // 3.46.1: back to the start panel. (It used to stay as an empty project that pointed at the file that could not be made: every automatic save
        // failed from then on, and a take would have been recorded into a folder that is not there.) The project that was open was saved above.
        juce::Logger::writeToLog ("New project: " + file.getFullPathName() + " could not be made: " + err);
        showError ("Could not create project", err + "\n\nNo project is open now: choose New project again (another place, or another drive), or Open project.");
        startBlankProject();
        return false;
    }
    project.createFolders();                         // Recorded Media, _Bounced Media, _Bounced Media/Mastered Audio
    afterProjectReplaced();
    props.getUserSettings()->setValue ("lastProject", file.getFullPathName());
    juce::Logger::writeToLog ("New project " + file.getFullPathName() + (rate > 0.0 ? " at " + juce::String (rate, 0) + " Hz" : juce::String (", sample rate not chosen yet")));
    juce::MessageManager::callAsync ([this] { offerDeviceRate(); });      // (the device at another rate: switch it?)
    return true;
}

bool AppContext::openBackupProject (const juce::File& bak)
{
    if (engine.isRecording()) { showError ("Recording", "Stop recording first."); return false; }
    const auto target = filesync::projectFileForBackup (bak);                            // Name.fermata.bak (or a "(replaced ...)" copy) -> Name.fermata
    if (target == juce::File()) { showError ("Open", bak.getFileName() + " is not the backup of a project file (that would be called Name.fermata.bak)."); return false; }
    const auto bakText = bak.loadFileAsString();                                         // (read first: saving the open project below may rewrite this very file)
    juce::var v;
    if (juce::JSON::parse (bakText, v).failed() || v.getDynamicObject() == nullptr) { showError ("Open", bak.getFileName() + " could not be read as a Fermata project, so nothing was changed."); return false; }
    stopPlayback();
    endVersionViews();
    if (hasProject())                              // the open project is saved first; if that fails nothing is touched (its unsaved changes would be lost)
    {
        juce::String serr;
        if (! project.save (serr)) { showError ("Open", "The project that is open could not be saved first, so nothing was changed.\n\n" + serr); return false; }
    }
    // the take windows, edits and mixers have files of their own, which are not put back: the lists of them stay as they are now
    const auto text = target.existsAsFile() ? Project::backupWithCurrentWindows (bakText, target.loadFileAsString()) : bakText;
    juce::String err; juce::File aside;
    if (! filesync::restoreBackupText (target, text, juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H.%M.%S"), aside, err)) { showError ("Open", err); return false; }
    project.projectFile = juce::File();            // (saved above: opening must not save it again, over the file just put back)
    juce::Logger::writeToLog ("Opened the save before: " + bak.getFullPathName() + " put back as " + target.getFullPathName()
                              + (aside != juce::File() ? "; the file it replaced is kept as " + aside.getFileName() : juce::String()));
    return openProject (target);
}

void AppContext::offerNewerBackup (const juce::String& couldNot)
{
    if (project.projectFile == juce::File() || ! project.backupIsNewer()) { backupQuestionOpen = false; return; }
    const auto file = project.projectFile;
    const auto when = project.backupProjectFile().getLastModificationTime(), saved = file.getLastModificationTime();
    juce::Logger::writeToLog ("Opening: an automatic backup newer than the project was found (" + when.toString (true, true) + "; the project was saved " + saved.toString (true, true) + ")");
    // 4.0.0 (asked for on 5 December 2026): when takes were recorded after the last save, keeping the last save comes in two kinds - the new
    // recordings placed in their take windows, or left on the disk only
    const int newTakes = project.takesOnlyInBackup();
    juce::Logger::writeToLog ("Opening: the backup has " + juce::String (newTakes) + " take(s) recorded after the last save");
    backupQuestionFor = project.projectFile; backupQuestionOpen = true; backupHoldLogged = false;
    auto box = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle ("A newer automatic backup");
    // 4.2.33: when "Open the backup" could not be done (a file of the backup that cannot be read just now, a drive that refuses the writing),
    // the question is asked again with the reason at its head - the error used to be shown and the question was
    // over, and the next automatic save, a minute later, cleared the backup that had just been asked for.
    const juce::String head = (couldNot.isNotEmpty() ? "THE BACKUP COULD NOT BE PUT IN PLACE:\n" + couldNot + "\n\nYou can try again, or keep your last save.\n\n" : juce::String())
                              + "Fermata was not closed properly last time, or was ended before this project was saved.\n\n"
                              "Your last save: " + saved.toString (true, true, false) + "\nThe automatic backup: " + when.toString (true, true, false) + "\n\n";
    if (newTakes > 0)
        box = box.withMessage (head + juce::String (newTakes) + (newTakes == 1 ? " take was" : " takes were") + " recorded after your last save. Nothing recorded is lost: the audio is on the disk.\n\n"
                               "Open the backup: everything as it was at the backup, edits and mixers too (the files it replaces are kept beside them as .bak).\n\n"
                               "Last save + new recordings: your edits and mixers as you last saved them, and the new recordings placed in the take windows they were recorded in.\n\n"
                               "Last save, recordings on disk only: the project exactly as you last saved it. The new recordings stay in the project's audio folder and are not in any take window.")
                 .withButton ("Open the backup").withButton ("Last save + new recordings").withButton ("Last save, recordings on disk only");
    else
        box = box.withMessage (head + "The backup has everything up to that moment. Opening it puts it in place of your last save (the files it replaces are kept beside them as .bak).")
                 .withButton ("Open the backup").withButton ("Keep my last save");
    juce::AlertWindow::showAsync (box,
                                  [this, file, newTakes, alive = saverAlive] (int r)
                                  {
                                      if (! *alive) return;
                                      backupQuestionOpen = false;
                                      if (project.projectFile != file) return;
                                      // (buttons answer 1, 2, ... and the last one 0; Escape is 0 too: the choice that changes least)
                                      if (r == 1)
                                      {
                                          waitForSaves();
                                          juce::String err;
                                          if (! Project::putBackupInPlace (file, err))
                                          {
                                              juce::Logger::writeToLog ("The newer backup could not be put in place (asked again): " + err);
                                              backupQuestionFor = file; backupQuestionOpen = true;       // (no automatic save in between: it would clear the backup)
                                              juce::MessageManager::callAsync ([this, file, err, alive] { if (*alive && project.projectFile == file) offerNewerBackup (err); });
                                              return;
                                          }
                                          juce::Logger::writeToLog ("The newer backup was put in place of the project and is opened");
                                          project.dirty = false; project.backupDirty = false;
                                          openProject (file);
                                          return;
                                      }
                                      if (newTakes <= 0) { project.forgetBackup(); juce::Logger::writeToLog ("The newer backup was not opened (the last save is kept)"); return; }
                                      const bool place = r == 2;
                                      const auto got = project.adoptBackupTakes (place);
                                      juce::Logger::writeToLog (juce::String (place ? "Last save kept, new recordings placed in their take windows: " : "Last save kept, new recordings left on the disk only: ")
                                                                + juce::String (got.takes) + " take(s) - " + got.names.joinIntoString ("; ")
                                                                + (place ? " (" + juce::String (got.newWindows) + " take window(s) made again, " + juce::String (got.strangeTracks) + " take(s) with a track the project does not have)"
                                                                         : " (" + juce::String (got.mended) + " cut off by the stop and put right)"));
                                      if (! place) { project.forgetBackup(); setNotice (juce::String (got.takes) + (got.takes == 1 ? " new recording was" : " new recordings were") + " left on the disk only (the log names them)."); return; }
                                      const auto mended = project.repairInterruptedRecordings();
                                      juce::String err;
                                      const bool ok = saveNow (false, &err, true);          // (a recording is always kept: the project is saved with the takes; saveNow lets go of the backup)
                                      project.sendChangeMessage();
                                      juce::String text = juce::String (got.takes) + (got.takes == 1 ? " new recording is" : " new recordings are") + " back in "
                                                          + (got.takes == 1 ? "its take window" : "their take windows") + ":\n\n" + got.names.joinIntoString ("\n");
                                      if (mended.size() > 0) text << "\n\nCut off when Fermata stopped, and put right:\n" << mended.joinIntoString ("\n");
                                      if (got.newWindows > 0) text << "\n\n" << got.newWindows << (got.newWindows == 1 ? " take window was" : " take windows were") << " made after your last save, and made again for these takes.";
                                      if (got.strangeTracks > 0) text << "\n\n" << got.strangeTracks << (got.strangeTracks == 1 ? " take was" : " takes were") << " recorded on a track that was added after your last save; that track's audio is on the disk but has no row.";
                                      if (! ok) text << "\n\nThe project could not be saved just now: " << err;
                                      juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::InfoIcon).withTitle ("New recordings").withMessage (text).withButton ("OK"), nullptr);
                                  });
}

/** 4.1.0 (6 December 2026: the bounce folder is "_Bounced Media", "so that it sits at the top of the list in file explorer"; for the projects there
    already: "B" - fermata asks, once, when such a project is opened, and renames the folder). Asked BEFORE the project is read, so that no file in the
    folder is open here. True: nothing to ask (or it has been answered), carry on opening. False: asked - the open is started again by the answer. */
bool AppContext::askBouncedName (const juce::File& file)
{
    const auto folder = file.getParentDirectory();
    const auto path = file.getFullPathName();
    auto* st = props.getUserSettings();
    if (bouncedAnsweredFor == path || ! file.existsAsFile() || ! Project::hasOldBouncedFolder (folder)) return true;
    if (st != nullptr && st->getBoolValue ("keepBouncedName|" + path)) return true;
    if (project.projectFile == file) return true;                         // (it is the project that is open: its files are in use - asked when it is next opened)
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle ("Bounce folder")
                                      .withMessage ("fermata's bounce folder is now called \"_Bounced Media\", so that it is at the top of the project's folder in File Explorer.\n\n"
                                                    "This project has the folder under its old name, \"Bounced Media\". Rename it?\n\n"
                                                    "Everything in it stays in it, and whatever in the project points into it is changed to match.")
                                      .withButton ("Rename it").withButton ("Keep the old name").withButton ("Ask me next time"),
                                  [this, file, folder, path, alive = saverAlive] (int r)
                                  {
                                      if (! *alive) return;
                                      bouncedAnsweredFor = path;
                                      if (r == 1)
                                      {
                                          juce::String err;
                                          if (Project::renameOldBouncedFolder (folder, err)) bouncedRenamedFor = path;
                                          else showError ("Bounce folder", "The folder could not be renamed, so it keeps its old name for now (fermata will ask again next time).\n\n" + err);
                                      }
                                      else if (r == 2) { if (auto* s2 = props.getUserSettings()) s2->setValue ("keepBouncedName|" + path, true); }
                                      openProject (file);
                                  });
    return false;
}

bool AppContext::openProject (const juce::File& file)
{
    if (engine.isRecording()) { showError ("Recording", "Stop recording first."); return false; }
    if (! askBouncedName (file)) return false;       // (4.1.0: "Bounced Media" -> "_Bounced Media", asked before anything of the project is read)
    if (! askBeforeLeaving ("Open project", [this, file] { openProject (file); })) return false;     // (3.91.0: the open project is no longer saved without asking)
    if (saveHold > 0) { showError ("A fix is being tried out", "A ReTouch or Pitch window is still trying something out. Write it back or close it first."); return false; }   // (3.27.1: a preview must not be saved as the project)
    // The "please wait" window: up at once, told what is being read as it goes, and closed only after the windows have caught up with the new project.
    busy::begin ("Opening project", file.getFileNameWithoutExtension());
    struct Closer { ~Closer() { busy::endAfterPendingMessages(); } } closer;
    stopPlayback();
    endVersionViews();                               // (3.54.0: the old project is saved with its working mixers)
    plugins.closeAllEditors();                       // (the old project's plug-ins go with it)
    if (project.projectFile != juce::File()) busy::step ("Saving " + project.name + " first");
    // (as in newProject: a project that cannot be saved stays open, nothing is changed)
    if (leaveDecision == 2) goBackToLastSave();      // (3.91.0: "Don't save" was answered)
    else if (juce::String serr; ! saveNow (false, &serr)) { showError ("Open project", "The project that is open could not be saved first, so nothing was changed.\n\n" + serr); return false; }
    takesSinceSave = 0;
    settleTempoMaps();                               // (4.0.0)
    juce::String err;
    // While the project is read: say which window is being read, and which plug-in is being loaded (a plug-in can take a few seconds to start).
    const auto realFactory = project.insertFactory;
    struct Restore
    {
        Project& p; InsertFactory f;
        ~Restore() { p.insertFactory = f; p.loadProgress = nullptr; }
    } restore { project, realFactory };
    project.loadProgress = [] (const juce::String& what, double progress) { busy::step (what, progress); };
    auto notStarted = std::make_shared<juce::StringArray>();         // the plug-ins that could not be started, with the reason: told once the project is open
    if (realFactory)
    {
        auto count = std::make_shared<int> (0);
        project.insertFactory = [this, realFactory, count, notStarted] (const juce::String& desc, const juce::String& state) -> std::unique_ptr<InsertProcessor>
        {
            juce::String nm, pluginFile;
            if (auto xml = juce::XmlDocument::parse (desc)) { nm = xml->getStringAttribute ("name"); pluginFile = xml->getStringAttribute ("file"); }
            if (pluginFile.isNotEmpty() && plugins.isIgnored (pluginFile))          // on the list of ignored plug-ins: not loaded (the slot keeps it, with its settings)
            {
                juce::Logger::writeToLog ("Plug-in not loaded: " + (nm.isNotEmpty() ? nm : pluginFile) + " is on the list of ignored plug-ins (Audio settings > Plug-ins...)");
                return nullptr;
            }
            busy::step ("Starting plug-in " + juce::String (++*count) + (nm.isNotEmpty() ? ":  " + nm : juce::String()), -1.0);
            auto p = realFactory (desc, state);
            if (p == nullptr) notStarted->add ((nm.isNotEmpty() ? nm : juce::String ("A plug-in")) + ":  " + plugins.lastFactoryError);
            return p;
        };
    }
    const auto tOpen0 = juce::Time::getMillisecondCounterHiRes();
    StepTimer steps ("Opening");                      // 3.17.0: each step into the log with its time, so a stuck open shows where it stopped
    openSteps = &steps;
    struct ClearSteps { AppContext& a; ~ClearSteps() { a.openSteps = nullptr; } } clearSteps { *this };
    bouncedAnsweredFor.clear();                      // (4.1.0: the question about the bounce folder's name has had its answer for this opening)
    backupQuestionOpen = false;
    if (! project.load (file, err)) { showError ("Could not open project", err); return false; }
    // 4.2.33: from this moment - not from the moment the question is drawn, a little later - no automatic save may touch the backup folder if it
    // holds a backup newer than the project (see saveNow). Reading the project can itself mark it as changed (a take that was still being
    // recorded when the program stopped gets its markers back: exactly the case in which there is a newer backup).
    backupQuestionFor = project.projectFile; backupQuestionOpen = project.backupIsNewer(); backupHoldLogged = false;
    const auto tRead = juce::Time::getMillisecondCounterHiRes();
    openStep ("project files read and set up (tracks, mixers, plug-ins)");
    project.insertFactory = realFactory;
    project.createFolders();
    openStep ("project folders made sure of");
    if (! project.loadNotes.isEmpty())
    {
        juce::String text = "Not everything could be read as it was saved. Nothing was deleted. Where a file is missing, put it back in the project folder and open the project again; where a .bak was used, the file had gone wrong and the save before it was taken instead.\n\n";
        for (auto& l : project.loadNotes) text << "   " << l << "\n";
        juce::MessageManager::callAsync ([text] { juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon).withTitle ("Project files").withMessage (text).withButton ("OK"), nullptr); });
    }
    if (! notStarted->isEmpty())                       // (said once, after the windows are up; the ignored ones are not in this list - they were chosen)
    {
        juce::String text = juce::String (notStarted->size()) + (notStarted->size() == 1 ? " plug-in could not be started" : " plug-ins could not be started")
                            + ", so the mix plays without " + (notStarted->size() == 1 ? "it" : "them") + " for now:\n\n";
        for (auto& l : *notStarted) text << "   " << l << "\n";
        text << "\nThe slots keep " << (notStarted->size() == 1 ? "it" : "them") << " with all the settings (shown as \"not loaded\"): they are saved with the project as before and come back "
                "the next time the project opens with the plug-in working. Choosing another plug-in for such a slot replaces it. The log has the details.";
        juce::MessageManager::callAsync ([text] { juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon).withTitle ("Plug-ins").withMessage (text).withButton ("OK"), nullptr); });
    }
    openStep ("messages about unread files and plug-ins prepared");
    project.slowTakeLog = [this] (const juce::String& what) { openStep (what); };     // (a take that takes long to check is named)
    restoreStashedMixers();                                          // 3.54.0: a mixer left with an older version's settings
    if (const int rows = fixtools::giveEditRows (project); rows > 0)  // 3.63.0: a track an edit plays always has a row there
        openStep (juce::String (rows) + " track row(s) given back to edits that played them without one");
    const auto mended = project.repairInterruptedRecordings();      // the program or the computer stopped while recording: keep everything that was recorded
    project.slowTakeLog = nullptr;
    const auto tChecked = juce::Time::getMillisecondCounterHiRes();
    openStep ("recordings checked (" + juce::String (mended.size()) + " put right)");
    busy::step ("Getting the audio ready", -1.0);
    if (mended.size() > 0)
    {
        saveNow();
        juce::String text = "The program stopped while this project was recording, but nothing recorded was lost. The recordings were put right and are in the project:\n\n";
        for (auto& l : mended) text << "   " << l << "\n";
        juce::MessageManager::callAsync ([text] { juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::InfoIcon).withTitle ("Recording recovered").withMessage (text).withButton ("OK"), nullptr); });
    }
    afterProjectReplaced();
    busy::step ("Checking for missing audio files", -1.0);
    const int missingNow = project.missingAudioCount (true);       // (quick: the takes found whole last time are not asked about again)
    openStep ("missing audio files looked for (" + juce::String (missingNow) + " missing)");
    if (const int missing = missingNow; missing > 0)
    {
        const auto list = project.missingAudioList (12, true);
        juce::String text = juce::String (missing) + (missing == 1 ? " audio file used by this project could not be found" : " audio files used by this project could not be found") + ":\n\n";
        for (auto& l : list) text << "   " << l << "\n";
        text << "\nPoint Fermata at the folder that holds them? It looks in that folder and all the folders inside it, by name; a file that was renamed is taken when "
                "its length, sample rate, bit depth and channels say it is the one. (Later: Takes or Edits menu > Find missing audio files...)";
        juce::Logger::writeToLog ("Missing audio files: " + juce::String (missing) + " - " + list.joinIntoString (" | "));
        juce::MessageManager::callAsync ([this, text]
        {
            juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon).withTitle ("Audio files missing").withMessage (text)
                                              .withButton ("Find the audio files...").withButton ("Ignore missing files permanently").withButton ("Later"),
                                          [this] (int r)
                                          {
                                              if (r == 1 && findMissingAudio) findMissingAudio();
                                              else if (r == 2) askIgnoreMissingAudio();
                                          });
        });
    }
    const auto tReady = juce::Time::getMillisecondCounterHiRes();
    {   // how long opening took, by stage (the log line to look at when a big project is slow to open)
        size_t takes = 0; for (auto& w : project.takeWindows) takes += w->groups.size();
        juce::Logger::writeToLog ("Opened " + project.name + " in " + juce::String (juce::roundToInt (tReady - tOpen0)) + " ms: files read " + juce::String (juce::roundToInt (tRead - tOpen0))
                                  + " ms, recordings checked " + juce::String (juce::roundToInt (tChecked - tRead)) + " ms, audio and undo ready " + juce::String (juce::roundToInt (tReady - tChecked))
                                  + " ms (" + juce::String ((int) project.takeWindows.size()) + " take windows, " + juce::String ((int) takes) + " takes, " + juce::String ((int) project.edits.size()) + " edits)");
    }
    steps.end ("finished");
    props.getUserSettings()->setValue ("lastProject", file.getFullPathName());
    // 3.9.0: a project from before 3.9.0 with no takes has no rate yet: asked for (it can wait: Record asks again). Otherwise the device is offered the
    // project's rate when it runs at another.
    if (bouncedRenamedFor == file.getFullPathName())      // 4.1.0: the folder has just been renamed - the paths that pointed into it are written anew
    {
        bouncedRenamedFor.clear();
        const auto oldPath = project.projectFolder().getChildFile ("Bounced Media").getFullPathName();
        if (auto* st = props.getUserSettings())           // (the folders remembered for this project: the Bounce window's, the video export's ...)
        {
            const auto all = st->getAllProperties();
            for (auto& k : all.getAllKeys())
                if (const auto v = all[k]; v.startsWithIgnoreCase (oldPath)) if (const auto now = project.mapOldBouncedPath (v); now != v) st->setValue (k, now);
        }
        project.markDirty();
        juce::String serr;
        if (! saveNow (false, &serr)) juce::Logger::writeToLog ("The project could not be saved after its bounce folder was renamed: " + serr);
        juce::Logger::writeToLog ("\"Bounced Media\" renamed to \"_Bounced Media\" for " + project.name);
        setNotice ("This project's bounce folder is now \"_Bounced Media\": it is at the top of the project's folder in File Explorer.");
    }
    juce::MessageManager::callAsync ([this]
    {
        if (! hasProject()) { backupQuestionOpen = false; return; }
        offerNewerBackup();                              // (3.91.0)
        if (project.audioRate() <= 0.0) askProjectRate ("This project has no sample rate yet. Choose the rate its takes will be recorded at.");
        else offerDeviceRate();
    });
    return true;
}

void AppContext::deleteWindowAndFile (bool isEdit, const juce::Uuid& id)
{
    if (engine.isRecording()) { showError ("Recording", "Stop recording first."); return; }
    stopPlayback();
    if (closeWindowByKey)
    {
        const auto key = id.toString();
        if (isEdit) { closeWindowByKey ("edit:" + key); closeWindowByKey ("trim:" + key); closeWindowByKey ("bounce:" + key); }
        else        { closeWindowByKey ("take:" + key); closeWindowByKey ("bounce:" + key); }
    }
    juce::MessageManager::callAsync ([this, isEdit, id]                // after the windows are gone (they close in the same queue, just before this)
    {
        if (isEdit) project.deleteEditAndFile (id);
        else
        {
            project.deleteTakeWindowAndFile (id);
            if (recordTarget == id) recordTarget = project.takeWindows.empty() ? juce::Uuid::null() : project.takeWindows.front()->id;
        }
        saveNow();
    });
}

// ------------------------------------------------------------------------------------------------ 4.0.0: the tempo map click
AppContext::TempoWork& AppContext::tempoWorkFor (const juce::Uuid& id)
{
    const auto key = id.toString();
    auto it = tempoWork.find (key);
    if (it != tempoWork.end()) return it->second;
    TempoWork w;
    if (auto* tw = project.findTakeWindow (id); tw != nullptr && tw->tempoClick.mapFile.isNotEmpty() && project.projectFile != juce::File())
    {
        const auto f = project.tempoMapsFolder().getChildFile (tw->tempoClick.mapFile);
        if (TempoMapDef::load (f, w.map)) w.file = tw->tempoClick.mapFile;
        else juce::Logger::writeToLog ("Tempo map: " + f.getFullPathName() + " could not be read (a new map is shown instead)");
    }
    return tempoWork.emplace (key, std::move (w)).first->second;
}

juce::StringArray AppContext::tempoMapFiles() const
{
    juce::StringArray names;
    if (project.projectFile == juce::File()) return names;
    for (auto& f : project.tempoMapsFolder().findChildFiles (juce::File::findFiles, false, juce::String ("*") + TempoMapDef::kExtension)) names.add (f.getFileName());
    names.sortNatural();
    return names;
}

bool AppContext::saveTempoWork (const juce::Uuid& id, const juce::String& fileName, juce::String& error)
{
    if (project.projectFile == juce::File()) { error = "There is no project open."; return false; }
    auto name = juce::File::createLegalFileName (fileName.trim());
    if (name.endsWithIgnoreCase (TempoMapDef::kExtension)) name = name.dropLastCharacters ((int) std::strlen (TempoMapDef::kExtension));
    if (name.trim().isEmpty()) { error = "Give the map a name."; return false; }
    auto& w = tempoWorkFor (id);
    w.map.name = name.trim();
    const auto file = name.trim() + TempoMapDef::kExtension;
    if (! w.map.save (project.tempoMapsFolder().getChildFile (file), &error)) return false;
    w.file = file; w.dirty = false;
    if (w.backupFile.isNotEmpty()) { project.tempoMapsFolder().getChildFile (w.backupFile).deleteFile(); w.backupFile.clear(); w.backupHash = 0; }
    for (auto& kv : tempoWork) if (&kv.second != &w && kv.second.file.equalsIgnoreCase (file) && ! kv.second.dirty) kv.second.map = w.map;      // (the other take windows that use it)
    if (auto* tw = project.findTakeWindow (id); tw != nullptr && tw->tempoClick.mapFile != file) { tw->tempoClick.mapFile = file; project.markDirty(); }
    juce::Logger::writeToLog ("Tempo map saved: " + file + " (" + juce::String ((int) w.map.sections.size()) + " lines, " + juce::String (w.map.totalBars()) + " bars)");
    return true;
}

bool AppContext::loadTempoWork (const juce::Uuid& id, const juce::String& fileName)
{
    TempoWork w;
    if (fileName.isNotEmpty())
    {
        if (! TempoMapDef::load (project.tempoMapsFolder().getChildFile (fileName), w.map)) return false;
        w.file = fileName;
    }
    if (tempoClickOwner == id) stopTempoClick();
    tempoWork[id.toString()] = std::move (w);
    if (auto* tw = project.findTakeWindow (id); tw != nullptr && tw->tempoClick.mapFile != fileName)
    {
        tw->tempoClick.mapFile = fileName; tw->tempoClick.startBar = 1; tw->tempoClick.endBar = 0; project.markDirty();
    }
    return true;
}

void AppContext::applyTempoClick (const juce::Uuid& id)
{
    auto* tw = project.findTakeWindow (id);
    if (tw == nullptr || (tempoClickOwner != id && engine.auxSounds().mapClick.running())) return;
    auto& aux = engine.auxSounds(); const auto& d = tw->tempoClick;
    aux.setMapClickOutputs (d.outputs); aux.setMapClickToTalkback (d.toTalkback);
    aux.mapClick.setLevelDb (d.levelDb); aux.mapClick.setSound (d.sound); aux.mapClick.setAccent (d.accent); aux.mapClick.setQuaverTicks (d.quaverTicks); aux.mapClick.setTickDb (d.tickDb);
}

bool AppContext::startTempoClick (const juce::Uuid& id, int fromBar, int toBar, juce::String* why)
{
    auto fail = [why] (const char* t) { if (why != nullptr) *why = t; return false; };
    auto* tw = project.findTakeWindow (id);
    if (tw == nullptr || ! hasProject()) return fail ("There is no take window to play it for.");
    auto& w = tempoWorkFor (id);
    const auto& d = tw->tempoClick;
    const bool whole = fromBar <= 0;                                   // from the start bar, after the map's count-in (a stretch asked for by its bars: straight in)
    if (whole) { fromBar = d.startBar; toBar = d.endBar; }
    const double sr = engine.auxSounds().mapClick.sampleRate();
    double secs = 0.0;
    const auto beats = w.map.beats (fromBar, toBar, whole, &secs);
    if (beats.empty()) return fail ("The tempo map has no bars to play.");
    juce::int64 total = 0;
    auto list = std::make_shared<const std::vector<MapClickEvent>> (TempoMapDef::events (beats, sr, &total));
    engine.auxSounds().mapClick.stop();
    tempoClickOwner = id;
    applyTempoClick (id);
    engine.auxSounds().mapClick.start (std::move (list), total);
    int counted = 0; for (auto& b : beats) if (b.countIn) ++counted;
    juce::Logger::writeToLog ("Tempo map click: " + tw->name + ", \"" + w.map.name + "\" bars " + juce::String (beats[(size_t) juce::jmin ((int) beats.size() - 1, counted)].bar) + " to " + juce::String (beats.back().bar)
                              + (counted > 0 ? ", " + juce::String (counted) + " beats counted in" : juce::String()) + ", " + juce::String (secs, 1) + " s"
                              + (engine.isRecording() ? " (while recording)" : ""));
    if (d.outputs.empty() && ! d.toTalkback && why != nullptr) *why = "The tempo map click is running, but goes nowhere: choose its outputs in the Tempo map window.";
    return true;
}

bool AppContext::toggleTempoClick (const juce::Uuid& id, juce::String* why)
{
    if (engine.auxSounds().mapClick.running()) { const bool mine = tempoClickOwner == id; stopTempoClick(); if (mine) return true; }      // (another window's: stopped, and this one's starts)
    if (auto& w = tempoWorkFor (id); w.file.isEmpty() && ! w.dirty)                       // (the 0 key with nothing built yet: say so, instead of eight bars from nowhere)
    {
        if (why != nullptr) *why = "This take window has no tempo map yet: press its Tempo map button to build one.";
        return false;
    }
    return startTempoClick (id, 0, 0, why);
}

void AppContext::stopTempoClick() { engine.auxSounds().mapClick.stop(); }

void AppContext::saveTempoMaps (bool automatic)
{
    if (project.projectFile == juce::File()) return;
    const auto folder = project.tempoMapsFolder();
    for (auto& kv : tempoWork)
    {
        auto& w = kv.second;
        if (! w.dirty) continue;
        const juce::Uuid id (kv.first);
        auto* tw = project.findTakeWindow (id);
        if (automatic)
        {
            const auto hash = juce::JSON::toString (w.map.toVar(), true).hashCode64();
            if (hash == w.backupHash && w.backupFile.isNotEmpty()) continue;                   // (written already, and not changed since)
            const auto base = juce::File::createLegalFileName ((w.file.isNotEmpty() ? folder.getChildFile (w.file).getFileNameWithoutExtension() : tw != nullptr ? tw->name : w.map.name) + " (automatic backup)");
            auto copy = w.map; copy.name = base;
            juce::String err;
            if (copy.save (folder.getChildFile (base + TempoMapDef::kExtension), &err)) { w.backupFile = base + TempoMapDef::kExtension; w.backupHash = hash; }
            else juce::Logger::writeToLog ("Tempo map: the automatic backup of \"" + w.map.name + "\" could not be written: " + err);
        }
        else
        {
            auto name = w.file;
            if (name.isEmpty())                                                                  // never named: its take window's name (one that is free)
            {
                const auto stem = juce::File::createLegalFileName (tw != nullptr ? tw->name : w.map.name);
                name = stem;
                for (int i = 2; folder.getChildFile (name + TempoMapDef::kExtension).existsAsFile(); ++i) name = stem + " " + juce::String (i);
            }
            juce::String err;
            if (! saveTempoWork (id, name, err)) juce::Logger::writeToLog ("Tempo map: \"" + w.map.name + "\" could not be saved with the project: " + err);
        }
    }
}

void AppContext::settleTempoMaps()
{
    stopTempoClick();
    if (project.projectFile != juce::File())
        for (auto& kv : tempoWork)
        {
            auto& w = kv.second;
            if (! w.dirty) continue;
            const auto base = (w.file.isNotEmpty() ? juce::File (project.tempoMapsFolder().getChildFile (w.file)).getFileNameWithoutExtension() : w.map.name) + " (not saved)";
            auto copy = w.map; copy.name = base;
            juce::String err;
            const bool ok = copy.save (project.tempoMapsFolder().getChildFile (juce::File::createLegalFileName (base) + TempoMapDef::kExtension), &err);
            if (ok && w.backupFile.isNotEmpty()) project.tempoMapsFolder().getChildFile (w.backupFile).deleteFile();
            juce::Logger::writeToLog ("Tempo map: changes that were not saved were kept as \"" + base + "\"" + (ok ? juce::String() : " - FAILED: " + err));
        }
    tempoWork.clear(); tempoClickOwner = juce::Uuid::null();
}

bool AppContext::closeProject (bool save)
{
    if (engine.isRecording()) { showError ("Recording", "Stop recording first."); return false; }
    if (saveHold > 0) { showError ("A fix is being tried out", "A ReTouch or Pitch window is still trying something out. Write it back or close it first."); return false; }   // (3.27.1: a preview must not be saved as the project)
    stopPlayback();
    engine.auxSounds().click.setRunning (false); engine.auxSounds().pipe.allOff();
    stopTempoClick();                                // (4.0.0)
    plugins.closeAllEditors();
    if (save)                                        // "Save and close": a save that fails keeps the project open (closing would lose what it could not write)
    {
        if (juce::String serr; ! saveNow (false, &serr, true)) { showError ("Close project", "The project could not be saved, so it stays open.\n\n" + serr); return false; }
    }
    else goBackToLastSave();                         // 3.91.0: "Close without saving" - everything since the last save is let go of (new recordings are kept)
    settleTempoMaps();                               // (4.0.0: a tempo map's changes that the save did not write - there was none - are kept beside it)
    props.saveIfNeeded();
    project.projectFile = juce::File();              // from here on nothing is written to it (the windows closing below may still mark changes)
    if (closeAllWindows) closeAllWindows();
    juce::MessageManager::callAsync ([this] { startBlankProject(); });       // after the windows are gone (they close in the same queue, just before this)
    return true;
}

void AppContext::startBlankProject()
{
    project.windowFiles.clear(); project.missingWindowRefs.clear();
    project.createDefaultDesign();
    project.addDefaultMainBus();
    project.projectFile = juce::File();
    project.name = "(no project yet)";
    afterProjectReplaced();
}

juce::File AppContext::lastProjectFile()
{
    juce::File last (props.getUserSettings()->getValue ("lastProject"));
    return last.existsAsFile() || filesync::backupOf (last).existsAsFile() ? last : juce::File();      // (a project whose file went while it was being written still opens, from its .bak)
}

void AppContext::setSessionMode (bool on)
{
    engine.setSessionMode (on);
    if (auto* st = props.getUserSettings()) { st->setValue ("sessionMode", on); props.saveIfNeeded(); }
    project.sendChangeMessage();
}

void AppContext::setPreRollSeconds (int seconds)
{
    seconds = juce::jlimit (AudioEngine::kPreRollMin, AudioEngine::kPreRollMax, seconds);
    if (seconds == engine.getPreRollSeconds()) return;
    engine.setPreRollSeconds (seconds);
    if (auto* st = props.getUserSettings()) { st->setValue ("preRollSeconds", seconds); props.saveIfNeeded(); }
    juce::Logger::writeToLog ("Pre: takes now start " + juce::String (seconds) + " s before Record is pressed" + (engine.isRecording() ? " (from the next take)" : ""));
    project.sendChangeMessage();
}

// ---------------------------------------------------------------------------- 3.18.0 Rec mode
void AppContext::updateCoreHold (bool aboutToRecord)
{
    auto& cr = CoreReservation::get();
    bool armed = false;
    for (auto& t : project.tracks) if (t.isArmed()) { armed = true; break; }
    // 4.10.0, the roles (CoreReservationSettings): something plays - and for three seconds after it stops, so that stop-and-start, a loop
    // that begins again, or a click on another place does not hand the cores back and take them again each time
    const auto nowMs = juce::Time::getMillisecondCounter();
    if (engine.isPlaying()) { coresPlayedAt = nowMs; coresPlayed = true; }
    const bool playing = coresPlayed && (engine.isPlaying() || nowMs - coresPlayedAt < 3000u);
    if (! playing) coresPlayed = false;
    const bool recording = aboutToRecord || engine.isRecording();
    const auto before = cr.why();
    // 4.11.0: a role held by hand in the CPU cores monitor is the role - but recording is never taken away (coreRoleHeld)
    const auto naturalRole = coreRoleNow (cr.when(), armed, recModeOn, recording, sessionMode(), playing);
    const auto why = coresWhyHeld (coresNeededWhy (cr.when(), armed, recModeOn, recording, sessionMode(), playing, coresWhilePlaying), naturalRole, heldRole);      // (4.2.20: Pre holds them too, and why is kept)
    cr.setRole (coreRoleHeld (naturalRole, heldRole));
    const bool changed = cr.setNeeded (why != CoresWhy::none, why);
    // (the log gets a line when what is in force changes - but not at every Play and Stop: the late-block lines say what was in force)
    const auto quiet = [] (CoresWhy w) { return w == CoresWhy::none || w == CoresWhy::playing; };      // (a role held or let go IS said)
    if (changed && ! (quiet (before) && quiet (why)))
        juce::Logger::writeToLog ("CPU cores: " + cr.statusText().replace ("\n", " "));
}

void AppContext::setRecMode (bool on)
{
    if (on == recModeOn) return;
    if (! on && engine.isRecording()) { setNotice ("A take is recording: stop it first, then switch Rec off."); return; }
    recModeOn = on;
    updateCoreHold();                                                          // (4.2.18: at once - Rec switched on from the "Rec mode is off" question is followed by the take)
    takeMatch.setRecHeld (on);                                                 // (the only work Fermata does on its own: held while Rec is on)
    usedParts.setRecHeld (on);                                                 // (4.2.9: and the already-used overlay)
    musicFind.setRecHeld (on);                                                 // (4.2.0: and the music finder)
    juce::Logger::writeToLog (on ? "Rec mode ON: recording / tracking - the take matching is held and heavy work asks first"
                                 : "Rec mode off: editing - the take matching carries on where it was");
    project.sendChangeMessage();
}

bool AppContext::recModeHolds (const juce::String& what, std::function<void()> startAgain)
{
    if (! recModeOn) return false;
    if (engine.isRecording()) { setNotice (what + " waits: a take is recording. Stop it, switch Rec off, then try again."); return true; }
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon).withTitle ("Rec mode is on")
                                      .withMessage (what + " is heavy work for the computer. While Rec is on, Fermata keeps the computer for the recording and "
                                                    "does no heavy work.\n\nSwitch Rec off and start it now?")
                                      .withButton ("Switch Rec off and start").withButton ("Cancel"),
                                  [this, startAgain] (int r)
                                  {
                                      if (r != 1) return;
                                      setRecMode (false);
                                      if (recModeOn) return;                    // (refused: a take started meanwhile)
                                      if (startAgain) startAgain();
                                  });
    return true;
}

void AppContext::setFindMusic (const juce::Uuid& takeWindowId, bool on)
{
    auto* w = project.findTakeWindow (takeWindowId);
    if (w == nullptr || w->findMusic == on) return;
    w->findMusic = on;
    juce::Logger::writeToLog ("Music finder switched " + juce::String (on ? "on" : "off") + " for the take window \"" + w->name + "\" (" + juce::String ((int) w->groups.size()) + " takes)");
    project.markDirty();
    ++musicGen;
    musicFind.sweepNow();                                  // (on: its takes are queued; off, 4.2.4: they are let go of)
}

void AppContext::setTakeMusic (const juce::Uuid& takeWindowId, const juce::Uuid& takeId, int what)
{
    auto* w = project.findTakeWindow (takeWindowId);
    auto* g = w != nullptr ? w->findGroup (takeId) : nullptr;
    if (g == nullptr) return;
    if (what == 1)      { g->musicState = 1; g->musicIn = 0; g->musicOut = g->lengthSamples; g->musicByHand = true; }
    else if (what == 2) { g->musicState = 2; g->musicIn = g->musicOut = 0; g->musicByHand = true; }
    else                { g->musicState = 0; g->musicIn = g->musicOut = 0; g->musicByHand = false; musicFind.lookAgain (takeId); }
    project.markDirty();
    ++musicGen;
    if (what == 0) { if (! w->findMusic) setFindMusic (takeWindowId, true); else musicFind.sweepNow(); }
}

void AppContext::setTakeMatching (const juce::Uuid& takeWindowId, bool on)
{
    auto* w = project.findTakeWindow (takeWindowId);
    if (w == nullptr || w->takeMatching == on) return;
    w->takeMatching = on;
    juce::Logger::writeToLog ("Take matching switched " + juce::String (on ? "on" : "off") + " for the take window \"" + w->name + "\" (" + juce::String ((int) w->groups.size()) + " takes)");
    project.changed();
    takeMatch.windowsChanged();
}

bool AppContext::takeMatchingUnavailable (const juce::Uuid& takeWindowId, const juce::String& what)
{
    auto* w = project.findTakeWindow (takeWindowId);
    if (w == nullptr) return true;
    if (! w->takeMatching)
    {
        const auto id = takeWindowId;
        confirmAsync ("Take matching is off", what + " needs this take window's takes to be analysed first (take matching), and it is switched off for \"" + w->name + "\".\n\n"
                      "Switch it on? Its " + juce::String ((int) w->groups.size()) + " takes are then analysed in the background - never while Rec is on - "
                      "and you can follow and pause it with the MATCHING box in the main window.",
                      "Switch take matching on", [this, id] { setTakeMatching (id, true); });
        return true;
    }
    return false;                    // (on: whatever is not ready yet says so where it is used - "still being analysed", "waiting")
}

void AppContext::saveTakeDisplay()
{
    if (auto* st = props.getUserSettings())
    {
        st->setValue ("tdLine", takeDisplay.line);
        st->setValue ("tdLogoMode", takeDisplay.logoMode);
        st->setValue ("tdLogoPath", takeDisplay.logoPath);
        st->setValue ("tdTimerMode", takeDisplay.timerMode);
        st->setValue ("tdEndAt", takeDisplay.endAtText);
        st->setValue ("tdLength", takeDisplay.lengthText);
        st->setValue ("tdEndMs", juce::String (takeDisplay.endMs));
        st->saveIfNeeded();
    }
}

juce::String AppContext::setSessionEndAt (const juce::String& hhmm)
{
    int h = 0, m = 0;
    if (! sessionclock::parseHHMM (hhmm, h, m, false)) return "Type the time the session ends as HH:MM, for example 17:30";
    takeDisplay.endAtText = juce::String::formatted ("%02d:%02d", h, m);
    takeDisplay.endMs = sessionclock::endAtMs (juce::Time::currentTimeMillis(), h, m);
    saveTakeDisplay();
    return {};
}

juce::String AppContext::setSessionLength (const juce::String& hhmm)
{
    int h = 0, m = 0;
    if (! sessionclock::parseHHMM (hhmm, h, m, true) || (h == 0 && m == 0)) return "Type the length of the session as HH:MM, for example 03:00";
    takeDisplay.lengthText = juce::String::formatted ("%02d:%02d", h, m);
    takeDisplay.endMs = juce::Time::currentTimeMillis() + ((juce::int64) h * 3600 + (juce::int64) m * 60) * 1000;
    saveTakeDisplay();
    return {};
}

void AppContext::clearSessionTimer() { takeDisplay.endMs = 0; saveTakeDisplay(); }

bool AppContext::sessionSecondsLeft (juce::int64& seconds) const
{
    if (takeDisplay.endMs <= 0) return false;
    seconds = sessionclock::remainingSeconds (takeDisplay.endMs, juce::Time::currentTimeMillis());
    return true;
}

bool AppContext::takeBoxInfo (int& number)
{
    number = 1;
    if (engine.isRecording())
    {
        for (auto& w : project.takeWindows)
            if (auto* g = w->findGroup (engine.currentTakeId())) { number = g->number; return true; }
        return true;
    }
    const auto* w = project.findTakeWindow (counterTakeWindow());
    number = w != nullptr ? w->nextNumber : 0;                               // (0: no take window is open - the counters show a dash, not the number of a window that was closed)
    return false;
}

juce::Uuid AppContext::counterTakeWindow()
{
    auto open = [this] (const juce::Uuid& id)
    {
        return ! id.isNull() && project.findTakeWindow (id) != nullptr && (! windowIsOpen || windowIsOpen ("take:" + id.toString()));     // (no window list at all - a test - counts as open)
    };
    if (lastTakeWindowId) if (const auto id = lastTakeWindowId(); open (id)) return id;
    if (open (recordTarget)) return recordTarget;
    for (auto& w : project.takeWindows) if (open (w->id)) return w->id;
    return juce::Uuid::null();
}

void AppContext::remoteTalk (bool down)
{
    remoteCrDown = down;
    remoteCrKey.update (down, juce::Time::getMillisecondCounter());          // at once, so even a very short tap is never missed between two ticks
}

void AppContext::remoteRecord()
{
    if (engine.isRecording()) { toggleRecord (juce::Uuid::null()); return; }
    const auto id = counterTakeWindow();                                     // the take window the counters show: an open one (3.0.2: never one that was closed)
    if (id.isNull()) { setNotice (noTakeWindowNotice ("Record")); return; }
    toggleRecord (id);
}

juce::String AppContext::noTakeWindowNotice (const juce::String& what) const
{
    if (project.takeWindows.empty()) return "Make a take window first (Take Window in the menu bar), then " + what + " records into it.";
    return "No take window is open: open one (Take Window in the menu bar), then " + what + " records into it.";
}

int AppContext::armState() const
{
    int armed = 0;
    for (auto& t : project.tracks) if (t.isArmed()) ++armed;
    return armed == 0 ? 0 : armed == (int) project.tracks.size() ? 2 : 1;
}

void AppContext::remoteArmToggle()
{
    if (engine.isRecording() || project.tracks.empty()) return;
    const bool on = armState() != 2;                                         // all armed: none; otherwise all (the Arm all / Arm none buttons of the take window)
    for (auto& t : project.tracks) t.setArmed (on);
    project.changed();
}

void AppContext::remotePlayPause()
{
    if (isPlaying()) { stopPlayback (true); return; }
    if (engine.isRecording()) return;
    if (transportHandler) { transportHandler(); return; }
    auto* w = project.findTakeWindow (recordTarget);
    if (w == nullptr && ! project.takeWindows.empty()) w = project.takeWindows.front().get();
    if (w == nullptr) { setNotice ("Nothing to play: click in a take or edit window first."); return; }
    const auto err = playTakeWindow (w->id, w->playheadSeconds);
    if (err.isNotEmpty()) setNotice (err);
}

// ---------------------------------------------------------------------------------------------------- 4.2.23: Space while the screen is busy
/** ON THE WATCHER'S THREAD: Space (the key that plays and stops) has just gone down. If something has been playing for a moment and no take
    records, it falls silent at the audio thread's next block; this thread is asked to finish the stop when it is free. Nothing else is touched
    from here: three atomics read, one flag set in the engine, one message posted. */
void AppContext::watchedSpacePressed (juce::uint32 at)
{
    if (! SpacePresses::watcherMayStop (engine.isPlaying(), engine.isRecording(), engine.playedForMs(), spaceIsTransport.load (std::memory_order_relaxed),
                                        engine.quickStopPending() || quickStopBegun.load (std::memory_order_relaxed))) return;
    if (! engine.askQuickStop()) return;
    quickStopTick.store (at, std::memory_order_relaxed);
    quickStopBegun.store (true, std::memory_order_release);
    auto alive = watchAlive;
    auto* self = this;
    juce::MessageManager::callAsync ([self, alive] { if (alive->load()) self->finishQuickStop(); });
}

/** This thread: the watcher silenced what played - the stop is finished as any Stop is (the playhead where the sound stopped, the windows told). */
void AppContext::finishQuickStop()
{
    if (! quickStopBegun.exchange (false, std::memory_order_acq_rel)) return;
    const auto at = quickStopTick.load (std::memory_order_relaxed), now = keywatch::tick();
    spacePresses.watcherStopped (at + (juce::uint32) kSpaceSkewMs);          // (its own key message carries a time of its own: a tick or two of the clock either way)
    ++quickStops;
    stopPlayback (true);
    spacePresses.quickStopFinished();
    const int waited = (int) (now - at);
    if (waited > 60) juce::Logger::writeToLog ("Transport: Space stopped the sound at once; the screen was busy for another " + juce::String (waited) + " ms");
}

/** A window's Space handler asks this before it plays or stops (spaceIsForRecording): true = do nothing with this press. A recording's Space as
    it always was. Then: the press the watcher has already answered, and a press made while an earlier one had not been answered yet (the key
    pressed again because nothing happened), are dropped - one press is one action. */
bool AppContext::spacePressSkipped()
{
    if (engine.isRecording() || spaceHeldAfterStop) return true;
    const auto pressedAt = keywatch::messageTick(), now = keywatch::tick();
    finishQuickStop();                                                       // (should its own message not have been handled yet)
    // 4.13.1: the first press to come to a window after the watcher's stop IS the press the watcher answered, whatever time its message
    // carries (SpacePresses.h: that time is when the message was taken from the queue, not when the key went down - with the screen more than
    // 32 ms behind, the press that had stopped the sound was taken for a second one and started it again)
    {
        const bool byItsTime = spacePresses.take (pressedAt);               // (what 4.13.0 and before went by)
        const auto stoppedAt = spacePresses.quickStopAt() - (juce::uint32) kSpaceSkewMs;
        if (spacePresses.ownMessage())
        {
            if (byItsTime)
                juce::Logger::writeToLog ("Transport: the press of Space that stopped the sound came to its window " + juce::String ((int) (now - stoppedAt))
                                          + " ms after the stop - it was not carried out a second time (one press is one action; by its message's time it would have started the play again)");
            return true;
        }
    }
    const int late = juce::jmax (0, (int) (now - pressedAt));
    if (! spacePresses.take (pressedAt))
    {
        if (late > 60) juce::Logger::writeToLog ("Transport: a press of Space made " + juce::String (late) + " ms ago was not carried out - it was made before the press before it had been answered (one press is one action)");
        return true;
    }
    // answered from now - and, when it had to wait, a moment longer: nobody presses again on purpose before they can hear what the first press did
    spacePresses.done (late > kSpaceLateMs ? now + (juce::uint32) kSpaceGraceMs : now);
    auto alive = watchAlive;
    auto* self = this;
    juce::MessageManager::callAsync ([self, alive] { if (alive->load()) self->spacePresses.done (keywatch::tick()); });      // (and until the window has carried it out)
    if (late > kSpaceLateMs) juce::Logger::writeToLog ("Transport: Space waited " + juce::String (late) + " ms for the screen");
    return false;
}

juce::String AppContext::checkQuickStopFinish()
{
    const auto t = keywatch::tick();
    const bool refused = ! engine.askQuickStop() && ! engine.quickStopPending();          // nothing plays here: the engine says no
    quickStopTick.store (t - 5, std::memory_order_relaxed); quickStopBegun.store (true, std::memory_order_release);
    finishQuickStop();
    const bool finished = ! quickStopBegun.load() && ! spacePresses.quickStopUnfinished() && ! engine.isPlaying();
    const bool own = ! spacePresses.take (t - 10), next = spacePresses.take (t + 400);
    // (4.13.1) its own message is waited for, is not given up while the key is down or a key message waits, is dropped when it comes however
    // late - and only once; and with nothing coming it is given up after three quiet looks
    bool ownLate = spacePresses.ownPending();
    spacePresses.pollOwn (true, false); spacePresses.pollOwn (false, true); spacePresses.pollOwn (false, false); spacePresses.pollOwn (false, false);
    ownLate = ownLate && spacePresses.ownPending() && spacePresses.ownMessage() && ! spacePresses.ownMessage();
    finishQuickStop();                                                                    // (again: nothing more to finish)
    const bool watching = keywatch::virtualKeyOf (juce::KeyPress::spaceKey) == 0x20 && keywatch::virtualKeyOf ('P') == 'P' && keywatch::virtualKeyOf (',') == 0;
    const bool ok = refused && finished && own && next && watching && ownLate;
    return juce::String ("check: space - with nothing playing the engine refuses a quick stop: ") + (refused ? "yes" : "NO") + "; a stop the watcher began is finished by the main thread: "
         + (finished ? "yes" : "NO") + "; the press it answered is not carried out again: " + (own ? "yes" : "NO") + "; nor when its message comes late: " + (ownLate ? "yes" : "NO") + "; a press made after it is: " + (next ? "yes" : "NO")
         + (ok ? ": as it should be" : ": WRONG");
}

bool AppContext::typingInTextBox()
{
    for (auto* c = juce::Component::getCurrentlyFocusedComponent(); c != nullptr; c = c->getParentComponent())
        if (auto* te = dynamic_cast<juce::TextEditor*> (c)) return ! te->isReadOnly() && te->isShowing();
    return false;
}

bool AppContext::rKeyHasOwnJobHere (const keymap::Key& key)
{
    // 3.69.0: the window the keyboard is in has a job of its own for this key in its HotKeys list (the edit window's R butts, ReTouch's R fixes):
    // then it is that job, not a recording. Its R moved to another key: R is free there and records. (The take window's own R records too.)
    {
        auto* at = juce::Component::getCurrentlyFocusedComponent();
        if (at == nullptr) at = juce::TopLevelWindow::getActiveTopLevelWindow();
        const auto res = keymap::KeyMap::get().resolveFor (at, key);
        if (res.kind != 0 && res.section != "Everywhere") return res.kind == 1 && ! (res.section == "Take window" && res.def == keymap::parse ("R"));
    }
    if (key != keymap::parse ("R")) return false;           // (a key the window has no list for: never its own job)
    for (auto* c = juce::Component::getCurrentlyFocusedComponent(); c != nullptr; c = c->getParentComponent())
        if (c->getProperties().contains (ownsRKeyProperty())) return true;
    if (auto* w = juce::TopLevelWindow::getActiveTopLevelWindow())          // nothing has the keyboard: the window in front decides
    {
        std::function<bool (juce::Component&, int)> marked = [&] (juce::Component& c, int depth)
        {
            if (c.getProperties().contains (ownsRKeyProperty())) return true;
            if (depth >= 3) return false;
            for (auto* ch : c.getChildren()) if (marked (*ch, depth + 1)) return true;
            return false;
        };
        return marked (*w, 0);
    }
    return false;
}

void AppContext::pollTransportKeys()
{
    // 3.69.0: the keys that do Space's and R's jobs from every window now (the "Everywhere" list: HotKeys) - Space and R unless they were changed -
    // down with exactly their modifiers (so a key without modifiers is still not seen with Ctrl or Shift held, as before)
    const auto spaceKey = keymap::KeyMap::get().current ("Everywhere", keymap::parse ("Space"));
    const auto rKey = keymap::KeyMap::get().current ("Everywhere", keymap::parse ("R"));
    const bool fg = juce::Process::isForegroundProcess();
    const bool space = fg && keymap::KeyMap::isDown (spaceKey);
    const bool r = fg && keymap::KeyMap::isDown (rKey);
    if (! space) spaceHeldAfterStop = false;
    spacePresses.pollOwn (space, keywatch::keyMessagesWaiting());          // (4.13.1: the watcher's own press, should its message never come)
    const bool spacePressed = space && ! spaceWasDown, rPressed = r && ! rWasDown;
    spaceWasDown = space; rWasDown = r;
    {   // 4.2.23: what the key watcher goes by (it has its own thread: it may be read while this one is busy, so it is the state as it was last seen)
        keyWatch.setKey (keywatch::virtualKeyOf (spaceKey.code), spaceKey.ctrl, spaceKey.shift, spaceKey.alt);
        auto* modal = juce::Component::getCurrentlyModalComponent();
        const bool menuOpen = modal != nullptr && dynamic_cast<juce::TopLevelWindow*> (modal) == nullptr;     // (a menu, a call-out: Space is theirs)
        spaceIsTransport.store (fg && ! typingInTextBox() && ! menuOpen && juce::TopLevelWindow::getActiveTopLevelWindow() != nullptr, std::memory_order_relaxed);
    }
    if ((! spacePressed && ! rPressed) || typingInTextBox()) return;
    if (juce::TopLevelWindow::getActiveTopLevelWindow() == nullptr) return;     // a Windows dialog of its own (a file chooser ...) is in front: typing there is typing
    if (spacePressed && engine.isRecording())
    {
        spaceHeldAfterStop = true;                           // (the windows' own Space handlers see this and do nothing with the same press)
        toggleRecord (juce::Uuid::null());
        return;
    }
    if (rPressed && ! engine.isRecording() && ! rKeyHasOwnJobHere (rKey))
    {
        const auto id = counterTakeWindow();          // the take window in front, or the one in front last - if it is open (3.0.2: with none open, R does nothing)
        if (id.isNull()) { setNotice (noTakeWindowNotice ("R")); return; }
        toggleRecord (id);
    }
}

void AppContext::toggleRecord (const juce::Uuid& takeWindowId)
{
    if (engine.isRecording())
    {
        engine.stopRecording();
        stopTempoClick();                               // (4.0.0: stopping the recording stops the tempo map click too)
        saveNow (true);
        return;
    }
    if (! hasProject()) { setNotice ("First choose where the project is saved (New project or Open project)."); return; }
    // 3.46.1 (decided on 9 November 2026): no take is started while a ReTouch or Pitch window is trying something out. The project is not saved in
    // that state (saveHold: the preview's files are in a take or an edit), so the new take would be in no project file until that window closed -
    // through Record, Stop and anything that happened in between. New, Open, Close and Quit already refuse there; Record (reached from a Stream
    // Deck or a controller: the fix window has the keyboard) did not.
    if (saveHold > 0) { showError ("A fix is being tried out", "A ReTouch or Pitch window is still trying something out. Write it back or close it first, then record."); return; }
    if (project.audioRate() <= 0.0)                 // 3.9.0: the rate is chosen on purpose before the first take, never taken from whatever the device runs at
    {
        askProjectRate ("Choose this project's sample rate before the first take: every take in it is recorded at this rate.");
        return;
    }
    if (! recModeOn)                                // 3.18.0: recording happens in Rec mode, where nothing heavy competes with it
    {
        if (project.findTakeWindow (takeWindowId) == nullptr) { showError ("Record", "Choose a take window to record into."); return; }
        if (recModeAsking) return;
        recModeAsking = true;
        const auto id = takeWindowId;
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon).withTitle ("Rec mode is off")
                                          .withMessage ("Fermata records in Rec mode: while it is on, the computer is kept for the recording - the take matching "
                                                        "is held and nothing heavy runs in the background.\n\n"
                                                        "Switch Rec on (the left half of the Rec | Pre button in the menu bar) and record?")
                                          .withButton ("Switch Rec on and record").withButton ("Cancel"),
                                      [this, id] (int r)
                                      {
                                          recModeAsking = false;
                                          if (r != 1) return;
                                          setRecMode (true);
                                          if (! engine.isRecording()) toggleRecord (id);
                                      });
        return;
    }
    stopPlayback();
    auto* w = project.findTakeWindow (takeWindowId);
    if (w == nullptr) { showError ("Record", "Choose a take window to record into."); return; }
    recordTarget = takeWindowId;
    setAlignOwner (project.alignOwnerFor (false, takeWindowId));           // monitoring while recording: this piece's alignment
    updateCoreHold (true);                                                     // (4.2.18: the cores are the engine's before the take starts, come what may)
    auto err = engine.startRecording (*w);
    if (err.isNotEmpty()) showError ("Cannot record", err);
    else { ++takesSinceSave; saveNow (true); }   // written at once (3.91.0: into the backup) so the new take is never lost; and it is kept even if the project is closed without saving
}

// ---------------------------------------------------------------------------- playback
/** How far an open-ended play (a transport with nothing left to play) carries on before it stops by itself. */
static constexpr double kOpenEndSeconds = 6.0 * 3600.0;

static juce::String beginSession (AppContext& app, std::vector<PlaySegment> segs, juce::int64 start, juce::int64 end, double rate,
                                  std::shared_ptr<AutomationPlan> automation = nullptr, bool loop = false, bool allowEmpty = false,
                                  const juce::Uuid& editId = juce::Uuid::null(), juce::int64 continueTo = -1, bool followAutomation = false,
                                  int cameraTrack = -1, float cameraGain = 0.0f)
{
    if (segs.empty() && ! allowEmpty) return "There is nothing to play here";
    if (end <= start) return "Nothing to play (empty range)";
    // 4.2.26: an edit plays through its own mixer - whose plug-ins may not have been started yet (MixerState::asleep). Never played dry: they
    // are started first, or (a take is recording, and nothing is started during a take) this is not played
    if (! editId.isNull() && ! app.wakeMixerOfEdit (editId))
        return "This edit's plug-ins have not been started yet, and they are not started while a take is recording. Stop the recording, then play it.";
    app.noteTransport();
    std::vector<int> counts;
    for (auto& t : app.project.tracks) counts.push_back (t.channelCount());
    if (cameraTrack == (int) counts.size()) counts.push_back (2);           // (3.68.0: the camera's sound of the edit's video, a track beyond the project's: see playEdit)
    else cameraTrack = -1;
    auto session = std::make_unique<PlaybackSession> (counts, std::move (segs), start, end, rate, app.engine.getMaxBlock());
    session->monitorTrack = cameraTrack; session->monitorGain.store (cameraGain);
    session->automation = std::move (automation);
    session->editId = editId;                                  // an Edit plays through its own mixer
    session->followsAutomation = followAutomation;             // (3.26.0: the edit itself, not its guide: a change to its automation is heard at once)
    session->setLooping (loop);
    if (continueTo > end) session->setContinueTo (continueTo);              // a loop let go of carries on to there (see PlaybackSession::releaseLoop)
    return app.engine.startPlayback (std::move (session), false);           // (returns at once: the sound starts as soon as the first moments are read)
}

/** Times a press of Play on the message thread (for the Play / Stop timing line in the log) and labels it for the stall watch. */
struct PlayStartTimer
{
    explicit PlayStartTimer (AppContext& a) : app (a) {}
    ~PlayStartTimer() { app.lastPlayStartMs = juce::Time::getMillisecondCounterHiRes() - t0; }
    AppContext& app;
    const double t0 = juce::Time::getMillisecondCounterHiRes();
    BusyLabel label { "starting playback" };
};

/** Playing from the middle of something (or to a mark) would start and stop the sound abruptly: a 1 ms fade in at the start and out at the end of what is played. */
static void transportFades (std::vector<PlaySegment>& segs, juce::int64 a, juce::int64 b, double rate, bool fadeEnd = true)
{
    const auto len = (juce::int64) std::llround (0.001 * rate);                   // (always 1 ms: just enough to avoid a click when starting / stopping)
    if (len <= 0) return;
    for (auto& s : segs)
    {
        if (s.begin < a && s.end > a && (s.fadeInLen == 0 || s.fadeInStart + s.fadeInLen <= a)) { s.fadeInStart = a; s.fadeInLen = len; }
        if (fadeEnd && s.end > b && s.begin < b && b - len > a && (s.fadeOutLen == 0 || s.fadeOutStart >= b - len)) { s.fadeOutStart = b - len; s.fadeOutLen = len; }
    }
}

juce::String AppContext::playTakeWindow (const juce::Uuid& windowId, double fromSec, double loopToSec, const juce::Uuid& rateOfTake)
{
    PlayStartTimer timing (*this);
    auto* w = project.findTakeWindow (windowId);
    if (w == nullptr) return "That take window no longer exists";
    double rate = engine.getSampleRate();
    for (auto& g : w->groups) if (g.sampleRate > 0.0) { rate = g.sampleRate; break; }
    if (auto* lg = w->findGroup (rateOfTake); lg != nullptr && lg->sampleRate > 0.0) rate = lg->sampleRate;     // (a loop plays at the rate of its own take)
    if (rate <= 0.0) rate = 48000.0;
    std::vector<PlaySegment> segs;
    for (auto& g : w->groups)
    {
        if (std::abs (g.sampleRate - rate) > 0.5) continue;                        // another sample rate cannot be mixed in
        for (auto s : segmentsForTake (project, g, (juce::int64) std::llround (g.startSeconds * rate))) segs.push_back (std::move (s));
    }
    setAlignOwner (project.alignOwnerFor (false, windowId));                // the piece's own spot-mic alignment, before the first sample plays
    const juce::int64 a = (juce::int64) std::llround (juce::jmax (0.0, fromSec) * rate);
    const juce::int64 open = a + (juce::int64) std::llround (kOpenEndSeconds * rate);
    const bool loop = loopToSec > fromSec;
    const juce::int64 b = loop ? juce::jmax (a + 1, (juce::int64) std::llround (loopToSec * rate)) : open;
    transportFades (segs, a, b, rate, ! loop);                            // (a loop's end is faded by the session, so it can be let go of)
    auto err = beginSession (*this, std::move (segs), a, b, rate, nullptr, loop, true, juce::Uuid::null(), loop ? open : -1);
    if (err.isEmpty()) { playInfo = {}; playInfo.kind = PlayInfo::Kind::Take; playInfo.windowId = windowId; playInfo.startSeconds = (double) a / rate; playInfo.windowTimeline = true;
                         playInfo.loopLen = loop ? (double) (b - a) / rate : 0.0; }
    return err;
}

juce::String AppContext::playTake (const juce::Uuid& windowId, const juce::Uuid& takeId, double fromSec, double toSec, bool loop)
{
    PlayStartTimer timing (*this);
    auto* g = project.findTake (windowId, takeId);
    if (g == nullptr) return "That take no longer exists";
    const auto rate = g->sampleRate;
    const juce::int64 a = juce::jlimit ((juce::int64) 0, g->lengthSamples, (juce::int64) (fromSec * rate));
    const juce::int64 b = toSec < 0 ? g->lengthSamples : juce::jlimit (a, g->lengthSamples, (juce::int64) (toSec * rate));
    auto segs = segmentsForTake (project, *g);
    transportFades (segs, a, b, rate);
    loop = loop && toSec >= 0 && b > a;
    setAlignOwner (project.alignOwnerFor (false, windowId));
    auto err = beginSession (*this, std::move (segs), a, b, rate, nullptr, loop);
    if (err.isEmpty()) { playInfo = { PlayInfo::Kind::Take, windowId, takeId, (double) a / rate }; playInfo.loopLen = loop ? (double) (b - a) / rate : 0.0; }
    return err;
}

juce::String AppContext::playEdit (const juce::Uuid& editId, double fromSec, double toSec, bool loop, bool goOnAfterLoop)
{
    // 3.54.0: the Edit window is showing a frozen version of this edit (look and listen): every play of the edit plays that version
    if (const int shown = shownVersion (editId); shown > 0)
        if (auto* liveEdit = project.findEdit (editId); liveEdit != nullptr && shown < liveEdit->versionNumber()) return playEditVersion (editId, shown, fromSec, toSec);
    PlayStartTimer timing (*this);
    auto* e = project.findEdit (editId);
    if (e == nullptr) return "That edit no longer exists";
    // the edit may be empty, and you can start anywhere on its timeline, also after its last piece: with no end given it simply carries on (silent where there is no audio)
    double rate = e->sampleRate > 0.0 ? e->sampleRate : engine.getSampleRate();
    if (rate <= 0.0) rate = 48000.0;
    const juce::int64 a = juce::jmax ((juce::int64) 0, (juce::int64) std::llround (fromSec * rate));
    const juce::int64 b = toSec < 0 ? a + (juce::int64) std::llround (kOpenEndSeconds * rate) : juce::jmax (a, (juce::int64) std::llround (toSec * rate));
    auto segs = segmentsForEdit (project, *e);
    // 3.68.0: the camera's sound of the edit's video rides along on a track of its own, beyond the project's (always, so the lane's Sound key
    // is heard the moment it is pressed; silent until then). It is placed as late as the edit's mixer makes the mix, so the two arrive together.
    int cameraTrack = -1;
    if (! e->videos.empty())
    {
        auto cam = cameraSoundSegments (*e, rate, (int) project.tracks.size(), engine.playMixerLatency (editId));
        if (! cam.empty()) { cameraTrack = (int) project.tracks.size(); segs.insert (segs.end(), std::make_move_iterator (cam.begin()), std::make_move_iterator (cam.end())); }
    }
    loop = loop && toSec >= 0 && b > a;
    const bool goOn = loop && goOnAfterLoop;
    setAlignOwner (project.alignOwnerFor (true, editId));
    transportFades (segs, a, b, rate, ! goOn);                            // (a loop that may be let go of has its end faded by the session)
    project.resolveAllAutomation();
    const auto sig = lanesSignature (e->lanes);                           // (what the plan is made from: a later change is heard at once, see followAutomation)
    auto err = beginSession (*this, std::move (segs), a, b, rate, automationPlanFor (project, *e), loop, true, editId,
                             goOn ? a + (juce::int64) std::llround (kOpenEndSeconds * rate) : -1, true, cameraTrack, video::soundOn (*e) ? 1.0f : 0.0f);
    if (err.isEmpty())
    {
        playInfo = { PlayInfo::Kind::Edit, e->windowId, editId, (double) a / rate }; playInfo.loopLen = loop ? (double) (b - a) / rate : 0.0;
        liveAutoEdit = editId; liveAutoSig = sig;
    }
    return err;
}

// ---- 3.54.0: look and listen ---------------------------------------------------------------------------------------------------------------------
juce::String AppContext::setShownMixer (const juce::Uuid& editId, int version)
{
    auto* live = project.findEdit (editId);
    auto* m = project.mixerOfEdit (editId);
    if (live == nullptr) return "That edit no longer exists";
    if (m == nullptr) return "This edit has no mixer of its own";
    auto& vv = versionViews[editId];
    if (vv.mixer == version) return {};
    // 4.3.0: the frozen versions belong to the stereo mix - their settings are not put into the immersive one
    if (version > 0 && m->immersive) return "The frozen versions keep the stereo mix: load the stereo mix first (Stereo | Immersive, in the mixer)";
    juce::var target;
    if (version > 0)
    {
        auto* v = live->version (version);
        if (v == nullptr || v->mixer.isVoid()) return "Edit " + juce::String (version) + " was frozen without its mixer";
        target = v->mixer;
    }
    if (vv.mixer == 0)                                         // the working mixer is about to be covered: kept here and - in case the program stops - in a file
    {
        vv.workingMixer = project.mixSnapshot (*m, true);
        project.stashMixer (*m, vv.workingMixer);
    }
    if (version == 0) target = vv.workingMixer;
    const double sr = engine.getSampleRate() > 0.0 ? engine.getSampleRate() : 48000.0;
    MixParts all; all.clearEmptySlots = true;
    project.applyMix (*m, target, sr, engine.getMaxBlock(), all);
    engine.rebuildPlan(); engine.checkLatency(); project.structure.sendChangeMessage();
    vv.mixer = version;
    if (version == 0) { vv.workingMixer = juce::var(); project.dropMixerStash (m->id); }
    juce::Logger::writeToLog ("Versions: the mixer of \"" + live->name + "\" " + (version > 0 ? "has the settings of Edit " + juce::String (version) + " for now (the working mixer is kept)" : juce::String ("is the working mixer again")));
    return {};
}

juce::String AppContext::showVersion (const juce::Uuid& editId, int version, bool withMixer)
{
    auto* live = project.findEdit (editId);
    if (live == nullptr) return "That edit no longer exists";
    if (engine.isRecording()) return "Not while recording";
    const int top = live->versionNumber();
    const int pieces = (version <= 0 || version >= top) ? 0 : version;
    if (pieces > 0 && live->versionEdit (pieces) == nullptr) return "Edit " + juce::String (pieces) + " is not there any more";
    const int before = shownVersion (editId);
    // where the music is now, on what is shown now - to go on (or stand) at the same music in what is shown next
    const bool wasPlaying = isPlaying() && playInfo.kind == PlayInfo::Kind::Edit && playInfo.id == editId;
    double at = wasPlaying ? juce::jmax (0.0, playheadSeconds()) : juce::jmax (0.0, live->playheadSeconds);
    const EditDef* from = before > 0 ? live->versionEdit (before) : live;
    const EditDef* to = pieces > 0 ? live->versionEdit (pieces) : live;
    if (from != nullptr && to != nullptr && from != to) at = juce::jmax (0.0, editversions::mapSeconds (*from, *to, at));
    if (wasPlaying) stopPlayback (true);
    juce::String err;
    if (withMixer) err = setShownMixer (editId, pieces);
    versionViews[editId].pieces = pieces;
    if (const auto it = versionViews.find (editId); it != versionViews.end() && it->second.pieces == 0 && it->second.mixer == 0) versionViews.erase (it);
    live->playheadSeconds = at;
    if (wasPlaying) { const auto perr = playEdit (editId, at); if (err.isEmpty()) err = perr; }
    const int mixerNow = shownMixer (editId);
    setNotice (pieces > 0 ? "Showing " + live->versionTitle (pieces) + " (frozen: look and listen only)" + (mixerNow > 0 ? ", through the mixer of Edit " + juce::String (mixerNow) + "." : juce::String (", through the mixer as it is now."))
                            + " Click Edit " + juce::String (top) + " to carry on working."
                          : mixerNow > 0 ? "The working edit, through the mixer of Edit " + juce::String (mixerNow) + ". Changes made in the mixer now are not kept: click + Mixer on Edit " + juce::String (top) + " for your own mixer."
                                         : juce::String ("Back in " + live->versionTitle (top) + ", the edit you are working on."));
    return err;
}

void AppContext::endVersionView (const juce::Uuid& editId)
{
    if (versionViews.find (editId) == versionViews.end()) return;
    if (project.findEdit (editId) != nullptr && project.mixerOfEdit (editId) != nullptr) setShownMixer (editId, 0);
    versionViews.erase (editId);
}

void AppContext::endVersionViews()
{
    std::vector<juce::Uuid> ids;
    for (auto& kv : versionViews) ids.push_back (kv.first);
    for (auto& id : ids) endVersionView (id);
}

void AppContext::restoreStashedMixers()
{
    const auto folder = project.projectFolder();
    if (folder == juce::File()) return;
    juce::StringArray back;
    for (auto& f : folder.getChildFile ("Recovery").findChildFiles (juce::File::findFiles, false, "mixer-*.json"))
    {
        const auto v = juce::JSON::parse (f.loadFileAsString());
        MixerState* m = nullptr;
        if (v.isObject()) for (auto& mx : project.mixers) if (mx != nullptr && mx->id.toString() == v["mixer"].toString()) m = mx.get();
        if (m != nullptr && ! v["state"].isVoid())
        {
            const double sr = engine.getSampleRate() > 0.0 ? engine.getSampleRate() : 48000.0;
            MixParts all; all.clearEmptySlots = true;
            project.applyMix (*m, v["state"], sr, engine.getMaxBlock(), all);
            project.markDirty();
            back.add ("\"" + m->name + "\"");
            juce::Logger::writeToLog ("Versions: the working mixer \"" + m->name + "\" put back from " + f.getFileName());
        }
        f.deleteFile();
    }
    if (back.isEmpty()) return;
    const juce::String text = "When Fermata stopped, the mixer " + back.joinIntoString (", ") + (back.size() == 1 ? " was" : " were") + " showing an older version's settings (+ Mixer on a frozen version's key).\n\n"
                              + (back.size() == 1 ? "It is" : "They are") + " back as you were working with " + (back.size() == 1 ? "it." : "them.");
    juce::MessageManager::callAsync ([text] { juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::InfoIcon).withTitle ("Your mixer is back").withMessage (text).withButton ("OK"), nullptr); });
}

juce::String AppContext::playEditVersion (const juce::Uuid& editId, int version, double fromSec, double toSec)
{
    auto* live = project.findEdit (editId);
    if (live == nullptr) return "That edit no longer exists";
    if (version == live->versionNumber()) return playEdit (editId, fromSec, toSec);
    const EditDef* e = live->versionEdit (version);
    if (e == nullptr) return "Edit " + juce::String (version) + " is not there any more";
    PlayStartTimer timing (*this);
    double rate = e->sampleRate > 0.0 ? e->sampleRate : engine.getSampleRate();
    if (rate <= 0.0) rate = 48000.0;
    const juce::int64 a = juce::jmax ((juce::int64) 0, (juce::int64) std::llround (fromSec * rate));
    const juce::int64 b = toSec < 0 ? a + (juce::int64) std::llround (kOpenEndSeconds * rate) : juce::jmax (a, (juce::int64) std::llround (toSec * rate));
    auto segs = segmentsForEdit (project, *e);
    setAlignOwner (project.alignOwnerFor (true, editId));
    transportFades (segs, a, b, rate, true);
    auto err = beginSession (*this, std::move (segs), a, b, rate, automationPlanFor (project, *e), false, true, editId, -1, false);     // (not followed: the frozen version's automation plays as it was)
    if (err.isEmpty())
    {
        playInfo = { PlayInfo::Kind::Edit, e->windowId, editId, (double) a / rate }; playInfo.loopLen = 0.0;
        if (shownVersion (editId) != version)                    // (the window that shows the version says so by itself)
        setNotice ("Playing " + live->versionTitle (version) + " from " + juce::String (fromSec, 1) + " s (on that version's timeline), through the edit's mixer as it is now.");
    }
    return err;
}

/** 3.26.0: while an edit plays, a point drawn, moved or deleted in its automation (or Ctrl+Z bringing one back) is heard at once, and the mixer's fader moves with
    it: a plan made from the lanes as they are now takes over from the one playing (AudioEngine::replaceAutomation) - before, the lanes were read once, as the
    play started, and a change was heard only after stopping and starting again. Looked at 20 times a second; the plan is only made again when the lanes changed. */
void AppContext::followAutomation()
{
    engine.serviceReplacedAutomation();                                   // (plans replaced earlier that the audio thread has left: freed)
    const bool follows = playInfo.kind == PlayInfo::Kind::Edit && engine.followsAutomationOf (playInfo.id);
    {   // 3.27.0: a control taken over by a new lane is remembered where it is (before the plan below drives it); one whose lane has no points any more - deleted,
        // or taken away by Ctrl+Z - goes back there, once nothing drives it (while its edit plays: once the plan without the lane has taken over)
        bool dirty = false;
        for (auto& ep : project.edits)
        {
            if (ep == nullptr || (ep->lanes.empty() && ep->autoBefore.empty())) continue;
            const auto sig = lanesSignature (ep->lanes);
            const bool driven = follows && ep->id == playInfo.id && (engine.hasReplacedAutomation() || liveAutoSig != sig);
            // (3.27.1: only when this edit's lanes changed since the last look, or a control was left waiting - the look used to build every lane's key
            // 20 times a second for every edit with nothing happening)
            auto& seen = autoHoldSeen[ep->id];
            if (seen.sig == sig && seen.looked && ! seen.pending && ! driven) continue;
            // (3.27.1: a control that another play's automation drives right now - another edit's lane on the same control, a disc preview - waits too)
            const auto r = holdAutomatedControls (project, *ep, ! driven, [this] (const AutomationPlan::Item& it) { return engine.automationDrives (it); });
            seen.sig = sig; seen.looked = true; seen.pending = r.pending || driven;
            dirty = r.changed || dirty;
        }
        if (autoHoldSeen.size() > project.edits.size() + 16)                            // (edits that are gone)
            for (auto it = autoHoldSeen.begin(); it != autoHoldSeen.end();) it = project.findEdit (it->first) != nullptr ? std::next (it) : autoHoldSeen.erase (it);
        if (dirty) project.markDirty();
    }
    if (! follows) return;
    auto* e = project.findEdit (playInfo.id);
    if (e == nullptr) return;
    const auto sig = lanesSignature (e->lanes);
    if (liveAutoEdit != e->id) { liveAutoEdit = e->id; liveAutoSig = sig; return; }
    if (sig == liveAutoSig) return;
    liveAutoSig = sig;
    engine.replaceAutomation (e->id, automationPlanFor (project, *e));
}

juce::String AppContext::playEditGuide (const juce::Uuid& editId, double fromSec, double toSec, bool loop, bool goOnAfterLoop)
{
    PlayStartTimer timing (*this);
    auto* e = project.findEdit (editId);
    if (e == nullptr) return "That edit no longer exists";
    if (! e->guide.active()) return "This edit has no visual guide";
    const double rate = e->guide.sampleRate;
    const juce::int64 a = juce::jmax ((juce::int64) 0, (juce::int64) std::llround (fromSec * rate));
    const juce::int64 b = toSec < 0 ? a + (juce::int64) std::llround (kOpenEndSeconds * rate) : juce::jmax (a, (juce::int64) std::llround (toSec * rate));
    auto segs = segmentsForGuide (project, *e);
    const int ti = guideTrackIndex (project, e->guide);
    if (segs.empty() || ti < 0) return "The guide has no track to play on (its track is gone, and no other track has as many channels)";
    loop = loop && toSec >= 0 && b > a;
    const bool goOn = loop && goOnAfterLoop;
    setAlignOwner (project.alignOwnerFor (true, editId));
    transportFades (segs, a, b, rate, ! goOn);
    auto err = beginSession (*this, std::move (segs), a, b, rate, nullptr, loop, true, editId, goOn ? a + (juce::int64) std::llround (kOpenEndSeconds * rate) : -1);
    if (err.isNotEmpty()) return err;
    playInfo = { PlayInfo::Kind::Edit, e->windowId, editId, (double) a / rate }; playInfo.loopLen = loop ? (double) (b - a) / rate : 0.0;
    // the guide plays on its track's strip in the edit's mixer: if that strip cannot be heard just now, say why (rather than play silence)
    if (auto* m = project.mixerOfEdit (editId))
        if (auto* st = m->stripFor (project.tracks[(size_t) ti].id))
        {
            bool otherSolo = m->vcaSoloMask() != 0u;
            for (auto& sp : m->stripPool) otherSolo = otherSolo || (sp.get() != st && sp->solo.get());
            for (auto& bp : m->busPool) otherSolo = otherSolo || bp->solo.get();
            const auto nm = project.tracks[(size_t) ti].name;
            if (st->mute.get()) setNotice ("The guide plays on the " + nm + " strip, which is muted in this edit's mixer: switch its M off to hear it.");
            else if (otherSolo && ! st->solo.get()) setNotice ("Another strip is soloed in this edit's mixer, so the guide (on " + nm + ") may not be heard.");
        }
    return {};
}

juce::String AppContext::setEditGuide (const juce::Uuid& windowId, const juce::Uuid& takeId, const juce::Uuid& trackId, juce::Uuid* editOut)
{
    auto* w = project.findTakeWindow (windowId);
    if (w == nullptr) return "No take window";
    auto* g = w->findGroup (takeId);
    if (g == nullptr) return "That take no longer exists";
    const TakeFile* tf = nullptr;
    for (auto& f : g->files) if (f.trackId == trackId) tf = &f;
    if (tf == nullptr) return "This take has no audio on that track.";
    const double rate = g->sampleRate;
    if (rate <= 0.0 || g->lengthSamples <= 0) return "This take has no audio yet.";
    juce::int64 a = 0, b = g->lengthSamples;
    if (w->editTake == takeId && w->editIn >= 0.0 && w->editOut > w->editIn)         // marks 1 and 2 in this take: only that part
    {
        a = juce::jlimit ((juce::int64) 0, g->lengthSamples, (juce::int64) std::llround (w->editIn * rate));
        b = juce::jlimit ((juce::int64) 0, g->lengthSamples, (juce::int64) std::llround (w->editOut * rate));
    }
    if (b - a < (juce::int64) (0.1 * rate)) return "That part is too short to be a guide.";
    // the edit: the one this take window sends to (3 / 4); else one made from it; else the edit window used last; else the only edit; else a new one
    EditDef* e = project.findEdit (w->targetEdit);
    if (e == nullptr) for (auto& ep : project.edits) if (ep->windowId == windowId) { e = ep.get(); break; }
    if (e == nullptr && lastWorkWindowKey) if (const auto k = lastWorkWindowKey(); k.startsWith ("edit:")) e = project.findEdit (juce::Uuid (k.fromFirstOccurrenceOf (":", false, false)));
    if (e == nullptr && project.edits.size() == 1) e = project.edits.front().get();
    if (e != nullptr && ! e->isEmpty() && std::abs (e->sampleRate - rate) > 0.5)
        return "This take is " + juce::String (rate, 0) + " Hz but the edit is " + juce::String (e->sampleRate, 0) + " Hz.";
    if (e == nullptr) e = &project.addEdit (w->name + " - EDIT", windowId);
    if (project.findEdit (w->targetEdit) == nullptr) w->targetEdit = e->id;          // (so what 3 and 4 send goes to the same edit as the guide)
    EditGuide gd;
    gd.windowId = windowId; gd.takeId = takeId; gd.trackId = trackId;
    gd.takeName = w->displayName (*g);
    gd.trackName = tf->trackName;
    if (auto* t = project.findTrack (trackId)) gd.trackName = t->name;
    gd.file = tf->file; gd.numChannels = juce::jmax (1, tf->numChannels); gd.sampleRate = rate;
    gd.srcIn = a; gd.srcOut = b; gd.start = 0;
    e->guide = gd; e->showGuide = true;
    project.changed();
    if (editOut != nullptr) *editOut = e->id;
    return {};
}

juce::String AppContext::playRenders (const std::vector<RenderPlayItem>& items, double fromSec, double toSec, const juce::Uuid& token, int outFirst)
{
    PlayStartTimer timing (*this);
    double rate = 0.0; juce::int64 endAll = 0;
    std::vector<PlaySegment> segs;
    for (auto& it : items)
    {
        if (! it.file.existsAsFile() || it.frames <= 0 || it.rate <= 0.0) continue;
        if (rate <= 0.0) rate = it.rate; else if (std::abs (it.rate - rate) > 0.5) continue;               // another sample rate cannot be played together with these
        const juce::int64 D = (juce::int64) std::llround (it.startSeconds * rate);
        PlaySegment s;
        s.trackIndex = 0; s.file = it.file; s.srcOffset = -D; s.begin = D; s.end = D + it.frames; s.rate = it.rate;
        if (it.gain != 1.0f) s.gainSteps.push_back ({ D, 0, it.gain, it.gain });       // (4.8.0: the piece's own level)
        segs.push_back (std::move (s));
        endAll = juce::jmax (endAll, D + it.frames);
    }
    if (segs.empty() || rate <= 0.0) return "There is nothing to play (the renders are not ready)";
    const juce::int64 a = juce::jlimit ((juce::int64) 0, endAll, (juce::int64) std::llround (fromSec * rate));
    const juce::int64 b = toSec < 0 ? endAll : juce::jlimit (a, endAll, (juce::int64) std::llround (toSec * rate));
    if (b <= a) return "Nothing to play (empty range)";
    transportFades (segs, a, b, rate);
    noteTransport();
    auto session = std::make_unique<PlaybackSession> (std::vector<int> { 2 }, std::move (segs), a, b, rate, engine.getMaxBlock());
    session->directOut = juce::jmax (0, outFirst);
    auto err = engine.startPlayback (std::move (session), false);
    if (err.isEmpty()) playInfo = { PlayInfo::Kind::Other, juce::Uuid::null(), token, (double) a / rate };
    return err;
}

juce::String AppContext::playAb (const std::vector<RenderPlayItem>& items, int piece, double secondsIn, const juce::Uuid& token, int outFirst, std::shared_ptr<AbPlan>& plan)
{
    PlayStartTimer timing (*this);
    plan.reset();
    if (items.empty()) return "There is nothing to play (the renders are not ready)";
    const double rate = items.front().rate;
    std::vector<juce::int64> frames;
    for (auto& it : items)
    {
        if (! it.file.existsAsFile() || it.frames <= 0 || it.rate <= 0.0) return "A render is missing: press Render previews";
        if (std::abs (it.rate - rate) > 0.5) return "The pieces have different sample rates: they cannot be played as one";
        frames.push_back (it.frames);
    }
    auto p = std::make_shared<AbPlan> (frames);
    std::vector<PlaySegment> segs;
    for (size_t i = 0; i < items.size(); ++i)
    {
        const auto& pc = p->pieces[i];
        PlaySegment s;
        s.trackIndex = 0; s.file = items[i].file; s.srcOffset = -pc.begin; s.begin = pc.begin; s.end = pc.begin + pc.frames; s.rate = items[i].rate;
        segs.push_back (std::move (s));
        p->setGain ((int) i, items[i].gain);
    }
    const int pi = juce::jlimit (0, (int) items.size() - 1, piece);
    const auto& pc = p->pieces[(size_t) pi];
    const juce::int64 a = pc.begin + juce::jlimit ((juce::int64) 0, juce::jmax ((juce::int64) 0, pc.frames - 1), (juce::int64) std::llround (juce::jmax (0.0, secondsIn) * rate));
    noteTransport();
    auto session = std::make_unique<PlaybackSession> (std::vector<int> { 2 }, std::move (segs), a, p->length(), rate, engine.getMaxBlock());
    session->directOut = juce::jmax (0, outFirst);
    session->setAb (p);
    auto err = engine.startPlayback (std::move (session), false);
    if (err.isEmpty()) { playInfo = { PlayInfo::Kind::Other, juce::Uuid::null(), token, (double) a / rate }; playInfo.noFollow = true; plan = std::move (p); }
    return err;
}

juce::String AppContext::playRegionOriginal (const juce::Uuid& editId, const EditRegion& piece, juce::int64 fromSample, juce::int64 toSample, bool dead)
{
    PlayStartTimer timing (*this);
    if (project.findEdit (editId) == nullptr) return "That edit no longer exists";
    const auto limit = piece.sourceLength > 0 ? piece.sourceLength : piece.srcOut + (juce::int64) (60.0 * piece.sampleRate);
    const juce::int64 a = juce::jlimit ((juce::int64) 0, limit, fromSample);
    const juce::int64 b = juce::jlimit (a, limit, toSample);
    setAlignOwner (project.alignOwnerFor (true, editId));
    auto segs = segmentsForRegionOriginal (project, piece);
    if (dead) transportFades (segs, a, b, piece.sampleRate);                // (4.2.24: a millisecond at each end - no click where the sound begins or stops)
    auto err = beginSession (*this, std::move (segs), a, b, piece.sampleRate, nullptr, false, false, editId);
    if (err.isEmpty()) playInfo = { PlayInfo::Kind::Other, juce::Uuid::null(), piece.id, (double) a / piece.sampleRate };
    return err;
}

juce::String AppContext::playEditCopy (const EditDef& copy, double fromSec, double toSec)
{
    PlayStartTimer timing (*this);
    if (project.findEdit (copy.id) == nullptr) return "That edit no longer exists";
    double rate = copy.sampleRate > 0.0 ? copy.sampleRate : engine.getSampleRate();
    if (rate <= 0.0) rate = 48000.0;
    const juce::int64 a = juce::jmax ((juce::int64) 0, (juce::int64) std::llround (fromSec * rate));
    const juce::int64 b = juce::jmax (a, (juce::int64) std::llround (toSec * rate));
    auto segs = segmentsForEdit (project, copy);
    setAlignOwner (project.alignOwnerFor (true, copy.id));
    transportFades (segs, a, b, rate, true);
    auto err = beginSession (*this, std::move (segs), a, b, rate, automationPlanFor (project, copy), false, true, copy.id, -1, false);     // (not followed: it is not the project's edit)
    if (err.isEmpty()) { playInfo = { PlayInfo::Kind::Edit, copy.windowId, copy.id, (double) a / rate }; playInfo.loopLen = 0.0; }
    return err;
}

// ---- 4.2.24: the shuttle (see AppContext.h) ----------------------------------------------------------------------------------------------------
/** The stretch [a, b) of 'segs' goes into memory (or is there already: keep) and a session that plays it at the dial's speed is started, standing
    still at 'at'. a and b come back as the stretch really made (shortened when it would not fit in kShuttleBytes). */
static juce::String beginShuttle (AppContext& app, std::vector<PlaySegment> segs, juce::int64& a, juce::int64& b, juce::int64 at, double rate,
                                  std::shared_ptr<AutomationPlan> automation, const juce::Uuid& editId, AppContext::ShuttleKeep& keep, const juce::String& key)
{
    if (app.engine.isRecording()) return "the dial does nothing while a take records";
    if (b <= a || segs.empty()) return "there is nothing to play here";
    if (! editId.isNull() && ! app.wakeMixerOfEdit (editId))                  // (4.2.26: as beginSession - never through a mixer whose plug-ins have not been started)
        return "this edit's plug-ins have not been started yet (they are not started while a take is recording)";
    app.noteTransport();
    std::vector<int> counts;
    for (auto& t : app.project.tracks) counts.push_back (t.channelCount());
    at = juce::jlimit (a, b - 1, at);
    ShuttleAudio::fit (counts, segs, a, b, at, AppContext::kShuttleBytes);
    const auto k = key + ":" + juce::String (a) + ":" + juce::String (b) + ":" + juce::String ((int) counts.size());
    if (keep.audio == nullptr || keep.key != k || keep.audio->start != a || keep.audio->length != b - a)
    {
        keep.audio = ShuttleAudio::make (counts, segs, a, b);
        keep.key = k;
    }
    if (keep.audio == nullptr) return "there is nothing to play here";
    auto session = std::make_unique<PlaybackSession> (counts, std::move (segs), a, b, rate, app.engine.getMaxBlock());
    session->automation = std::move (automation);
    session->editId = editId;                                              // (through the edit's own mixer, as its ordinary play)
    session->setShuttle (keep.audio, at);
    return app.engine.startPlayback (std::move (session), false);
}

juce::String AppContext::shuttleEditCopy (const EditDef& copy, double fromSec, double toSec, double atSec, ShuttleKeep& keep, const juce::String& key)
{
    PlayStartTimer timing (*this);
    if (project.findEdit (copy.id) == nullptr) return "that edit no longer exists";
    double rate = copy.sampleRate > 0.0 ? copy.sampleRate : engine.getSampleRate();
    if (rate <= 0.0) rate = 48000.0;
    juce::int64 a = juce::jmax ((juce::int64) 0, (juce::int64) std::llround (fromSec * rate));
    juce::int64 b = juce::jmax (a, (juce::int64) std::llround (toSec * rate));
    setAlignOwner (project.alignOwnerFor (true, copy.id));
    auto err = beginShuttle (*this, segmentsForEdit (project, copy), a, b, (juce::int64) std::llround (atSec * rate), rate, automationPlanFor (project, copy), copy.id, keep, key);
    if (err.isEmpty()) { playInfo = { PlayInfo::Kind::Edit, copy.windowId, copy.id, (double) a / rate }; playInfo.loopLen = 0.0; playInfo.noFollow = true; }
    return err;
}

juce::String AppContext::shuttleRegionOriginal (const juce::Uuid& editId, const EditRegion& piece, juce::int64 fromSample, juce::int64 toSample, juce::int64 atSample,
                                                ShuttleKeep& keep, const juce::String& key)
{
    PlayStartTimer timing (*this);
    if (project.findEdit (editId) == nullptr) return "that edit no longer exists";
    const auto limit = piece.sourceLength > 0 ? piece.sourceLength : piece.srcOut + (juce::int64) (60.0 * piece.sampleRate);
    juce::int64 a = juce::jlimit ((juce::int64) 0, limit, fromSample);
    juce::int64 b = juce::jlimit (a, limit, toSample);
    setAlignOwner (project.alignOwnerFor (true, editId));
    auto err = beginShuttle (*this, segmentsForRegionOriginal (project, piece), a, b, atSample, piece.sampleRate, nullptr, editId, keep, key);
    if (err.isEmpty()) playInfo = { PlayInfo::Kind::Other, juce::Uuid::null(), piece.id, (double) a / piece.sampleRate };
    return err;
}

void AppContext::redrawWaveforms (const std::vector<juce::File>& files)
{
    const auto dir = project.projectFolder().getChildFile ("Waveforms");
    int n = 0;
    for (auto& f : files)
    {
        wavestore::fileFor (dir, f, ".fwave").deleteFile(); wavestore::fileFor (dir, f, ".fwave2").deleteFile();
        wavestore::fileFor (dir, f, ".fwcol").deleteFile();
        waveColors.forget (f);
        redrawLog.push_back ({ ++redrawStamp, f.getFullPathName() });
        ++n;
    }
    if (redrawLog.size() > 4000) redrawLog.erase (redrawLog.begin(), redrawLog.begin() + 2000);
    setNotice (n == 0 ? juce::String ("There are no waveforms to re-draw here") : "Re-drawing " + juce::String (n) + (n == 1 ? " waveform..." : " waveforms..."));
    project.sendChangeMessage();
}

void AppContext::forgetWaveforms (const std::vector<juce::File>& files)
{
    for (auto& f : files)
    {
        waveColors.forget (f);
        redrawLog.push_back ({ ++redrawStamp, f.getFullPathName() });
    }
    if (redrawLog.size() > 4000) redrawLog.erase (redrawLog.begin(), redrawLog.begin() + 2000);
}

std::vector<juce::File> AppContext::audioFilesOfWindow (const juce::String& key) const
{
    std::vector<juce::File> v;
    auto add = [&v] (const juce::File& f) { if (f != juce::File() && std::find (v.begin(), v.end(), f) == v.end()) v.push_back (f); };
    const auto id = juce::Uuid (key.fromFirstOccurrenceOf (":", false, false));
    if (key.startsWith ("edit:"))
    {
        if (auto* e = const_cast<Project&> (project).findEdit (id))
        {
            for (auto& r : e->regions) for (auto& f : r.files) add (f.file);
            for (auto& r : e->overdubs) for (auto& f : r.files) add (f.file);
        }
    }
    else if (key.startsWith ("take:"))
    {
        if (auto* w = const_cast<Project&> (project).findTakeWindow (id))
            for (auto& g : w->groups) for (auto& f : g.files) add (f.file);
    }
    return v;
}

void AppContext::setShowInsertFlag (bool on)
{
    showInsertFlag = on;
    if (auto* st = props.getUserSettings()) { st->setValue ("showInsertFlag", on); props.saveIfNeeded(); }
    project.sendChangeMessage();
}

void AppContext::setTrimSlip (bool left, bool right)
{
    trimSlipLeft = left; trimSlipRight = right;
    if (auto* st = props.getUserSettings()) { st->setValue ("trimSlipLeft", left); st->setValue ("trimSlipRight", right); props.saveIfNeeded(); }
}

void AppContext::changeTrimWaveZoom (float factor)
{
    trimWaveZoom = juce::jlimit (0.25f, 40.0f, trimWaveZoom * factor);
    if (auto* st = props.getUserSettings()) { st->setValue ("trimWaveZoom", (double) trimWaveZoom); props.saveIfNeeded(); }
    trimWaveZoomChanged.sendChangeMessage();           // only the Trim windows redraw
}

void AppContext::setPlayheadFollows (bool on)
{
    playheadFollows = on;
    if (auto* st = props.getUserSettings()) { st->setValue ("playheadFollows", on); props.saveIfNeeded(); }
    project.sendChangeMessage();                       // windows redraw their button
}

void AppContext::stopPlayback (bool quick)
{
    const bool wasPlaying = engine.isPlaying();
    BusyLabel busy ("stopping playback");
    if (wasPlaying) noteTransport();
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    const double firstSound = wasPlaying ? engine.playbackFirstSoundMs() : 0.0;
    if (playheadFollows && engine.isPlaying() && ! engine.playbackFinished() && ! playInfo.noFollow)      // stopped by hand: the playhead stays where it got to
    {
        const double pos = playInfo.startSeconds + playedSeconds();
        if (playInfo.kind == PlayInfo::Kind::Take)
        {
            if (auto* w = project.findTakeWindow (playInfo.windowId))
            {
                if (playInfo.windowTimeline) { w->setPlayhead (pos); project.sendChangeMessage(); }
                else if (auto* g = w->findGroup (playInfo.id)) { w->setPlayhead (g->startSeconds + pos); project.sendChangeMessage(); }
            }
        }
        else if (playInfo.kind == PlayInfo::Kind::Edit)
        {
            if (auto* e = project.findEdit (playInfo.id)) { e->playheadSeconds = pos; project.sendChangeMessage(); }
        }
    }
    engine.stopPlayback (quick);                       // (quick: a press of Space or Stop - the tidying up of the play is left to a thread of its own)
    playInfo = {};
    freeRetiredMixersSoon();                           // (mixers retired while it played waited for this)
    // (no save after Stop any more: the automatic save waits for a quiet moment - see autosaveIfIdle)
    const auto stopMs = juce::Time::getMillisecondCounterHiRes() - t0;
    if (wasPlaying && (lastPlayStartMs > 60.0 || firstSound > 600.0 || stopMs > 40.0))      // (only when something was slow: the log is not filled with every press)
        juce::Logger::writeToLog ("Play / Stop timing: Play took " + juce::String (juce::roundToInt (lastPlayStartMs)) + " ms of the screen's time, the first sound came after "
                                  + (firstSound > 0.0 ? juce::String (juce::roundToInt (firstSound)) + " ms" : juce::String ("(not yet)")) + ", Stop took " + juce::String (juce::roundToInt (stopMs)) + " ms");
    lastPlayStartMs = 0.0;
}

double AppContext::playheadSeconds() const
{
    if (! engine.isPlaying() || playInfo.kind == PlayInfo::Kind::None) return -1.0;
    return playInfo.startSeconds + playedSeconds();
}

double AppContext::playheadSecondsSmooth() const
{
    if (! engine.isPlaying() || playInfo.kind == PlayInfo::Kind::None) return -1.0;
    return playInfo.startSeconds + engine.playbackTimelineSeconds (true);       // (round a loop; straight on once the loop is let go of)
}

double AppContext::playedSeconds() const
{
    return engine.playbackTimelineSeconds (false);       // in a loop the playhead goes round and round; once the loop is let go of it goes straight on
}

juce::String AppContext::copyMarkedToEdit (const juce::Uuid& windowId, bool atEditPlayhead, juce::Uuid* editIdOut, bool insert)
{
    auto* w = project.findTakeWindow (windowId);
    if (w == nullptr) return "No take window";
    auto* g = w->findGroup (w->editTake);
    if (g == nullptr || w->editIn < 0.0 || w->editOut <= w->editIn)
        return "Press 1 (edit IN) and 2 (edit OUT) in the same take first.";

    const double rate = g->sampleRate;
    EditRegion r;
    r.windowId = windowId; r.takeId = g->id; r.takeName = w->displayName (*g); r.sampleRate = rate; r.barIn = g->barIn; r.barOut = g->barOut;
    r.srcIn  = juce::jlimit ((juce::int64) 0, g->lengthSamples, (juce::int64) std::llround (w->editIn * rate));
    r.srcOut = juce::jlimit ((juce::int64) 0, g->lengthSamples, (juce::int64) std::llround (w->editOut * rate));
    if (r.srcOut - r.srcIn < (juce::int64) (0.001 * rate)) return "The marked part is too short.";

    EditDef* e = project.findEdit (w->targetEdit);
    if (e == nullptr) { e = &project.addEdit (w->name + " - EDIT", windowId); w->targetEdit = e->id; }
    if (! e->isEmpty() && std::abs (e->sampleRate - rate) > 0.5)
        return "This take is " + juce::String (rate, 0) + " Hz but the edit is " + juce::String (e->sampleRate, 0) + " Hz.";

    // the edit keeps its own list of files, so it keeps working even if the take is later removed from the take window
    for (auto& f : g->files) r.files.push_back ({ f.trackId, f.trackName, f.file, f.numChannels });
    r.sourceLength = g->lengthSamples;
    const juce::int64 at = (juce::int64) std::llround (juce::jmax (0.0, e->playheadSeconds) * rate);
    const auto pieceLen = r.length();
    if (w->overdub)             e->addOverdub (r, at);
    else if (atEditPlayhead && insert)
    {
        e->insertRegionAt (r, at);
        setNotice ("Inserted at " + juce::String ((double) at / rate, 2) + " s: everything after it moved " + juce::String ((double) pieceLen / rate, 2) + " s later.");
    }
    else if (atEditPlayhead)
    {
        juce::int64 gone = 0;
        e->overwriteRegionAt (r, at, &gone);
        setNotice ("Placed at " + juce::String ((double) at / rate, 2) + " s: replaced " + juce::String ((double) gone / rate, 2) + " s of the edit (Shift + 4 inserts instead and moves the rest later).");
    }
    else                        e->insertRegion (r);
    // the edit may have its own track order: every track of the take goes to ITS row there (by identity, never by the row it had in the take window),
    // and a track the edit does not list yet is added at the bottom, so no audio is ever hidden or put on the wrong track
    if (! e->trackIds.empty())
        for (auto& f : g->files)
            if (std::find (e->trackIds.begin(), e->trackIds.end(), f.trackId) == e->trackIds.end()) e->trackIds.push_back (f.trackId);
    // 4.2.11 (asked for on 8 December 2026): the take's bar marks inside the part sent come along into the edit's bars lane, each where its
    // music now is (BarMarks.h: bringBarMarks). Not with an overdub: that is laid over music that has its own.
    if (! w->overdub && ! g->barMarks.empty())
        for (auto& placed : e->regions)
            if (placed.id == r.id)
            {
                bringBarMarks (e->barMarks, g->barMarks, (double) placed.srcIn / rate, (double) placed.srcOut / rate, (double) placed.startSample / rate);
                break;
            }
    // (the 1 / 2 marks stay where they are after the take is sent: they are only replaced by new ones, or taken away with 5)
    project.changed();
    if (editIdOut) *editIdOut = e->id;
    return {};
}

EditDef& AppContext::makeEdit (const juce::String& name)
{
    auto& e = project.addEdit (name, juce::Uuid::null());
    project.changed();
    return e;
}

void AppContext::shutdown()
{
    takeDisplayHub.reset();
    if (engine.isRecording()) engine.stopRecording();
    stopPlayback();
    stopTempoClick();                                  // (4.0.0)
    endVersionViews();                                 // 3.54.0: every mixer is the working one again before the last save
    closing::step ("playback stopped");
    finishTakesBeforeClosing();                        // 3.46.1: before the last save, and before the closing safety net starts to count
    closing::step ("recordings made sure of on the disk");
    project.preampDriver = std::make_shared<NullPreampDriver>();
    closing::step ("preamp connections handed over to close");
    plugins.closeAllEditors();
    closing::step ("plug-in windows closed");
    takeMatch.stop();                                  // 3.17.0: the background take analysis stops first (it was what kept a closed Fermata running)
    usedParts.stop();                                  // (4.2.9: and the already-used overlay)
    musicFind.stop();                                  // (4.2.0: and the music finder)
    closing::step ("take matching stopped");
    closingProgram = true;
    if (! skipFinalSave) { juce::String err; saveNow (false, &err); }     // (a failure is in the log; no message box can be shown while the program closes - Save and quit asks before it gets here)
    else { waitForSaves(); retryFailedSave(); }      // "Quit without saving" keeps what was saved automatically: so it must really be on the disk
    settleTempoMaps();                                 // 4.0.0: a tempo map changed and not saved (quit without saving) is kept beside the others
    closing::step (skipFinalSave ? "automatic saves made sure of (quit without saving)" : "project saved");
    if (auto* s = props.getUserSettings())
        if (auto xml = devices.createStateXml()) { s->setValue ("audioDevice", xml.get()); }
    props.saveIfNeeded();
    closing::step ("settings saved");
    devices.removeAudioCallback (&engine);
    devices.closeAudioDevice();
    closing::step ("audio device closed");
}
} // namespace td
