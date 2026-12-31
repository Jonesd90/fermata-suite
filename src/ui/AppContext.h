#pragma once
#include "../core/TalkbackKey.h"
#include "../core/KeyWatch.h"
#include "../core/SpacePresses.h"
#include "../core/PreampMemory.h"
#include "Uikit.h"
#include "WaveColor.h"
#include "LiveWaveColours.h"
#include "TuningLine.h"
#include "WindowPlace.h"
#include "../core/WaveShape.h"
#include "PluginHost.h"
#include "../core/SessionClock.h"
#include "../core/SaveWriter.h"
#include "StallWatch.h"
#include "TakeMatchService.h"
#include "MusicFindService.h"
#include "UsedParts.h"
#include "ClosingLog.h"
#include "DeviceGuard.h"
#include "OnceSavedBin.h"

namespace td::keymap { struct Key; }          // (3.69.0: KeyMap.h)
namespace td::takeversions { class Search; }  // (4.2.7: TakeVersions.h)

namespace td
{
class TakeDisplayHub;
class SurfaceController;

/** What the Bounce Out window is asked to bounce. */
struct BounceContext
{
    enum class Kind { Edit, Take } kind = Kind::Edit;
    juce::Uuid id;                          // the edit, or the take window
    std::vector<juce::Uuid> selected;       // Edit: the pieces selected in the edit window
    juce::String defaultName;
};

/** Windows with level meters get told (about 30 times a second) when fresh peaks are available in AppContext::inPeaks / outPeaks. */
struct PeakListener { virtual ~PeakListener() = default; virtual void peaksUpdated() = 0; };

/** Everything the windows share. Owned by the application object. */
struct AppContext : private juce::Timer, private juce::ChangeListener
{
    AppContext();
    ~AppContext() override;

    /** Peak of every driver input (before any fader) and driver output (after the faders) since the previous update. Read once, then shared by every meter. */
    std::vector<float> inPeaks, outPeaks;
    juce::ListenerList<PeakListener> peakListeners;
    /** 3.70.0: the highest peak of each driver input since it was last reset (the headroom shown on the main window's input strips, for setting
        the preamps' gain in a rehearsal). Kept here, not by the strips, so it holds whatever window is open; reset only by the user. */
    std::vector<float> inHeld;
    void resetHeldPeaks (int input = -1)                    // (-1: every input)
    {
        for (size_t i = 0; i < inHeld.size(); ++i) if (input < 0 || (int) i == input) inHeld[i] = 0.0f;
    }
    float heldPeak (int input) const { return juce::isPositiveAndBelow (input, (int) inHeld.size()) ? inHeld[(size_t) input] : 0.0f; }

    /** How much the drawn waveforms are enlarged (the . and , keys in the take, edit and trim windows). Display only: the audio is never touched. */
    float waveZoom = 1.0f;
    void changeWaveZoom (float factor) { waveZoom = juce::jlimit (0.25f, 40.0f, waveZoom * factor); project.sendChangeMessage(); }

    /** 3.27.0: compressed waveforms (display only: never what is heard) - 0 off, 1 light, 2 medium, 3 strong (see waveshape). Remembered on this computer.
        'waveCompressLast': the strength a click on the button switches on.
        3.90.0 (asked for on 3 December 2026: "I usually WANT compressed view in the edit window, but DONT want it in the trim editor"): the take, edit and
        trim windows each have their own (indexed by WaveWin); until one is changed, each has what the one shared setting had. */
    enum WaveWin { waveTake = 0, waveEdit = 1, waveTrim = 2 };
    int waveCompress[3] = { 0, 0, 0 }, waveCompressLast[3] = { 2, 2, 2 };
    void setWaveCompress (WaveWin win, int strength);
    float waveShape (WaveWin win) const noexcept { return waveshape::exponentFor (waveCompress[win]); }
    /** The compress-waveforms button's right-click menu: Off, Light, Medium, Strong. */
    void showWaveCompressMenu (WaveWin win, juce::Component* target);

    /** WaveColour: the waveforms are coloured by what is in them (pitch = hue, tonal = vivid, a thump below 100 Hz = black). Off by default; the rainbow button in the take and edit windows. */
    /** 3.67.0: a take records, or is being finished on the disk (kept by the watcher in AppContext's constructor): the background readers of take
        files - the waveform colours', the tuning line's - hold off while it is true. (Declared before them: they read it from their threads.) */
    std::atomic<bool> takesBusy { false };
    bool waveColour = false;                             // (4.2.23: true while ANY window has its WaveColour on - see waveColourOn)
    /** 4.2.23 (asked for on 18 December 2026: "can we make it so that the colour WAV profiles are switched on and off individually per take or edit
        window, at the moment it seems like it is a global switch? each window should be able to display it's own preference"): WaveColour is each
        take window's and each edit window's own, off until it is switched on there, and kept with the project the way a window's place is
        (Project::windowBounds, "wavecolour:" and the window's id). */
    bool waveColourOn (const juce::Uuid& windowId) const { return project.windowBounds.count (waveColourKey (windowId)) != 0; }
    void setWaveColourOn (const juce::Uuid& windowId, bool on);
    void refreshAnyWaveColour();                         // after a project is opened, or a switch: waveColour, and the engine's feed for takes being recorded
    static juce::String waveColourKey (const juce::Uuid& windowId) { return "wavecolour:" + windowId.toString(); }
    // 4.2.23: colours that arrive are shown at most twice a second (once a second while more are on their way). Every file that was ready used
    // to tell every window at once - a take window of an orchestral project asks for hundreds, and the windows drew themselves over and over
    // (the log of 18 December 2026: 25 slow redraws in 12 seconds, and Space waiting behind them).
    bool coloursArrived = false; juce::uint32 coloursShownAt = 0;
    void showArrivedColours();
    WaveColorCache waveColors;
    /** 3.59.0: WaveColour while a take records - the engine feeds what it records (setLiveFeeds, while WaveColour is on) and this colours it as
        it comes in; a finished take's colours go straight to waveColors (see takeInFinishedTakes). */
    LiveWaveColours liveColours;
    /** 3.63.0 (asked for on 23 November 2026): the tuning line (src/ui/TuningLine.h) - the ensemble's tuning across each take, in a lane under the
        take banners of the take and edit windows. Shown or hidden (the Tuning button; remembered on this computer); Absolute (cents from A = the Hz
        set) or Relative (from the take's starting pitch; in an edit, from the edit's) and the tracks it is measured from are the project's own
        (kept in its Analysis folder, "Tuning.settings"). Measured live while a take records (only while it is shown: the engine's feeds run while
        WaveColour or the tuning line is on); other takes from their files, in the background, never while a take records. */
    bool tuningShow = false;
    tuning::Settings tuningSet;
    tuning::Store tuningStore;
    tuning::Live liveTuning;
    void setTuningShow (bool on);
    void setTuningSettings (const tuning::Settings& s);
    void showTuningMenu (juce::Component* target, bool editWindow);
    /** A take's line: the live one while it records (or is being finished), else the stored one; nothing while it is not known yet (it is then
        read or measured in the background: tuningStore.generation goes up when it is). */
    std::shared_ptr<const tuning::Line> tuningOf (const TakeGroup& g)
    {
        if (auto l = liveTuning.lineFor (g.id)) return l;
        return tuningStore.get (g, tuning::sourceOf (g, tuningSet));
    }
    /** The take window's timer, while a take records into it: the take's feeds go to the live tuning line (while it is shown). */
    void watchTuning (const TakeGroup& recording);
    /** 3.61.0 (asked for on 23 November 2026): how readily a knock is drawn black in WaveColour - 0 Normal (as before), 1 Light, 2 Medium, 3 Strong
        (knockweight, src/ui/WaveColor.h). The same in every window; remembered on this computer; the WaveColour button's right-click menu. */
    int waveKnock = 0;
    void setWaveKnock (int weight);
    void showWaveColourMenu (juce::Component* target, const juce::Uuid& windowId = juce::Uuid::null());      // (4.2.23: the window whose colours a choice switches on)
    /** The colours of this file's waveform, or nothing while it is not wanted or not worked out yet (it is being worked out in the background). */
    std::shared_ptr<const WaveColorData> waveColourOf (const juce::Uuid& windowId, const juce::File& f) { return waveColourOn (windowId) ? waveColors.get (f) : nullptr; }

