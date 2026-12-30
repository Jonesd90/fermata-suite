#pragma once
#include "AppContext.h"
#include "Uikit.h"
#include "../core/AudioOps.h"

namespace td { namespace fixtools
{
// ---- Take window ----
/** Opens the "Import takes" dialog for these files (an empty list asks which files / folder to use first). */
void importTakes (AppContext&, const juce::Uuid& takeWindowId, const juce::Array<juce::File>& files, juce::Component* parent, const juce::Uuid& intoEdit = juce::Uuid::null());
/** Pass an edit id as intoEdit to bring the audio into that edit (one piece per take, each file on its own track) instead of into a take window. */
void showImportMenu (AppContext&, const juce::Uuid& takeWindowId, juce::Component* source, const juce::Uuid& intoEdit = juce::Uuid::null());
/** 3.57.0: "Move this window's takes onto the tracks of another take window": every track's clips onto the track the same mic went on in the
    other window (whatever it is called there), a left and a right track joined into its stereo track; asks first, with the list. */
void moveTakesOntoWindow (AppContext&, const juce::Uuid& takeWindowId, juce::Component* parent);
/** Can that be done from this window now: it has takes, and another take window has some too. */
bool canMoveTakesOntoWindow (const AppContext&, const juce::Uuid& takeWindowId);
void pitchTake (AppContext&, const juce::Uuid& takeWindowId, juce::Component* parent);
/** Export for Processing: sends the marked part of all tracks out to the Processing Media folder (to be corrected in other software) and shows it as 'Waiting for corrected audio'. */
void exportForProcessingEdit (AppContext&, const juce::Uuid& editId, juce::Component* parent);
void exportForProcessingTake (AppContext&, const juce::Uuid& windowId, juce::Component* parent);
/** One set of files to send out of an edit (Export for Processing: Create files to edit, or Open in a linked program): the take range [a,b) of piece 'rid', one file per track. 'label' is
    "Out Stream" / "In Stream" when the marks hold an edit point (empty otherwise). */
struct SendPart
{
    juce::Uuid rid; juce::int64 a = 0, b = 0; juce::String label;
    std::vector<juce::File> src; std::vector<juce::String> names; std::vector<juce::int64> fstart; std::vector<juce::Uuid> trk; std::vector<int> channels;
};
/** 3.22.0: what marks 1 - 2 of an edit send out - the piece they are in, or with an edit point between them the OUT and / or IN stream (asked) - checked and with
    the messages for what cannot be sent. 'go' gets the part(s), whether only some tracks were marked (Ctrl + Alt + drag), and notes for the final message. */
void planSendOut (AppContext&, const juce::Uuid& editId, const juce::String& title,
                  std::function<void (std::shared_ptr<std::vector<SendPart>>, bool subset, const juce::String& notes)> go);
/** A new folder for a job inside the project's Processing Media folder, named after it ("name", "name (2)" ...). */
juce::File processingJobFolder (AppContext&, const juce::String& name);
/** A small window with a progress bar while 'work' runs in the background; 'onSuccess' runs (message thread) when it has finished well, and the window closes. */
void runSimpleJob (const juce::String& text, AudioJob::Work work, std::function<void()> onSuccess, const juce::String& title, juce::Component* parent);
/** Brings the corrected files back (checks that they have the same channels, rate and length) and shows their waveform again. */
void relinkEdit (AppContext&, const juce::Uuid& editId, const juce::Uuid& regionId, juce::Component* parent);
void relinkTake (AppContext&, const juce::Uuid& windowId, const juce::Uuid& takeId, juce::int64 waitingFrom, juce::Component* parent);
/** The ReTouch window (spectral repair): rebuilds a box of the picture from the sound around it, finds and mends clicks (De-click), denoises a box. */
void repairTake (AppContext&, const juce::Uuid& takeWindowId, juce::Component* parent);
/** Draw a line of pitch against time over the marked part, audition it, then accept or revert. */
void pitchCurveTake (AppContext&, const juce::Uuid& takeWindowId, juce::Component* parent);
/** The Pitch button: one window, Pitch curve on the first tab and Pitch process (semitones / cents) on the second. */
void pitchTabsTake (AppContext&, const juce::Uuid& takeWindowId, juce::Component* parent);

// ---- Edit window ----
void pitchEdit (AppContext&, const juce::Uuid& editId, juce::Component* parent);
/** The same for marks 1 - 2 of an edit (each piece repaired in its own place). */
void repairEdit (AppContext&, const juce::Uuid& editId, juce::Component* parent);
/** 4.2.26: ReTouch, DeClick & Denoise on ONE overdub of an edit, whole - no marks needed (the edit window: an overdub clicked, no marks 1 / 2 set). */
void repairOverdub (AppContext&, const juce::Uuid& editId, const juce::Uuid& overdubId, juce::Component* parent);
void pitchCurveEdit (AppContext&, const juce::Uuid& editId, juce::Component* parent);
void pitchTabsEdit (AppContext&, const juce::Uuid& editId, juce::Component* parent);
/** 4.2.26: the Pitch window (Pitch curve and Pitch process) on ONE overdub of an edit, whole - no marks needed. */
void pitchTabsOverdub (AppContext&, const juce::Uuid& editId, const juce::Uuid& overdubId, juce::Component* parent);
/** Re-HarmoniSer: retunes individual out-of-tune notes in the marked part of all tracks, every track in the same way. */
void reharmoniserEdit (AppContext&, const juce::Uuid& editId, juce::Component* parent);
/** 4.2.26: the ReHarmoniSer on ONE overdub of an edit, whole - no marks needed. */
void reharmoniserOverdub (AppContext&, const juce::Uuid& editId, const juce::Uuid& overdubId, juce::Component* parent);
/** Noise mode: the whole edit in one spectral window (built once at several zoom levels) with Gain, ReTouch, De-click and the denoiser all to hand; each fix
    goes into the edit at once (new piece files), Undo takes it off, Write back to clip keeps them and the window stays open, Finished closes it. */
void noiseModeEdit (AppContext&, const juce::Uuid& editId, juce::Component* parent);
/** The Room tone button: learns the project's room tone (every track's noise, per channel and for the mono mix) from a take marked as the room tone in a take
    window, or from marks 1 - 2 of this edit; kept with the project, used by the ReTouch and Noise mode windows' Denoise. */
void roomToneEdit (AppContext&, const juce::Uuid& editId, juce::Component* parent);

/** Undoes the last pitch correction / repair (any window). */
void undoLastFix (AppContext&);

/** Project menu: 'Save as...' (a new folder; then the project continues there) or 'Create copy of entire project...' (a perfect, checked copy of every file, to take elsewhere; the project stays where it is). */
void copyProject (AppContext&, juce::Component* parent, bool saveAs);

/** 3.63.0 (asked about on 23 November 2026): every track whose audio an edit plays has a row in that edit's window. An edit with a list of rows of its
    own that leaves out a track it plays (an AAF imported by 3.62.0 or earlier could: the audio played through the mixer but had no row) gets that track
    added at the bottom. Called when a project opens. Returns how many rows were added. */
int giveEditRows (Project&);

/** 3.62.0, Project menu: "Import source tracks to project folders..." - copies every audio file the project plays from outside its own folder into
    it (checked), then points the project at the copies (src/core/AudioGather.h). The originals are not touched. */
void gatherAudio (AppContext&, juce::Component* parent);

/** Project menu: reads an AAF (from Pyramix etc.), splits its timeline into pieces and makes one edit window per piece from the audio already imported. */
void importAaf (AppContext&, juce::Component* parent);
/** 4.7.0: Project > Import a session recorded in another program: the audio files of a folder (and the folders inside it) into take windows of
    their own, one per piece. */
void importSession (AppContext&, juce::Component* parent);
/** ... the same with the folder already chosen (the folder chooser's own step; tools/fit-check). */
void importSessionFolder (AppContext&, const juce::File& folder, juce::Component* parent);

bool isAudioFile (const juce::File&);

// ---- plumbing the process windows share (3.1.7: the ReTimEr had copies of its own) ----
/** A message box with an OK button. */
void say (const juce::String& title, const juce::String& text);
/** Opens a process window as a dialog round 'content', centred on 'around' (native title bar, Escape closes it). resizable: its size and place are
    remembered under the title. mayClose: asked before the window closes (false keeps it open: a job still running, say). */
void launchDialog (std::unique_ptr<juce::Component> content, const juce::String& title, juce::Component* around, bool resizable = false, std::function<bool()> mayClose = {});
/** The 'applied' flag of a fix window's state: while it is true the fix's preview files are in a take or an edit (to be played, or one stream of an
    edit point waiting for the other), and the automatic save waits (AppContext::saveHold) - a crash can then never leave the project file pointing
    at files that were only being listened to. Written like a bool; it raises and drops the hold itself (and drops it if the state goes while on). */
struct PreviewApplied
{
    AppContext* app = nullptr;                                         // (set when the state is made)
    PreviewApplied() = default;
    explicit PreviewApplied (AppContext& a) : app (&a) {}
    PreviewApplied (const PreviewApplied&) = delete;
    PreviewApplied& operator= (const PreviewApplied&) = delete;
    ~PreviewApplied() { if (on && app != nullptr) app->saveHold -= 1; }
    PreviewApplied& operator= (bool b) { if (b != on) { on = b; if (app != nullptr) app->saveHold += b ? 1 : -1; } return *this; }
    operator bool() const noexcept { return on; }
private:
    bool on = false;
};
}} // namespace td::fixtools
