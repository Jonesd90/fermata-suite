#pragma once
#include "AppContext.h"
#include "TuningLine.h"
#include "Uikit.h"
#include "TimeReadout.h"
#include "ScoreWindow.h"
#include "LaneFold.h"
#include "HeadButtons.h"
#include "Video.h"

namespace td
{
class EditTimeline;
class VersionStrip;

/** The edit window: the pieces you sent from the take window(s), placed on a timeline. It stands on its own: it keeps working
    even if the takes are later removed from their take windows. Slide a piece with the mouse; Slip Left / Slip Right
    decide whether the pieces before / after it move along with it. */
class EditWindowComponent : public juce::Component, public juce::FileDragAndDropTarget, private juce::ChangeListener, private juce::Timer
{
public:
    EditWindowComponent (AppContext&, const juce::Uuid& editId);
    ~EditWindowComponent() override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    /** The Loop button, for the Stream Deck: is it lit, and the same as pressing it (key L). */
    bool loopIsOn() const { return loopToggle.getToggleState(); }
    void toggleLoop();
    /** The Stream Deck's window keys: what = mark1 mark2 align trim markers feedback. State: -1 not in this window, 0 off, 1 lit. Action: the same as pressing that button. */
    int deskActState (const juce::String& what) const;
    void deskAct (const juce::String& what);
    void mouseDown (const juce::MouseEvent&) override;
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void goToSeconds (double seconds) { goTo (seconds); }       // (the timeline's feedback flags use it)
    /** 3.43.0: one of this window's transport keys, pressed from the transport row of the edit's mixer: exactly as the key here (|< << Play >> >|). */
    void transportKey (AppContext::TransportKey k);
    const juce::Uuid& getEditId() const noexcept { return editId; }
    void removeTracks (const std::vector<juce::Uuid>& ids) { for (auto& t : ids) removeTrackFromEdit (t); }   // (the timeline's name menu)
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    /** Plays from 'from' (to 'to', looping: as AppContext::playEdit) - the edit, or the visual guide on its own while the guide's S is on. */
    juce::String play (double from, double to = -1.0, bool loop = false, bool goOn = false);
    /** Playing this edit: starts again from where it is now (the guide's S was switched). */
    void replayFromPlayhead();
    /** For the small-screen check (tools/fit-check, 4.2.19): "overdub" works the mouse on the edit's last overdub as a hand would - a click, a
        drag by its header, its clip's end drawn in, its clip's start drawn in - and writes to the log what each did ("check: overdub ..."). */
    void checkStep (const juce::String& what);
    /** 3.39.0: the Atmos pass - plays the whole edit through the mixers from a few seconds before its first sound to well after its last, so the Dolby
        Atmos Composer (which writes its file while the piece plays through it) sees the play position start before its in-point and pass its out-point,
        with the reverbs' tails included. Set the Composer's in and out points to the edit's start and end. */
    juce::String playAtmosPass();

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    EditDef* edit() const { return app.project.findEdit (editId); }
    /** 4.2.26 (asked for on 18 and 19 December 2026: "if the user clicks on an 'overdubbed' bit of audio with no 1/2 selection made, then they should be
        able to bring up any of the offline processor tools to manipulate that audio section"): the overdub ReTouch, the ReHarmoniSer and the Pitch
        window open on - the clip that was clicked, when marks 1 and 2 are not set. Null: there is none (the tools then work between the marks, or on
        the main piece that was clicked, as they always did). With marks set the marks win: they are the stretch that was asked for. */
    juce::Uuid overdubForTools() const;
    void checkOverdubTool (const juce::String& tool);       // (for tools/fit-check)
    void togglePlay();
    void loopChanged();                  // the Loop button / key L: loop the area between marks 1 and 2
    bool loopRange (double& from, double& to) const;
    void trimSelected();
    void buttSelected();
    void placeFromTakeWindow (bool insert = false);
    void deleteSelected();
    void moveSelected (int delta);
    void setFixMark (bool in);
    void snipAtPlayhead();                        // F1: a snip (an unnumbered join with a normal crossfade) at the playhead
    void setGlueMode (bool on);                   // 3.35.0: F3 / the glue button: a click on a snip glues it back together
    void glueSnip (int k);                        // 3.35.0: the snip at join k glued (EditDef::glueSnip)
    void markWholeSelected();
    void openBounce();
    void showTracksMenu();
    void showFeedbackMenu();
    void importFeedback();
    void importFeedbackFiles (juce::Array<juce::File> files, double frameRate);
    std::unique_ptr<juce::FileChooser> feedbackChooser;
    // ---- transport: Start, Back 5 s, Play / Stop, Forward 5 s, End (of the last piece). They work while playing too, and you can play on beyond the end.
    double transportNow() const;
    void goTo (double seconds);
    void jumpBy (double seconds) { goTo (transportNow() + seconds); }
    void goToEnd();
    void removeTrackFromEdit (const juce::Uuid& trackId);
    /** If the edit's audio belongs to tracks that are no longer in the project (so there is no mixer strip for them) asks whether to add them back. */
    void checkMixerStrips();
    void refreshGuideButton();                    // the Guide button: lit when the guide is shown, dim when the edit has none
    void applyViewLock();                         // 3.54.0: the keys that change the edit are dim while a frozen version is on show

