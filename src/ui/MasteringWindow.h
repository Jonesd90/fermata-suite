#pragma once
#include "AppContext.h"
#include "MasterBusy.h"
#include "SessionExportPanel.h"
#include <map>
#include <set>
#include "../core/MasterExport.h"
#include "../core/MasterRender.h"

namespace td
{
class MasterListPanel;
class MasterTimeline;
class MasterPqTable;
class MasterLevelsPanel;

/** The LEVEL box of the Virtual Master tab and of the Listening copy tab (each has its own settings): Set the level - the peak at a figure (as
    always), EBU R 128 (-23 LUFS, true peak no higher than -1 dBTP), or your own loudness target with a true-peak ceiling - and per album (one
    gain, measured as one programme, the balance kept) or per track. 'forms' = the Listening copy tab's fields. */
class LevelBox : public juce::Component
{
public:
    LevelBox (std::function<MasterExportSettings&()> settings, bool forms, std::function<void()> changed);
    void refresh();                                     // the controls show the settings
    void resized() override;
    static constexpr int kHeight = 4 * 26;
private:
    void write();
    MasterExportSettings& vm() const { return get(); }
    std::function<MasterExportSettings&()> get; bool forms; std::function<void()> onChange;
    juce::ToggleButton onBox { "Set the level:" }, albumBox { "Per album: one gain for all the files (measured as one programme; they keep their balance)" }, trackBox { "Per track: every file reaches the level on its own" };
    juce::ComboBox modeBox; juce::TextEditor valueEditor, ceilingEditor; juce::Label valueUnit, ceilingCaption, ceilingUnit; juce::TextButton picks { "Presets" };
    bool updating = false;
};
struct MasterField;

/** The outline of an edit's audio (the loudest level in each small slice), drawn inside its box on the DDP timeline. */
struct MasterEnvelope { std::vector<float> bins; double fraction = 1.0; };      // fraction: how much of the box the audio fills (the rest is the tail)

/** A small round light: red / orange / green. */
struct RenderLight : public juce::Component
{
    juce::Colour colour { 0xff777777 };
    void set (juce::Colour c) { if (c != colour) { colour = c; repaint(); } }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        g.setColour (colour.withAlpha (0.35f)); g.fillEllipse (r.expanded (1.5f));
        g.setColour (colour); g.fillEllipse (r);
        g.setColour (juce::Colours::white.withAlpha (0.35f)); g.fillEllipse (r.reduced (r.getWidth() * 0.28f).translated (-r.getWidth() * 0.08f, -r.getHeight() * 0.1f));
    }
};

/** The Mastering window. Two views: the Virtual Master (the edits as audio files in any format, with levels and tags) and the DDP builder (the edits laid out as a CD
    with automatic PQ points, CD-Text, and a DDP fileset / WAV + CUE as the result). */
class MasteringComponent : public juce::Component, private juce::ChangeListener, private juce::Timer
{
public:
    explicit MasteringComponent (AppContext&);
    ~MasteringComponent() override;
    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;

    // ---- model helpers
    MasteringDef& def() { return app.project.mastering; }
    const MasteringDef& def() const { return app.project.mastering; }
    const EditDef* editOf (const juce::Uuid&) const;
    juce::String editName (const juce::Uuid&) const;
    std::vector<juce::int64> clipFrames() const;          // 44.1 kHz length of every clip of the disc
    juce::String signature() const;                       // changes when the set / names / lengths of the edits change
    void touched() { app.project.markDirtyForUndo(); }     // (an undo step of its own: 3.1.4)

    // ---- building / refreshing
    void setView (int v);
    void refreshAll (bool force);
    void refreshVm();
    void refreshDdp (bool reloadFields = true);
    void refreshSource();
    void refreshFormatControls();
    void refreshFields();
    void rebuildQualityBox();
    void layoutVm (juce::Rectangle<int> area);
    void layoutDdp (juce::Rectangle<int> area);
    MasterField* addField (juce::Component& parent, juce::OwnedArray<MasterField>& list, const juce::String& caption, std::function<juce::String*()> ref, int maxChars = 0);

