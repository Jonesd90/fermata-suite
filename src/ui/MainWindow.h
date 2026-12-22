#pragma once
#include "AppContext.h"
#include "StageMixer.h"
#include "DeskLook.h"
#include "SurfacePanel.h"
#include "StatusLines.h"

namespace td
{
class InputRow;
class OutputRow;

/** The Fermata mark and name, in one line at the left of the main window's top row. */
class LogoBadge : public juce::Component
{
public:
    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat();
        drawFermataLogo (g, b.removeFromLeft (b.getHeight() * 1.3f).reduced (1.0f, b.getHeight() * 0.12f), desk::pal().cream, desk::pal().cyan);
        g.setColour (desk::pal().cream);
        g.setFont (juce::Font (juce::FontOptions (theme::wordmarkFontName(), juce::jmin (24.0f, b.getHeight() * 0.72f), juce::Font::bold)));
        g.drawText ("fermata", b.toNearestInt().withTrimmedLeft (5), juce::Justification::centredLeft, false);
    }
};

/** A thin bar you drag to resize the two areas next to it. */
class Divider : public juce::Component
{
public:
    explicit Divider (bool isVertical) : vertical (isVertical) { setMouseCursor (vertical ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor); }
    std::function<void (juce::Point<int>)> onMove;      // pointer position in the parent's coordinates
    void mouseDrag (const juce::MouseEvent& e) override { if (onMove && getParentComponent() != nullptr) onMove (e.getEventRelativeTo (getParentComponent()).getPosition()); }
    void paint (juce::Graphics& g) override
    {
        g.setColour (juce::Colours::white.withAlpha (isMouseOver() ? 0.45f : 0.22f));
        auto b = getLocalBounds().toFloat();
        if (vertical) g.fillRoundedRectangle (b.withSizeKeepingCentre (3.0f, juce::jmin (60.0f, b.getHeight())), 1.5f);
        else          g.fillRoundedRectangle (b.withSizeKeepingCentre (juce::jmin (60.0f, b.getWidth()), 3.0f), 1.5f);
    }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
private:
    bool vertical;
};

/** Minimised windows: each one is a title bar along the bottom of the main window; a click brings the window back. */
class DockBar : public juce::Component, private juce::ChangeListener, private juce::Timer
{
public:
    DockBar() { DockHub::get().changes.addChangeListener (this); startTimerHz (4); }
    ~DockBar() override { DockHub::get().changes.removeChangeListener (this); }
    std::function<void()> onChange;
    void resized() override
    {
        auto r = getLocalBounds().reduced (0, 2);
        const int w = juce::jlimit (120, 260, wins.empty() ? 200 : r.getWidth() / (int) wins.size() - 4);
        for (auto* b : buttons) b->setBounds (r.removeFromLeft (w).reduced (1, 0)), r.removeFromLeft (3);
    }
    void paint (juce::Graphics&) override {}                         // it sits on the wooden rail
private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override { rebuild(); }
    void timerCallback() override { for (size_t i = 0; i < wins.size() && (int) i < buttons.size(); ++i) if (wins[i] != nullptr) buttons[(int) i]->setButtonText (wins[i]->getName()); }
    void rebuild()
    {
        buttons.clear();
        wins.clear();
        for (auto* w : DockHub::get().windows())
        {
            wins.push_back (juce::Component::SafePointer<juce::DocumentWindow> (w));
            auto* b = buttons.add (new juce::TextButton (w->getName()));
            b->setTooltip ("Minimised: click to bring this window back");
            b->setColour (juce::TextButton::buttonColourId, juce::Colour (0xffefe4c8));
            b->setColour (juce::TextButton::textColourOffId, juce::Colour (0xff2a2418));
            b->setWantsKeyboardFocus (false);
            juce::Component::SafePointer<juce::DocumentWindow> sp (w);
            b->onClick = [sp] { if (sp != nullptr) DockHub::get().show (sp.getComponent()); };
            addAndMakeVisible (b);
        }
        resized();
        if (onChange) onChange();
    }
    juce::OwnedArray<juce::TextButton> buttons;
    std::vector<juce::Component::SafePointer<juce::DocumentWindow>> wins;
};

