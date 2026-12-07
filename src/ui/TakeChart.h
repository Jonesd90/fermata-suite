#pragma once
#include "AppContext.h"
#include "Uikit.h"
#include "BarCoverage.h"

namespace td
{
/** The take chart (3.8.0): a panel that drops down from the BARS label at the left of a take window's bar strip (click BARS; click it again, Esc or
    Close to put it away) and shows at a glance which bars of the piece have been recorded. The piece's bars run across it (how many: right-click the
    bar strip, or the box at the top of the chart - 100 bars, and a take of bars 1 - 50 covers half the width); every take is a line of its own, in
    recording order, from its IN Bar to its OUT Bar (the bars and notes box: B, or double-click a take). Duds are drawn dimmed and never count. The
    ALL line along the top (above the bar numbers since 3.12.1) has every bar in the coverage colours (3.11.0, coverage::colourFor): crimson no take, bright red one, red-orange two, darkish
    yellow three, green from four - very light - to ten and more - dark.
    The buttons No take / Only 1 / 2 takes / 3 takes / 4+ light those bars up across the chart, and the list underneath says where they are ("Bars 51 - 58: only
    take 3"); with no button on, the list has the whole piece, run by run. Click a take's line, the ALL line or a line of the list: the take window goes
    there (in that take, when a take's line was clicked). It never takes the keyboard (but for its own box, and that only when the box itself is clicked: 4.2.3): the take window's keys work while it is down.
    3.89.0 (asked for on 2 December 2026: "the ability to zoom in and out and move around ... with more [takes] it gets too congested and I can't read
    it properly"): the chart zooms and scrolls. A take's line is never under 14 pixels high now (the takes scroll when they do not all fit; "Fit all"
    squeezes them all in, as before); Bars - / + and Takes - / + (or Ctrl + wheel and Alt + wheel, about the mouse) zoom; the wheel, the scroll bars or
    a drag move it about. The ALL line, the bar numbers and the takes' names stay in view. */
class TakeChartComponent : public juce::Component, private juce::ChangeListener, private juce::Timer, private juce::ListBoxModel
{
public:
    /** 4.2.3 (asked for on 7 December 2026: "only clicking inside the 'Bars in the piece' box puts the user into that box and typing. Too many times
        I am clicking other stuff and I find myself randomly focussed in there"): a box that takes the keyboard ONLY when it is clicked. It was the
        one thing in the chart that wanted the keyboard, so a click on anything that does not (the chart, its buttons, its list - and JUCE then
        looks for the nearest thing that does), and Windows giving the program its keyboard back, put the typing in it. It does not want the
        keyboard until it is clicked, and stops wanting it the moment it loses it. */
    struct ClickToTypeBox : public juce::TextEditor
    {
        ClickToTypeBox() { setWantsKeyboardFocus (false); }
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (! hasKeyboardFocus (true)) { setWantsKeyboardFocus (true); grabKeyboardFocus(); }
            juce::TextEditor::mouseDown (e);
        }
        void focusLost (FocusChangeType cause) override { juce::TextEditor::focusLost (cause); setWantsKeyboardFocus (false); }
    };

    /** One of the No take / Only 1 / 2 takes / 3 takes / 4+ buttons: drawn here, whatever the look, so it always shows its coverage colour - a swatch
        beside the words while it is off, the whole button in the colour while it is on. */
    struct CoverageButton : public juce::TextButton
    {
        juce::Colour colour;
        bool striped = false;                                              // (No take: the crimson's pinstripe, 3.12.0)
        void paintButton (juce::Graphics& g, bool over, bool down) override
        {
            auto b = getLocalBounds().toFloat().reduced (0.5f);
            const bool on = getToggleState();
            g.setColour (on ? colour : (down ? theme::field.brighter (0.25f) : over ? theme::field.brighter (0.15f) : theme::field.brighter (0.06f)));
            g.fillRoundedRectangle (b, 4.0f);
            if (on && striped) drawNoTakeStripes (g, b.reduced (2.0f), juce::Colours::white.withAlpha (0.35f));
            g.setColour (on ? colour.brighter (0.4f) : theme::border); g.drawRoundedRectangle (b, 4.0f, 1.0f);
            auto r = getLocalBounds().reduced (6, 0);
            if (! on)
            {
                const auto sw = r.removeFromLeft (10).withSizeKeepingCentre (10, 10).toFloat();
                g.setColour (colour); g.fillRoundedRectangle (sw, 2.0f);
                if (striped) drawNoTakeStripes (g, sw, juce::Colours::white.withAlpha (0.6f), 4.0f, 0.7f);
                r.removeFromLeft (5);
            }
            g.setColour (on ? (colour.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white) : theme::text);
            g.setFont (juce::FontOptions (12.5f, on ? juce::Font::bold : juce::Font::plain));
            g.drawFittedText (getButtonText(), r, on ? juce::Justification::centred : juce::Justification::centredLeft, 1, 0.8f);
        }
    };