    // (3.15.0: the closing::Mark between the members log, as Fermata closes, how long each one took to go - see ClosingLog.h)
    closing::Mark closedProject { "project freed: mixers and plug-ins unloaded, preamp connections let go" };
    Project project;
    closing::Mark closedDevices { "audio device manager closed" };
    GuardedDeviceManager devices;                       // 3.31.0: JUCE's manager with its driver types wrapped - it never changes the device by itself (DeviceGuard.h)
    std::unique_ptr<DeviceGuard> deviceGuard;           // asks before any change of device (made in the constructor, started once the device is open)
    closing::Mark closedEngine { "audio engine stopped" };
    AudioEngine engine { project };
    closing::Mark closedPlugins { "plug-in host closed" };
    PluginHost plugins;
    closing::Mark closedTakeMatch { "take matching stopped" };
    /** The fingerprints of the takes and their alignments, for "the same place in another take" (3.4.0): made in the background, kept in the project's Analysis folder. */
    TakeMatchService takeMatch { project, engine };
    // 4.2.0: where the music is in each take (MusicFindService.h): looked for between takes, for the take windows it is switched on for
    MusicFindService musicFind { project, engine };
    usedparts::Service usedParts { project, engine, takeMatch };      // 4.2.9: the take windows' "already used" overlay (UsedParts.h)
    /** The overlay's setting (one for every take window, kept with the user's settings; on to begin with). */
    bool usedOverlayOn() { auto* st = props.getUserSettings(); return st == nullptr || st->getBoolValue ("usedOverlay", true); }
    void setUsedOverlay (bool on) { if (auto* st = props.getUserSettings()) { st->setValue ("usedOverlay", on); props.saveIfNeeded(); } usedParts.lookNow(); }
    int musicGen = 0;                                   // goes up when a take's music has been found: the take windows draw again
    /** Switches the music finder on or off for a take window (on: its takes are looked at between takes, and the rest of each is greyed). */
    void setFindMusic (const juce::Uuid& takeWindowId, bool on);
    /** A take's music set by hand (the take's menu): what 0 = find it again, 1 = the whole take, 2 = none in it. */
    void setTakeMusic (const juce::Uuid& takeWindowId, const juce::Uuid& takeId, int what);
    /** Opens the Exports window on its Full Session Export page, for this take window. Set by the application. */
    std::function<void (const juce::Uuid& takeWindowId)> showSessionExport;
    // 4.2.7: the other versions of a marked part, in a take window (TakeVersions.h): the search of each take window that has one, a request to a
    // take window to go to a place in a take (with marks 1 and 2 put on it), and the list window
    std::map<juce::Uuid, std::shared_ptr<takeversions::Search>> takeSearches; int takeSearchGen = 0;
    struct TakeGoTo { juce::Uuid windowId, takeId; double from = 0.0, to = 0.0; } takeGoTo; int takeGoToGen = 0;
    std::function<void (const juce::Uuid& takeWindowId)> showTakeVersions;
    std::function<void()> showSmartOrganiser;           // 4.2.6: the Smart Organiser window (right-click a take window's Smart Organiser box)
    juce::Uuid sessionExportWindow = juce::Uuid::null();   // the take window the Full Session Export page was last asked for (null: none asked)
    bool sessionExportWanted = false;                      // the Exports window is to show that page (it looks at this on its timer)
    closing::Mark closedRest { "the rest of the program's helpers freed" };
    juce::ApplicationProperties props;

    // windows (set by the application)
    std::function<void (const juce::Uuid&)> showTakeWindow, showMixer, showEdit;
    /** The T / E / M squares of the menu bar: bring the take / edit / mixer window used last ("take", "edit", "mixer") to the front (opening it if need be); and which kind the person is working in now ("" = none). */
    std::function<void (const juce::String& kind)> focusRecent;
    std::function<juce::String()> activeKind;
    /** The light after Take Window / Edit Window / Mixer in the menu bar, for "take", "edit" or "mixer": 0 none open, 1 open, 2 the one in use, 3 minimised. */
    std::function<int (const juce::String& kind)> windowLight;
    /** Makes sure the edit's window exists WITHOUT taking the focus: a new one opens behind 'stayInFront' (a window of the caller); an open one is left alone. */
    std::function<void (const juce::Uuid& editId, juce::Component* stayInFront)> showEditBehind;
    std::function<void (const juce::Uuid& editId, const juce::Uuid& regionId, bool atEnd)> showTrim;   // trim the join BEFORE this region (atEnd: the END of the edit; the region is then the last one)
    std::function<void (const juce::String& key)> closeWindowByKey;                        // closes a window by its key ("edit:<id>", "take:<id>", ...)
    /** Deletes the edit / take window AND its .fmedit / .fmtake file (the caller has already asked the person). Its windows are closed first; recordings are never touched. */
    void deleteWindowAndFile (bool isEdit, const juce::Uuid& id);
    std::function<void (const juce::Uuid& editId)> closeTrim;                              // closes the trim window of that edit
    /** 3.16.0: every edit whose sound no longer begins at 0:00 (or at its "Leave space before the first edit") is moved there as a whole - see
        EditDef::anchorStart. Not while a mouse button is down (a drag in progress), something plays, a dialog is up, or that edit's trim window is open
        (they work on the positions as they are); it is done on the next tick after. 'always': regardless (a project just opened). */
    void anchorEdits (bool always = false);
    /** 4.2.19: whatever has been changed up to now is a step of the undo history from this moment - not half a second after the last change, as
        the ticker makes them. The trim editor's Accept: the step is exactly what was accepted, and nothing done a moment later is caught in it.
        'anchor': the edits are first moved to begin at 0:00 where they do not (as the ticker does before every step), so that is in the same
        step. Nothing while a dialog is trying something out (undoHold). */
    void undoStepNow (bool anchor);
    /** 3.17.0: while a project opens, each step is logged with its time (see StepTimer); null otherwise. */
    StepTimer* openSteps = nullptr;
    void openStep (const juce::String& what) { if (openSteps != nullptr) openSteps->step (what); }
    std::function<void()> showDesign, showAudioSettings, refreshTitles, showBridge, showMedia;
    std::function<void (const juce::Uuid&)> showScope;
    std::function<void()> showOrganiser;
    std::function<void()> showTakeDisplay;
    std::function<void()> showMastering;                // the EXPORTS window (3.76.0: what was called the Mastering window - Listening copy, Virtual Master, DDP, Atmos; its code keeps the name)
    std::function<void()> showMasteringNow;             // 3.76.0: the top row's Mastering - the spectrogram window (showSpecEdit) as it is, or for the piece worked on last
    std::function<void (const juce::Uuid& editId)> showSpecEdit;     // 3.74.0: the Spectrogram Editing window (SpecEditWindow.h) for this piece - one window; open already: it takes the piece

    // ---- the Take Display (take number, time of day and time left, on other screens) ----
    struct TakeDisplaySettings
    {
        juce::String line;                              // the project: usually an artist name or an album title
        int logoMode = 0;                               // 0 = the Fermata mark, 1 = no logo, 2 = an image file
        juce::String logoPath;
        int timerMode = 0;                              // 0 = the session ends at a time of day, 1 = the session has a length
        juce::String endAtText = "17:00", lengthText = "03:00";
        juce::int64 endMs = 0;                          // when the session ends (ms since 1970); 0 = no countdown
    } takeDisplay;
    void saveTakeDisplay();
    juce::String setSessionEndAt (const juce::String& hhmm);      // returns an error message or ""
    juce::String setSessionLength (const juce::String& hhmm);
    void clearSessionTimer();
    /** Seconds left (negative when over time). False if no countdown is set. */
    bool sessionSecondsLeft (juce::int64& seconds) const;
    std::unique_ptr<TakeDisplayHub> takeDisplayHub;

    // ---- preamp memory: the full preamp state is written next to the project every second; opening the project later offers to restore it ----
    struct PreampMemoryTicker : juce::Timer { std::function<void()> fn; void timerCallback() override { if (fn) fn(); } } preampTicker;
    std::shared_ptr<bool> anemanAlive = std::make_shared<bool> (true);
    bool preampChecked = true, preampAsking = false, haveWrittenPreamps = false;
    int preampWaitTicks = 0;
    PreampMemory lastWrittenPreamps;
    juce::File preampMemoryFile() const;
    void preampMemoryTick();
    void askRestorePreamps (const PreampMemory& stored, const std::vector<int>& differing);