/** How big the writing in the menu bar is: the bar always stays on one line, so on a narrow screen the writing and the space round it get smaller. */
struct MenuStyle { float font = 14.0f; int pad = 14; };
inline MenuStyle& menuStyle() { static MenuStyle s; return s; }
inline int menuTextW (const juce::String& t, float size, bool bold)
{
    juce::GlyphArrangement ga;
    ga.addLineOfText (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain), t, 0.0f, 0.0f);
    return (int) std::ceil (ga.getBoundingBox (0, -1, true).getWidth());
}

/** The menu bar of the main window lives in its own borderless window that always stays on top of the other Fermata windows (not other programs), laid exactly over the
    top strip of the main window and following it when it moves. Only this strip floats: the rest of the main window behaves as a normal window. */
class MenuBarStrip : public juce::Component
{
public:
    MenuBarStrip()
    {
        setOpaque (true);
        addToDesktop (juce::ComponentPeer::windowIsTemporary);          // no title bar, no taskbar button. It is OWNED by the main window (see MainComponent::syncMenuStrip): above it and the other Fermata windows, but not above other programs
        place::partOfMain (*this);                                       // (3.64.0: a click here counts as a click in the main window - WindowPlace.h)
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (desk::pal().menu);
        g.setColour (desk::pal().menuEdge); g.fillRect (0, getHeight() - 1, getWidth(), 1);
        g.setColour (desk::pal().menuEdge.brighter (0.35f));
        for (int x : separators) g.fillRect (x, 7, 1, getHeight() - 14);       // thin lines between the entries
    }
    std::vector<int> separators;
};

/** The main window: transport, the Driver Inputs (live meters, name, preamp controls), ARM and monitoring for each input, and the menus that open the other windows. */
/** One entry of the menu bar along the top of the main window: flat text that lights up under the mouse (and stays lit when it is a switch that is on). */
class MenuBarButton : public juce::TextButton
{
public:
    using juce::TextButton::TextButton;
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto b = getLocalBounds().toFloat().reduced (1.0f, 4.0f);
        if (getToggleState())  { g.setColour (findColour (buttonOnColourId)); g.fillRoundedRectangle (b, 3.0f); }
        else if (down)         { g.setColour (theme::accent.withAlpha (0.55f)); g.fillRoundedRectangle (b, 3.0f); }
        else if (over)         { g.setColour (desk::pal().menuEdge.brighter (0.25f)); g.fillRoundedRectangle (b, 3.0f); }
        g.setColour (juce::Colour (0xffeef2f6));
        g.setFont (juce::FontOptions (menuStyle().font, getToggleState() ? juce::Font::bold : juce::Font::plain));
        g.drawText (getButtonText(), getLocalBounds(), juce::Justification::centred, false);
    }
    /** The width this entry needs for the given text (at the menu bar's present size). */
    static int widthFor (const juce::String& text) { return menuTextW (text, menuStyle().font, true) + 2 * menuStyle().pad; }
};