    bool stripAskOpen = false, skipStripAsk = false;     // the "more tracks than strips" question is open / was answered No (not asked again at every Play)
    AppContext& app;
    juce::Uuid editId;
    juce::Label nameCaption, infoLabel;
    /** 4.2.39: the "26 Takes" of the line under the buttons. It was counted again at every tick of this window's timer, twice: a list of 400 texts
        made and sorted ten times a second on an edit of 400 pieces, with nothing happening - a third of what the whole program did when idle.
        Now the pieces' windows and take names are kept from the last count, and the count is made again only when one of them differs. */
    std::vector<std::pair<juce::Uuid, juce::String>> takesCounted; int takesCount = -1;
    int takesInThisEdit (const EditDef&);
    juce::ToggleButton leadInBox { "Leave space before the first edit" };     // 3.16.0: the edit begins at 0:00, or this many seconds later
    juce::TextEditor leadInSecs;
    juce::Label leadInUnit;
    void commitLeadIn();
    TimeReadout clock;                                        // the big time readout in the top bar
    static constexpr int kClockH = 58;
    juce::TextEditor nameEditor;
    StackedField nameBlock { nameCaption, nameEditor };      // "Piece / Edit Window Name:" above the name box
    IconButton playButton { "Play [Space]" }, startButton { "|<" }, backButton { "<<" }, fwdButton { ">>" }, endTransportButton { ">|" }, trimButton { "Trim Window [T]" }, snipButton { "Snip [F1]" }, glueButton { "Glue [F3]" }, deleteButton { "Delete piece" },
               leftButton { "Move earlier" }, rightButton { "Move later" }, bounceButton { "Bounce Out..." }, videoButton { "Export for video edit..." }, aafButton { "Export AAF..." }, mixerButton { "Edit Mixer" }, automationButton { "Automation" },
               pitchButton { "Pitch..." }, repairButton { "Repair & DeClick..." }, reharmoniserButton { "ReHarmoniSer..." }, retimerButton { "ReTimEr..." }, undoFixButton { "Undo fix" }, tracksButton { "Tracks..." }, feedbackButton { "Feedback..." },
               endButton { "Next goes at end" }, exportProcButton { "Export for Processing..." }, importButton { "Import..." }, alignButton { "Align spot mics" }, roomToneButton { "Room tone" }, noiseModeButton { "Noise mode" },
               slipLeftToggle { "Slip Left" }, slipRightToggle { "Slip Right" }, shuffleToggle { "Shuffle" }, insertFlagToggle { "Insert flag" }, markersToggle { "Markers" }, feedbackToggle { "Feedback markers" },
               guideToggle { "Guide" };                     // (3.10.0: a picture - a tour guide with a flag - instead of the word)
    bool shownNames = true;                                   // (4.1.0: the picture buttons were laid out with their names in them)
    juce::TextButton zoomInButton { "+" }, zoomOutButton { "-" };
    IconButton ltcButton { "LTC" };                     // shows / hides the LTC track - lit while it is shown (4.2.1: a picture button, was "> LTC" / "v LTC")
    LoopButton loopToggle;
    PlayheadModeButton playheadMode;
    RainbowButton waveColourBtn;
    int shownKnock = -1;                                // (3.61.0: the knock weighting its dots show)
    tuning::Button tuningBtn;                           // 3.63.0: the tuning line (shown / hidden; right-click: its settings)
    CompressWaveButton waveCompressBtn;                 // 3.27.0: compressed waveforms (the picture only)
    ScoreButton scoreButton;                            // 3.51.0: the edit's score (a PDF) in a window of its own: opens / closes it
    void scoreKey();                                    //   a click: the window open / closed (the first time: asks for the PDF)
    void scoreMenu();                                   //   a right-click: another PDF, the folder, take it off
    video::MenuButton pictureButton { "Video" };        // 3.68.0: the edit's video - a click opens / closes the picture (the first time: adds a video file); right-click: the lane's menu
    lanefold::Folds laneFolds;                                // 3.72.0: which lanes above the tracks are folded (declared before the timeline and the strip: destroyed after them)
    std::vector<lanefold::Lane> foldableLanes() const;        //   the lanes there are just now (the LANES key's menu)
    std::unique_ptr<EditTimeline> timeline;
    std::unique_ptr<juce::Viewport> viewportOwner;
    std::unique_ptr<KeepKeysOnTimeline> keysKeeper;           // declared after the viewport: destroyed first
    std::unique_ptr<VersionStrip> versionStrip;               // 3.42.0: the versions' tabs and lanes above the timeline (uses the timeline and viewport: destroyed first)
    // 4.2.24: while this edit's Trim window is open the edit window is LOCKED - it can be looked at, nothing in it can be changed (the Trim window
    // works on its own copy of the edit and writes it back in one go: core/TrimCopy.h). A veil over the whole window takes the mouse; the keys
    // are refused in keyPressed, a file dropped on it in isInterestedInFileDrag. Looked at by the window's timer (AppContext::editHeldByTrim).
    std::unique_ptr<juce::Component> trimVeil;
    void setTrimLock (bool on);
    std::unique_ptr<WakeOnClick> wakeOnClick;                 // 4.2.26: a click anywhere in the window asks for the edit's mixer's plug-ins (AppContext::wakeMixer)
public:
    /** For tools/fit-check: whether the window is locked just now, as the mouse and the keys find it. */
    bool checkLocked() { return trimVeil != nullptr && trimVeil->isVisible() && trimVeil->getBounds() == getLocalBounds() && getComponentAt (getLocalBounds().getCentre()) == trimVeil.get(); }
};
} // namespace td
