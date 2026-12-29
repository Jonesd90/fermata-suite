#pragma once
#include "AppContext.h"
#include "MixerLook.h"

namespace td
{
class MixerStripsHolder;
class StripBase;

/** A small square button with a drawn icon: the clipboard-with-a-fader (copy mix menu) and the sun / moon (look). */
class MixIconButton : public juce::Button
{
public:
    enum class Kind { CopyMix, Look, AltDeck };
    explicit MixIconButton (Kind k) : juce::Button ({}), kind (k) {}
    void setDarkLook (bool dark) { if (dark != darkLook) { darkLook = dark; repaint(); } }
    void setGlow (bool on) { if (on != glowing) { glowing = on; setToggleState (on, juce::dontSendNotification); repaint(); } }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto& t = mixTheme();
        auto b = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (down ? t.soft : over ? t.field.brighter (0.15f) : t.field); g.fillRoundedRectangle (b, 4.0f);
        g.setColour (t.line); g.drawRoundedRectangle (b, 4.0f, 1.0f);
        const auto ink = t.text;
        g.setColour (ink);
        auto c = b.getCentre();
        if (kind == Kind::AltDeck)                                   // a little key pad (like a Stream Deck): glows when this is the Alt Mixer
        {
            const juce::Colour lit (0xff29d3ff);
            if (glowing)
            {
                g.setColour (lit.withAlpha (0.22f)); g.fillRoundedRectangle (b.expanded (0.0f), 4.0f);
                g.setColour (lit.withAlpha (0.55f)); g.drawRoundedRectangle (b, 4.0f, 2.0f);
            }
            for (int r = 0; r < 2; ++r)
                for (int k = 0; k < 3; ++k)
                {
                    juce::Rectangle<float> key (c.x - 10.0f + (float) k * 7.0f, c.y - 6.5f + (float) r * 7.0f, 6.0f, 6.0f);
                    g.setColour (glowing ? lit : ink.withAlpha (0.65f)); g.fillRoundedRectangle (key, 1.4f);
                }
            return;
        }
        if (kind == Kind::CopyMix)
        {
            const float w = 12.0f, h = 15.0f;
            juce::Rectangle<float> board (c.x - w * 0.5f, c.y - h * 0.5f + 1.0f, w, h);
            g.drawRoundedRectangle (board, 1.5f, 1.2f);
            g.fillRoundedRectangle (juce::Rectangle<float> (c.x - 3.0f, board.getY() - 2.0f, 6.0f, 3.5f), 1.0f);       // the clip
            g.fillRect (c.x - 0.6f, board.getY() + 3.5f, 1.2f, h - 6.5f);                                              // the fader slot
            g.fillRect (c.x - 3.0f, board.getY() + 6.0f, 6.0f, 2.4f);                                                   // the fader cap
            g.fillRect (c.x - 4.2f, board.getY() + 4.2f, 1.5f, 1.0f); g.fillRect (c.x + 2.7f, board.getY() + 4.2f, 1.5f, 1.0f);
        }
        else if (darkLook)                                           // the dark look is on: a moon
        {
            juce::Path moon;
            moon.addEllipse (c.x - 6.0f, c.y - 6.0f, 12.0f, 12.0f);
            juce::Path bite; bite.addEllipse (c.x - 1.0f, c.y - 6.5f, 11.0f, 11.0f);
            juce::Path both (moon); both.setUsingNonZeroWinding (false); both.addPath (bite);
            g.saveState(); g.reduceClipRegion (moon);                // inside the moon only: the moon minus the bite is a crescent
            g.fillPath (both);
            g.restoreState();
        }
        else                                                         // the light look is on: a sun
        {
            g.fillEllipse (c.x - 3.6f, c.y - 3.6f, 7.2f, 7.2f);
            for (int i = 0; i < 8; ++i)
            {
                const float a = juce::MathConstants<float>::twoPi * (float) i / 8.0f;
                g.drawLine (c.x + std::cos (a) * 5.6f, c.y + std::sin (a) * 5.6f, c.x + std::cos (a) * 8.0f, c.y + std::sin (a) * 8.0f, 1.3f);
            }
        }
    }
private:
    Kind kind; bool darkLook = true, glowing = false;
};