/** One of the status squares at the right end of the menu bar: a small labelled box that is dark when its state is off and lit in its own colour when on. */
class StatusFlag : public juce::Component, public juce::SettableTooltipClient
{
public:
    StatusFlag (juce::String text, juce::Colour colour, juce::String tip) : label (std::move (text)), lit (colour) { setTooltip (tip); setInterceptsMouseClicks (true, false); }
    void set (bool on) { if (on != isOn) { isOn = on; repaint(); } }
    std::function<void()> onClick;                                  // the square is also a button
    void mouseDown (const juce::MouseEvent&) override { if (onClick) onClick(); }
    juce::MouseCursor getMouseCursor() override { return onClick ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor; }
    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (1.0f, 4.0f);
        if (isOn)
        {
            g.setColour (lit); g.fillRoundedRectangle (b, 4.0f);
            g.setColour (lit.getPerceivedBrightness() > 0.6f ? juce::Colours::black : juce::Colours::white);
        }
        else
        {
            g.setColour (theme::field); g.fillRoundedRectangle (b, 4.0f);
            g.setColour (theme::border); g.drawRoundedRectangle (b.reduced (0.5f), 4.0f, 1.0f);
            g.setColour (theme::dimText.withAlpha (0.6f));
        }
        g.setFont (juce::FontOptions (menuStyle().font - 1.0f, juce::Font::bold));
        g.drawText (label, getLocalBounds(), juce::Justification::centred, false);
    }
    virtual int wantedWidth() const { return label.length() <= 1 ? 0 : menuTextW (label, menuStyle().font - 1.0f, true) + juce::jmax (10, menuStyle().pad + 4); }
private:
    juce::String label; juce::Colour lit; bool isOn = false;
};

/** 3.18.0: the Rec | Pre button, where the Pre-Rec square was: one rectangle in two halves.
    Rec (left): Rec mode - recording / tracking, the computer kept for the recording (no take matching, heavy work asks first); Record needs it.
    Lit: the left half red, and the right half's outline red too. Always off when Fermata starts.
    Pre (right): the take starts a few seconds before Record was pressed (what Pre-Rec did). Lit: green. Right-click: its length (1 to 10 s). */
class RecPreFlag : public StatusFlag
{
public:
    RecPreFlag() : StatusFlag ("Rec|Pre", juce::Colour (0xffe53935), {}) {}
    void setState (bool rec, bool pre, int preSecs)
    {
        if (rec != recOn || pre != preOn || preSecs != secs) { recOn = rec; preOn = pre; secs = preSecs; repaint(); }
    }
    std::function<void()> onRec, onPre, onPreMenu;
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { if (onPreMenu) onPreMenu(); return; }
        if (e.x >= getWidth() / 2) { if (onPre) onPre(); }
        else if (onRec) onRec();
    }
    juce::MouseCursor getMouseCursor() override { return juce::MouseCursor::PointingHandCursor; }
    juce::String getTooltip() override
    {
        if (getMouseXYRelative().x >= getWidth() / 2)
            return "Pre (green when on): the inputs are kept for the last " + juce::String (secs) + " seconds all the time, so a take starts " + juce::String (secs)
                 + " seconds BEFORE you press Record - a start is never missed. Works with or without Rec. Click to switch it on or off; right-click to change how many seconds (1 to 10).";
        return "Rec (red when on): Rec mode, for recording / tracking. Fermata keeps the computer for the recording: the take matching is held, and heavy work "
               "(a bounce, an export, a process window, a plug-in scan) asks first. Record needs it. Off every time Fermata starts. Click to switch it on or off.";
    }
    int wantedWidth() const override { return 2 * (menuTextW ("Rec", menuStyle().font - 1.0f, true) + juce::jmax (12, menuStyle().pad + 6)); }
    void paint (juce::Graphics& g) override
    {
        const auto red = juce::Colour (0xffe53935), green = juce::Colour (0xff2e9e4f);
        auto b = getLocalBounds().toFloat().reduced (1.0f, 4.0f);
        const float mid = (float) (getWidth() / 2);
        const auto leftHalf = juce::Rectangle<float> (b.getX(), b.getY(), mid - b.getX(), b.getHeight());
        const auto rightHalf = juce::Rectangle<float> (mid, b.getY(), b.getRight() - mid, b.getHeight());
        g.setColour (theme::field); g.fillRoundedRectangle (b, 4.0f);
        auto fillHalf = [&] (juce::Rectangle<float> half, juce::Colour c)
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (half.toNearestInt());
            g.setColour (c); g.fillRoundedRectangle (b, 4.0f);
        };
        if (recOn) fillHalf (leftHalf, red);
        if (preOn) fillHalf (rightHalf, green);
        g.setColour (theme::border); g.drawRoundedRectangle (b.reduced (0.5f), 4.0f, 1.0f);
        if (recOn)                                        // the right half's outline goes red with Rec
        {
            juce::Graphics::ScopedSaveState s (g);
            g.reduceClipRegion (rightHalf.expanded (0.0f, 2.0f).toNearestInt());
            g.setColour (red); g.drawRoundedRectangle (b.reduced (1.0f), 4.0f, 2.0f);
        }
        g.setColour (recOn ? red : theme::border); g.fillRect (mid - 0.5f, b.getY(), 1.0f, b.getHeight());     // (the line between the halves)
        g.setFont (juce::FontOptions (menuStyle().font - 1.0f, juce::Font::bold));
        g.setColour (recOn ? juce::Colours::white : theme::dimText.withAlpha (0.6f));
        g.drawText ("Rec", leftHalf, juce::Justification::centred, false);
        g.setColour (preOn ? juce::Colours::white : theme::dimText.withAlpha (0.6f));
        g.drawText ("Pre", rightHalf, juce::Justification::centred, false);
    }