    TakeChartComponent (AppContext& a, const juce::Uuid& wid) : app (a), windowId (wid), view (*this), corner (this, &limits)
    {
        addAndMakeVisible (barsCaption); addAndMakeVisible (barsBox); addAndMakeVisible (summary); addAndMakeVisible (view); addAndMakeVisible (list);
        addAndMakeVisible (closeButton); addAndMakeVisible (corner);
        closeButton.setWantsKeyboardFocus (false);
        closeButton.setTooltip ("Put the take chart away (or click BARS again, or Esc)");
        closeButton.onClick = [this] { if (onClose) onClose(); };
        limits.setMinimumSize (520, 300);
        barsCaption.setText ("Bars in the piece", juce::dontSendNotification);
        barsCaption.setColour (juce::Label::textColourId, theme::text);
        barsBox.setInputRestrictions (5, "0123456789");
        barsBox.setJustification (juce::Justification::centred);
        barsBox.setTooltip ("How many bars the piece has: the chart then runs from bar 1 to there, so the bars at the end that nobody has recorded show too. Empty: up to the last bar any take reaches.");
        barsBox.onReturnKey = [this] { applyBars(); if (onDoneTyping) onDoneTyping(); };
        barsBox.onFocusLost = [this] { applyBars(); };
        barsBox.onEscapeKey = [this] { showBarsBox(); if (onDoneTyping) onDoneTyping(); };
        const char* names[5] = { "No take", "Only 1", "2 takes", "3 takes", "4+" };
        const char* tips[5] = { "Light up the bars that no take has (duds do not count)", "Light up the bars that only one take has",
                                "Light up the bars that exactly two takes have", "Light up the bars that exactly three takes have",
                                "Light up the bars that four or more takes have (lighter green: four, darker the more, dark from ten)" };
        for (int i = 0; i < 5; ++i)
        {
            auto& b = shows[(size_t) i];
            b.setButtonText (names[i]); b.setTooltip (tips[i]);
            b.setClickingTogglesState (true);
            b.colour = colourFor (i == 4 ? 7 : i);
            b.striped = i == 0;
            b.setWantsKeyboardFocus (false);
            b.onClick = [this] { refresh(); };
            addAndMakeVisible (b);
        }
        {
            struct Z { juce::TextButton* b; const char* text; const char* tip; };
            const Z zs[] = { { &barsOut, "Bars -", "Narrower bars: more of the piece in view (or Ctrl + mouse wheel over the chart)" },
                             { &barsIn, "Bars +", "Wider bars, to read them: then scroll along with Shift + mouse wheel, the bar underneath, or by dragging the chart (or Ctrl + mouse wheel over the chart)" },
                             { &takesOut, "Takes -", "Lower lines: more takes in view (or Alt + mouse wheel over the chart)" },
                             { &takesIn, "Takes +", "Higher lines for the takes, to read them: then scroll with the mouse wheel, the bar at the right, or by dragging the chart (or Alt + mouse wheel over the chart)" },
                             { &fitAll, "Fit all", "The whole piece and every take in view at once, however small" } };
            for (auto& z : zs) { z.b->setButtonText (z.text); z.b->setTooltip (z.tip); z.b->setWantsKeyboardFocus (false); addAndMakeVisible (*z.b); }
            barsOut.onClick = [this] { view.zoomBars (1.0 / 1.5, -1); };  barsIn.onClick = [this] { view.zoomBars (1.5, -1); };
            takesOut.onClick = [this] { view.zoomTakes (1.0 / 1.3, -1); }; takesIn.onClick = [this] { view.zoomTakes (1.3, -1); };
            fitAll.onClick = [this] { view.fitEverything(); };
        }
        summary.setColour (juce::Label::textColourId, theme::dimText);
        summary.setFont (juce::FontOptions (12.5f));
        summary.setMinimumHorizontalScale (0.7f);
        list.setModel (this);
        list.setRowHeight (20);
        list.setColour (juce::ListBox::backgroundColourId, theme::field);
        list.setColour (juce::ListBox::outlineColourId, theme::border);
        list.setOutlineThickness (1);
        list.setWantsKeyboardFocus (false);
        view.setWantsKeyboardFocus (false);
        setWantsKeyboardFocus (false);
        app.project.addChangeListener (this);
        startTimer (500);                            // (a take still being recorded grows; its bars may be typed meanwhile)
        setSize (900, 520);
        showBarsBox();
        refresh();
    }
    ~TakeChartComponent() override { app.project.removeChangeListener (this); list.setModel (nullptr); }