/** The view the mixer's strips scroll in. The mouse wheel moves the strips left and right (no fader or knob in a mixer turns with the wheel: they
    hand it on to here); Shift + wheel scrolls up and down when the window is shorter than the strips (the plain wheel too, when every strip fits across). */
class MixerViewport : public juce::Viewport
{
public:
    /** 3.26.0: asked first - true when the wheel was used for something else (the section above the fader line, scrolled up and down). */
    std::function<bool (const juce::MouseEvent&, const juce::MouseWheelDetails&)> onWheel;
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override
    {
        if (onWheel && onWheel (e, w)) return;
        const float d = std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY;
        if (d == 0.0f) return;
        int step = juce::roundToInt (d * 400.0f);                  // (one notch of a mouse wheel: about one strip)
        if (step == 0) step = d > 0.0f ? 1 : -1;
        auto pos = getViewPosition();
        const bool canX = getHorizontalScrollBar().isVisible(), canY = getVerticalScrollBar().isVisible();
        if (canY && (e.mods.isShiftDown() || ! canX)) pos.y -= step;      // (every strip fits across: the wheel scrolls up / down instead)
        else pos.x -= step;
        setViewPosition (pos);
    }
};

/** One mixer. Several can be open at once; each has its own solo/mute/levels/sends/plug-ins and output pair. */
class MixerComponent : public juce::Component, private juce::ChangeListener, private juce::Timer, private juce::ScrollBar::Listener
{
public:
    MixerComponent (AppContext&, const juce::Uuid& mixerId);
    ~MixerComponent() override;
    void resized() override;
    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;       // 4.2.14: where a strip being dragged can be pinned
    void parentHierarchyChanged() override;
    /** Used when the window opens: makes it as big as the strips need (everything shown), but never wider than the display nor so tall that its
        bottom edge (the horizontal scroll bar) is off the screen; strips that do not fit get a scroll bar. 'remembered': the size the window had
        when it was last closed (from the project), kept instead (still within those limits). */
    void fitWindowToStrips (juce::Rectangle<int> remembered = {});
    /** The control surface's Select key: as a click on the strip's name plate (selected on its own, or unselected if it was the only one). */
    void selectStrip (const juce::Uuid& trackId);
    bool isStripSelected (const juce::Uuid& trackId) const;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void rebuild();
    /** 3.58.0: a bus or VCA strip moved sideways - dragged between two strips (it now comes right after 'after'; null: first), or from its name
        plate's menu (StripBase::kMoveNext / kMoveBack). Kept in the mixer (MixerState::stripPlaces) and saved; the strips are rebuilt afterwards. */
    void moveStrip (const juce::Uuid& strip, const juce::Uuid& after);
    void moveCommand (const juce::Uuid& strip, int what);
    /** 4.2.14: PINNED STRIPS (MixerState::pinnedLeft / pinnedRight). The strips of the mixer are in up to three areas side by side: the ones
        pinned at the left, the rest in the middle, the ones pinned at the right - each a view of its own with its own horizontal scroll bar
        when its strips do not fit. An area with no strips is not there. Between a pinned area and the middle is a bar to drag: the area's
        width (never more than its strips need; narrower, it scrolls). A strip is pinned by dragging it (its coloured bar; a bus or a VCA
        also by its name) to the left or right edge - onto the area there, or, when there is none yet, onto the band that shows at the edge
        while a strip is dragged - or from its name plate's right-click menu; dragged back over the middle it is let go.
        stripDrag: every strip's drag comes here (phase 1 = moving, 2 = let go). pinStrips: pins (1 left, 2 right) or lets go (0). */
    void stripDrag (StripBase&, const juce::MouseEvent&, int phase);
    void pinStrips (const std::vector<juce::Uuid>& ids, int where);
    int areaNatural (int side) const;                       // the width an area's strips need (0: none pinned there)
    int areaWanted (int side) const;                        // the width it would like: the user's, never more than that
    bool anyAreaScrolls() const;                            // some area's strips do not fit across it
    juce::Rectangle<int> zoneRect (int zone) const;         // 0 the middle, 1 the left, 2 the right: where a dragged strip is dropped to go there
    void placeAreas (juce::Rectangle<int>);
    void splitDrag (int side, int phase, int dx);
    juce::Rectangle<int> stripsArea;                        // everything under the top row
    int topBarX = 0, splitStartW = 0;
    int dragFrom = -1, pinHover = -1;                       // while a strip is dragged: the area it is in, and the other area the mouse is over (-1: none)
    int naturalContentW() const;
    int naturalContentH() const;
    int minContentH() const;
    void applyHeight();
    bool inApply = false;
    int slotsBase = 1, extraSlots = 0;
    // 3.26.0: the rows every strip lays out (see StripLayout in MixerWindow.cpp), what the last layout gave, and the fader line / the top section's scroll bar
    int lyInputRows = 2, lyPanRows = 1, lySendRows = 1;
    bool lyPostRow = false;               // 3.40.0: the post-fader slot's row under every fader (Project::postFaderSlots)
    int lastTopShown = 0, lastTopContent = 0, lastFaderH = 0, topScroll = 0, dragFader = 0, shownFaderGen = 0, lastViewY = 0;
    bool lineDragging = false;
    juce::ScrollBar topBar { true };
    void layoutView();                                      // the view, the strips and the top section's scroll bar at the window's size
    void placeTopBar();
    void scrollBarMoved (juce::ScrollBar*, double newRangeStart) override;
    bool wheelOverTop (MixerStripsHolder&, const juce::MouseEvent&, const juce::MouseWheelDetails&);
    void saveFaderPref();
    void updateWindowLimits();
    void updateBars();
    bool inLimits = false;
    int lastMaxW = 0, lastMaxH = 0;
    MixerState* mixer() const;