private:
    bool recOn = false, preOn = false;
    int secs = 5;
};


/** The small light just after Take Window, Edit Window and Mixer in the menu bar: green = a window of that kind is the one you are working in, orange = one is
    open, red = open but minimised, unlit = none is open. Click it to bring back the one you used last. */
class WindowLamp : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit WindowLamp (const juce::String& tip) { setTooltip (tip); }
    void set (int s) { if (s != state) { state = s; repaint(); } }        // 0 none open, 1 open, 2 in use, 3 minimised
    std::function<void()> onClick;
    void mouseDown (const juce::MouseEvent&) override { if (onClick) onClick(); }
    juce::MouseCursor getMouseCursor() override { return juce::MouseCursor::PointingHandCursor; }
    void paint (juce::Graphics& g) override
    {
        const float d = 9.0f;
        auto c = juce::Rectangle<float> (d, d).withCentre (getLocalBounds().toFloat().getCentre());
        const juce::Colour col (state == 2 ? 0xff35e07a : state == 1 ? 0xffff9a2e : state == 3 ? 0xffe5484d : 0xff2a3644);
        if (state != 0) { g.setColour (col.withAlpha (0.3f)); g.fillEllipse (c.expanded (2.5f)); }
        g.setColour (col); g.fillEllipse (c);
        g.setColour (juce::Colours::black.withAlpha (0.55f)); g.drawEllipse (c, 1.0f);
    }
private:
    int state = 0;
};

/** One of the small black displays in the main window's top row (project, rate, depth, disk free), with its caption to the left. */
class InfoBox : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit InfoBox (juce::String cap = {}) : caption (std::move (cap)) { setInterceptsMouseClicks (false, false); }
    void setText (const juce::String& t, juce::Colour c = {}) { if (t != text || c != colour) { if (t != text) textW = -1; text = t; colour = c; repaint(); } }
    void setFontHeight (float h) { fontH = h; textW = -1; repaint(); }
    int wantedWidth() const { return captionWidth() + textWidth() + 16; }
    void paint (juce::Graphics& g) override
    {
        const auto& p = desk::pal();
        auto r = getLocalBounds();
        if (caption.isNotEmpty())
        {
            g.setColour (p.cream); g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText (caption, r.removeFromLeft (captionWidth()), juce::Justification::centredLeft, false);
        }
        g.setColour (p.disp); theme::fillBox (g, r);                 // (3.73.0: rounded)
        g.setColour (p.dispEdge); theme::drawBox (g, r);
        g.setColour (colour.isTransparent() ? p.cyan : colour);
        g.setFont (font());
        g.drawFittedText (text, r.reduced (8, 0), juce::Justification::centredLeft, 1, 0.75f);
    }