    // ---- actions
    void startVmExport();
    void startDdpExport();
    void startFormExport();
    void startJob (const MasterJobSpec&, int kind);           // kind: 0 Virtual Master, 1 DDP, 2 listening copies
    void jobFinished (const MasterExportResult&, int kind);
    /** 3.26.0: the box at the end of an export - Export complete, what was written and where, Show the files / OK (or why it stopped). */
    void showDoneBox (const MasterExportResult&, int kind);
    /** 3.26.0: the Stems row of the Virtual Master - a tick box per Int / Ext bus (not the one the master is rendered from), in a box of its own. */
    void chooseStems();
    void refreshStemsButton();
    void layoutForms (juce::Rectangle<int> area);
    // 3.40.0: the Atmos tab (fermata's own Dolby Atmos master files)
    void buildAtmosTab();
    void refreshAtmosControls();
    void chooseAtmosBuses();
    void chooseAtmosFolder();
    void startAtmosExport();
    void atmosFinished (const AtmosExportResult&);
    void layoutAtmos (juce::Rectangle<int> area);
    void setBusy (bool);
    void chooseFolder (bool disc, bool forms = false);
    void applyGapToSelected (const juce::String& text);
    void setAllGaps (double seconds);
    void moveItem (int from, int to, bool disc);
    void swapClips (int a, int b);

    void requestEnvelope (const juce::Uuid& editId);
    void moveFlag (int kind, int clipIndex, int sector);
    void resetFlag (int kind, int clipIndex);
    std::map<juce::String, MasterEnvelope> envelopes;      // by edit id; message thread only
    std::map<juce::String, juce::String> envelopeKeys;     // what each stored outline was made from
    std::set<juce::String> envelopePending;

    AppContext& app;
    int view = 0;
    juce::TextButton vmTab { "Virtual Master" }, ddpTab { "DDP" }, formTab { "Listening copy" }, atmosTab { "Atmos" };
    juce::TextButton sessionTab { "Full Session Export" };     // 4.2.0: view 4 - every take of a take window, for someone to audition (SessionExportPanel.h)
    /** 4.8.0: view 5, the Levels page (MasterLevelsPanel.h) - every piece's loudness and true peak side by side, each piece's own level
        (MasterItem::levelDb), and the previews played back to back with no gap, from piece to piece without stopping. Like view 4 it is
        not what the window opens on next time. It needs the previews, so the render row is shown and kept up to date as on the DDP page. */
    juce::TextButton levelsTab { "Levels" };
    std::unique_ptr<MasterLevelsPanel> levelsPanel;
    void refreshLevelsPage();                                  // gives the panel the pieces of the kind of file it shows, as the renders stand
    bool needsPreviews() const { return view == 1 || view == 5; }
    std::unique_ptr<SessionExportPanel> sessionPanel;          // (it covers everything under the tabs while its page is shown; the view is not saved as the window's)
    juce::Label renderCaption, tailCaption, renderNote;
    juce::ComboBox mixerBox, sourceBox, tailBox;
    juce::ToggleButton prepareToggle { "Give plug-ins time to prepare" };      // 3.83.0: MasteringDef::prepareOn / prepareSeconds
    juce::ComboBox prepareBox;
    std::vector<juce::Uuid> mixerIds, sourceIds;
    juce::String lastSignature;
    bool updating = false;

    // ---- the Virtual Master page
    std::unique_ptr<MasterListPanel> vmList;
    juce::TextButton vmAll { "Tick all" }, vmNone { "Tick none" }, vmUp { "Move up" }, vmDown { "Move down" };
    juce::Label fmtCaption, rateCaption, bitsCaption, ditherCaption, qualityCaption, levelCaption, albumCaption, fileCaption, nameCaption, folderCaption, vmStatus;
    juce::ComboBox formatBox, rateBox, bitsBox, ditherBox, qualityBox;
    juce::Label alsoCaption, formCaption, formAudioCaption, formInfo;
    juce::Label stemsCaption; juce::TextButton stemsButton;          // 3.26.0
    juce::ToggleButton feedbackToggle { "Include Feedback Form (a listening copy of every file)" };
    juce::ComboBox formAudioBox;
    juce::ToggleButton alsoToggle[5];
    juce::ToggleButton numberToggle { "Number the files: 01 - name" };
    juce::TextEditor folderEditor;
    juce::TextButton chooseButton { "Choose folder..." }, exportButton { "Export" }, showButton { "Show in folder" }, reportButton { "Loudness report" }, formReportButton { "Loudness report" };
    LevelBox levelBox, formLevelBox;
    juce::String lastReport;                               // the loudness report of the last export (the Loudness report button)
    void showReport();
    /** The loudness check: a piece that cannot reach the target under the ceiling. The job waits for the answer (retain / ignore / cancel). */
    void askLoudness (const LoudnessCheck&);
    juce::OwnedArray<MasterField> albumFields, fileFields;
    juce::Viewport vmSettings;
    struct VmHolder : juce::Component { } vmHolder;
    double progressValue = 0.0;                 // shown by the progress bars below (declared first: they hold a reference to it)
    juce::ProgressBar vmProgress;