    AppContext& app;
    juce::Uuid mixerId;
    juce::Label statusLabel, nameCaption;
    juce::TextEditor nameEditor;
    MixIconButton themeButton { MixIconButton::Kind::Look }, copyButton { MixIconButton::Kind::CopyMix }, altButton { MixIconButton::Kind::AltDeck };
    juce::TextButton auditionButton, deleteButton { "Delete this mixer" };
    juce::TextButton atmosButton { "Atmos pass" };          // 3.39.0: shown while the project has a Dolby Atmos Composer (see checkAtmos)
    // 4.3.0 (the immersive mix: docs/IMMERSIVE.md): an Edit's mixer - makes its immersive mix, or switches between its two mixes; the room view
    juce::TextButton generateButton, stereoMixButton, immersiveMixButton, roomButton;
    static constexpr int kImmersiveW = 8 + 214;
    void updateImmersiveKeys();                                // which of them are shown, and which mix is lit (the timer, and after a change)
    void askGenerateImmersive();                               // the room's formats, as a menu under the key
    void switchMix (bool immersive);
    void askRemoveImmersive();
    void mouseDown (const juce::MouseEvent&) override;         // (a right-click on Stereo / Immersive: remove the immersive mix)
    std::unique_ptr<juce::DocumentWindow> roomWindow;
public:
    void showRoomView();
private:
    juce::ToggleButton followBox { "Follow Processing Mixer" };    // a cue mixer: plays the processing mixer's main mix instead of its own (which is kept)
    // 3.43.0: the transport of the window whose audio this mixer plays - an edit's mixer: its edit window; the processing and cue mixers: the take window
    // playing, or used last - beside the name box: |< << Play/Stop >> >|. With that window closed it works through the project just the same.
    IconButton tStart { "|<" }, tBack { "<<" }, tPlay { "Play" }, tFwd { ">>" }, tEnd { ">|" };
    void transportKey (AppContext::TransportKey k);
    void updateTransport (bool full);                          // full: the window it plays looked up again (tooltips), else just Play / Stop and enabled
    juce::String transportTarget;                              // "the edit 'The Lion - Edit 2'" / "the take window 'Session 1'" (empty: nothing to play)
    std::unique_ptr<juce::Component> followCover;               // over the strips while it follows (they rest, untouchable, until it is unticked)
    void updateFollow();
    int slotCount = 1;                    // insert slots shown on every strip: one more than the highest one in use
    int slotsNeeded();
    juce::String routeSignature();        // 3.23.0: the strips' outputs and the Main out ticks (a change rebuilds the strips: their send dials follow it)
    juce::String routeSig;
    int topBarMinWidth() const;
    static constexpr int kTransportW = 10 + 5 * 32;           // 3.43.0: the transport row's width (a gap, five keys)
    void showCopyMenu();
    juce::TextButton pasteButton;
    void pasteHere();
    int statusFlash = 0;
    int refreshCounter = 0;                                 // (timerCallback: every tenth tick, 3 Hz, the plug-in names and slot rows)
    void updateAuditionButton();
    /** 3.39.0: what the Dolby Atmos Composer needs that is not so (two of them; a sample rate other than 48 or 96 kHz; this mixer going nowhere), for the
        status line - looked at when the strips are rebuilt and every few seconds. Empty: nothing. */
    void checkAtmos();
    juce::String atmosNote;
    MixerLookAndFeel mixLook;             // declared before the viewport: it must outlive it
    // 4.2.19 (asked for on 15 December 2026: "for the mixer to remember where it was on the ... scroll bar and load up each time where the user
    // left the view, at the moment it just goes back to the far left each time"): where the strips were scrolled to - the middle, and each pinned
    // area - is kept with the project the way a window's place is (Project::windowBounds, under viewKey: nothing is "changed" by scrolling), and
    // put back when the mixer is opened. A window finds its size in several steps as it opens, so for the first moments ('viewSettle' ticks of
    // the timer, once it is on screen) the view is put where it was left after every step; from then on where it is scrolled to is remembered.
    juce::Point<int> wantView; int wantLeftX = 0, wantRightX = 0, viewSettle = 0;
    juce::String viewText;
    juce::String viewKey() const { return "mixerview:" + mixerId.toString(); }
    void applyView();
    void keepView();
    bool shownDark = false;
    int shownGen = 0;
    int shownWidthGen = 0;                                  // the strip width (see stripWidthGen) when the strips were last laid out                                       // theme::generation() when the colours were last taken
    MixerViewport viewport, leftView, rightView;            // (4.2.14: the middle, and the two pinned areas)
    std::unique_ptr<MixerStripsHolder> holder;
    std::unique_ptr<MixerStripsHolder> leftHolder, rightHolder;        // (after 'holder': their strips go before its gang does - every strip is in holder's gang)
    juce::Component::SafePointer<juce::Component> metersStrip;         // 4.2.24: the METERS strip - right after the Main strip, in whichever area that is (rebuild)
public:
    /** For tools/fit-check (4.2.24): where the METERS strip stands - "middle" / "left" / "right", and whether the strip before it is the mixer's
        (first) Main strip; then the Main strip is moved to first place among the strips, pinned at the left, and put back, and the METERS strip
        is looked for again each time. The answer comes in the log a moment later ("check: mixer meters ..."). */
    void checkMeters();
private:
    std::unique_ptr<juce::Component> leftSplit, rightSplit;            // the bars between a pinned area and the middle
    std::unique_ptr<WakeOnClick> wakeOnClick;                          // 4.2.26: a click anywhere in the window asks for this mixer's plug-ins (AppContext::wakeMixer)
};
} // namespace td