private:
    juce::Font font() const { return juce::Font (theme::figureFont (fontH)); }
    // 4.2.32 (the whole-program check, measured: a third of what the idle program did). The main window asks every box for its width thirty times
    // a second, before and after giving it its text, to see whether the menu bar must be laid out again - and each asking measured the caption and
    // the text afresh, which means shaping them. The widths are now measured when the text or the font is another one (the font is another one
    // after a change of UI style), and remembered in between: the same figures, a few hundred text measurements a second fewer.
    int captionWidth() const
    {
        if (caption.isEmpty()) return 0;
        const juce::Font f (juce::FontOptions (11.0f, juce::Font::bold));
        if (capW < 0 || f != capFont) { capFont = f; capW = juce::roundToInt (juce::GlyphArrangement::getStringWidth (f, caption)) + 8; }
        return capW;
    }
    int textWidth() const
    {
        const auto f = font();
        if (textW < 0 || f != textFont) { textFont = f; textW = juce::roundToInt (juce::GlyphArrangement::getStringWidth (f, text)); }
        return textW;
    }
    juce::String caption, text;
    juce::Colour colour;
    float fontH = 13.0f;
    mutable int capW = -1, textW = -1;
    mutable juce::Font capFont { juce::FontOptions() }, textFont { juce::FontOptions() };
};

/** 3.18.0: the MATCHING box in the top row (what the take matching is doing); a click opens its panel. */
class MatchBox : public InfoBox
{
public:
    MatchBox() : InfoBox ("MATCHING") { setInterceptsMouseClicks (true, false); }
    std::function<void()> onClick;
    void mouseDown (const juce::MouseEvent&) override { if (onClick) onClick(); }
    juce::MouseCursor getMouseCursor() override { return juce::MouseCursor::PointingHandCursor; }
};

/** A lamp with a label in the menu bar: red when nothing is happening, green when LTC is arriving / being sent, with the frame rate beside it. Click for its menu. */
class LtcLamp : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit LtcLamp (juce::String name, juce::String tip) : title (std::move (name)), baseTip (std::move (tip)) { setTooltip (baseTip); setInterceptsMouseClicks (true, false); }
    void set (bool on, const juce::String& rateText)
    {
        if (on != isOn || rateText != rate)
        {
            isOn = on; rate = rateText; repaint();
            setTooltip (baseTip + "\n\nNow: " + (isOn ? rate : juce::String ("no signal")));      // (the lamp itself only shows the light and its name)
        }
    }
    std::function<void()> onClick;
    void mouseDown (const juce::MouseEvent&) override { if (onClick) onClick(); }
    juce::MouseCursor getMouseCursor() override { return juce::MouseCursor::PointingHandCursor; }
    void paint (juce::Graphics& g) override
    {
        auto b = getLocalBounds().toFloat().reduced (1.0f, 4.0f);
        g.setColour (theme::field); g.fillRoundedRectangle (b, 4.0f);
        g.setColour (theme::border); g.drawRoundedRectangle (b.reduced (0.5f), 4.0f, 1.0f);
        const auto lamp = isOn ? juce::Colour (0xff2ecc40) : juce::Colour (0xffe53935);
        const float d = 11.0f;
        auto c = juce::Rectangle<float> (d, d).withCentre ({ b.getX() + 12.0f, b.getCentreY() });
        if (isOn) { g.setColour (lamp.withAlpha (0.30f)); g.fillEllipse (c.expanded (3.0f)); }
        g.setColour (lamp); g.fillEllipse (c);
        g.setColour (juce::Colours::black.withAlpha (0.45f)); g.drawEllipse (c, 1.0f);
        const float fs = menuStyle().font - 1.5f;
        g.setColour (juce::Colour (0xffeef2f6)); g.setFont (juce::FontOptions (fs, juce::Font::bold));
        g.drawText (title, getLocalBounds().withTrimmedLeft (24).reduced (2, 0), juce::Justification::centredLeft, false);
    }
    int wantedWidth() const { return 24 + menuTextW (title, menuStyle().font - 1.5f, true) + 10; }