    // ---- talkback: numpad + opens the CR mic (tap = latch, hold = momentary), numpad - switches playback to the TB speakers on / off ----
    void setCrMicInput (int inputIndex, bool on);        // adds or removes one input from the CR mic (any number can be on)
    void setTbPair (int firstOutput, bool on);           // a talkback pair starting at this output (it and the next; mono on the last output); any number of pairs
    bool talkbackReady() const { return ! project.crMicInputs.empty() && ! project.tbOutputs.empty(); }
    bool crMicOpen() const { return crWanted && talkbackReady(); }              // what the screens show (only when it really is routed)
    bool tbPlaybackOn() const { return tbWanted && ! project.tbOutputs.empty(); }
    std::function<juce::Rectangle<int>()> mainWindowArea;                      // set by the application: where the main window is
    void applyTalkback();
    /** LTC (timecode as audio): the input it arrives on / the output it is sent on, from the project's settings. */
    void applyLtc (bool restartOutput = false);
    /** 3.67.0: how late MIDI timecode arrives on this computer, in milliseconds - a setting of the computer (its network and rtpMIDI), not of a
        project. Measured from the LTC IN menu. */
    double mtcInOffsetMs();
    void setMtcInOffsetMs (double ms);
    /** Chooses the driver input that carries LTC (-1 = none). The LTC track (recorded with every take) is made if there is none, and gets that input. */
    void setLtcInput (int inputChannel);
    /** The LTC track of the project (nullptr if there is none yet). */
    TrackDef* ltcTrack();
    TalkbackKey crKey;
    // ---- remote control (Stream Deck): the same talkback logic with a 1 second hold, and the transport / mixer actions ----
    TalkbackKey remoteCrKey;
    bool remoteCrDown = false;
    void remoteTalk (bool down);                         // the Talk key went down / up
    void remotePlayback() { if (! project.tbOutputs.empty()) tbWanted = ! tbWanted; }
    void remoteRecord();                                 // start (green) / stop (red) a take in the take window used last (only an open one: counterTakeWindow)
    /** What R or Record says when there is no open take window to record into (none made yet, or all of them closed). */
    juce::String noTakeWindowNotice (const juce::String& what) const;
    /** Space and R, watched straight from the keyboard 60 times a second (like the talkback keys) so that they work from every window of the program,
        whichever window or button has the keyboard: Space stops the recording, R starts one (in the take window used last). Not while a text box is
        being typed in, not with Shift / Ctrl / Alt held, not in a window whose R has its own job (the edit window, the process windows), and only
        while Fermata is the program in front. */
    void pollTransportKeys();
    // ---- 4.2.23: Space while the screen is busy (core/SpacePresses.h has the story). keyWatch sees the key from a thread of its own and silences
    //      what plays at once (never a recording); the stop is finished here when this thread is free. And one press is one action: every window's
    //      Space goes through spacePressSkipped() (it is what spaceIsForRecording() asks), which drops a press made while an earlier one had not
    //      been answered yet. A press that had to wait is written to the log with how long.
    KeyWatch keyWatch;
    SpacePresses spacePresses;                                        // (this thread's)
    static constexpr int kSpaceLateMs = 150, kSpaceGraceMs = 300;     // a press that waited this long "had to wait"; then a moment more counts as before its answer
    static constexpr int kSpaceSkewMs = 32;                           // the watcher's clock reading and the time on the press's own key message: two ticks apart at most
    int quickStops = 0;                                               // the stops the watcher made, counted: a window that plays again by itself when its sound ENDS (the Trim
                                                                      // window's Loop) does not after one of these - it was a stop by hand
    std::atomic<bool> spaceIsTransport { false };                     // Space would play or stop now: no text box has the keyboard, no menu is open, a window of ours is in front
    std::atomic<bool> quickStopBegun { false };                       // the watcher silenced what played: finishQuickStop has it to finish
    std::atomic<juce::uint32> quickStopTick { 0 };                    // ... for a press it saw then
    std::shared_ptr<std::atomic<bool>> watchAlive = std::make_shared<std::atomic<bool>> (true);
    void watchedSpacePressed (juce::uint32 at);                       // ON THE WATCHER'S THREAD
    void finishQuickStop();
    bool spacePressSkipped();                                         // a window's Space handler asks before it plays or stops: true = not this window's to act on
    /** For tools/fit-check only: the watcher's stop finished by this thread with nothing playing (it must not mind), and the presses it then
        answers - the one the watcher saw is dropped, one made after it is carried out. What it found, for the log. */
    juce::String checkQuickStopFinish();
    bool spaceWasDown = false, rWasDown = false;
    bool spaceHeldAfterStop = false;                     // the Space that stopped a recording is still held: no window acts on it
    static bool typingInTextBox();
    static bool rKeyHasOwnJobHere (const keymap::Key& key);     // (3.69.0: the key that does R's job now)
    void remotePlayPause();                              // plays in the window you used last (take or edit), or stops
    void remoteMixer (int index) { if (toggleMixerAt) toggleMixerAt (index); }
    std::function<void (int)> toggleMixerAt;             // set by the application: opens / closes the mixer with this index (0 = the processing mixer)
    std::function<bool (int)> mixerOpenAt;
    // ---- the Stream Deck + XL (see core/RemoteDesk.h) ----
    /** Windows by name: "bridge", "pitchpipe", "click", "take", and (2.97) "editwin", "takedisplay", "organiser", "media", "mastering". State: 0 not open, 1 open and shown,
        3 open but minimised. Toggle: opens it, or closes it (a minimised one is brought back; nothing is closed while a menu or message is up), or for "take" minimises / brings
        back the take window used last (never closes it). "minimiseall" minimises every window but the main one; pressed again it brings those back. Set by the application. */
    std::function<int (const juce::String&)> deskWindowState;
    std::function<void (const juce::String&)> deskWindowToggle;
    /** The Loop button of the take or edit window used last: -1 there is none, 0 off, 1 on; and the same as pressing it (key L). Set by the application. */
    std::function<int()> deskLoopState;
    std::function<void()> deskLoopToggle;
    /** The window keys of the take or edit window used last (mark1 mark2 align search trim markers feedback) and the slip keys (slipl slipr, the setting every window shares).
        State: -1 not available now, 0 off, 1 lit; Act: the same as pressing that button. Set by the application. */
    std::function<int (const juce::String&)> deskActState;
    std::function<void (const juce::String&)> deskAct;
    /** Arm All / Arm None in one key: 0 no track is armed, 1 some are, 2 all are; the toggle arms all, or disarms all when they all are armed (not while recording). */
    int armState() const;
    void remoteArmToggle();
    void remoteWaveColour() { const auto id = counterTakeWindow(); if (! id.isNull()) setWaveColourOn (id, ! waveColourOn (id)); }      // (4.2.23: the take window in front, or the one used last)
    /** The levels of the stage speaker panel were changed from outside (the Stream Deck): the engine takes them. */
    void applyStageMix() { engine.setStageMix (project.stageGainDb, project.stagePan, project.stagePlaybackDb, project.stageOutputDb, project.stageClickDb, project.stagePipeDb); }
    // ---- the control surface (an Avid S1 or any other Mackie Control surface, over MIDI): see Surface.h. Owned by the application. ----
    SurfaceController* surface = nullptr;
    /** The mixer whose window is in front, or was in front most recently (the first mixer when none has been opened yet); null only when there are no mixers
        (at the start screen it is the blank project's mixer: callers check hasProject() themselves). Set by the application. */
    std::function<juce::Uuid()> frontMixerId;
    /** Sends a key to the take or edit window that was last in front, as if it had been typed there (the surface's zoom keys). False if there is no such window. */
    std::function<bool (const juce::KeyPress&)> keyToWorkWindow;
    /** The strip of this audio track in this mixer's window: selected / unselected (as a click on its name plate), and whether it is selected now. */
    std::function<void (const juce::Uuid& mixerId, const juce::Uuid& trackId)> selectStripInMixer;
    std::function<bool (const juce::Uuid& mixerId, const juce::Uuid& trackId)> isStripSelectedInMixer;
    std::function<void()> showSurfacePanel;              // the "Mixer controller" window (MIDI ports, what the buttons do, the MIDI monitor)
    std::function<void()> showPitchPipe, showClick;      // the Pitch pipe and Click windows (menu bar)
    std::function<void()> showHelp;                      // 4.2.15: the help window (F12), at the page of the window in use
    std::function<void()> showHotKeys;                   // Project > HotKeys: every key and what it does (3.0.1)
    /** The Align window (spot-mic time alignment), measuring on a take window (isEdit false) or an edit. */
    std::function<void (bool isEdit, const juce::Uuid& id)> showAlign;
    std::function<void (const juce::Uuid& takeWindowId)> showTempoMap;      // 4.0.0: a take window's Tempo map window
    /** Gives the engine the pitch pipe's and the click's settings from the project (outputs, level, tempo ...). */
    void applyAux();
    /** Spot-mic alignment: the mixers use this piece's set from now on (a take window's id, or an edit's: see Project::alignOwnerFor). */
    void setAlignOwner (const juce::String& owner);
    /** The piece the mixers should align for now: the one being recorded, played, or worked on (the take / edit window used last). */
    juce::String currentAlignOwner();
    /** 3.43.0: the transport keys of a take or edit window (|< << Play/Stop >> >|), pressed for it from elsewhere: the transport row of the mixer that
        plays its audio (MixerComponent::transportKey). */
    enum class TransportKey { Start, Back, PlayStop, Forward, End };
    /** The take or edit window you last worked in registers how its Play button behaves; the remote's play / pause uses it. */
    void setTransportHandler (const void* owner, std::function<void()> fn) { transportOwner = owner; transportHandler = std::move (fn); }
    void clearTransportHandler (const void* owner) { if (transportOwner == owner) { transportOwner = nullptr; transportHandler = nullptr; } }
    std::function<void()> transportHandler; const void* transportOwner = nullptr;
    bool crWanted = false, tbWanted = false, minusWasDown = false, crClickLatch = false;     // crClickLatch: the C-R square in the menu bar was clicked (it stays on until clicked again)
    struct TalkbackPoller : juce::Timer { std::function<void()> fn; void timerCallback() override { if (fn) fn(); } } talkbackPoller;
    /** Display Organiser (set by Main.cpp): the windows it can arrange - the main window, every take window, edit and mixer of the project (open or
        not: a closed one is opened when it is arranged) and the other windows open now; 'recency' orders them by when they were last in front
        (higher = later; -1 = not open). placeWindows puts windows into parts of the screen the main window is on (key, fraction of that screen).
        windowPlacesNow gives the windows on that screen as they are (for "save how the windows are now"): the screen area, and each window's bounds. */
    struct WindowEntry { juce::String key, title, kind; bool open = false; int recency = -1; };
    std::function<std::vector<WindowEntry>()> listWindows;
    std::function<juce::StringArray (const std::vector<std::pair<juce::String, juce::Rectangle<float>>>&)> placeWindows;     // (3.28.1: returns the windows that needed more room than their part)
    struct WindowPlaces { juce::Rectangle<int> area; std::vector<std::pair<juce::String, juce::Rectangle<int>>> windows; };
    std::function<WindowPlaces()> windowPlacesNow;
    /** Highlights this file in the Media window (if it is open; otherwise it is remembered for when it opens). */
    juce::File mediaSelection;
    std::function<void (const juce::File&)> mediaReveal;
    void revealInMedia (const juce::File& f) { mediaSelection = f; if (mediaReveal) mediaReveal (f); }
    std::function<void (const BounceContext&)> showBounce;
    std::function<void (const juce::Uuid& editId, juce::Component* parent)> showVideoExport;     // Export for video edit (3.2.0): the dialog, from the edit window's button
    std::function<void (const juce::Uuid& editId, juce::Component* parent)> showAafExport;       // Export AAF (3.3.0): the same, for the AAF
    std::function<void (const juce::Uuid& editId)> showScore;                                    // 3.51.0: the edit's score (its PDF) in a window of its own (ScoreWindow.h; key "score:<edit id>")
    std::function<void (const juce::Uuid& editId)> showVideo;                                    // 3.68.0: the edit's video picture in a window of its own (Video.h; key "video:<edit id>")
    std::function<void (const juce::String& key, juce::Component* over)> bringWindowOver;        // 3.68.0: an open window of this key moved over the window 'over' is in (and to the front)
    std::function<void (const juce::Uuid& editId, juce::Component* parent)> showVersions;        // Find other versions (3.5.0): the window, from the edit window's right-click menu
    std::function<void (const juce::File& pdf)> showTakeList;                                    // 3.85.0: the "Import a take list" window for this PDF (TakeListWindow.h; the file has been read once already and found to hold a list)
    std::function<bool (const juce::String& key)> windowIsOpen;       // is the program window with this key open ("trim:<edit id>", "bounce:<edit id>")? The edit window lights its Trim and Bounce Out buttons from it
    /** "Find missing audio files": the folder chooser and the search (the main window). Set by the main window. */
    std::function<void()> findMissingAudio;
    /** 3.15.0: "Ignore missing files permanently" (asks to confirm, lists the files) and its way back (Project menu). */
    void askIgnoreMissingAudio();
    void askUnignoreMissingAudio();

