#pragma once
#include "AppContext.h"
#include "ShuttleDial.h"
#include "../core/TrimCopy.h"

namespace td
{
class TrimWaves;

/** The trim window for one join of an edit (or for the start or end of the edit, where only a fade-in or a fade-out exists): the outgoing piece (A, top) and the incoming piece (B, bottom) around the join,
    with the crossfade drawn over them. Drag a waveform to slide that audio under the join, drag the crossfade handles to
    shape the out- and in-fades independently, audition with F2, write it back to the edit with Enter.

    4.2.24: everything here is done to the window's OWN COPY of the edit (core/TrimCopy.h has the story): edit() is that copy, and the
    drags, the typed lengths, the levels, the waveforms and what the audition plays are all the copy's. The edit in the project is touched
    in one place only - writeBack ("Write Back To Clip", and "Write Back, next / previous fade"): one undo step. Closing the window writes
    nothing. Ctrl+Z / Ctrl+Y in the window step through what was adjusted in it (AppContext::trimUndo sends them here). While the window is
    open its edit's window is locked and the project's undo is held (AppContext::TrimHold); should the edit change all the same, the
    window starts again from the edit as it is (changeListenerCallback). */
class TrimComponent : public juce::Component, private juce::ChangeListener, private juce::Timer, private juce::ScrollBar::Listener
{
public:
    /** atEnd: the end of the edit: regionBId is then the LAST piece and the window shows its fade-out. (The start of the edit is the first piece's fade-in.) */
    TrimComponent (AppContext&, const juce::Uuid& editId, const juce::Uuid& regionBId, bool atEnd = false);
    ~TrimComponent() override;
    /** For the small-screen check (tools/fit-check): "undo" (4.2.19, made again for 4.2.24's copy) changes the fade's shape and copies a fade as
        the buttons do, and says in the log whether the edit in the project, its history and its saved state were left alone, whether Ctrl+Z
        and Ctrl+Y in the window took the adjustment off and put it back, then writes back and says how many undo steps that made (one), and
        undoes it. "waves" (4.2.23): the waveforms' size. "dial" (4.2.24): the shuttle dial and the two stream buttons. */
    void checkStep (const juce::String& what);
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    /** Show another join of the same edit. (4.2.24: what was adjusted on this one and not written back is dropped - the buttons that go to the
        next or the previous fade write back first.) */
    void gotoJoin (const juce::Uuid& regionBId, bool atEnd = false);
    /** 4.2.24: something was adjusted here that is not in the edit yet. */
    bool pendingChanges() const noexcept { return steps.pending(); }
    /** 4.2.24, for the waveforms: which of the three the shuttle dial was left on (0 the join, 1 the take going out, 2 the one coming in) and
        where - seconds on the timeline for the join, samples of the take for the other two. -1: nowhere yet. */
    int shuttleParked (double& place) const;

    // ---- used by TrimWaves ----
    AppContext& getApp() { return app; }
    EditDef* edit() const { return work.get(); }                                    // (4.2.24: the window's own copy - see the class comment)
    EditDef* liveEdit() const { return app.project.findEdit (editId); }             // the edit in the project: read when the copy is taken, written by writeBack only
    int joinIndex() const;                                  // 0 = the start of the edit, n = its end; -1 if that join no longer exists
    struct Refs { EditDef* e = nullptr; int k = -1; EditRegion* A = nullptr; EditRegion* B = nullptr; bool ok() const { return e != nullptr && k >= 0 && (A != nullptr || B != nullptr); } };
    Refs refs() const;
    juce::AudioFormatReader* readerA() const { return rdA.get(); }
    juce::AudioFormatReader* readerB() const { return rdB.get(); }
    int readersStamp() const { return stamp; }
    juce::int64 fileStartA() const { return fsA; }
    juce::int64 fileStartB() const { return fsB; }
    bool slipLeft() const  { return app.trimSlipLeft; }                 // (the setting the edit window and the Stream Deck share; the boxes only show it)
    bool slipRight() const { return app.trimSlipRight; }
    bool originalPlaying() const { const auto& i = app.playInfo; if (! app.isPlaying() || i.kind != AppContext::PlayInfo::Kind::Other) return false; const auto rf = refs(); return rf.ok() && ((rf.A != nullptr && i.id == rf.A->id) || (rf.B != nullptr && i.id == rf.B->id)); }
    bool isAuditioning() const { return app.isPlaying() && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == editId; }
    double viewSeconds = 2.0;
    juce::int64 centreSample = 0;
    juce::int64 refSample = 0;                              // the "join" reference line: only a reference (the ruler counts from it, zoom centres on it); it never changes the edit
    void refMoved();                                        // the reference line was dragged: refresh the "relative to" texts
    void viewMoved();                                    // the view was panned: redraw (no edit changed)
    /** 3.20.0: how far the view can be moved (edit timeline samples): from where the earlier of the two takes begins to where the later one
        ends - all the audio the join could be moved into, not only the edit's own length. */
    juce::Range<juce::int64> viewLimits() const;
    juce::int64 clampCentre (double t) const;            // a centre for the view, kept inside viewLimits
    void dragChanged();                                     // while dragging: cheap
    void dragFinished();                                    // mouse released: tell everyone

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override;      // 3.20.0: the scroll bar under the waveforms
    void syncScrollBar();                                                      // the bar follows the view (zoom, pan, a new join)
    void refreshReaders();
    void refreshControls();
    void describe();
    void typedFadeLength (bool outFade);                    // 4.2.14: a length typed into one of the two boxes
    void recentre();
    void zoomBy (double factor);
    void audition();
    void playOriginal (bool outgoing);
    void playStream (bool outgoing);                        // 4.2.24: "Play out stream until edit" / "Play in stream from edit"
    void stopAll();
    void accept();
    void revert();
    void step (int delta);
    void resetFades();
    void copyFade (bool outToIn);
    void closeGap();
    // ---- 4.2.24: the copy
    void takeCopy();                                        // the edit as it is in the project now: the copy, with no steps of its own yet
    void changedHere (bool stepNow = true);                 // the copy was changed: brought up to date, shown; a step of the window's own (at once, or when the fader is let go)
    void flushStep();
    void afterCopyChanged();                                // what is shown follows the copy
    void showPending();
    bool writeBack (bool anchor);                           // the copy into the project's edit: one undo step. False: nothing was pending (or it could not be written)
    bool ownStep (bool redo);                               // Ctrl+Z / Ctrl+Y for the window's own steps
    bool inFront() const;
    // ---- 4.2.24: the shuttle dial
    enum class Stream { Join = 0, Out = 1, In = 2 };        // what was played last, and so what the dial plays
    bool shuttleGrab();
    void shuttleLetGo();
    void notePlace();                                       // where the dial's sound is now is where it starts next time
    double preRoll() const  { return preSlider.getValue(); }
    double postRoll() const { return postSlider.getValue(); }