private:
    juce::String title, baseTip, rate; bool isOn = false;
};

class MainComponent : public juce::Component, private juce::ChangeListener, private juce::Timer, private PeakListener, private juce::ComponentListener
{
public:
    explicit MainComponent (AppContext&);
    ~MainComponent() override;
    void resized() override;
    void paint (juce::Graphics&) override;
    /** Width the menu bar needs to show every entry on one line. */
    int menuBarWidth() const;
    /** The height the main window needs to show everything at full size. */
    int fullHeight() const;
    /** How wide the driver line (status) is with this text: the stage speaker boxes have the room to the right of it. */
    int statusWidthFor (const juce::String& t) const
    {
        // (4.2.32: measured when the text or the font is another one, not thirty times a second - see InfoBox::textWidth)
        const auto f = statusLabel.getFont();
        if (statusMeasuredW >= 0 && t == statusMeasured && f == statusMeasuredFont) return statusMeasuredW;
        int w = 0;                                                       // (two lines: the wider one; a long notice wraps onto the second)
        for (auto& l : juce::StringArray::fromLines (t)) w = juce::jmax (w, juce::GlyphArrangement::getStringWidthInt (f, l));
        statusMeasured = t; statusMeasuredFont = f;
        return statusMeasuredW = juce::jlimit (60, 620, w + 10);         // (4.1.0: 620, was 520 - the Manuscript UI's lines are wider; the stage boxes keep their room: see resized)
    }
    mutable juce::String statusMeasured; mutable juce::Font statusMeasuredFont { juce::FontOptions() }; mutable int statusMeasuredW = -1;
    int statusWidth() const { return statusWidthFor (statusLabel.getText()); }
    int lastStatusTextW = -1;
    /** Where the bottom edge of the menu bar is on the screen: the Display Organiser keeps everything else below it. */
    int menuBarBottomOnScreen() const;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void parentHierarchyChanged() override;
    void componentMovedOrResized (juce::Component&, bool, bool) override { syncMenuStrip(); }
    void syncMenuStrip();                       // lays the floating menu bar exactly over the top strip of this window
    juce::Component::SafePointer<juce::Component> watchedTop;
    void timerCallback() override;
    void peaksUpdated() override;
    void rebuildRows();
    void startStereoPick (int leftInput);                  // 3.60.0: the next click on another input strip makes it the right channel
    std::unique_ptr<juce::Component> stereoPick;
    void showProjectMenu();
    void showTakesMenu();
    void importWindowFileDialog (bool isEdit);
    void relinkAudioDialog (bool isEdit, const juce::Uuid& openAfter);
    void showMixersMenu();
    void rebuildAuditionBar();
    void showEditsMenu();
    void newProjectDialog();
    void closeProjectDialog();
    void openProjectDialog();
    void showStartPanel();
    std::unique_ptr<juce::Component> startPanel;           // the "where do you want to save your project?" screen, until a project is chosen
    ClickAwayEndsTyping clickAway { *this };               // a click outside an input / output name box ends the typing in it