    /** The last pitch correction / repair, so it can be undone (the new audio files stay on the disk; the originals were never touched). */
    int undoHold = 0;      // > 0 while a dialog is trying something out (pitch curve audition): the undo history is not written to meanwhile
    int saveHold = 0;      // > 0 while a fix's preview files are in a take or an edit (FixTools.cpp: PreviewApplied): the automatic save waits, so a crash can never leave the project pointing at them
    /** 3.46.1: files a fix that was taken off again leaves behind, when the project file on the disk may name them (Noise mode: its fixes are in the edit at
        once, and the automatic save writes them). They are deleted once the project has been saved without them - see OnceSavedBin. */
    void deleteOnceSaved (const std::vector<juce::File>& files);
    std::function<void()> fixUndo;
    juce::String fixUndoLabel;
    /** Arms Undo fix: 'fn' puts the edit (or take window) 'id' back as it was before the fix. It is only good for the state the fix left - the hash of
        the edit as this handler leaves it is remembered - so Undo fix after further editing refuses rather than put the whole edit back to before
        those changes too (3.1.4: it replaced the pieces wholesale; Ctrl+Z steps back through everything, the fix among them). */
    void armFixUndo (const juce::String& label, std::function<void()> fn, bool isEdit, const juce::Uuid& id, const juce::Uuid& takeGroup = juce::Uuid::null());
    /** False once the edit (or, for a take's fix, that take) has changed since the fix, or it is gone: Undo fix would take more than the fix out. */
    bool fixUndoStillValid();
private:
    juce::uint64 fixUndoHashNow (bool isEdit, const juce::Uuid& id, const juce::Uuid& takeGroup);
    juce::uint64 fixUndoHash = 0; bool fixUndoIsEdit = true; juce::Uuid fixUndoId, fixUndoGroup;
public:

    /** Pre (session mode): every patched input is kept for the last few seconds (1 to 10, chosen: setPreRollSeconds), so a take starts that long before
        Record was pressed. Remembered for next time, like its length. Works with or without Rec mode. */
    void setSessionMode (bool on);
    bool sessionMode() const { return engine.isSessionMode(); }
    /** 3.18.0: the Pre length, 1 to 10 whole seconds (5 unless chosen), remembered on this PC. */
    void setPreRollSeconds (int seconds);

    /** 3.18.0 Rec mode (the left half of the Rec | Pre button): recording / tracking. While it is on, Fermata keeps the computer for the recording: the
        take matching is held, and heavy work asked for (a bounce, an export, a process window, a plug-in scan, an import, Save as) asks first
        (recModeHolds). Record needs it: without it, a warning offers to switch it on. Always off when Fermata starts; it cannot be switched off while a
        take records. */
    bool recMode() const { return recModeOn; }
    void setRecMode (bool on);
    /** 4.2.18: tells the core reservation whether the audio engine needs its cores now (coresNeededNow: a track is armed, Rec mode is on - whichever
        the CPU cores box says - or a take records), and writes a line to the log when what is in force changes. The watcher asks ten times a second,
        so arming a track puts the cores into force within a tenth of a second; setRecMode and the start of a take ask at once ('aboutToRecord': the
        cores are in force before the engine starts the take, whatever else is the case). */
    void updateCoreHold (bool aboutToRecord = false);
    /** 4.10.0: CoreReservationSettings::whilePlaying, as the CPU cores window last set it (the reservation keeps 'when' itself; this one is
        asked ten times a second here). */
    bool coresWhilePlaying = true;
    /** 4.10.0, for the CPU cores window: the late blocks since Fermata started and in each of the last 60 seconds, and the log's line about
        the latest one ("" when there has been none). Message thread (tickLoad). */
    int lateSession = 0, lateRecent[60] = {}, lateRecentAt = 0;
    /** 4.11.0, for the CPU cores monitor: the driver's late calls and the blocks that came near (AudioEngine::LoadStats) in each of the last
        60 seconds, and the highest load of a block in each of the last ten. */
    int lateCallsSession = 0, lateCallsRecent[60] = {}, slowRecent[60] = {}, peakRecentAt = 0;
    float peakRecent[10] = {};
    int lateCallsLastMinute() const { int n = 0; for (int v : lateCallsRecent) n += v; return n; }
    int slowLastMinute() const { int n = 0; for (int v : slowRecent) n += v; return n; }
    float peakLastTenSeconds() const { float p = 0.0f; for (float v : peakRecent) p = juce::jmax (p, v); return p; }
    /** 4.11.0: the role held by hand in the CPU cores monitor (a CoreRole's number), or kHoldNone: the program chooses. Never kept from one
        run of the program to the next. setHeldRole says it to the reservation at once. */
    int heldRole = kHoldNone;
    void setHeldRole (int role)
    {
        const int was = heldRole;
        heldRole = role >= 0 && role <= 2 ? role : kHoldNone;
        if (heldRole != was)                                                       // (said in the log every time: a held role explains the lines after it)
            juce::Logger::writeToLog (heldRole == kHoldNone ? juce::String ("CPU cores monitor: Auto - the program chooses the role again.")
                                      : "CPU cores monitor: role held by hand: " + juce::String (heldRole == (int) CoreRole::recording ? "1 recording" : heldRole == (int) CoreRole::playing ? "2 playing" : "3 editing")
                                        + " (a take that records or an armed track is still the recording role).");
        updateCoreHold();
    }
    /** 4.11.0: the CPU cores window (a window of the program's like any other - it no longer blocks them) and the small monitor that floats
        over everything. Set by the application. */
    std::function<void()> showCpuCores, showCpuMonitor;
    juce::String lastLateLine;
    int lateLastMinute() const { int n = 0; for (int v : lateRecent) n += v; return n; }
    /** Heavy work about to start: false when Rec mode is off (go ahead now). While it is on, true - and the person is asked whether to switch Rec off
        and start it ('startAgain' then runs, with Rec off) or leave it; while a take records it is simply refused. 'what' names it ("The bounce"). */
    bool recModeHolds (const juce::String& what, std::function<void()> startAgain);
    /** 3.18.0: switches take matching on or off for a take window (saved with it; not an undo step). */
    void setTakeMatching (const juce::Uuid& takeWindowId, bool on);
    /** J or Find other versions in a take window whose take matching is off (or held): says why, and offers to switch it on. True when it is not
        available yet (the caller stops there). */
    bool takeMatchingUnavailable (const juce::Uuid& takeWindowId, const juce::String& what);

    /** Start recording into the given take window, or stop if already recording. (3.18.0: starting needs Rec mode - see setRecMode.) */
    void toggleRecord (const juce::Uuid& takeWindowId);
    /** Deletes a cue mixer (never the processing mixer, which is the first one). */
    bool deleteMixer (const juce::Uuid& mixerId);
    juce::Uuid recordTarget;                         // take window used by the main Record button (the one recorded into last)
    int alignTicks = 0;                              // (the watcher looks at which piece to align for three times a second)
    /** For the "Next Take / This Take" box: true while recording (number = the take being recorded), otherwise number = the next take of the take window
        counterTakeWindow() names - or 0 when no take window is open (the boxes, the Take Display and the Stream Deck then show a dash). */
    bool takeBoxInfo (int& number);
    /** The take window the take counters outside the take windows speak of, and the one R, the Stream Deck's Record and the controller's Record record
        into: the take window used last if it is open, else the one recorded into last if that is open, else the first open one. Null when no take window
        is open (3.0.1: a closed window's number stayed up; 3.0.2: R recorded into a closed window). */
    juce::Uuid counterTakeWindow();