    std::function<void (int bar, const juce::Uuid& take)> onGoTo;      // a click: the take window goes to that bar (in that take when it is not null)
    std::function<void()> onClose;                                      // Close pressed: put the chart away
    std::function<void()> onDoneTyping;                                 // Enter / Esc in its box: the keyboard goes back to the take window
    std::function<void()> onResized;                                    // the corner was dragged (the take window keeps the size)

    /** The colour of a bar that this many takes cover (coverage::colourFor: crimson, bright red, red-orange, darkish yellow, then light to dark green). */
    static juce::Colour colourFor (int takes)
    {
        const auto c = coverage::colourFor (takes);
        return juce::Colour ((juce::uint8) c.r, (juce::uint8) c.g, (juce::uint8) c.b);
    }
    /** Which button a bar belongs to: no take, only one, two, three, four or more. */
    static int categoryOf (int takes) { return juce::jlimit (0, 4, takes); }

    void resized() override
    {
        corner.setBounds (getWidth() - 16, getHeight() - 16, 16, 16);
        auto r = getLocalBounds().reduced (8);
        auto top = r.removeFromTop (26);
        closeButton.setBounds (top.removeFromRight (70).reduced (2, 0));
        barsCaption.setBounds (top.removeFromLeft (118));
        barsBox.setBounds (top.removeFromLeft (64).reduced (0, 1));
        top.removeFromLeft (16);
        for (auto& b : shows) { b.setBounds (top.removeFromLeft (78).reduced (2, 0)); }
        r.removeFromTop (4);
        {
            auto row = r.removeFromTop (22);                               // (3.89.0: the zoom buttons at the right of the summary's line)
            for (auto* b : { &fitAll, &takesIn, &takesOut, &barsIn, &barsOut }) { b->setBounds (row.removeFromRight (b == &fitAll ? 54 : 60).reduced (2, 0)); if (b == &fitAll || b == &takesOut) row.removeFromRight (6); }
            summary.setBounds (row);
        }
        r.removeFromTop (4);
        const int listH = juce::jlimit (60, 220, r.getHeight() / 3);
        list.setBounds (r.removeFromBottom (listH).withTrimmedRight (12));
        r.removeFromBottom (6);
        view.setBounds (r);
        if (onResized) onResized();
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::window); theme::fillBox (g, getLocalBounds());                // (3.73.0: rounded)
        g.setColour (theme::border.brighter (0.3f)); theme::drawBox (g, getLocalBounds(), 2.0f);
    }

    /** For the small-screen check: bars and takes zoomed in, scrolled part of the way along and down. */
    void checkStep() { view.zoomBars (4.0, -1); view.zoomTakes (1.6, -1); view.sx = 0.4f * view.maxSx(); view.sy = 0.5f * view.maxSy(); view.layout(); view.repaint(); }

    /** Reads the take window again (its takes, their bars, the piece's bars) and redraws. */
    void refresh()
    {
        rows.clear(); runs.clear(); shown.clear(); noBars.clear();
        last = 0;
        if (auto* w = app.project.findTakeWindow (windowId))
        {
            last = coverage::lastBar (*w);
            for (auto& g : w->groups) { rows.push_back ({ g.id, g.number, g.barIn, juce::jmax (g.barIn, g.barOut), g.dud }); if (g.barIn <= 0) noBars.add (juce::String (g.number)); }
            std::stable_sort (rows.begin(), rows.end(), [] (const Row& a, const Row& b) { return a.number < b.number; });
            runs = coverage::runs (*w);
            counts = coverage::counts (*w);
        }
        else counts.clear();
        bool any = false;
        for (auto& b : shows) any = any || b.getToggleState();
        for (auto& rn : runs) if (! any || shows[(size_t) categoryOf (rn.count())].getToggleState()) shown.push_back (rn);
        // the summary: how many bars of each kind
        int k[5] = { 0, 0, 0, 0, 0 };
        for (int c : counts) ++k[categoryOf (c)];
        juce::String s;
        if (last == 0) s = "No bars yet: type the piece's bars above, and each take's bars with B in the take window (or double-click a take).";
        else
        {
            s << last << " bars: " << k[0] << " with no take, " << k[1] << " with only one, " << k[2] << " with two, " << k[3] << " with three, " << k[4] << " with four or more.";
            if (! noBars.isEmpty()) s << "  Takes with no bars entered: " << noBars.joinIntoString (", ") << ".";
        }
        summary.setText (s, juce::dontSendNotification); summary.setTooltip (s);          // (the zoom buttons share its line: the whole of it on hover)
        list.updateContent(); list.repaint();
        view.layout(); view.repaint();
    }