    AppContext& app;
    MenuBarButton projectButton { "Project" }, preampsButton { "Preamps" }, designButton { "Project Designer" },      // (3.76.0: Audio settings is in the Project menu)
                  mainWinButton { "Main Window" },             // 4.1.0: every other window to the rail along the bottom (again: they come back); lit while they are there
                  takesButton { "Take Window" }, editsButton { "Edit Window" }, mixersButton { "Mixer" }, bridgeButton { "Meter bridge" }, mediaButton { "Media" }, masteringButton { "Mastering" },
                  takeDisplayButton { "Take Display" }, organiserButton { "Display Organiser" }, pitchPipeButton { "Pitch pipe" }, clickButton { "Click" },
                  exportsButton { "Exports" },                 // 3.76.0: what was the Mastering window; Mastering is the spectrogram window (SpecEditWindow.h)
                  helpButton { "Help" };
    int menuBarH = 34;
    std::unique_ptr<MenuBarStrip> menuStrip;                  // declared after the buttons: it goes first when this window is destroyed
    std::vector<MenuBarButton*> menuItems() { return { &projectButton, &preampsButton, &designButton, &mainWinButton, &takesButton, &editsButton, &mixersButton, &bridgeButton, &takeDisplayButton, &organiserButton, &pitchPipeButton, &clickButton, &mediaButton, &masteringButton, &exportsButton, &helpButton }; }
    LogoBadge logo;
    static constexpr int kTakeBoxW = 36;                       // the take counter at the left of the menu bar
    void layoutMenuBar();                                      // everything in the bar on one line, as large as the width allows
    NextTakeBox takeBox;
    // always-visible status squares at the right end of the menu bar (they replaced the coloured borders)
    LtcLamp ltcInLamp { "LTC IN", "LTC in: red = no timecode arriving, green = LTC is arriving (with its frame rate). Click to choose the audio input it comes in on (a Hapi TC input routed in Aneman arrives as an ordinary input channel), or the MIDI port it comes in on as MIDI timecode (the Hapi's LTC_in through rtpMIDI). It is recorded with every take on the track named LTC." },
            ltcOutLamp { "LTC OUT", "LTC out: green = Fermata is sending LTC. Click to choose the output channel (route it in Aneman to the Hapi TC output) and/or a MIDI port to send it on as MIDI timecode (the Hapi's LTC_out through rtpMIDI), the frame rate and the start time." };
    void showLtcInMenu();
    void typeMtcOffset();                       // (3.67.0: the offset of MIDI timecode coming in, typed ...
    void measureMtcOffset (int inputChannel);   //  ... or measured against the same timecode as LTC on an audio input)
    int ltcPortRetry = 0;                       // (3.56.0: counts lamp updates between tries at opening a MIDI timecode port that is not there)
    void showLtcOutMenu();
    RecPreFlag flagPre;                                       // 3.18.0: the Rec | Pre button (it was the Pre-Rec square)
    StatusFlag flagCr  { "Talkback", juce::Colour (0xffa83cff), "Talkback (purple): the talkback mic is OPEN - you are talking to the talkback speakers. Click it (or press numpad +) to open or close the mic (it stays as you leave it)." },
               flagPb  { "Playback", juce::Colour (0xffffd21f), "Playback (yellow): recorded material only is being played to the talkback output. Click it (or press numpad -) to switch it on or off." };
    // little squares to the right of Take Window / Edit Window / Mixer: bring back the one you used last (lit while that kind of window is the one you are working in)
    WindowLamp flagT { "Take windows - green: the one you are working in, orange: open, red: minimised, unlit: none open. Click to bring back the take window you used last (it opens if it was closed)." },
               flagE { "Edit windows - green: the one you are working in, orange: open, red: minimised, unlit: none open. Click to bring back the edit window you used last (it opens if it was closed)." },
               flagM { "Mixers - green: the one you are working in, orange: open, red: minimised, unlit: none open. Click to bring back the mixer you used last (it opens if it was closed)." };
    WindowLamp* flagFor (const juce::Component* b) { return b == &takesButton ? &flagT : b == &editsButton ? &flagE : b == &mixersButton ? &flagM : nullptr; }
    InfoBox projectBox, rateBox { "RATE" }, depthBox { "DEPTH" }, diskBox { "DISK FREE" };
    MatchBox matchBox;                                         // 3.18.0: what the take matching is doing (a click opens its panel)
    int matchTick = 0;                                         // (the box is brought up to date twice a second)
    /** The control surface (Avid S1): which mixer it controls, and a lamp (lit while it is connected) that opens the Mixer controller window. */
    struct CaptionLabel : public juce::Component
    {
        explicit CaptionLabel (juce::String t) : text (std::move (t)) { setInterceptsMouseClicks (false, false); }
        void paint (juce::Graphics& g) override { g.setColour (desk::pal().cream); g.setFont (juce::FontOptions (11.0f, juce::Font::bold)); g.drawText (text, getLocalBounds(), juce::Justification::centredLeft, false); }
        int wantedWidth() const { return juce::roundToInt (juce::GlyphArrangement::getStringWidth (juce::Font (juce::FontOptions (11.0f, juce::Font::bold)), text)) + 8; }
        juce::String text;
    } controllerCaption { "CONTROLLER" };
    SurfaceTargetBox controllerBox;
    LtcLamp controllerLamp { "S1", "The control surface (Avid S1 / Mackie Control): green = connected on its MIDI ports. Click to set it up: the ports, which mixer it controls, what its keys do, and a MIDI monitor." };
    /** 3.70.0: resets the headroom held on every input strip (each strip's own display resets that input). */
    desk::DeskKey resetPeaksKey { "RESET PEAKS", desk::Ic::None, 3.0f };
    static constexpr int kResetPeaksW = 92;
    int controllerRowWidth() const { return diskBox.wantedWidth() + 12 + controllerCaption.wantedWidth() + 190 + 6 + controllerLamp.wantedWidth() + 12 + kResetPeaksW; }
    int headerLineY = -1;                              // the line under the top row
    juce::uint32 lastDiskCheck = 0;
    int lastDiskW = 0;
    juce::String diskAlarm;                    // while recording: "DISK NEARLY FULL ..." when the drive has only minutes left
    bool problemNoticed = false;               // the notice about a file that stopped taking data was shown for this recording
    DockBar dock;
    juce::Label projectName, timeLabel, recStatus, inputsCaption, outputsCaption;
    StatusLines statusLabel;                                         // 4.1.0: the driver lines - two lines that always fit; click for everything (StatusLines.h)
    juce::StringArray statusNow;                                     // (4.1.0: the warnings and states put in front of the driver line, for its details panel)
    /** 4.1.0: what the driver lines' panel shows - everything in full. */
    juce::String statusDetails() const;
    // Driver inputs (left) and outputs (right) are always shown; the divider between them can be dragged
    juce::Viewport inputsViewport, outputsViewport;
    juce::Component inputsHolder, outputsHolder;
    juce::OwnedArray<InputRow> inputRows;
    juce::OwnedArray<OutputRow> outputRows;
    desk::PictureBadge auditionIcon { desk::Ic::Phones };
    static constexpr int kCheekW = wood::kCheekW, kRailFull = 44, kRailCompact = 30;   // the wooden side panels and the wooden rail along the bottom
    int railH = kRailFull;                             // thinner when the screen is short (see resized)
    float squeeze = 0.0f;                              // how much the input strips are shrunk to fit the height (0 = not at all)
    int laidOutStageW = -2;                            // the stage speaker panel's width at the last layout (-1 = not shown): a change means a new layout
    std::vector<int> headerSeps;                       // x of the thin lines between the parts of the top row
    juce::Rectangle<int> headerLine;                   // the one line of the top row
    void pickColour (int index);
    void pickStyle (int style);                                     // Project > UI style
    void chooseBackupFolder();                         // Project > Second recording drive                       // the colour of the desk (chosen in the Project menu)
    StageSpeakerPanel stagePanel { app };
    juce::OwnedArray<juce::TextButton> auditionButtons;
    juce::Label auditionCaption;
    std::unique_ptr<juce::FileChooser> chooser;
};
} // namespace td