    // ---- playback (everything plays through the mixers) ----
    struct PlayInfo
    {
        enum class Kind { None, Take, Edit, Other } kind = Kind::None;
        juce::Uuid windowId = juce::Uuid::null(), id = juce::Uuid::null();     // take window + take, or the edit
        double startSeconds = 0.0;        // where on the take / edit timeline playback began
        bool noFollow = false;            // the playhead stays put when this stops (the trim window's audition)
        double loopLen = 0.0;             // > 0: the range [startSeconds, startSeconds + loopLen) is playing in a loop
        bool windowTimeline = false;      // Take: startSeconds is a time on the take WINDOW's timeline (all its takes play where they stand), not inside one take
    };
    PlayInfo playInfo;
    /** Plays a take (all its tracks) from fromSec to toSec (-1 = to the end), seconds from the start of the take. */
    /** Plays the whole take window from 'fromSec' on its timeline: every take sounds where it stands, the gaps and everything after the last take are silent,
        and it keeps going (about 6 hours) until you stop it. */
    /** Plays the take window's timeline from fromSec. With loopToSec > fromSec it goes round [fromSec, loopToSec) until the loop is let go of
        (Loop switched off: it then carries straight on), at the sample rate of rateOfTake if given. */
    juce::String playTakeWindow (const juce::Uuid& windowId, double fromSec, double loopToSec = -1.0, const juce::Uuid& rateOfTake = juce::Uuid::null());
    juce::String playTake (const juce::Uuid& windowId, const juce::Uuid& takeId, double fromSec, double toSec = -1.0, bool loop = false);
    /** Plays the edit, crossfades included, from fromSec to toSec (-1 = to the end), on the edit timeline. goOnAfterLoop: a loop that is let go of
        (the edit window's Loop switched off) carries straight on past toSec; without it the pass finishes and it stops (the process windows). */
    juce::String playEdit (const juce::Uuid& editId, double fromSec, double toSec = -1.0, bool loop = false, bool goOnAfterLoop = false);
    /** 3.42.0: plays a frozen earlier version of the edit ("Edit 2": version 2) from 'fromSec' on THAT version's timeline, through the edit's mixer as it is
        now - to hear how a passage went before it was changed. The same arguments and rules as playEdit; the live version number plays the edit itself. */
    juce::String playEditVersion (const juce::Uuid& editId, int version, double fromSec, double toSec = -1.0);

    // ---- 3.54.0: look and listen (asked for on 11 November 2026). The Edit window's version keys show and play a frozen version without touching the
    //      edit being worked on: 'pieces' is the frozen version the window shows and every play of the edit plays (0 = the working edit), 'mixer'
    //      the frozen version whose settings the edit's mixer has for now (0 = the working mixer). The two are chosen separately: a key's left
    //      half sets the pieces and leaves the mixer, its "+ Mixer" half sets both.
    struct VersionView { int pieces = 0, mixer = 0; juce::var workingMixer; };
    std::map<juce::Uuid, VersionView> versionViews;
    int shownVersion (const juce::Uuid& editId) const { const auto it = versionViews.find (editId); return it != versionViews.end() ? it->second.pieces : 0; }
    int shownMixer (const juce::Uuid& editId) const   { const auto it = versionViews.find (editId); return it != versionViews.end() ? it->second.mixer : 0; }
    /** Shows version 'version' of the edit (its live number, or 0: the working edit), with its own mixer too when withMixer. An edit that is
        playing goes on from the same music in what is shown now. Returns what went wrong ("" = done). */
    juce::String showVersion (const juce::Uuid& editId, int version, bool withMixer);
    /** Every edit back to its working pieces and its working mixer (the program closes, another project is opened, the Edit window closes: one edit). */
    void endVersionViews();
    void endVersionView (const juce::Uuid& editId);
    /** After a project is opened: a mixer that was left with an older version's settings (the program stopped meanwhile) is put back as it was worked on. */
    void restoreStashedMixers();
private:
    juce::String setShownMixer (const juce::Uuid& editId, int version);
public:
    /** The edit window's visual guide on its own (its S button, 2.102): plays only the guide, where it stands on the edit's timeline, through the
        edit's own mixer on the guide's track - the same arguments and rules as playEdit. */
    juce::String playEditGuide (const juce::Uuid& editId, double fromSec, double toSec = -1.0, bool loop = false, bool goOnAfterLoop = false);
    /** Right-click on a clip in a take window: that track's clip of the take - between marks 1 and 2 if they are set in this take, otherwise the
        whole take - becomes the visual guide of the take window's edit (the one 3 and 4 send to; else an edit made from that take window, the
        edit window used last, or the only edit; made if there is none), starting at 0:00. It replaces the edit's guide, if it had one (Undo puts
        that back). Returns an error or ""; 'editOut' is told which edit it went to. */
    juce::String setEditGuide (const juce::Uuid& takeWindowId, const juce::Uuid& takeId, const juce::Uuid& trackId, juce::Uuid* editOut = nullptr);
    /** One clip of a disc audition: the edit and where it starts on the disc's timeline. */
    struct DiscPlayItem { juce::Uuid editId = juce::Uuid::null(); double startSeconds = 0.0; };
    /** One finished render (a stereo file made by the Mastering window) and where it starts on the disc's timeline. */
    struct RenderPlayItem { juce::File file; double startSeconds = 0.0; double rate = 0.0; juce::int64 frames = 0;
                            float gain = 1.0f; };      // 4.8.0: the piece's own level (MasterItem::levelDb), as a factor
    /** Plays the renders where they sit on the timeline (the pauses are silence; a tail that runs into the next piece is added to it), straight to the
        driver outputs outFirst and outFirst + 1 at unity: no mixer, no gain change. From fromSec to toSec (-1 = to the end of the last one); 'token' goes
        into playInfo.id so the caller knows it is its own playback. */
    juce::String playRenders (const std::vector<RenderPlayItem>& items, double fromSec, double toSec, const juce::Uuid& token, int outFirst);
    /** 4.8.0 (the Mastering window's Levels page): the renders back to back, in the order given, as ONE play that can be sent to any
        place in any of them without stopping (AbPlan::jump - the sound crosses over in 20 ms) and in which each has its own level, live
        (AbPlan::setGain; item.gain to begin with). It begins secondsIn into piece 'piece'. Straight to the driver outputs outFirst and
        outFirst + 1, no mixer. Every item must be there and at the first one's sample rate (the caller leaves the others out).
        'plan' comes back for the caller to steer it with; 'token' goes into playInfo.id. An error text, or "". */
    juce::String playAb (const std::vector<RenderPlayItem>& items, int piece, double secondsIn, const juce::Uuid& token, int outFirst, std::shared_ptr<AbPlan>& plan);
    /** Plays one piece's raw files (no fades, no neighbours) on the timeline of the file's own samples: the trim window's 'play original A / B'.
        The piece is given (4.2.24: the Trim window's own copy of it - where its edit point is now may not be where the project's is). 'dead':
        the sound begins and ends within a millisecond of the two places asked for, without a click ("Play out stream until edit", "Play in
        stream from edit" - so the edit point itself is heard as the place the sound stops, or starts). */
    juce::String playRegionOriginal (const juce::Uuid& editId, const EditRegion& piece, juce::int64 fromSample, juce::int64 toSample, bool dead = false);
    /** 4.2.24: plays an edit that is NOT the project's own - the Trim window's copy of it, as the trim has it now - through the edit's mixer,
        from 'fromSec' to 'toSec' on the copy's timeline. The edit it is a copy of must still be there. */
    juce::String playEditCopy (const EditDef& copy, double fromSec, double toSec);

    // ---- 4.2.24: the shuttle (asked for on 18 December 2026: "a rotary dial that allows the user to fast forward and rewind the audio" - the dial is
    //      ShuttleDial.h, its speeds core/Shuttle.h, the playing PlaybackSession's shuttle). A stretch of an edit (or of its copy), or of a piece's
    //      own take, is read into memory and played from there at whatever speed setShuttleSpeed gives, forwards or backwards; it stands still
    //      and silent until then, and is ended by stopPlayback like any play. 'keep' is the memory, kept by whoever owns the dial: with the same
    //      'key' (what the sound is made from) and the same stretch, taking hold of the dial again reads nothing. A stretch too long for
    //      kShuttleBytes is shortened about 'at'. Nothing while a take records. playInfo is set as for the ordinary play of the same thing, so the
    //      windows' playheads follow the dial.
    struct ShuttleKeep { std::shared_ptr<ShuttleAudio> audio; juce::String key; };
    static constexpr juce::int64 kShuttleBytes = (juce::int64) 512 << 20;
    juce::String shuttleEditCopy (const EditDef& copy, double fromSec, double toSec, double atSec, ShuttleKeep& keep, const juce::String& key);
    juce::String shuttleRegionOriginal (const juce::Uuid& editId, const EditRegion& piece, juce::int64 fromSample, juce::int64 toSample, juce::int64 atSample,
                                        ShuttleKeep& keep, const juce::String& key);
    void setShuttleSpeed (float timesNormal) { engine.setShuttleSpeed (timesNormal); }
    bool isShuttling() const { return engine.isShuttling(); }