    // ---- the Listening copy page: the same pieces (the list of the Virtual Master), each made into one .html page with its audio inside
    juce::Label formIntro, formSingleCaption, formRateCaption, formBitsCaption, formLevelNote, formFolderCaption, formStatus;
    juce::ComboBox formSingleBox, formRateBox, formBitsBox;
    juce::TextEditor formFolderEditor;
    juce::TextButton formChoose { "Choose folder..." }, formExport { "Make listening copies" }, formShow { "Show in folder" };
    juce::ProgressBar formProgress;
    juce::Label formEditorCaption; juce::TextEditor formEditorName;        // 3.61.0: the editor's name, shown with their replies in the copies
    juce::Label formNameCaption; juce::TextEditor formNameEditor;          // 4.2.24: the user's own name for the ONE file with all the pieces in it
    // ---- 3.40.0: the Atmos page
    juce::Label atmosCaption, atmosIntro, atmosBusesCaption, atmosLfeUnit, atmosNotes, atmosFolderCaption, atmosStatus;
    juce::TextButton atmosBusesButton, atmosChoose { "Choose folder..." }, atmosExport { "Export Atmos files" }, atmosShow { "Show in folder" };
    juce::ToggleButton atmosLfeToggle, atmosDitherToggle;
    juce::Slider atmosLfeSlider;
    juce::TextEditor atmosFolderEditor;
    // 4.5.0 (the immersive mix, build 3): what the files are made from, Dolby's settings in them, the limiter, the stereo preview - and
    // the chosen piece's own level and its silence before and after (that silence is the Virtual Master's file's too)
    juce::Label atmosSourceCaption, atmosCeilingUnit, atmosPieceCaption, atmosGainCaption, atmosBeforeCaption, atmosAfterCaption, atmosPadNote;
    juce::ComboBox atmosSourceBox;
    juce::ToggleButton atmosDolbyToggle, atmosLimitToggle, atmosPreviewToggle;
    juce::Slider atmosCeilingSlider, atmosGainSlider, atmosBeforeSlider, atmosAfterSlider;
    std::vector<juce::Component*> atmosMore();
    /** 4.9.0: the pre-flight list (MasterExport.h: atmosPreflight) - everything that can be said of the ticked pieces before the files are
        made, in a window of its own; its Check lines are also in the notes on the tab. */
    juce::TextButton atmosPreflightBtn { "Pre-flight list..." };
    void showAtmosPreflight();
    double atmosProgressValue = 0.0;
    juce::ProgressBar atmosProgress { atmosProgressValue };
    std::unique_ptr<AtmosExportJob> atmosJob;
    juce::File lastAtmosOutput;

    // ---- the DDP page
    std::unique_ptr<MasterListPanel> ddpList;
    std::unique_ptr<MasterTimeline> timeline;
    std::unique_ptr<MasterPqTable> pqTable;
    juce::Viewport pqView, rightView;
    struct RightHolder : juce::Component { } rightHolder;      // the selected track's panel: scrolls when the window is short, so nothing is ever lost
    juce::OwnedArray<MasterField> discFields, clipFields;
    juce::Label gapCaption, discCaption, clipCaption, pqCaption, warnings, ddpStatus, allGapsCaption, ddpFolderCaption, ddpPeakUnit;
    juce::TextEditor gapEditor, ddpFolderEditor, ddpPeakEditor;
    juce::ComboBox allGapsBox;
    juce::TextButton autoPq { "Auto PQ" }, isrcBtn { "ISRCs..." }, zoomIn { "+" }, zoomOut { "-" }, zoomFit { "Fit" }, ddpUp { "Move earlier" }, ddpDown { "Move later" },
                     ddpChoose { "Choose folder..." }, ddpExport { "Make DDP" }, ddpShow { "Show in folder" }, ddpCheck { "Check DDP" };
    juce::ToggleButton preToggle { "Pre-emphasis" }, copyToggle { "Copy permitted" }, zipToggle { "Also make a .zip" }, cueToggle { "Also make a WAV + CUE sheet" },
                       ddpNorm { "Set the peak level to" }, ddpTogether { "One gain for the whole disc" };
    juce::ProgressBar ddpProgress;
    // the playhead and the audition of the disc
    juce::TextButton playBtn { "Play" }, gapPlayBtn { "Play the gap" }, startBtn { "Track start" };
    juce::Label timeLabel;
    double playheadSec = 0.0, playStartSec = 0.0;
    bool discPlaying = false, fitted = false;
    juce::Uuid playToken;
    void setPlayhead (double seconds, bool fromUser);
    void startPlay (double fromSec, double toSec);
    void stopPlay();
    void togglePlay();
    void playGap();
    void zoomKey (bool in);
    void autoPqInPlace();
    void openIsrcTool();
    void centrePlayhead();
    void updateTimeLabel();
    void pollPlayback();
    std::vector<AppContext::DiscPlayItem> discItems() const;