private:
    struct Row { juce::Uuid id; int number = 0, in = 0, out = 0; bool dud = false; };

    /** The chart itself: the bar ruler, a line per take, the ALL line. */
    struct View : public juce::Component, public juce::SettableTooltipClient, private juce::ScrollBar::Listener
    {
        explicit View (TakeChartComponent& o) : owner (o)
        {
            for (auto* sb : { &hbar, &vbar }) { sb->setAutoHide (false); sb->addListener (this); addChildComponent (*sb); }
        }
        // top to bottom (3.12.1): the ALL line, the bar numbers, the takes - the ALL line at the top, where it is seen first
        static constexpr int kLabelW = 84, kRulerH = 18, kAllH = 22, kRowsTop = kAllH + kRulerH, kBar = 10;
        // ---- 3.89.0: zoom and scroll. zoomX: 1 = the whole piece across the chart. rowPx: the height of a take's line when the user has set one (0: as
        //      high as fits, but never under 14 pixels - or, after "Fit all", however low). sx / sy: how far the bars / the takes are scrolled, in pixels.
        double zoomX = 1.0; float rowPx = 0.0f, sx = 0.0f, sy = 0.0f; bool squeeze = false;
        juce::ScrollBar hbar { false }, vbar { true };
        float viewW() const { return (float) juce::jmax (1, getWidth() - kLabelW - 4 - kBar); }
        float viewH() const { return (float) juce::jmax (1, getHeight() - kRowsTop - 4 - kBar); }
        float baseCell() const { return viewW() / (float) juce::jmax (1, owner.last); }
        double maxZoomX() const { return juce::jmax (1.0, 64.0 / (double) baseCell()); }                 // (a bar up to 64 pixels wide)
        float cell() const { return baseCell() * (float) juce::jlimit (1.0, maxZoomX(), zoomX); }
        float fitRowH() const { return viewH() / (float) juce::jmax (1, (int) owner.rows.size()); }
        float rowH() const { return rowPx > 0.0f ? rowPx : juce::jlimit (squeeze ? 2.0f : 14.0f, 24.0f, fitRowH()); }
        float maxSx() const { return juce::jmax (0.0f, (float) owner.last * cell() - viewW()); }
        float maxSy() const { return juce::jmax (0.0f, (float) owner.rows.size() * rowH() - viewH()); }
        float xOf (int bar) const { return (float) kLabelW + (float) (bar - 1) * cell() - sx; }
        int barAt (int x) const { return owner.last <= 0 ? 0 : juce::jlimit (1, owner.last, 1 + (int) (((float) (x - kLabelW) + sx) / cell())); }
        /** -2 the ALL line, -1 the ruler, 0 .. rows-1 a take, -3 nothing. */
        int rowAt (int y) const
        {
            if (y < kAllH) return -2;
            if (y < kRowsTop) return -1;
            const int i = (int) (((float) (y - kRowsTop) + sy) / rowH());
            return juce::isPositiveAndBelow (i, (int) owner.rows.size()) ? i : -3;
        }
        /** Keeps the scroll inside what there is, and the two scroll bars in step (each shows only while there is something out of view that way). */
        void layout()
        {
            zoomX = juce::jlimit (1.0, maxZoomX(), zoomX);
            sx = juce::jlimit (0.0f, maxSx(), sx); sy = juce::jlimit (0.0f, maxSy(), sy);
            hbar.setBounds (kLabelW, getHeight() - kBar - 1, juce::jmax (10, getWidth() - kLabelW - kBar - 2), kBar);
            vbar.setBounds (getWidth() - kBar - 1, kRowsTop, kBar, juce::jmax (10, getHeight() - kRowsTop - kBar - 2));
            hbar.setVisible (maxSx() > 0.5f); vbar.setVisible (maxSy() > 0.5f);
            hbar.setRangeLimits (0.0, (double) (maxSx() + viewW()), juce::dontSendNotification); hbar.setCurrentRange ((double) sx, (double) viewW(), juce::dontSendNotification);
            vbar.setRangeLimits (0.0, (double) (maxSy() + viewH()), juce::dontSendNotification); vbar.setCurrentRange ((double) sy, (double) viewH(), juce::dontSendNotification);
            hbar.setSingleStepSize (40.0); vbar.setSingleStepSize ((double) rowH());
        }
        void resized() override { layout(); }
        void scrollBarMoved (juce::ScrollBar* bar, double start) override { (bar == &hbar ? sx : sy) = (float) start; layout(); repaint(); }
        /** Bars wider (by > 1) or narrower, the bar under x staying where it is (x < 0: the middle of what is shown). */
        void zoomBars (double by, int x)
        {
            if (owner.last <= 0) return;
            const float at = x >= kLabelW ? (float) (x - kLabelW) : 0.5f * viewW();
            const float bar = (at + sx) / cell();                             // (bars from the piece's start, as a fraction)
            zoomX = juce::jlimit (1.0, maxZoomX(), zoomX * by);
            sx = bar * cell() - at;
            layout(); repaint();
        }
        /** The takes' lines higher or lower, the take under y staying where it is (y < 0: the middle of what is shown). From 3 to 40 pixels. */
        void zoomTakes (double by, int y)
        {
            if (owner.rows.empty()) return;
            const float at = y >= kRowsTop ? (float) (y - kRowsTop) : 0.5f * juce::jmin (viewH(), (float) owner.rows.size() * rowH());
            const float row = (at + sy) / rowH();
            rowPx = juce::jlimit (3.0f, 40.0f, rowH() * (float) by); squeeze = false;
            sy = row * rowH() - at;
            layout(); repaint();
        }
        void fitEverything() { zoomX = 1.0; rowPx = 0.0f; squeeze = true; sx = sy = 0.0f; layout(); repaint(); }
        void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wh) override
        {
            const float d = std::abs (wh.deltaY) >= std::abs (wh.deltaX) ? wh.deltaY : wh.deltaX;
            if (d == 0.0f) return;
            if (e.mods.isCtrlDown() || e.mods.isCommandDown()) { zoomBars (d > 0 ? 1.25 : 1.0 / 1.25, e.x); return; }
            if (e.mods.isAltDown()) { zoomTakes (d > 0 ? 1.15 : 1.0 / 1.15, e.y); return; }
            const bool sideways = e.mods.isShiftDown() || std::abs (wh.deltaX) > std::abs (wh.deltaY) || maxSy() <= 0.5f;
            if (sideways) sx -= d * 240.0f; else sy -= d * 180.0f;
            layout(); repaint();
        }
        void mouseDown (const juce::MouseEvent&) override { dragSx = sx; dragSy = sy; }
        void mouseDrag (const juce::MouseEvent& e) override                  // (a drag moves the chart about; a click still goes to the bar)
        {
            if (e.mouseWasClicked() || (maxSx() <= 0.5f && maxSy() <= 0.5f)) return;
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
            sx = dragSx - (float) e.getDistanceFromDragStartX(); sy = dragSy - (float) e.getDistanceFromDragStartY();
            layout(); repaint();
        }
        float dragSx = 0.0f, dragSy = 0.0f;
        void paint (juce::Graphics& g) override
        {
            g.setColour (theme::field); theme::fillBox (g, getLocalBounds());
            g.setColour (theme::border); theme::drawBox (g, getLocalBounds());
            const int last = owner.last;
            if (last <= 0)
            {
                g.setColour (theme::dimText); g.setFont (juce::FontOptions (14.0f));
                g.drawText ("No bars entered yet", getLocalBounds(), juce::Justification::centred, false);
                return;
            }
            const float cw = cell(), rh = rowH();
            const float right = juce::jmin (xOf (last + 1), (float) kLabelW + viewW() + 1.0f);
            const float allY = 0.0f, bottom = (float) getHeight() - 1.0f - (hbar.isVisible() ? (float) kBar + 1.0f : 0.0f);
            const int b0 = barAt (kLabelW), b1 = juce::jlimit (b0, last, barAt (kLabelW + (int) viewW()) + 1);      // (3.89.0: the bars in view)
            const auto barsArea = juce::Rectangle<int> (kLabelW, 0, (int) viewW() + 2, getHeight());              // (scrolled bars never run under the takes' names)
            const auto rowsArea = juce::Rectangle<int> (0, kRowsTop, getWidth(), juce::jmax (1, (int) bottom - kRowsTop + 1));   // (nor scrolled takes over the bar numbers)
            {
                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (barsArea);
                // the bars lit up by the buttons: bands down through the takes
                for (int b = b0; b <= b1; ++b)
                {
                    const int n = owner.counts[(size_t) (b - 1)];
                    if (! owner.shows[(size_t) categoryOf (n)].getToggleState()) continue;
                    const auto band = juce::Rectangle<float> (xOf (b), (float) kRowsTop, cw, bottom - (float) kRowsTop);
                    g.setColour (colourFor (n).withAlpha (0.5f));
                    g.fillRect (band);
                    if (n == 0) drawNoTakeStripes (g, band, juce::Colours::white.withAlpha (0.22f), 9.0f);
                }
                // the ruler: bar numbers as the room allows, and a faint line at each numbered bar
                const int step = cw >= 28.0f ? 1 : cw >= 14.0f ? 2 : cw >= 6.0f ? 5 : cw >= 3.0f ? 10 : cw >= 1.5f ? 20 : 50;
                g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
                for (int b = b0; b <= b1; ++b)
                    if (b == 1 || b % step == 0)
                    {
                        const float x = xOf (b);
                        g.setColour (theme::border.withAlpha (0.5f)); g.drawVerticalLine ((int) x, (float) kRowsTop, bottom);
                        if (x + 26.0f > (float) kLabelW + viewW() + 2.0f || x + 2.0f < (float) kLabelW) continue;      // (a number that would be cut off at the right edge, or at the names, is left out)
                        g.setColour (theme::text.withAlpha (0.8f));
                        g.drawText (juce::String (b), juce::Rectangle<float> (x + 2.0f, (float) kAllH, 40.0f, (float) kRulerH), juce::Justification::centredLeft, false);
                    }
            }
            g.setColour (theme::border); g.drawVerticalLine ((int) right, (float) kAllH, bottom);
            g.setColour (theme::border.withAlpha (0.7f)); g.drawHorizontalLine (kAllH, (float) kLabelW, right);          // (under the ALL line)
            // the takes
            auto* w = owner.app.project.findTakeWindow (owner.windowId);
            const TakeGroup* cur = w != nullptr ? w->takeAt (w->playheadSeconds) : nullptr;
            const bool recording = owner.app.engine.isRecording();
            {
                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (rowsArea);
                for (size_t i = 0; i < owner.rows.size(); ++i)
                {
                    const auto& row = owner.rows[i];
                    const float y = (float) kRowsTop + (float) i * rh - sy;
                    if (y + rh < (float) kRowsTop || y > bottom) continue;           // (scrolled out of view)
                    const bool live = recording && row.id == owner.app.engine.currentTakeId();
                    g.setColour (theme::text.withAlpha (row.dud ? 0.45f : 0.9f));
                    g.setFont (juce::FontOptions (juce::jmin (12.5f, rh - 1.0f)));
                    g.drawText ("Take " + juce::String (row.number) + (row.dud ? " (dud)" : live ? " REC" : ""), juce::Rectangle<float> (4.0f, y, (float) kLabelW - 6.0f, rh),
                                juce::Justification::centredLeft, false);
                    if (row.in <= 0) continue;
                    juce::Graphics::ScopedSaveState bars (g);
                    g.reduceClipRegion (barsArea);
                    const auto r = juce::Rectangle<float> (xOf (row.in), y + 1.5f, (float) (row.out - row.in + 1) * cw, juce::jmax (2.0f, rh - 3.0f));
                    g.setColour (row.dud ? juce::Colour (0xff6b7480).withAlpha (0.55f) : juce::Colour (0xff2f74b5));       // (blue: the greens are the coverage colours since 3.11.0)
                    g.fillRoundedRectangle (r, juce::jmin (3.0f, r.getHeight() * 0.3f));
                    if (r.getWidth() > 60.0f && rh >= 12.0f)
                    {
                        // (3.89.0: the words stay in view when the line's start is scrolled off to the left)
                        const auto words = r.withLeft (juce::jmax (r.getX(), (float) kLabelW)).reduced (4.0f, 0.0f);
                        g.setColour (juce::Colours::white.withAlpha (row.dud ? 0.6f : 0.95f)); g.setFont (juce::FontOptions (juce::jmin (11.0f, rh - 3.0f), juce::Font::bold));
                        if (words.getWidth() > 50.0f) g.drawText (barsLabel (row.in, row.out), words, juce::Justification::centredLeft, false);
                    }
                    if (live) { g.setColour (juce::Colour (0xffff5555)); g.drawRoundedRectangle (r, 3.0f, 1.5f); }
                    else if (cur != nullptr && cur->id == row.id) { g.setColour (theme::playhead); g.drawRoundedRectangle (r.expanded (0.5f), 3.0f, 1.5f); }
                }
            }
            // ALL: how many takes have each bar, in the coverage colours (crimson none, bright red one, red-orange two, yellow three, green four and more)
            g.setColour (theme::text.withAlpha (0.9f)); g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            g.drawText ("ALL", juce::Rectangle<float> (4.0f, allY, (float) kLabelW - 6.0f, (float) kAllH), juce::Justification::centredLeft, false);
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (barsArea);
            for (int b = b0; b <= b1; ++b)
            {
                const int c = owner.counts[(size_t) (b - 1)];
                const auto r = juce::Rectangle<float> (xOf (b), allY + 3.0f, cw, (float) kAllH - 6.0f);
                g.setColour (colourFor (c));
                g.fillRect (r.reduced (cw > 4.0f ? 0.5f : 0.0f, 0.0f));
            }
            for (int b = b0; b <= b1;)                                      // (the no-take bars: the pinstripe, run by run so it joins up)
            {
                if (owner.counts[(size_t) (b - 1)] > 0) { ++b; continue; }
                int e = b; while (e + 1 <= b1 && owner.counts[(size_t) e] == 0) ++e;
                drawNoTakeStripes (g, juce::Rectangle<float> (xOf (b), allY + 3.0f, (float) (e - b + 1) * cw, (float) kAllH - 6.0f));
                b = e + 1;
            }
        }
        void mouseMove (const juce::MouseEvent& e) override
        {
            const int bar = barAt (e.x);
            if (bar <= 0 || e.x < kLabelW) { setTooltip ({}); return; }
            const int c = owner.counts[(size_t) (bar - 1)];
            juce::String t = "Bar " + juce::String (bar) + ": " + (c == 0 ? juce::String ("no take") : c == 1 ? juce::String ("one take") : juce::String (c) + " takes");
            for (auto& rn : owner.runs) if (bar >= rn.from && bar <= rn.to) { t = coverage::describe (rn); break; }
            setTooltip (t + "\nClick: go there in the take window. Ctrl + wheel: wider or narrower bars. Alt + wheel: higher or lower lines. Wheel or drag: move about.");
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            setMouseCursor (juce::MouseCursor::NormalCursor);
            if (! e.mouseWasClicked() || e.x < kLabelW) return;
            const int bar = barAt (e.x);
            if (bar <= 0 || ! owner.onGoTo) return;
            const int row = rowAt (e.y);
            juce::Uuid take;
            if (row >= 0 && barsContain (owner.rows[(size_t) row].in, owner.rows[(size_t) row].out, bar)) take = owner.rows[(size_t) row].id;
            owner.onGoTo (bar, take);
        }
        TakeChartComponent& owner;
    };

    // the list
    int getNumRows() override { return (int) shown.size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (! juce::isPositiveAndBelow (row, (int) shown.size())) return;
        const auto& rn = shown[(size_t) row];
        if (selected) g.fillAll (theme::accent.withAlpha (0.25f));
        g.setColour (colourFor (rn.count()));
        g.fillRoundedRectangle (6.0f, 4.0f, 12.0f, (float) h - 8.0f, 2.0f);
        if (rn.count() == 0) drawNoTakeStripes (g, { 6.0f, 4.0f, 12.0f, (float) h - 8.0f }, juce::Colours::white.withAlpha (0.6f), 4.0f, 0.7f);
        g.setColour (theme::text); g.setFont (juce::FontOptions (13.0f));
        g.drawText (coverage::describe (rn), juce::Rectangle<int> (26, 0, w - 30, h), juce::Justification::centredLeft, true);
    }
    void listBoxItemClicked (int row, const juce::MouseEvent&) override
    {
        if (! juce::isPositiveAndBelow (row, (int) shown.size()) || ! onGoTo) return;
        const auto& rn = shown[(size_t) row];
        juce::Uuid take;
        if (rn.count() == 1) for (auto& r : rows) if (r.number == rn.takes.front() && ! r.dud) { take = r.id; break; }
        onGoTo (rn.from, take);
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override { if (! barsBox.hasKeyboardFocus (true)) showBarsBox(); refresh(); }
    void timerCallback() override { if (app.engine.isRecording()) view.repaint(); }
    void showBarsBox()
    {
        const auto* w = app.project.findTakeWindow (windowId);
        barsBox.setText (w != nullptr && w->pieceBars > 0 ? juce::String (w->pieceBars) : juce::String(), juce::dontSendNotification);
    }
    void applyBars()
    {
        auto* w = app.project.findTakeWindow (windowId);
        if (w == nullptr) return;
        const int n = juce::jlimit (0, 99999, barsBox.getText().getIntValue());
        if (n == w->pieceBars) return;
        w->pieceBars = n;
        app.project.changed();                                             // (the take window's strip follows; saved with the window; an undo step)
    }

    AppContext& app;
    juce::Uuid windowId;
    juce::Label barsCaption, summary;
    ClickToTypeBox barsBox;
    std::array<CoverageButton, 5> shows;
    juce::TextButton closeButton { "Close" }, barsOut, barsIn, takesOut, takesIn, fitAll;
    View view;
    juce::ComponentBoundsConstrainer limits;
    juce::ResizableCornerComponent corner;
    juce::ListBox list;
    std::vector<Row> rows;
    std::vector<coverage::Run> runs, shown;
    std::vector<int> counts;
    juce::StringArray noBars;
    int last = 0;
};
} // namespace td