    // ---- 4.2.24: the Trim window works on its own copy of the edit (core/TrimCopy.h has the story). While one is open: its edit's window is
    //      locked (EditWindowComponent asks editHeldByTrim), and the project's Ctrl+Z / Ctrl+Y are held - in front, the Trim window takes them
    //      for its own steps; anywhere else a notice says to write back or close it first (trimUndo, asked by undoStep and redoStep).
    struct TrimHold
    {
        juce::Uuid editId;
        std::function<bool (bool redo)> step;         // Ctrl+Z (false) / Ctrl+Y (true) for the Trim window's own steps
        std::function<bool()> inFront;                // its window is the one in use
        std::function<void()> toFront;
    };
    std::vector<TrimHold*> trimHolds;                 // the Trim windows open now (each owns its entry: addTrimHold in its constructor, removeTrimHold in its destructor)
    void addTrimHold (TrimHold* h) { removeTrimHold (h); trimHolds.push_back (h); }
    void removeTrimHold (TrimHold* h) { trimHolds.erase (std::remove (trimHolds.begin(), trimHolds.end(), h), trimHolds.end()); }
    bool editHeldByTrim (const juce::Uuid& editId) const { for (auto* h : trimHolds) if (h != nullptr && h->editId == editId) return true; return false; }
    void trimToFront (const juce::Uuid& editId) { for (auto* h : trimHolds) if (h != nullptr && h->editId == editId && h->toFront) { h->toFront(); return; } }
    /** True: this Ctrl+Z / Ctrl+Y was a Trim window's, or was refused because one is open - the project's history is left alone. */
    bool trimUndo (bool redo);
    /** Playhead behaviour (all windows): on = after Stop the playhead stays where playback stopped, so the next Play goes on from there;
        off = it goes back to where playback started. Remembered between runs. */
    bool playheadFollows = true;
    /** The trim window's Slip Left / Slip Right boxes: on by default, and they stay as the user last set them (all trim windows, remembered between runs). */
    bool trimSlipLeft = true, trimSlipRight = true;
    /** The INSERT flag in the edit window can be hidden (while only fades are being worked on). Remembered between runs. */
    bool showInsertFlag = true;
    /** Re-draw waveforms: forgets the saved waveform outline and colours of these audio files (in the Waveforms folder and in memory) so they are worked out again from the audio.
        The windows notice through redrawLog / redrawStamp. */
    void redrawWaveforms (const std::vector<juce::File>& files);
    /** The same, quietly and only in memory: a take whose files have just been finished (a window may have read them half written). */
    void forgetWaveforms (const std::vector<juce::File>& files);
    std::vector<std::pair<int, juce::String>> redrawLog; int redrawStamp = 0;
    /** The edit or take window that was last in front ("edit:<id>" / "take:<id>"; "" = none), set by the application. */
    std::function<juce::String()> lastWorkWindowKey;
    /** The take window that is in front, or was in front last (whatever has been in front since): where R records. Null if no take window has been
        open yet. Set by the application. */
    std::function<juce::Uuid()> lastTakeWindowId;
    std::vector<juce::File> audioFilesOfWindow (const juce::String& key) const;
    void setShowInsertFlag (bool on);
    void setTrimSlip (bool left, bool right);
    void setPlayheadFollows (bool on);
    /** quick: a press of Space or Stop (the play's tidying up is handed to a thread of its own, so it returns at once). Without it (everything
        else: closing, a process window's Stop or Revert ...) the files that were playing are closed when it returns, so they can be deleted. */
    void stopPlayback (bool quick = false);
    /** Seconds played since the playback began, wrapped to the loop length while a loop plays. */
    double playedSeconds() const;
    /** playheadSeconds, moving on smoothly between the audio blocks: what the windows draw the moving playhead with. */
    double playheadSecondsSmooth() const;
    bool isPlaying() const { return engine.isPlaying(); }
    /** Time on the timeline of the thing being played (take or edit), or -1 if nothing plays. */
    double playheadSeconds() const;

    /** Sends the EDIT-marked part (keys 1 and 2) of the marked take to the edit. Without 'atEditPlayhead' it goes after the last piece (key 3);
        with it, at the edit window's playhead (key 4): it REPLACES the same length of what is there and nothing else moves (EditDef::overwriteRegionAt),
        or with 'insert' (Shift + 4) it cuts what is there in two and pushes everything after it later (EditDef::insertRegionAt). With the window's
        Overdub box ticked it is laid over the edit at the playhead instead and plays together with what is under it. Returns an error or "". */
    juce::String copyMarkedToEdit (const juce::Uuid& takeWindowId, bool atEditPlayhead = false, juce::Uuid* editIdOut = nullptr, bool insert = false);
    /** A new, empty edit (not tied to any take window). */
    EditDef& makeEdit (const juce::String& name);

    /** Opens every channel of the audio driver and makes the project's input / output lists match it. */
    void syncWithDevice();
    /** The Audio settings window's Apply button: remember the device setup and re-plan the engine. */
    void applyAudioSettings();
    /** 3.8.0: tells the engine the project's sample rate (Project::audioRate) and, when that changes the rate the engine should run at on this device (a
        96 kHz project on a 48 kHz device: the engine at 96 kHz behind the live converter; no takes yet: the device's own rate), restarts the engine on the
        device. Never while recording or playing (it waits). Called when a project is opened or started, and once a second (a first take or an import
        can change the project's rate). Also says once when the converter comes on. */
    void matchEngineRate();
    /** While the converter is on, a sentence about it for the Audio settings window and the main window ("" when it is off). */
    juce::String converterNote() const;

    // ---- engineer audition and copying mixes (the FIRST mixer is the engineer's) ----
    juce::Uuid auditionId = juce::Uuid::null();                    // null = the engineer hears their own mixer
    bool isAuditioning (const juce::Uuid& mixerId) const { return auditionId == mixerId && ! mixerId.isNull(); }
    /** Listen to another mixer on the engineer's outputs until switched off (pass a null id, or the same id again, to stop). */
    void setAudition (const juce::Uuid& mixerId);
    /** Copies the balance of one mixer onto another (toId null = onto every other mixer). Returns a sentence for the status line. */
    /** Copy the chosen parts of a mixer onto another mixer (toId), or every other one (null id). It is also kept, to paste in other mixers later. */
    juce::String copyMix (const juce::Uuid& fromId, const juce::Uuid& toId, const Project::MixParts& parts);
    /** Paste the last copied mixer (those parts) onto a mixer. */
    juce::String pasteMix (const juce::Uuid& toId);
    /** Keep the chosen parts of a mixer to paste into other mixers later (nothing changes yet). */
    juce::String copyMixToClipboard (const juce::Uuid& fromId, const Project::MixParts& parts);
    bool canPasteMix() const { return mixClipName.isNotEmpty(); }
    /** 4.3.0 (the immersive mix: docs/IMMERSIVE.md). An edit's mixer holds its stereo mix or its immersive one; these make the immersive one
        from the stereo one ('room': the format of its main output, the encoder bus), load one or the other, and take the immersive one away
        again. Not while recording or playing, nor while the mixer shows an older version's settings. Each returns a sentence for the status
        line; 'ok' (optional) says whether it was done. setMixBusFormat: a bus's format in a mixer that holds an immersive mix (the encoder
        bus's room; an Int Bus converted to surround) - the sentence says which of its plug-ins cannot run in that layout. */
    juce::String generateImmersiveMix (const juce::Uuid& editId, BusFormat room, bool* ok = nullptr);
    juce::String setImmersive (const juce::Uuid& editId, bool on, bool* ok = nullptr);
    juce::String removeImmersiveMix (const juce::Uuid& editId, bool* ok = nullptr);
    juce::String setMixBusFormat (const juce::Uuid& mixerId, const juce::Uuid& bus, BusFormat, bool* ok = nullptr);
    juce::String mixClipLabel() const { return mixClipName; }
    Project::MixParts mixClipParts;
    bool canUndoCopyMix() const { return ! mixUndo.empty(); }
    juce::String undoCopyMix();
    MixerState* findMixer (const juce::Uuid&) const;
    /** 4.2.26 (asked for on 19 December 2026: "each time a mixer is called on for the first time, is when the mixer is loaded, rather than all of
        them at the beginning of opening the session"): an Edit's mixer is read asleep (Project::lazyEditMixers, MixerState::asleep) and its
        plug-ins are started here, the first time it is called on - its edit window or its mixer window opened, the edit played. A window says
        which plug-in is starting; one on the ignored list stays as saved; the ones that would not start are listed once, as when a project
        opens. NEVER while a take is being recorded (starting a plug-in holds the program up, seconds at a time): the mixer stays asleep and
        a line says so. And never by itself afterwards - the moment a take stops is when the next one may have to start: a mixer that was
        called on during a take starts its plug-ins at the next click in its edit's window or its own (WakeOnClick), or when the edit is
        played. True: the mixer is awake (or there is no such mixer). */
    bool wakeMixer (const juce::Uuid& mixerId);
    bool wakeMixerOfEdit (const juce::Uuid& editId);
    /** Sets one send of a track / Int Bus (<= -60 dB = off). Refuses sends that would loop; re-plans the engine when a send is switched on. */
    SendResult setSendLevel (MixerState&, const juce::Uuid& src, const juce::Uuid& dest, float db);
    bool isEngineerMixer (const juce::Uuid& id) const { return ! project.mixers.empty() && project.mixers.front()->id == id; }