    // ---- the renders (MasterRender.h): every ticked piece is rendered through its own mixer when this window is opened or comes to the front and something
    // changed; the disc is played from those renders, and the export uses them. At most two renders of a piece are kept.
    struct RenderView { juce::String text; bool bad = false; bool previous = false, backup = false; juce::File file; double rate = 0.0; juce::int64 frames = 0; };
    std::map<juce::String, RenderView> renders;                // by edit id; message thread only
    std::unique_ptr<MasterRenderJob> renderJob;
    double renderProgressValue = 0.0;
    juce::ProgressBar renderProgress;
    juce::Label renderStatus;
    RenderLight renderLight;
    std::vector<juce::Uuid> renderingIds;            // the pieces being rendered right now
    std::map<juce::String, MasterRenderParts> renderingParts;   // their descriptions as the render started (3.27.1: so a change made meanwhile is told from one that happens by itself)
    juce::String lookKey;                            // what the last look at the renders found (nothing is redrawn when it has not changed)
    bool renderNowNeeded = false;                    // some ticked piece has no up-to-date render
    void lookAtRenders();                            // looks at the renders (never makes any): sets the light and the line
    juce::TextButton prevRenderBtn { "Use previous render" }, renderAgainBtn { "Render again" }, renderNowBtn { "Render previews" };
    bool wasActive = false;
    juce::uint32 recheckDue = 0;
    bool projectDirty = false;                       // the project changed since the renders were last looked at
    juce::uint32 lastGateCheck = 0;
    std::map<juce::String, juce::String> lastFps;    // what each ticked piece's sound depended on at the last look: the renders are only looked at again when this changes
    std::map<juce::String, juce::String> currentFps() const;
    struct PendingPlay { bool on = false; double from = 0.0, to = -1.0; } pendingPlay;
    std::vector<juce::Uuid> includedEdits() const;
    bool checkRenders (bool force = false);          // true = every ticked piece has an up-to-date render (nothing was started)
    void scheduleRecheck (int ms = 800) { recheckDue = juce::jmax<juce::uint32> (1, juce::Time::getMillisecondCounter() + (juce::uint32) ms); }
    void renderFinished (const juce::String& error);
    void updateRenderButtons();
    int previewOutFirst() const;
    juce::Uuid selectedPiece() const { return view == 0 ? def().selectedItem : def().selectedClip; }

    std::unique_ptr<MasterExportJob> job;
    // 3.74.0: only one thing renders the previews at a time (MasterBusy.h): this window holds the gate while it renders or exports, and waits
    // while the Spectrogram Editing window renders the piece it measures
    std::unique_ptr<masterbusy::Hold> busyHold;
    void syncBusy() { const bool b = job != nullptr || renderJob != nullptr || atmosJob != nullptr; if (b != (busyHold != nullptr)) { if (b) busyHold = std::make_unique<masterbusy::Hold>(); else busyHold.reset(); } }
    bool othersRendering() const { return masterbusy::holds() > (busyHold != nullptr ? 1 : 0); }
    std::unique_ptr<juce::FileChooser> chooser;
    juce::File lastOutput;
    bool lastWasDisc = false;
    int lastJobKind = 0;                         // 0 Virtual Master, 1 DDP, 2 listening copies
};
} // namespace td