    AppContext& app;
    juce::Uuid editId, regionBId;
    bool endEdge = false;
    juce::AudioFormatManager formats;
    std::unique_ptr<juce::AudioFormatReader> rdA, rdB;
    juce::Uuid readersForA, readersForB;
    int readersTrack = -1, stamp = 0;
    juce::int64 fsA = 0, fsB = 0;                           // where each reader's file starts in take samples (a corrected piece is a short file)
    std::unique_ptr<EditDef> work;                          // 4.2.24: the copy everything here is done to (null: the edit has gone)
    trimcopy::Steps steps;                                  // ... and its own Ctrl+Z / Ctrl+Y; steps.asTaken() is the edit as the copy was taken
    bool stepSoon = false; juce::uint32 stepAt = 0;         // a fader is being moved: its step is made when it has stood still for a moment
    AppContext::TrimHold hold;                              // (the edit window locked, the project's undo held, while this window is open)
    AppContext::ShuttleKeep shuttleKeep;                    // the dial's sound in memory, kept while the copy is as it was
    Stream lastPlayed = Stream::Join, shuttleStream = Stream::Join;
    double shuttlePlace[3] = { -1.0, -1.0, -1.0 };         // where the dial left each (seconds on the copy's timeline; samples of the take for the two streams); < 0: at the edit point
    bool shuttleOn = false;

    std::unique_ptr<TrimWaves> waves;
    juce::Label infoLabel, fadeLabel, trackCaption, curveCaption, rollCaption;
    juce::Label outLenCap, outLenBox, inLenCap, inLenBox;   // 4.2.14: the two fades' lengths in ms; a double click, and a length can be typed
    juce::ComboBox trackBox, curveBox;
    juce::Slider preSlider, postSlider, levelA, levelB;
    juce::Uuid levelRangeFor[2];                            // 3.43.0: the pieces the Level faders' ranges were last fitted to (a range widens for a piece raised beyond 12 dB)
    juce::Label levelACap, levelBCap;
    juce::ToggleButton normaliseBox { "Normalise volume over next take" };
    juce::TextButton wavesBigger { "Waves +" }, wavesSmaller { "Waves -" };      // 4.2.23: the waveforms' size, both streams together
    juce::TextButton zoomIn { "Zoom +" }, zoomOut { "Zoom -" }, centreButton { "Centre on join" }, resetFade { "Reset crossfade" },
                     acceptButton { "Write Back To Clip  [Enter]" }, revertButton { "Revert this join" },
                     prevButton { "<< Write Back, previous fade  [" }, nextButton { "Write Back, next fade  ] >>" },
                     auditionButton { "Audition  [F2]" }, origA { "Play original A" }, origB { "Play original B" }, stopButton { "Stop" },
                     outUntil { "Play out stream until edit" }, inFrom { "Play in stream from edit" },      // 4.2.24
                     copyOutIn { "Copy out-fade to in  [A]" }, copyInOut { "Copy in-fade to out  [Z]" }, closeGapButton { "Close gap" };
    juce::Label gapLabel, pendingLabel, dialCap;
    ShuttleDial dial;                                       // 4.2.24
    juce::ScrollBar hScroll { false };                      // 3.20.0: left and right at any zoom
    juce::ToggleButton loopToggle { "Loop" }, slipLeftToggle { "Slip Left" }, slipRightToggle { "Slip Right" };
    CompressWaveButton waveCompressBtn;                     // 3.27.0: compressed waveforms (the picture only; the trim window's own setting since 3.90.0)
    bool wasAuditioning = false, updatingControls = false;
    int seenQuickStops = 0, auditionsAsked = 0;                  // (4.2.23: the Space watcher's stops as they were when the audition began - see timerCallback)
};
} // namespace td