    /** The Merging devices whose preamps Fermata controls. Kept with the project and also remembered for new projects. */
    void setPreampDevices (const std::vector<PreampDeviceCfg>&, bool chosenByUser = true);
    /** Asks ANEMAN (in the background) which mic inputs are patched to which ASIO inputs, and follows it if that differs from what is set up. Quietly does nothing if ANEMAN is not there. */
    void refreshPreampsFromAneman();
    void rebuildPreampDriver();
    /** rate: the project's sample rate (3.9.0: chosen in ProjectRateChooser; 0 = not chosen yet - it is asked for before the first recording). */
    bool newProject (const juce::File& projectFile, double rate = 0.0);
    /** 3.46.1: why a new project cannot be made at this file ("" = it can): a project is already there. New project never replaces one. */
    static juce::String newProjectProblem (const juce::File& projectFile);
    bool openProject (const juce::File& projectFile);
    /** 3.9.0: puts up the sample-rate chooser for the open project (why: the sentence above the buttons) and, when a rate is picked, makes it the project's
        (only while it has no takes), the engine follows and the device is offered the rate (offerDeviceRate). */
    void askProjectRate (const juce::String& why, bool fromMenu = false);
    /** 3.9.0: the project's rate differs from the audio device's: asks whether to switch the device to it (when the device offers that rate), or says once
        per session that this device cannot run at it (the project then plays through the converter and cannot record). Nothing when they match. */
    void offerDeviceRate();
    /** Switches the audio device to this rate (Audio settings' setup, saved). "" or what went wrong (said to the person as well). */
    juce::String switchDeviceRate (double rate);
    /** A project file's backup (Name.fermata.bak: the project as it was saved the time before) put back as the project file and opened. The file it
        replaces is kept beside it as "Name (replaced <date> <time>).fermata.bak"; the take and edit windows' own files are left as they are. */
    bool openBackupProject (const juce::File& bakFile);
    /** Project > Close: the project's windows close and Fermata goes back to its start panel (New / Open). save: write it first; otherwise nothing more is
        written (what was saved automatically as you worked stays). False if it cannot close now (recording). */
    bool closeProject (bool save);
    std::function<void()> closeAllWindows;            // (set by the application) closes every project window
    AudioEngine::LoadStats lastLoad;                  // the load meter: the audio thread's last second (see tickLoad)
    juce::uint32 coresPlayedAt = 0; bool coresPlayed = false;      // 4.10.0: updateCoreHold - when something last played

    /** What the recording monitor shows (the take window's three lamps and the Recording monitor window, 3.2.0): the main drive, the second drive,
        the audio device, and the events of the take being recorded (kept after Stop until the next take starts). Sampled ten times a second by
        the watcher (tickRecordMonitor); message thread only. */
    struct RecordMonitor
    {
        struct Event { juce::String time, text; bool bad = true; };     // time: the clock, "14:32:07"; bad: red in the list (an ordinary note is grey)
        std::vector<Event> events;                   // this take's, oldest first (at most kMaxEvents)
        bool recording = false;                      // (as of the last tick)
        juce::String takeName;                       // "Take 12 - Piece 01" of the take being (or last) recorded
        juce::Uuid windowId = juce::Uuid::null(), takeId = juce::Uuid::null();     // which take it is (null: not known)
        juce::uint32 startedMs = 0;                  // when it started (the clock)
        int overruns = 0; juce::int64 lostSamples = 0; bool writeFailed = false;     // the main drive, this take
        int deviceStops = 0; bool deviceDown = false; bool deviceQuiet = false;      // the device: stopped during the take (count), down / not delivering right now
        int copiesBinned = 0; bool copyKept = false; double worstLagSeconds = 0.0;  // the second drive, this take
        // 3.53.0: dropouts of this take (the audio thread's late blocks, and what the driver itself reports), each marked on the take where it
        // happened (at most kMaxTakeMarks marks); the driver's count as last seen (-1: not looked at yet); the tick the take's notes are kept safe on
        int dropouts = 0, takeMarks = 0, driverXruns = -1, notesTick = 0;
        static constexpr int kMaxTakeMarks = 40;
        bool everRecorded = false;                   // (a take has run since the program started: the lamps show its outcome, not "idle")
        static constexpr size_t kMaxEvents = 200;
    } recordMonitor;
    /** One lamp of the monitor. level: -1 off (grey), 0 fine (green), 1 warning (amber), 2 problem (red). word: a few capitals for the lamp; detail: a line for the monitor window. */
    struct Lamp { int level = -1; juce::String word, detail; };
    Lamp mainDriveLamp() const;
    struct AutoHoldSeen { juce::uint64 sig = 0; bool looked = false, pending = false; };
    std::map<juce::Uuid, AutoHoldSeen> autoHoldSeen;       // followAutomation: each edit's lanes as last looked at (3.27.1)
    mutable juce::File freeSpaceFolder; mutable double freeSpaceGb = -1.0; mutable juce::uint32 freeSpaceAtMs = 0;   // (mainDriveLamp's once-a-second look at the drive)
    Lamp secondDriveLamp() const;
    Lamp deviceLamp() const;
    std::function<void()> showRecordMonitor;          // (set by the application) opens the Recording monitor window
    int quietSeconds = 0;                             // how many seconds in a row the device has been "running" but delivered no block (a hung driver: see tickLoad)
    bool wasConverting = false;                       // (matchEngineRate: the converter was on at the last look)
    juce::StringArray rateToldCannot;                 // (offerDeviceRate: "device|rate" pairs already told that the device cannot run at the rate, this session)
    /** quick: an automatic save - a snapshot here, written on the saver's thread (see BackgroundSaver). Save from the menu, closing, Save and
        quit: a full one, written there and then (after the saver has finished what it was given).
        True when the project was written (or handed to the saver), or there was nothing to write (no project file yet). False when the save
        failed: it is said in a message box, unless errorOut is given - then the reason goes there and the caller says it in its own words
        (what is called next must not go ahead over a project that could not be saved: see newProject, openProject, closeProject, Save and quit). */
    /** keepAll (3.19.0): a save the PERSON asked for (Project > Save, Save and close, Save and quit) marks every window as kept - see Project::kept.
        The program's own full saves (after an import, a relink, a window deleted, a plug-in scan ...) leave that alone: what the person has not
        decided about is still asked about at quit. */
    bool saveNow (bool quick = false, juce::String* errorOut = nullptr, bool keepAll = false);
    /** 3.19.0: puts a window back as it was last kept (see Project::revertWindowToKept) and tells everything that shows it. */
    bool revertWindow (const juce::Uuid& id);
    /** Waits until the automatic saves handed to the saver's thread are on the disk, and takes in what they did (a failed one is saved again). */
    void waitForSaves();
    /** Play / Stop just happened (the automatic save keeps out of the way for a few seconds: the next press may be coming). */
    void noteTransport() noexcept { lastTransportMs = juce::Time::getMillisecondCounter(); }
    juce::uint32 lastTransportMs = 0;
    double lastPlayStartMs = 0.0;                     // how long the last Play took on the message thread (for the log)
    SystemLoad::Snapshot minuteSys;                    // the PC's processor times at the start of the timing line's minute (3.13.0)
    unsigned long busyThreadId = 0; int busyMinutes = 0, busyTraces = 0;   // 3.17.0: one thread keeping a core busy minute after minute: where it is, logged
    unsigned long messageThreadId = 0;                 // Windows' id of the main thread (for the thread listings)
    std::unique_ptr<StallWatch> stallWatch;           // logs every moment the message thread is held up (see StallWatch)
    bool skipFinalSave = false;                       // "Quit without saving": the last save when closing is left out
    /** After a plan rebuild: the mixers retired before it (a removed mixer, the mixers of a project that was open before) are freed with their
        plug-ins, a little later on the message thread (once every window has let go of them), if the rebuild freed the old plan. */
    void freeRetiredMixersSoon();
    void closeEditorsOfMixer (MixerState&);                // every plug-in window of this mixer (before its plug-ins are replaced or freed)
    /** Has a project been chosen (new or opened)? Until then nothing is saved or recorded. */
    bool hasProject() const { return project.projectFile != juce::File(); }
    /** The start-up state: an empty in-memory project that is not saved anywhere, until the user picks where the project goes. */
    void startBlankProject();
    juce::File lastProjectFile();
    void shutdown();

private:
    bool recModeOn = false;                          // 3.18.0 (see setRecMode): never saved - Fermata always starts with Rec off
    bool recModeAsking = false;                      // the "Rec mode is off" warning is up (R pressed again meanwhile does not stack another)
    std::vector<std::pair<juce::Uuid, juce::var>> mixUndo;
    // 4.2.14: a copied mixer brings its window's layout too (the order of its strips, the pinned ones): kept beside the copy, and what each
    // mixer pasted onto had before, for Undo copy
    MixerState::WindowLayout mixClipLayout;
    std::vector<std::pair<juce::Uuid, MixerState::WindowLayout>> mixLayoutUndo;
    juce::var mixClipboard; juce::String mixClipName; juce::Uuid mixClipFrom;
    struct PeakPoller : juce::Timer { std::function<void()> fn; void timerCallback() override { if (fn) fn(); } } peakPoller;
    struct UndoTicker : juce::Timer { std::function<void()> fn; void timerCallback() override { if (fn) fn(); } } undoTicker;
public:
    /** Ctrl+Z / Ctrl+Y: the last 30 steps of the takes' details (bars, duds, names, positions, removed takes), the edits and the mastering. Says what happened in the status line. */
    void undoStep();
    void redoStep();
    bool undoMustWait (bool redo);                 // 4.2.35: not in the middle of a drag, nor while a window is trying something out (says so; true = wait)
    juce::String notice; juce::uint32 noticeUntil = 0;
    void setNotice (const juce::String& t) { notice = t; noticeUntil = juce::Time::getMillisecondCounter() + 3500; }
private:
    struct PlaybackWatcher : juce::Timer { std::function<void()> fn; void timerCallback() override { if (fn) fn(); } } watcher;
    /** 3.26.0, 20 Hz: while an edit plays, a change to its automation is heard at once (followAutomation). */
    struct LiveAutoTicker : juce::Timer { std::function<void()> fn; void timerCallback() override { if (fn) fn(); } } liveAutoTicker;
    juce::Uuid liveAutoEdit = juce::Uuid::null();     // the edit whose automation is being followed, and what it was when the playing plan was made (lanesSignature)
    juce::uint64 liveAutoSig = 0;
    void followAutomation();
    /** The load meter (once a second) and the timing log (a line in fermata-log.txt every minute while the audio runs, and at the end of each take). */
    struct LoadTicker : juce::Timer { std::function<void()> fn; void timerCallback() override { if (fn) fn(); } } loadTicker;
    AudioEngine::LoadStats minuteLoad;                // gathered for the next log line
    int minuteSeconds = 0;
    int lateListed = 0, lateUnlisted = 0;             // 4.5.1: the late blocks said in the log this minute, and those only counted
    int slowListed = 0, callsListed = 0;              // 4.11.0: the slow blocks and late calls said this minute
    bool loadWasRecording = false;
    void tickLoad();
    /** 3.53.0: every insert slot of the project - the strips' and the buses', of every mixer - with the name of its channel, its mixer and the
        channel's colour (ARGB, 0 = none). fn returns true to stop. */
    void forEachInsertSlot (const std::function<bool (InsertSlot&, const juce::String& channel, const MixerState&, juce::uint32 argb)>& fn);
    void tellPluginsTheirChannels();                  // once a second: "Piano - The Egg Man EDIT" to every plug-in (PluginHost::setTrackName)
    void tickRecordMonitor();                        // the watcher, 10 Hz: samples the engine for the recording monitor and raises its notices
    /** The takes whose files the engine has finished on the disk are taken in: their real waveforms are drawn, and a take whose file refused its last
        moments is marked cut short. tellPerson: with a message (the watcher); without, only the log (closing). */
    void takeInFinishedTakes (bool tellPerson);
    /** 3.46.1: closing - waits until the last take's files (and the second drive's copies) are whole on the disk; see the function. */
    void finishTakesBeforeClosing();
    void timerCallback() override;                   // autosave
    void changeListenerCallback (juce::ChangeBroadcaster*) override;   // re-plan the engine after structural edits
    // ---- saving (2.102). An automatic save is a snapshot taken here (a few tens of milliseconds) and written on the saver's thread, and it only
    //      happens when nothing is going on: not while playing or recording, not within a few seconds of Play / Stop or of a change, never with
    //      a mouse button held, and at most every 30 seconds (every 5 minutes at the least, if the project keeps changing). Saving from the menu,
    //      opening another project and closing wait for the saver, then write everything there and then.
    static constexpr juce::uint32 kAutosaveGapMs = 30000, kAutosaveLatestMs = 300000;
    void autosaveIfIdle();
    void savedInBackground (BackgroundSaver::Result&, int generation, int snapshot);
public:
    // ---- 4.0.0: the tempo map click (TempoMap.h). Each take window has a map it works on here - read from its file in the project's "Tempo maps"
    //      folder the first time it is wanted, changed in the Tempo map window, written back by Save there. The click plays the map as it is here
    //      (so a change can be tried before it is saved). One take window's map plays at a time.
    struct TempoWork { TempoMapDef map; juce::String file; bool dirty = false;          // file: its name in the folder ("" = never saved)
                       juce::String backupFile; juce::int64 backupHash = 0; };          // (its unsaved changes as an automatic save wrote them: saveTempoMaps)
    TempoWork& tempoWorkFor (const juce::Uuid& takeWindowId);
    /** The maps in the project's folder (file names, sorted). */
    juce::StringArray tempoMapFiles() const;
    /** Writes the window's map to this file name in the project's folder (and makes it the window's map). Other windows that use the same file
        unchanged get the new version. */
    bool saveTempoWork (const juce::Uuid& takeWindowId, const juce::String& fileName, juce::String& error);
    /** Makes this file (in the project's folder) the window's map; "" = a new, empty map. */
    bool loadTempoWork (const juce::Uuid& takeWindowId, const juce::String& fileName);
    /** Starts the window's click from bar to bar (0, 0: as the window has them set), or stops it when it plays. False with 'why' when it cannot. */
    bool toggleTempoClick (const juce::Uuid& takeWindowId, juce::String* why = nullptr);
    bool startTempoClick (const juce::Uuid& takeWindowId, int fromBar, int toBar, juce::String* why = nullptr);
    void stopTempoClick();
    bool tempoClickRunning (const juce::Uuid& takeWindowId) { return tempoClickOwner == takeWindowId && engine.auxSounds().mapClick.running(); }
    /** The sound, level and outputs of the window's click, to the engine (only while it is the one that plays, or is about to). */
    void applyTempoClick (const juce::Uuid& takeWindowId);
    /** The maps with changes, when the project is saved. A save the person asks for writes each to its file (one that never had a name gets its
        take window's). An automatic save leaves the maps' own files alone, as it does the project's: the changes go into the folder beside them as
        "<name> (automatic backup)", there to be chosen after a crash, and taken away again once the map is saved. */
    void saveTempoMaps (bool automatic);
    /** Before the project goes: a map changed and not saved is kept in the folder as "<name> (not saved)". */
    void settleTempoMaps();
    std::map<juce::String, TempoWork> tempoWork;
    juce::Uuid tempoClickOwner;
    // ---- 3.91.0: automatic saves go to the backup; the project's own files are written only by a save the person asks for
    bool goBackToLastSave();
    /** Before another project takes this one's place: asks Save / Don't save / Cancel when there are unsaved changes, and calls 'again' once answered
        (leaveDecision then says which: 1 save, 2 don't). True: nothing to ask, carry on now. */
    bool askBeforeLeaving (const juce::String& title, std::function<void()> again);
    int leaveDecision = 0, takesSinceSave = 0;
    /** 4.1.0: "Bounced Media" -> "_Bounced Media" for a project from before 4.1.0, asked when it is opened (see AppContext.cpp). */
    bool askBouncedName (const juce::File& projectFile);
    juce::String bouncedAnsweredFor, bouncedRenamedFor;
    bool backupQuestionOpen = false, backupHoldLogged = false;
    juce::File backupQuestionFor;
    /** 4.2.33: a backup newer than this project is waiting for the person's answer (from the moment the project is read until the question is
        answered): no automatic save may write into the backup folder meanwhile - the first one of a session clears it. Lets go by itself when
        the backup is no longer newer (a save the person asked for, another project). */
    bool backupAwaitsAnswer() const { return backupQuestionOpen && backupQuestionFor == project.projectFile && project.backupIsNewer(); }
    /** After a project has been opened: an automatic backup newer than the project itself (the program ended without a save) is offered. */
    void offerNewerBackup (const juce::String& couldNot = {});       // (4.2.33: couldNot - why "Open the backup" failed a moment ago; the question is asked again)
private:
    OnceSavedBin onceSaved;                          // 3.46.1: files to delete once a save without them is on the disk
    void savedWithout (int snapshot);                // the save made from that snapshot is on the disk
    bool projectNamesFile (const juce::File&) const;
    void showSaveError (const juce::String& err, bool automatic);
    void retryFailedSave();                          // closing without saving: the automatic save that failed (if the last one did) is written again
    std::unique_ptr<Project::SaveJob> lastFailedJob; // the automatic save that failed, until a save gets through
    bool quickSaveWanted = false;                    // an automatic save was asked for while one was being written: taken once that is done
    bool closingProgram = false;
    std::unique_ptr<BackgroundSaver> saver;
    std::shared_ptr<bool> saverAlive = std::make_shared<bool> (true);
    int saveGeneration = 0;                          // another project since a save was handed over: what it did is not this project's
    juce::uint32 lastAutosaveMs = 0, lastSaveErrorMs = 0;
    juce::String channelsAskedFor, channelsGivenNoted;    // 3.78.1: "all channels" asked for once per device, rate and channel count (see syncWithDevice)
    juce::String channelsErrorShownFor;              // the device whose "not all channels could be enabled" message has been shown (once per device: see syncWithDevice)
    bool wholeSaveNext = false;                      // a window file could not be written: the next save is a full one, there and then
    void afterProjectReplaced();
public:
    /** The Trim window's own waveform size (its . and , keys): independent of the take and edit windows, remembered between sessions, and every Trim window opens at it. */
    float trimWaveZoom = 1.0f;
    juce::ChangeBroadcaster trimWaveZoomChanged;
    void changeTrimWaveZoom (float factor);
};
/** 4.2.26: a window that shows an Edit's mixer, or the edit itself, asks for that mixer's plug-ins again at every click in it (wakeMixer does
    nothing once the mixer is awake). So a window that was opened while a take was recording - when nothing is started - gets its plug-ins the
    first time it is used once the take is over, and not by itself the moment the take stops. Owned by the window; listens to all of it. */
struct WakeOnClick : juce::MouseListener
{
    WakeOnClick (juce::Component& c, std::function<void()> f) : comp (c), wake (std::move (f)) { comp.addMouseListener (this, true); }
    ~WakeOnClick() override { comp.removeMouseListener (this); }
    void mouseDown (const juce::MouseEvent&) override { if (wake) wake(); }
    juce::Component& comp; std::function<void()> wake;
};
} // namespace td
