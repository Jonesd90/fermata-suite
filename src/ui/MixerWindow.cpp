#include "MixerWindow.h"
#include "MixChangesPanel.h"
#include "ColourPicker.h"
#include "PluginManager.h"
#include "ValueEntry.h"
#include "LowCutPanel.h"
#include "SurroundUi.h"
#include "ImmersiveUi.h"
#include "EditWindow.h"
#include "TakeWindow.h"
#include "../core/StripOrder.h"

namespace td
{
namespace
{
constexpr int kStripW = 90;                                        // the usual strip width (level 3 of the six below)
/** The width of the mixer strips: six steps, chosen with - / + in the METERS strip (shared by all the mixers, remembered on this computer). */
constexpr int kStripWidths[] = { 66, 74, 82, 90, 104, 118 };
int& stripWidthLevel() { static int level = 3; return level; }
int& stripWidthGen()   { static int gen = 0; return gen; }        // goes up when the width changes, so every open mixer lays itself out again
int stripWidth() { return kStripWidths[juce::jlimit (0, 5, stripWidthLevel())]; }
constexpr int kBandH = 16, kPlateH = 26, kInputRowH = 19, kSlotH = 16, kSendCellH = 50, kPanRowH = 30, kMSH = 24, kFaderH = 280, kFaderMin = 110, kOutRowH = 20, kSecH = 11, kLatH = 13;
constexpr int kLcRowH = 18;      // the LC and polarity keys' row (audio tracks and Int Buses), between the inputs and the inserts
constexpr int kDividerH = 9;     // 3.26.0: the line above the pans, dragged to make the faders taller (its height; the groove is in its middle)
constexpr int kSendHdrH = 16;    // 3.26.0: the SENDS title line, with the + (a send to another track) at its right
constexpr int kPostRowH = 18;    // 3.40.0: the post-fader slot's row, between the fader and the output row (one insert slot and its well)
constexpr int kMinTopShown = 40; // 3.26.0: the least of the section above the line that stays in sight
constexpr int kTopBarW = 12;     // 3.26.0: the scroll bar of the section above the line
constexpr int kTopMargin = 1 + kBandH + 3, kBottomMargin = 1 + kPlateH + 3 + kLatH;      // above and below the body of a strip (the coloured bar; the delay line and the name plate)
constexpr int kMetersMinH = 452; // the METERS strip's buttons and boxes (its own layout, from the top): the strips are never shorter, so none of them is cut off

/** 3.26.0: the fader height chosen by dragging the line above the pans (0 = the normal size, kFaderH). Shared by all the mixers, remembered on this computer;
    the generation goes up when it changes, so every open mixer follows. */
int& mixerFaderPref() { static int h = 0; return h; }
int& faderPrefGen()   { static int gen = 0; return gen; }

/** 3.26.0: what every strip of one mixer is laid out by, so that their rows line up: the rows the inputs, the pans and the send dials take (the most any of
    its strips needs: two inputs only when a stereo track is there - 3.58.0: always one pan row -, no send row when no strip has a dial), the insert slots, the fader's height,
    how much of the section above the fader line (inputs, LC, inserts, sends) is in sight, and how far that section is scrolled. */
struct StripLayout
{
    int inputRows = 2, panRows = 1, sendRows = 1, slots = 1;           // (3.58.0: one pan row - a stereo track's two pans side by side)
    bool postRow = false;           // 3.40.0: the post-fader slot's row under the fader (the project's switch: Project::postFaderSlots)
    int faderH = kFaderH;
    int topShown = 0;
    int topScroll = 0;
    /** The height of the whole section above the line (the same on every strip). */
    int topContentH() const noexcept { return inputRows * kInputRowH + 3 + kLcRowH + 2 + kSecH + slots * kSlotH + 2 + 4 + kSendHdrH + sendRows * kSendCellH + 2; }
    /** Everything of a strip but the fader and the part of the top section in sight. */
    int fixedH() const noexcept { return kTopMargin + kDividerH + panRows * kPanRowH + 4 + 3 + kMSH + 3 + kOutRowH + kBottomMargin + (postRow ? kPostRowH + 3 : 0); }
    int maxScroll() const noexcept { return juce::jmax (0, topContentH() - topShown); }
};

/** 3.26.0: the fader's height and the part of the top section in sight, for strips 'h' high. faderPref: chosen by dragging the line (0 = the normal size,
    kFaderH). The fader keeps that height - in a shorter window the top section is covered and scrolls - but never takes the last kMinTopShown of the top
    section, and is never shorter than kFaderMin; room the top section does not need goes to the fader. */
void fitStrip (StripLayout& L, int h, int faderPref)
{
    const int content = L.topContentH(), room = juce::jmax (0, h - L.fixedH());          // what the top section in sight and the fader share
    int fader = juce::jlimit (kFaderMin, juce::jmax (kFaderMin, room - kMinTopShown), faderPref > 0 ? faderPref : kFaderH);
    int shown = juce::jmax (0, room - fader);
    if (shown > content) { shown = content; fader = room - content; }
    L.faderH = fader; L.topShown = shown;
    L.topScroll = juce::jlimit (0, L.maxScroll(), L.topScroll);
}

/** A small recessed read-out field (peak value, fader value, pan position), and a tiny caption (no background). The looks themselves are
    lcui::field and lcui::caption (LowCutPanel.h): until 4.2.40 the same lines stood here a second time. */
void styleField (juce::Label& l, float size = 10.0f, bool bold = true) { lcui::field (l, size, bold); }
void styleCaption (juce::Label& l, const juce::String& text, juce::Justification j = juce::Justification::centredLeft) { lcui::caption (l, text, j); }

/** A small arrow button beside the fader reading: the down arrow on its left and the up arrow on its right move the fader 1 dB in the direction they
    point. Held down, it repeats. */
class NudgeButton : public juce::Button
{
public:
    explicit NudgeButton (bool pointsUp) : juce::Button (pointsUp ? "Fader up 1 dB" : "Fader down 1 dB"), up (pointsUp)
    {
        setWantsKeyboardFocus (false);
        setTriggeredOnMouseDown (true);                    // steps at once on the press (and then repeats while held), so nothing extra happens on release
        setRepeatSpeed (450, 90);
        setTooltip (pointsUp ? "Fader up 1 dB (hold to keep going)" : "Fader down 1 dB (hold to keep going)");
    }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const auto& t = mixTheme();
        const auto r = getLocalBounds().toFloat();
        g.setColour (down ? t.line : over ? t.soft : t.field);  g.fillRoundedRectangle (r, 2.0f);
        g.setColour (t.line);                                   g.drawRoundedRectangle (r.reduced (0.5f), 2.0f, 1.0f);
        const auto c = r.getCentre();
        const float w = juce::jmin (r.getWidth() * 0.55f, 7.0f), h = w * 0.75f;
        juce::Path p;
        if (up) p.addTriangle (c.x - w * 0.5f, c.y + h * 0.5f, c.x + w * 0.5f, c.y + h * 0.5f, c.x, c.y - h * 0.5f);
        else    p.addTriangle (c.x - w * 0.5f, c.y - h * 0.5f, c.x + w * 0.5f, c.y - h * 0.5f, c.x, c.y + h * 0.5f);
        g.setColour (t.text);  g.fillPath (p);
    }
private:
    bool up;
};

/** Vertical fader with a finely divided dB scale on its left, a stereo peak meter on its right (on the SAME scale, so the
    markings line up), the held peak above and the fader value below (with a small down arrow on its left and up arrow on its right: 1 dB a press). */
class FaderBlock : public juce::Component
{
public:
    explicit FaderBlock (std::function<void (float)> onChange, float initialDb) : changed (std::move (onChange))
    {
        slider.setSliderStyle (juce::Slider::LinearVertical);
        slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        slider.setRange (-80.0, 12.0, 0.1);
        slider.setSkewFactorFromMidPoint (-20.0);
        slider.setSliderSnapsToMousePosition (false);          // grab the cap; clicking the slot does not make it jump
        slider.setDoubleClickReturnValue (true, 0.0, juce::ModifierKeys::ctrlModifier);       // double-click (or Ctrl + click) the cap = back to 0 dB; double-click the number under it to type a level
        slider.getProperties().set ("fader", true);
        slider.setValue (initialDb <= -99.0f ? -80.0 : (double) initialDb, juce::dontSendNotification);
        slider.onValueChange = [this] { const float db = (float) slider.getValue(); updateLabel(); changed (db <= -79.5f ? -100.0f : db); };
        meterL.useFaderScale(); meterR.useFaderScale();
        addAndMakeVisible (slider); addAndMakeVisible (meterL); addAndMakeVisible (meterR);
        addChildComponent (bank);
        addAndMakeVisible (label); addAndMakeVisible (peakLabel);
        addAndMakeVisible (downBtn); addAndMakeVisible (upBtn);
        downBtn.onClick = [this] { nudge (-1.0); };
        upBtn.onClick   = [this] { nudge (+1.0); };
        styleField (label, 10.5f);
        styleField (peakLabel, 9.5f);
        peakLabel.setInterceptsMouseClicks (true, false);      // 3.58.0: the slot runs under it now - a click on the read-out must not move the fader
        peakLabel.setTooltip ("Highest peak so far. Held for 10 seconds, or until 'Reset peaks' if it went above -2 dBFS.");
        label.setTooltip ("Fader level in dB. Double-click here to type a level. (Double-click the fader cap to go back to 0 dB.)");
        labelClick = std::make_unique<valueentry::ReadoutClick> (label, true, [this] { askValue(); });
        updateLabel();
    }
    /** The cap of the fader takes the channel's colour. */
    void setAccent (juce::Colour c)
    {
        if (c == accent) return;
        accent = c;
        slider.getProperties().set ("cap", (juce::int64) c.getARGB());
        slider.repaint();
    }
    void setDb (float db)
    {
        const double v = db <= -99.0f ? -80.0 : (double) db;
        if (std::abs (slider.getValue() - v) > 0.05) { slider.setValue (v, juce::dontSendNotification); updateLabel(); }
    }
    bool isBeingDragged() const { return slider.isMouseButtonDown(); }
    void noModeSwap() { slider.setVelocityModeParameters (1.0, 1, 0.0, false); }
    void pushPeaks (float l, float r, float rmsL, float rmsR)
    {
        meterL.setLevel (l, rmsL); meterR.setLevel (r, rmsR);
        const float pk = juce::jmax (meterL.getHoldDb(), meterR.getHoldDb());
        const bool latched = meterL.isLatched() || meterR.isLatched();
        peakLabel.setText (pk <= -99.0f ? juce::String() : juce::String (pk, 1), juce::dontSendNotification);
        peakLabel.setColour (juce::Label::textColourId, latched ? juce::Colour (0xffe03a2c) : mixTheme().text);
    }
    void resetPeaks() { meterL.resetPeak(); meterR.resetPeak(); bank.resetPeaks(); peakLabel.setText ({}, juce::dontSendNotification); }
    /** 3.39.0: a surround bus - a meter for each of its channels instead of the stereo pair (stereo: the pair again). */
    void setMeterFormat (BusFormat f)
    {
        const bool sur = surround::isSurround (f);
        if (sur) bank.setFormat (f);
        if (sur == bank.isVisible() && (! sur || bank.getFormat() == f)) return;
        bank.setVisible (sur); meterL.setVisible (! sur); meterR.setVisible (! sur);
        resized();
    }
    void pushChannelPeaks (const float* peaks, const float* rms)
    {
        bank.push (peaks, rms);
        const float pk = bank.maxHoldDb();
        peakLabel.setText (pk <= -99.0f ? juce::String() : juce::String (pk, 1), juce::dontSendNotification);
        peakLabel.setColour (juce::Label::textColourId, bank.anyLatched() ? juce::Colour (0xffe03a2c) : mixTheme().text);
    }
    /** The extra width a strip needs for a surround bus's meters (0 for stereo). */
    static int extraWidthFor (BusFormat f) { return surround::isSurround (f) ? juce::jmax (0, SurroundMeterBank::widthFor (f) - (2 * 8 + 1)) : 0; }
    /** The VCAs that control this strip: what they add (dB, all of them together), whether one of them is muted, and the colour to draw it in.
        active false: no VCA controls it. A line beside the slot then runs from the fader cap to where the level really is, with a faint cap there. */
    void setVcaGhost (bool active, float addDb, bool muted, juce::Colour c)
    {
        if (active == ghostOn && std::abs (addDb - ghostDb) < 0.05f && muted == ghostMuted && c == ghostColour) return;
        ghostOn = active; ghostDb = addDb; ghostMuted = muted; ghostColour = c;
        repaint();
    }

    void paintOverChildren (juce::Graphics& g) override
    {
        if (! ghostOn || (! ghostMuted && std::abs (ghostDb) < 0.05f)) return;
        const float top = (float) travelTop, bottom = (float) travelBottom, span = bottom - top;
        auto yOf = [&] (float db) { return bottom - span * LevelMeter::faderFrac (juce::jlimit (-80.0f, 12.0f, db)); };
        const float faderDb = (float) slider.getValue();
        const float realDb = ghostMuted || faderDb <= -79.5f ? -80.0f : faderDb + ghostDb;
        const float y0 = yOf (faderDb), y1 = yOf (realDb);
        const float x = (float) sliderRect.getRight() + (float) ghostX;                 // in the gap between the slot and the meters
        g.setColour (ghostColour.withAlpha (0.95f));
        g.fillRect (juce::Rectangle<float> (x - 1.0f, juce::jmin (y0, y1), 2.0f, juce::jmax (1.0f, std::abs (y1 - y0))));
        g.fillRect (juce::Rectangle<float> (x - 3.0f, y1 - 1.0f, 5.0f, 2.0f));          // where it ends: the real level
        const float slotX = (float) sliderRect.getCentreX();                           // a faint ghost of the cap at the real level
        g.setColour (ghostColour.withAlpha (0.55f));
        g.fillRoundedRectangle (juce::Rectangle<float> (slotX - (float) sliderRect.getWidth() * 0.32f, y1 - 2.0f, (float) sliderRect.getWidth() * 0.64f, 4.0f), 1.5f);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = mixTheme();
        const float top = (float) travelTop, bottom = (float) travelBottom, span = bottom - top;
        auto yOf = [&] (float db) { return bottom - span * LevelMeter::faderFrac (db); };
        g.setFont (juce::FontOptions (scaleRect.getWidth() < 19 ? 7.0f : 8.5f));          // (smaller numbers in a narrow strip, so "+12" still fits)
        for (int db : LevelMeter::faderScaleDbs())                                       // numbered marks
        {
            const int y = (int) std::round (yOf ((float) db));
            g.setColour (t.dim);  g.drawText (db > 0 ? "+" + juce::String (db) : juce::String (db), scaleRect.getX(), y - 5, scaleRect.getWidth() - 5, 10, juce::Justification::centredRight, false);
            g.setColour (t.line); g.fillRect (scaleRect.getRight() - 4, y, 5, 1);
        }
        g.setColour (t.dim);  g.drawText ("inf", scaleRect.getX(), travelBottom - 5, scaleRect.getWidth() - 5, 10, juce::Justification::centredRight, false);
        g.setColour (t.line); g.fillRect (scaleRect.getRight() - 4, travelBottom, 5, 1);
        g.setColour (t.soft);                                                             // the fine divisions in between
        for (int db = 12; db >= -12; db -= 3) if (db % 6 != 0) g.fillRect (scaleRect.getRight() - 2, (int) std::round (yOf ((float) db)), 3, 1);
        for (int db : { 9, 3, -3, -9, -15, -25, -35, -50, -70 }) g.fillRect (scaleRect.getRight() - 2, (int) std::round (yOf ((float) db)), 3, 1);
        for (int db = 11; db >= -11; --db) if (db % 3 != 0) g.fillRect (scaleRect.getRight() - 1, (int) std::round (yOf ((float) db)), 2, 1);
        // the unity mark runs across the slot
        g.setColour (t.line); g.fillRect (sliderRect.getX() - 1, (int) std::round (yOf (0.0f)), 3, 1);
    }

    void resized() override
    {
        auto r = getLocalBounds();
        {   // the reading with its two arrow buttons (the same height as the reading), the whole row centred
            auto row = r.removeFromBottom (15);
            const int bw = row.getWidth() < 72 ? 12 : 14, gp = 2;
            row = row.withSizeKeepingCentre (juce::jmin (row.getWidth(), 62 + 2 * (bw + gp)), 15);
            downBtn.setBounds (row.removeFromLeft (bw));   row.removeFromLeft (gp);
            upBtn.setBounds (row.removeFromRight (bw));    row.removeFromRight (gp);
            label.setBounds (row);
        }
        peakLabel.setBounds (r.removeFromTop (14).withSizeKeepingCentre (62, 14));
        // 3.58.0: the travel (and the meters, the scale) runs from just under the peak read-out to just over the fader's reading: at the very ends
        // the cap tucks under them. It used to stop a whole half cap (22 px) short of each, which left an empty band above +12 and below -inf.
        const int travelFrom = r.getY() + 8, travelTo = r.getBottom() - 7;
        r = r.withTop (travelFrom - MixerLookAndFeel::kCapHalf).withBottom (travelTo + MixerLookAndFeel::kCapHalf);
        int scaleW = 20, sliderW = 28, between = 5;
        const int meterW = 8, gap = 1;
        const int metersW = bank.isVisible() ? SurroundMeterBank::widthFor (bank.getFormat()) : meterW * 2 + gap;      // (3.39.0: a surround bus's meters)
        {   // a narrow strip: the gap, the scale and the slot give a little each, so everything still fits
            int over = scaleW + sliderW + between + metersW - r.getWidth();
            auto give = [&over] (int& v, int least) { const int d = juce::jlimit (0, juce::jmax (0, v - least), over); v -= d; over -= d; };
            give (between, 2); give (sliderW, 22); give (scaleW, 16);
        }
        const int total = scaleW + sliderW + between + metersW;
        const int x0 = r.getX() + juce::jmax (0, (r.getWidth() - total) / 2);
        scaleRect  = { x0, r.getY(), scaleW, r.getHeight() };
        sliderRect = { x0 + scaleW, r.getY(), sliderW, r.getHeight() };
        slider.setBounds (sliderRect);
        travelTop = r.getY() + MixerLookAndFeel::kCapHalf; travelBottom = r.getBottom() - MixerLookAndFeel::kCapHalf;
        const int mx = x0 + scaleW + sliderW + between;
        // the meters' bars run exactly over the fader's travel; the well's edge and the clip light sit above it, the edge below
        const int above = 1 + LevelMeter::kClipH + 1;
        meterL.setBounds (mx, travelTop - above, meterW, travelBottom - travelTop + above + 1);
        meterR.setBounds (mx + meterW + gap, travelTop - above, meterW, travelBottom - travelTop + above + 1);
        bank.setBounds (mx, travelTop - above, metersW, travelBottom - travelTop + above + 1);
        ghostX = juce::jmax (1, between / 2);
        syncDrag();
    }
    void lookAndFeelChanged() override { syncDrag(); }
    void parentHierarchyChanged() override { syncDrag(); }
private:
    /** The mouse has to move the cap exactly as far as the cap travels: a slider that does not jump to the mouse otherwise counts a fixed 250 pixels for the whole
        way, so on a tall fader the cap fell behind the mouse (and on a short one it ran ahead). */
    void syncDrag()
    {
        const int travel = slider.getLookAndFeel().getSliderLayout (slider).sliderBounds.getHeight();
        slider.setMouseDragSensitivity (juce::jmax (40, travel));
    }
    /** The arrow buttons: the fader moves by 'deltaDb' from where it is, through the same path as the mouse (so linked strips, the project and the
        mixer's sound all follow). All the way down is -inf (off) and stays there; one step up from it is -79 dB. */
    void nudge (double deltaDb)
    {
        const double v = slider.getValue();
        if (deltaDb < 0.0 && v <= -79.95) return;
        slider.setValue (juce::jlimit (-80.0, 12.0, v + deltaDb), juce::sendNotificationSync);
    }
    void askValue()
    {
        const double v = slider.getValue();
        juce::Component::SafePointer<FaderBlock> safe (this);
        valueentry::ask (slider, "Fader level in dB (or -inf)", v <= -79.5 ? juce::String ("-inf") : juce::String (v, 1), [safe] (const juce::String& t)
        {
            double db = 0.0;
            if (safe != nullptr && valueentry::parseDb (t, -80.0, -80.0, 12.0, db)) safe->slider.setValue (db, juce::sendNotificationSync);
        });
    }
    void updateLabel()
    {
        const double v = slider.getValue();
        label.setText (v <= -79.5 ? juce::String ("-inf") : juce::String (v, 1), juce::dontSendNotification);
    }
    valueentry::TypedSlider slider; LevelMeter meterL, meterR; juce::Label label, peakLabel;
    SurroundMeterBank bank;                                // 3.39.0: a surround bus's meters (hidden for stereo)
    NudgeButton downBtn { false }, upBtn { true };
    std::unique_ptr<valueentry::ReadoutClick> labelClick;
    std::function<void (float)> changed;
    juce::Colour accent { 0 };
    juce::Rectangle<int> scaleRect, sliderRect; int travelTop = 0, travelBottom = 0;
    bool ghostOn = false, ghostMuted = false; float ghostDb = 0.0f; juce::Colour ghostColour; int ghostX = 2;
};

/** What the VCAs in 'mask' do to a strip of mixer m, for the fader's ghost line: their gains added up (dB), whether one is muted, and the colour of the first. */
static void vcaGhostFor (AppContext& app, const MixerState& m, juce::uint32 mask, float& addDb, bool& muted, juce::Colour& colour)
{
    addDb = 0.0f; muted = false; colour = chan::automaticFor (NodeKind::Vca);
    bool first = true;
    for (int i = 0; i < kMaxVcas; ++i)
        if (mask & (1u << i))
        {
            if (m.vcas[i].mute.get()) muted = true;
            addDb += juce::jmax (-100.0f, m.vcas[i].gainDb.get());
            if (first) { if (const auto* vd = app.project.vcaByNumber (i + 1); vd != nullptr && vd->colour != 0) colour = juce::Colour (vd->colour); first = false; }
        }
}

/** A mixer strip that can be selected (click its name plate; Shift + click another for every strip in between, Ctrl + click one more or one less)
    and, while Shift + Alt are held, moved together with the other selected strips. */
/** 4.2.36: a change to a LINKED strip's output (its OUT key, or where it goes), taken back when it would close a loop (Project::outputAllowed).
    The strip the change is made on is asked before anything changes (StripOutput); each strip linked to it is asked here, as it gets the change. */
void linkedOutput (AppContext& app, MixerState& m, const juce::Uuid& node, Flag& on, juce::Uuid& dest, const std::function<void (Flag&, juce::Uuid&)>& fn)
{
    const bool on0 = on.get(); const auto dest0 = dest;
    fn (on, dest);
    if (on.get() && ! app.project.outputAllowed (m, node, dest)) { on.set (on0); dest = dest0; }
}

/** 4.2.15: what an audio strip and an Int Bus both have, by address - the things selected strips change on each other while Shift + Alt are held.
    (StripState and BusState keep them under the same names and types; this is what lets a bus be selected and linked like a track.) A null
    address: that strip has no such thing (a bus has one pan, its balance - 'pan' - and no panL / panR; a surround bus none at all). */
struct GangFields
{
    Param* gain = nullptr; Param* pan = nullptr; Param* panL = nullptr; Param* panR = nullptr;
    Flag* mute = nullptr; Flag* solo = nullptr; Flag* outOn = nullptr; juce::Uuid* outDest = nullptr;
    LowCut* lowCut = nullptr; Flag* polarity = nullptr; InsertSlot* slots = nullptr;
};

class GangMember
{
public:
    virtual ~GangMember() = default;
    virtual juce::Uuid gangId() const = 0;
    virtual GangFields gangFields() = 0;
    virtual bool gangIsBus() const { return false; }  // 4.2.15: an Int Bus (asked for on 9 December 2026: "I should be able to click and select int busses in the same way I can select audio tracks, and control them by pressing shift and alt")
    virtual int gangSurround() const { return 0; }    // 0: mono / stereo; else the surround format - a plug-in is only put on linked strips of the same one
    virtual int gangChannels() const = 0;
    virtual void gangRefresh() = 0;                   // show what the model now says (pans, M / S, sends, inserts)
    virtual juce::Component& gangComponent() = 0;
};

/** The selected strips of one mixer window, and whether they are linked right now: only while Shift + Alt are held, and only for a strip that is
    one of two or more selected. Faders, sends and pans then move by the same amount on every selected strip (each keeps its own offset); M, S, a
    send's MUTE / PRE / Follow mute are set the same; a plug-in inserted, removed or bypassed is on every one of them; 3.58.0: so are the output (OUT
    and where it goes), LC, polarity and the low cut's settings, a send to another track (+) and the colour. Let go of the keys and each strip is on
    its own again (the selection stays). 4.2.15: an Int Bus is selected and linked the same way, with the audio strips or among buses (its balance is
    its pan; a plug-in goes only onto linked strips of the same kind of sound - not from a stereo strip onto a surround bus). */
struct StripGang
{
    std::vector<juce::Uuid> selected;
    juce::Uuid anchor;
    std::vector<GangMember*> members;                 // the audio-track strips (4.2.15: and the Int Bus strips), left to right
    bool shownLinked = false;

    bool isSelected (const juce::Uuid& id) const { return std::find (selected.begin(), selected.end(), id) != selected.end(); }
    static bool keysHeld()
    {
        const auto m = juce::ModifierKeys::getCurrentModifiersRealtime();
        return m.isShiftDown() && m.isAltDown() && ! m.isCtrlDown() && ! m.isCommandDown();
    }
    bool linked (const juce::Uuid& id) const { return selected.size() > 1 && isSelected (id) && keysHeld(); }
    /** fn on every OTHER selected strip, when 'id' is linked to them right now (nothing otherwise). */
    void forOthers (const juce::Uuid& id, const std::function<void (GangMember&)>& fn) const
    {
        if (! linked (id)) return;
        forSelectedOthers (id, fn);
    }
    /** 3.58.0: fn on every OTHER selected strip when 'id' is one of two or more selected, whatever keys are held now - for a choice made in a drop-down
        or a panel that opened while Shift + Alt were held (the keys may be let go of before the choice is made). */
    void forSelectedOthers (const juce::Uuid& id, const std::function<void (GangMember&)>& fn) const
    {
        if (selected.size() < 2 || ! isSelected (id)) return;
        for (auto* m : std::vector<GangMember*> (members)) if (m->gangId() != id && isSelected (m->gangId())) fn (*m);
    }
    /** 3.58.0: the other selected strips' ids while 'id' is linked to them right now (empty otherwise): for a menu whose choice comes later, by id. */
    std::vector<juce::Uuid> othersNow (const juce::Uuid& id) const
    {
        std::vector<juce::Uuid> v;
        forOthers (id, [&v] (GangMember& o) { v.push_back (o.gangId()); });
        return v;
    }
    /** A click on a strip's name plate: on its own = select only this one (or nothing, if it was the only one); Shift = every strip from the last one
        clicked to this one; Ctrl = this one in or out of the selection. */
    void click (const juce::Uuid& id, const juce::ModifierKeys& mods)
    {
        const bool ctrl = mods.isCtrlDown() || mods.isCommandDown();
        int a = -1, b = -1;
        for (int i = 0; i < (int) members.size(); ++i) { if (members[(size_t) i]->gangId() == anchor) a = i; if (members[(size_t) i]->gangId() == id) b = i; }
        if (mods.isShiftDown() && a >= 0 && b >= 0)
        {
            if (! ctrl) selected.clear();
            for (int i = juce::jmin (a, b); i <= juce::jmax (a, b); ++i) if (! isSelected (members[(size_t) i]->gangId())) selected.push_back (members[(size_t) i]->gangId());
        }
        else if (ctrl)
        {
            if (isSelected (id)) selected.erase (std::remove (selected.begin(), selected.end(), id), selected.end());
            else selected.push_back (id);
            anchor = id;
        }
        else
        {
            if (! mods.isShiftDown() && selected.size() == 1 && selected.front() == id) selected.clear();
            else selected.assign (1, id);
            anchor = id;
        }
        repaintAll();
    }
    void selectAll (bool buses = false) { selected.clear(); for (auto* m : members) if (m->gangIsBus() == buses) selected.push_back (m->gangId()); repaintAll(); }      // (every audio strip, or every Int Bus)
    void clear() { selected.clear(); repaintAll(); }
    void repaintAll() { for (auto* m : members) m->gangComponent().repaint(); }
    /** From the meter timer: the strips' outlines change when Shift + Alt go down or up. */
    void tick()
    {
        const bool now = selected.size() > 1 && keysHeld();
        if (now != shownLinked) { shownLinked = now; repaintAll(); }
    }
};

/** A send of 'src' moved from oldDb to newDb (-100 = off) on a linked strip: the same send of 'other' moves by as many dB (a send that is off counts
    as the lowest level, so it comes in from there). A send to an audio track is only moved on a strip that already sends to that track. */
static void nudgeSend (AppContext& app, MixerState& m, const juce::Uuid& other, const juce::Uuid& dest, float oldDb, float newDb, bool destIsTrack)
{
    if (other == dest) return;
    auto* l = app.project.sendsOf (m, other);
    auto* s = l != nullptr ? l->find (dest) : nullptr;
    if (destIsTrack && (s == nullptr || ! s->active())) return;
    auto fl = [] (float v) { return v <= kSendOffDb + 0.05f ? kSendOffDb : v; };
    const float cur = s != nullptr && s->active() ? s->gainDb.get() : kSendOffDb;
    const float nv = juce::jlimit (kSendOffDb, 6.0f, fl (cur) + (fl (newDb) - fl (oldDb)));
    app.setSendLevel (m, other, dest, nv <= kSendOffDb + 0.05f ? -100.0f : nv);
}

/** Linked strips must not change how a slider drags: JUCE switches a slider to its velocity mode while Ctrl / Alt is held. */
static void noModeSwap (juce::Slider& s) { s.setVelocityModeParameters (1.0, 1, 0.0, false); }

/** 4.2.15: what a strip does to the strips linked to it - the same for an audio strip and an Int Bus (it was ChannelStrip's own).
    The fader of 'id' moved from oldDb to newDb: every linked strip's fader moves by as many dB (each keeps its own level; -inf counts as the
    bottom of the fader). Their faders follow on the next meter tick. */
static void gangLinkFader (StripGang* gang, const juce::Uuid& id, float oldDb, float newDb)
{
    if (gang == nullptr) return;
    auto fl = [] (float v) { return v <= -79.5f ? -80.0f : v; };
    const float d = fl (newDb) - fl (oldDb);
    if (std::abs (d) < 1.0e-4f) return;
    gang->forOthers (id, [&] (GangMember& o)
    {
        const auto f = o.gangFields();
        if (f.gain == nullptr) return;
        const float nv = juce::jlimit (-80.0f, 12.0f, fl (f.gain->get()) + d);
        f.gain->set (nv <= -79.5f ? -100.0f : nv);
    });
}
/** A pan of 'id' moved by d - 'side' 0 / 1 of a stereo audio strip ('myChannels' 2), or the one pan of a mono strip or a bus (1): the linked strips'
    pans move by as much - a stereo audio strip's same side, or both its sides when the strip moved has one pan; a mono strip's pan; a bus's balance. */
static void gangLinkPan (StripGang* gang, const juce::Uuid& id, int myChannels, int side, float d)
{
    if (gang == nullptr || std::abs (d) < 1.0e-6f) return;
    gang->forOthers (id, [&] (GangMember& o)
    {
        const auto f = o.gangFields();
        auto move = [d] (Param* p) { if (p != nullptr) p->set (juce::jlimit (-1.0f, 1.0f, p->get() + d)); };
        if (o.gangChannels() == 2 && f.panL != nullptr && f.panR != nullptr) { if (myChannels == 2) move (side == 0 ? f.panL : f.panR); else { move (f.panL); move (f.panR); } }
        else move (f.pan);
        o.gangRefresh();
    });
}
/** fn on what each linked strip has (M, S ...), and each shows it. */
static void gangLinkAll (StripGang* gang, const juce::Uuid& id, const std::function<void (const GangFields&)>& fn)
{
    if (gang == nullptr) return;
    gang->forOthers (id, [&] (GangMember& o) { fn (o.gangFields()); o.gangRefresh(); });
}
/** The insert slots ('post': the post-fader slot) of the strips linked to 'id' right now - those of the same kind of sound (not a surround bus's
    for a stereo strip, nor the other way round). */
static std::vector<InsertSlot*> gangLinkedSlots (StripGang* gang, const juce::Uuid& id, int surroundKind, bool post)
{
    std::vector<InsertSlot*> v;
    if (gang != nullptr)
        gang->forOthers (id, [&] (GangMember& o)
        {
            const auto f = o.gangFields();
            if (f.slots != nullptr && o.gangSurround() == surroundKind) v.push_back (f.slots + (post ? kPostSlot : 0));
        });
    return v;
}

class SlotButtons;

/** One insert slot as drawn: the name (click it to open the plug-in straight away) and a little dot on the right (click it for the menu).
    Drag the name onto another slot, in this mixer or another one, to MOVE the plug-in with all its settings (two plug-ins swap places);
    hold Alt while dropping to put an exact COPY there instead, with all its current settings (Shift does the same). */
class SlotCell : public juce::Component, public juce::SettableTooltipClient
{
public:
    SlotCell (SlotButtons& o, int i) : owner (o), index (i) { setRepaintsOnMouseActivity (true); }
    juce::String layoutNote;                                   // 3.39.0: what the tooltip says about the plug-in's layout on a surround bus (see SlotButtons::refresh)
    juce::String emptyText;                                    // 3.40.0: written faintly in the slot while it is empty ("POST" in the post-fader slot)
    void setLook (const juce::String& n, juce::Colour c, bool loadedNow)
    {
        if (name == n && fill == c && loaded == loadedNow) return;                   // (3.27.1: no repaint when nothing changed)
        name = n; fill = c; loaded = loadedNow; repaint();
    }
    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override { dragging = false; downOnDot = dotArea().contains (e.getPosition()); }
    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;
    juce::Rectangle<int> dotArea() const { return getLocalBounds().removeFromRight (16); }
    /** Alt (or Shift) held while dragging: the plug-in is copied, not moved. */
    static bool isCopyDrag (const juce::ModifierKeys& m) { return m.isAltDown() || m.isShiftDown(); }
    SlotButtons& owner; int index;
    bool dropHighlight = false, dropCopy = false;
private:
    juce::String name; juce::Colour fill; bool loaded = false, dragging = false, downOnDot = false;
    juce::Component::SafePointer<SlotCell> hovered;                                  // (the cell under a drag may be in another mixer window, rebuilt meanwhile - 3.27.1)
};

/** A column of VST3 insert slots (four on a channel, two on a send; 3.40.0: one, the post-fader slot under a channel's fader). */
class SlotButtons : public juce::Component
{
public:
    SlotButtons (AppContext& a, InsertSlot* s, int n = kNumSlots, bool postFader = false) : app (a), slots (s), count (n), post (postFader)
    {
        for (int i = 0; i < count; ++i)
        {
            auto* b = cells.add (new SlotCell (*this, i));
            b->setTooltip (baseTip());
            if (post) b->emptyText = "POST";
            addAndMakeVisible (b);
        }
        refresh();
    }
    /** What every slot's tooltip says (a plug-in's layout note is added after it). */
    juce::String baseTip() const
    {
        return juce::String (post ? "Post-fader insert slot: after this channel's fader and mute, before its output. The meters, the output and the post-fader sends "
                                    "take what comes out of it (a Dolby Atmos Beam here follows the fader). Project menu > Post-fader slots shows or hides these slots. "
                                  : "Insert slot. ")
             + "Click the name to open the plug-in (an empty slot opens the list), click the dot for the menu (load, bypass, remove). "
               "Drag the name onto another slot, in any mixer, to move the plug-in with its settings; hold Alt (or Shift) to drop an exact copy instead (all its settings).";
    }
    void refresh()
    {
        const auto& t = mixTheme();
        for (int i = 0; i < count; ++i)
        {
            auto name = slots[i].getName();
            const bool loaded = name.isNotEmpty();
            if (! loaded && slots[i].savedName.isNotEmpty()) name = slots[i].savedName + " (not loaded)";     // kept in the slot with its settings, but it could not be started (see openProject)
            const bool byp = slots[i].bypass.get();
            cells[i]->setLook (name, loaded ? (byp ? t.insertByp : t.insertOn) : t.field, loaded);
            // 3.39.0: a plug-in on a surround bus that is not running in the bus's full layout says so (its tooltip)
            const auto note = loaded ? slots[i].getProcessorUnsafe()->layoutNote() : juce::String();
            if (note != cells[i]->layoutNote)
            {
                cells[i]->layoutNote = note;
                cells[i]->setTooltip (baseTip() + (note.isNotEmpty() ? "\n\n" + name + ": " + note + "." : juce::String()));
            }
        }
    }
    void resized() override
    {
        auto r = getLocalBounds();
        const int h = r.getHeight() / count;
        for (auto* b : cells) b->setBounds (r.removeFromTop (h).reduced (1, 1));
    }
    /** A channel strip linked to others right now (Shift + Alt held, see StripGang): their insert slots, so a plug-in inserted, removed or bypassed
        here is on them too; and a function that shows the result on their strips. Empty: on its own. */
    std::function<std::vector<InsertSlot*>()> gangSlots;
    std::function<void()> gangRefresh;
    /** The slot of another strip a linked plug-in goes into: the same one if it is empty, else the first empty one of the column (nothing is replaced);
        -1: full. 'arr' is the other strip's column as gangSlots gives it (its insert slots, or its post-fader slot), n its length. */
    static int slotFor (InsertSlot* arr, int want, int n)
    {
        if (! arr[want].isLoaded()) return want;
        for (int k = 0; k < n; ++k) if (! arr[k].isLoaded()) return k;
        return -1;
    }
    /** Puts a fresh instance (made by 'make') into each linked strip; says so if some had no free slot. */
    void insertOnLinked (const std::vector<InsertSlot*>& others, int want, const std::function<std::unique_ptr<InsertProcessor>()>& make, bool bypassed)
    {
        if (others.empty()) return;
        // 'make' loads a plug-in, and one that shows a window while it loads (a licence, a trial notice) runs a modal loop in which this row of slots can be
        // rebuilt and deleted (the mixer's refresh sees the new plug-in): from here on nothing of 'this' is used, only these copies
        auto& a = app; const auto refreshGang = gangRefresh;
        int full = 0, stuck = 0;
        const double sr = a.engine.getSampleRate(); const int blk = a.engine.getMaxBlock();
        for (auto* arr : others)
        {
            const int k = slotFor (arr, want, post ? 1 : kNumSlots);
            if (k < 0) { ++full; continue; }
            auto p = make();
            if (p == nullptr) { showError ("Plug-in", "Could not load the plug-in on every selected strip (the log says why)."); break; }
            if (arr[k].set (std::move (p), sr, blk, 2)) arr[k].bypass.set (bypassed);
            else ++stuck;                                                                 // (the slot could not be locked: the new instance is dropped, that strip is as it was)
        }
        a.project.markDirty(); a.engine.checkLatency();
        if (refreshGang) refreshGang();
        a.project.structure.sendChangeMessage();                                     // (a strip may need another slot row)
        if (full > 0) showError ("Plug-in", juce::String (full) + " of the selected strips had no free insert slot: the plug-in was not added there.");
        if (stuck > 0) showError ("Plug-in", juce::String (stuck) + " of the selected strips did not let go of the slot for " + juce::String (InsertSlot::kLockWaitMs / 1000)
                                               + " seconds (a plug-in stuck in its process call?): the plug-in was not added there. The log has the details.");
    }
    /** The name was clicked: open the plug-in, or (empty slot) offer the list. */
    void openOrMenu (int i)
    {
        if (slots[i].isLoaded()) app.plugins.showEditor (slots[i].getProcessorUnsafe());
        else clicked (i);
    }
    void menu (int i) { clicked (i); }

    /** Move (or, with copy, duplicate) the plug-in in this column's slot 'from' to slot 'to' of 'target'. */
    void dropTo (int from, SlotButtons& target, int to, bool copy)
    {
        if (&target == this && from == to) return;
        auto& src = slots[from]; auto& dst = target.slots[to];
        auto* sp = src.getProcessorUnsafe();
        if (sp == nullptr) return;
        const double sr = app.engine.getSampleRate(); const int blk = app.engine.getMaxBlock();
        if (copy)
        {
            const auto desc = sp->getDescription(); const auto state = sp->getStateBase64();
            auto factory = app.plugins.makeFactory ([sr] { return sr; }, [blk] { return blk; });
            auto p = factory ? factory (desc, state) : nullptr;
            if (p == nullptr) { showError ("Plug-in", "Could not make a copy of " + sp->getName()); return; }
            app.plugins.closeEditorsFor (dst.getProcessorUnsafe());
            if (! dst.set (std::move (p), sr, blk, 2)) { showError ("Plug-in", stuckText (dst)); return; }
            dst.bypass.set (src.bypass.get());
        }
        else
        {
            app.plugins.closeEditorsFor (sp); app.plugins.closeEditorsFor (dst.getProcessorUnsafe());
            const bool bs = src.bypass.get(), bd = dst.bypass.get();
            auto pa = src.take();                                              // (null and still loaded: the slot could not be locked - a plug-in stuck in its process call)
            if (pa == nullptr && src.isLoaded()) { showError ("Plug-in", stuckText (src)); return; }
            auto pb = dst.take();                                              // the one that was there (if any) swaps places with it
            if (pb == nullptr && dst.isLoaded()) { src.set (std::move (pa), sr, blk, 2); src.bypass.set (bs); showError ("Plug-in", stuckText (dst)); return; }
            // Both slots are empty and unlocked now, so these cannot be refused in practice; still, a plug-in is never dropped without a word: one that
            // cannot be put in goes back where it came from, and if even that fails it is said (the log has the rest)
            auto putBack = [&] (InsertSlot& into, std::unique_ptr<InsertProcessor>& p, bool byp, juce::String& msg)
            {
                if (into.setKeeping (p, sr, blk, 2)) { into.bypass.set (byp); return; }
                msg << "\n\n" << p->getName() << " could not be put back in its slot either: it is gone from the mixer.";
            };
            if (! dst.setKeeping (pa, sr, blk, 2))
            {
                juce::String msg = stuckText (dst);
                putBack (src, pa, bs, msg);
                if (pb != nullptr) putBack (dst, pb, bd, msg);
                showError ("Plug-in", msg);
                app.project.markDirty(); app.engine.checkLatency(); refresh(); target.refresh();
                return;
            }
            dst.bypass.set (bs);
            if (pb != nullptr)
            {
                if (! src.setKeeping (pb, sr, blk, 2)) showError ("Plug-in", stuckText (src) + "\n\n" + pb->getName() + ", which was in the slot the other one was dropped on, could not be put in its place: it is gone from the mixer.");
                else src.bypass.set (bd);
            }
            else src.bypass.set (false);
        }
        app.project.markDirty(); app.engine.checkLatency();
        refresh(); target.refresh();
        if (copy && target.gangSlots)                                          // dropped (as a copy) on a strip linked to others: a copy on each of them too
        {
            const auto desc = sp->getDescription(); const auto state = sp->getStateBase64(); const bool byp = src.bypass.get();
            auto others = target.gangSlots();
            others.erase (std::remove (others.begin(), others.end(), slots), others.end());                  // (not back onto the strip it came from)
            auto factory = app.plugins.makeFactory ([sr] { return sr; }, [blk] { return blk; });
            target.insertOnLinked (others, to, [factory, desc, state] { return factory ? factory (desc, state) : nullptr; }, byp);
        }
    }
    /** The message when a slot could not be locked within InsertSlot::kLockWaitMs (see InsertSlot). */
    static juce::String stuckText (const InsertSlot& s)
    {
        return (s.getName().isNotEmpty() ? s.getName() : juce::String ("The plug-in")) + " did not let go of its slot for " + juce::String (InsertSlot::kLockWaitMs / 1000)
               + " seconds (it may be stuck inside its process call). Nothing was changed; the log has the details.";
    }
    /** The slot cell under a screen position (any mixer window), or null. */
    static SlotCell* cellAt (juce::Point<int> screenPos)
    {
        for (auto* c = juce::Desktop::getInstance().findComponentAt (screenPos); c != nullptr; c = c->getParentComponent())
            if (auto* sc = dynamic_cast<SlotCell*> (c)) return sc;
        return nullptr;
    }
    AppContext& app;
private:
    void clicked (int i)
    {
        auto descs = std::make_shared<std::vector<juce::PluginDescription>>();
        juce::PopupMenu m;
        auto& slot = slots[i];
        const bool loaded = slot.isLoaded();
        if (loaded)
        {
            m.addItem (1, "Open editor");
            m.addItem (2, "Bypass", true, slot.bypass.get());
            m.addItem (3, "Remove");
            m.addSeparator();
            // 3.53.0: a plug-in's settings copied, and pasted into the same plug-in on any channel of any mixer (the plug-in's window has the same two keys)
            m.addItem (4, "Copy settings");
            m.addItem (5, app.plugins.canPaste (slot.getProcessorUnsafe()) ? "Paste settings (copied from " + app.plugins.copiedName() + ")" : juce::String ("Paste settings"),
                       app.plugins.canPaste (slot.getProcessorUnsafe()));
            m.addSeparator();
            m.addSubMenu ("Replace with...", app.plugins.buildPluginMenu (1000, *descs));
        }
        else
        {
            if (slot.savedName.isNotEmpty())                                               // a plug-in kept here that could not be started (see openProject)
            {
                m.addItem (-2, slot.savedName + " is kept here with its settings, but could not be started", false);
                m.addItem (3, "Remove it (its settings go with it)");
                m.addSeparator();
            }
            if (app.plugins.hasCopied()) { m.addItem (6, "Paste " + app.plugins.copiedName() + " with the copied settings"); m.addSeparator(); }      // 3.53.0
            if (app.plugins.getKnownPlugins().getNumTypes() == 0) m.addItem (-1, "No plug-ins known yet", false);
            else m.addSubMenu (slot.savedName.isNotEmpty() ? "Replace it with..." : "Insert VST3 plug-in", app.plugins.buildPluginMenu (1000, *descs));
        }
        m.addSeparator();
        m.addItem (9, app.plugins.isScanning() ? "Scanning..." : "Scan for VST3 plug-ins", ! app.plugins.isScanning());
        m.addItem (10, "Plug-ins: ignore one, try one again...");

        auto safe = juce::Component::SafePointer<SlotButtons> (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (cells[i]), [safe, i, descs] (int r)
        {
            if (safe == nullptr || r == 0) return;
            safe->handle (i, r, *descs);
        });
    }
    void handle (int i, int r, const std::vector<juce::PluginDescription>& descs)
    {
        auto& slot = slots[i];
        const auto linkedSlots = gangSlots ? gangSlots() : std::vector<InsertSlot*>();      // (Shift + Alt held as the menu item was chosen)
        const auto name = slot.getName();
        if (r == 1) { app.plugins.showEditor (slot.getProcessorUnsafe()); return; }
        if (r == 2)
        {
            const bool b = ! slot.bypass.get();
            slot.bypass.set (b);
            for (auto* arr : linkedSlots) if (arr[i].isLoaded() && arr[i].getName() == name) arr[i].bypass.set (b);     // the same plug-in in the same slot
            app.project.markDirty(); app.engine.checkLatency(); refresh(); if (! linkedSlots.empty() && gangRefresh) gangRefresh(); return;
        }
        if (r == 3)
        {
            app.plugins.closeEditorsFor (slot.getProcessorUnsafe());
            if (! slot.clear (app.engine.getSampleRate(), app.engine.getMaxBlock(), 2)) showError ("Plug-in", stuckText (slot));
            for (auto* arr : linkedSlots)
                if (arr[i].isLoaded() && arr[i].getName() == name)
                {
                    app.plugins.closeEditorsFor (arr[i].getProcessorUnsafe());
                    if (! arr[i].clear (app.engine.getSampleRate(), app.engine.getMaxBlock(), 2)) showError ("Plug-in", stuckText (arr[i]));
                }
            app.project.markDirty(); app.engine.checkLatency(); refresh(); if (! linkedSlots.empty() && gangRefresh) gangRefresh(); return;
        }
        if (r == 9)
        {
            auto safe = juce::Component::SafePointer<SlotButtons> (this);
            auto* appPtr = &app;
            auto scanNow = [appPtr, safe] { appPtr->plugins.startScan ([safe] { if (safe != nullptr) safe->refresh(); }); };
            if (app.recModeHolds ("A plug-in scan", scanNow)) return;          // (3.18.0: asks first while Rec is on)
            scanNow();
            return;
        }
        if (r == 10) { showPluginManager (app); return; }
        if (r == 4) { app.plugins.copySettings (slot.getProcessorUnsafe()); return; }
        if (r == 5)
        {
            if (app.plugins.pasteSettings (slot.getProcessorUnsafe())) { app.project.markDirty(); app.engine.checkLatency(); refresh(); }
            return;
        }
        if (r == 6)                                                                     // an empty slot: the copied plug-in, with the copied settings
        {
            auto& a = app;                                                              // (a plug-in that shows a window while it loads: see below)
            juce::Component::SafePointer<SlotButtons> safe (this);
            const auto what = a.plugins.copiedName();
            juce::String err;
            auto p = a.plugins.createFromCopied (a.engine.getSampleRate(), a.engine.getMaxBlock(), err);
            if (p == nullptr) { showError ("Plug-in", "Could not load " + what + ":\n" + err); return; }
            if (! slot.set (std::move (p), a.engine.getSampleRate(), a.engine.getMaxBlock(), 2)) { showError ("Plug-in", stuckText (slot)); if (safe != nullptr) refresh(); return; }
            a.project.markDirty(); a.engine.checkLatency(); if (safe != nullptr) refresh();
            a.project.structure.sendChangeMessage();                                    // (a strip may need another slot row)
            return;
        }
        if (r >= 1000 && (size_t) (r - 1000) < descs.size())
        {
            // A plug-in that shows a window while it loads runs a modal loop, in which this row of slots can be rebuilt and deleted: after a load only what
            // outlives the row is used ('a', the strip's own slot, the copies), and 'this' only after checking 'safe'.
            auto& a = app;
            juce::Component::SafePointer<SlotButtons> safe (this);
            const auto desc = descs[(size_t) (r - 1000)];
            juce::String err;
            auto p = a.plugins.create (desc, a.engine.getSampleRate(), a.engine.getMaxBlock(), err);
            if (p == nullptr) { showError ("Plug-in", "Could not load " + desc.name + ":\n" + err); return; }
            a.plugins.closeEditorsFor (slot.getProcessorUnsafe());
            if (! slot.set (std::move (p), a.engine.getSampleRate(), a.engine.getMaxBlock(), 2)) { showError ("Plug-in", stuckText (slot)); if (safe != nullptr) refresh(); return; }
            a.project.markDirty(); a.engine.checkLatency(); if (safe != nullptr) refresh();
            if (! linkedSlots.empty() && safe != nullptr)                              // linked strips: the same plug-in on each (its own instance)
            {
                const double sr = a.engine.getSampleRate(); const int blk = a.engine.getMaxBlock();
                insertOnLinked (linkedSlots, i, [&a, desc, sr, blk] { juce::String e2; return a.plugins.create (desc, sr, blk, e2); }, false);
            }
            a.plugins.showEditor (slot.getProcessorUnsafe());
        }
    }
    InsertSlot* slots;
    int count;
    bool post = false;                          // 3.40.0: the post-fader slot (one cell; its gang column is the other strips' post-fader slot)
    juce::OwnedArray<SlotCell> cells;
};

void SlotCell::paint (juce::Graphics& g)
{
    const auto& t = mixTheme();
    auto r = getLocalBounds().toFloat();
    g.setColour (isMouseOver() && ! dragging ? fill.brighter (0.12f) : fill); g.fillRoundedRectangle (r, 3.0f);
    g.setColour (dropHighlight ? juce::Colour (dropCopy ? 0xff3fbf6a : 0xfff2c200) : t.line); g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, dropHighlight ? 2.0f : 1.0f);
    auto text = getLocalBounds().withTrimmedRight (16).reduced (4, 0);
    g.setColour (t.text); g.setFont (juce::FontOptions (11.0f));
    g.drawText (name, text, juce::Justification::centredLeft, true);
    if (name.isEmpty() && emptyText.isNotEmpty())              // 3.40.0: the post-fader slot says what it is while it is empty
    {
        g.setColour (t.dim); g.setFont (juce::FontOptions (8.5f, juce::Font::bold));
        g.drawText (emptyText, text, juce::Justification::centredLeft, true);
    }
    const auto dot = dotArea().toFloat();
    const bool overDot = isMouseOver() && dotArea().contains (getMouseXYRelative());
    g.setColour (t.text.withAlpha (overDot ? 1.0f : loaded ? 0.6f : 0.35f));
    g.fillEllipse (dot.getCentreX() - 3.0f, dot.getCentreY() - 3.0f, 6.0f, 6.0f);
}

void SlotCell::mouseDrag (const juce::MouseEvent& e)
{
    if (downOnDot || ! loaded) return;
    if (! dragging && e.getDistanceFromDragStart() < 6) return;
    dragging = true;
    setMouseCursor (juce::MouseCursor::DraggingHandCursor);
    auto* now = SlotButtons::cellAt (e.getScreenPosition());
    if (now == this) now = nullptr;
    if (hovered != now) { if (hovered != nullptr) hovered->dropHighlight = false, hovered->repaint(); hovered = now; }
    if (hovered != nullptr) { hovered->dropHighlight = true; hovered->dropCopy = isCopyDrag (e.mods); hovered->repaint(); }
}

void SlotCell::mouseUp (const juce::MouseEvent& e)
{
    const bool wasDragging = dragging;
    dragging = false; setMouseCursor (juce::MouseCursor::NormalCursor);
    if (hovered != nullptr) { hovered->dropHighlight = false; hovered->repaint(); }
    auto* target = wasDragging ? SlotButtons::cellAt (e.getScreenPosition()) : nullptr;
    hovered = nullptr;
    if (wasDragging)
    {
        if (target != nullptr && target != this) owner.dropTo (index, target->owner, target->index, isCopyDrag (e.mods));
        return;
    }
    if (e.mods.isPopupMenu() || (downOnDot && dotArea().contains (e.getPosition()))) { owner.menu (index); return; }
    if (getLocalBounds().contains (e.getPosition())) owner.openOrMenu (index);
}

/** Whether the channel a send comes from has its MUTE on (an audio track or an Int Bus of this mixer). */
bool channelMuteOn (AppContext& app, MixerState& m, const juce::Uuid& src)
{
    switch (app.project.kindOf (src))
    {
        case NodeKind::Track:  return m.stripFor (src)->mute.get();
        case NodeKind::IntBus: return m.busFor (src)->mute.get();
        default: break;
    }
    return false;
}

/** 3.39.0: how many channels a send from 'src' carries before it reaches a surround bus: an audio track's own channels (after its inserts), an Int
    Bus's format. A mono or stereo one is placed by the send's surround panner; a wider one goes across channel for channel. */
int sourceChannels (AppContext& app, const MixerState& m, const juce::Uuid& src)
{
    if (auto* t = app.project.findTrack (src)) return t->channelCount();
    return surround::channels (app.project.busFormat (m, src));         // (4.3.0: the bus's format in THIS mixer - its own in an immersive mix)
}

/** 4.3.0 (the immersive mix): where an output really goes - 'Main' (no bus chosen) of an immersive mix is its encoder bus. A null id otherwise
    stays null (a stereo mix's 'Main': its stereo main outputs). */
juce::Uuid realDest (AppContext& app, const MixerState& m, const juce::Uuid& dest)
{
    if (! dest.isNull()) return dest;
    if (auto* enc = app.project.encoderBus (m)) return enc->busId;
    return dest;
}
/** 4.3.0: is this bus the encoder bus of the mixer's immersive mix? */
bool isEncoderBus (AppContext& app, const MixerState& m, const juce::Uuid& bus)
{
    auto* enc = app.project.encoderBus (m);
    return enc != nullptr && enc->busId == bus;
}

/** The plug-in delay of a strip's or bus's slots: the ones before the fader, and (3.40.0) the post-fader one while the project's switch has it in the sound. */
int slotsLatency (AppContext& app, const InsertSlot* slots)
{
    int t = 0;
    for (int i = 0; i < kNumSlots; ++i) t += slots[i].latencySamples();
    if (app.project.postFaderSlots) t += slots[kPostSlot].latencySamples();
    return t;
}

/** 3.39.0: the pans a surround panner follows (mono, left, right) for a send from 'src' in mixer 'mid' - looked up afresh each time (the panner may
    outlive the mixer's window): a track's own pans; a stereo Int Bus is simply left and right. */
std::function<std::array<float, 3>()> pansOf (AppContext& app, const juce::Uuid& mid, const juce::Uuid& src)
{
    auto* a = &app;
    return [a, mid, src]() -> std::array<float, 3>
    {
        if (auto* mx = a->findMixer (mid))
            for (auto& st : mx->stripPool)
                if (st->trackId == src) return { st->pan.get(), st->panL.get(), st->panR.get() };
        return { 0.0f, -1.0f, 1.0f };
    };
}

/** 3.39.0: what happens to a send / an output going from 'src' into 'dest', for a line under its controls ("" = nothing special to say). */
juce::String surroundRouteNote (AppContext& app, const MixerState& m, const juce::Uuid& src, const juce::Uuid& dest)
{
    const auto df = app.project.busFormat (m, dest);
    const int sc = sourceChannels (app, m, src);
    const auto sf = app.project.busFormat (m, src);
    if (surround::isSurround (df) && sc > 2)
        return surround::isSurround (sf) && sf == df ? "Goes across to " + surround::name (df) + " channel for channel."
                                                    : "Goes into " + surround::name (df) + " channel for channel; the speakers it lacks are folded down (as Dolby's downmixes do).";
    if (! surround::isSurround (df) && sc > 2)
        return "Folded down to stereo (Lo/Ro: centre and surrounds at -3 dB, no LFE).";
    return {};
}

/** 3.39.0: changes a bus's channel format (stereo or a surround format) from its strip's menu. Its plug-ins, and those on the sends into it, are told the
    new layout (Project::setBusFormat); the mixers are rebuilt and the engine re-planned from the structure change. Not while recording. */
void changeBusFormat (AppContext& app, const juce::Uuid& id, BusFormat f)
{
    if (app.engine.isRecording()) { showError ("Recording", "A bus's format cannot be changed while recording."); return; }
    auto* b = app.project.findBus (id);
    if (b == nullptr || b->format == f) return;
    const auto name = b->name;
    if (! app.project.setBusFormat (id, f)) { showError ("Bus format", surround::name (f) + " is for an Ext Bus only (the Dolby Atmos Composer's monitor output)."); return; }
    app.setNotice ("'" + name + "' is now " + surround::name (f) + ".");
}

/** A send's own MUTE (in its panel): lit red while the send is muted; a red outline while the channel's MUTE silences it (Follow mute ticked and the
    channel muted), so it is plain why the send is silent although its own button is off. */
class SendMuteButton : public juce::Button
{
public:
    SendMuteButton() : juce::Button ("MUTE") { setClickingTogglesState (true); }
    void setFollowMuted (bool b) { if (b != followMuted) { followMuted = b; repaint(); } }
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        const juce::Colour red (0xffe0312b);
        const bool on = getToggleState();
        auto b = getLocalBounds().toFloat().reduced (1.0f);
        auto base = on ? red : theme::button;
        if (down) base = base.darker (0.2f); else if (over) base = base.brighter (0.12f);
        g.setColour (base); g.fillRoundedRectangle (b, 4.0f);
        if (followMuted && ! on) { g.setColour (red); g.drawRoundedRectangle (b.reduced (1.0f), 4.0f, 2.0f); }
        else { g.setColour (on ? red.darker (0.5f) : theme::border); g.drawRoundedRectangle (b, 4.0f, 1.0f); }
        g.setColour (on ? juce::Colours::white : followMuted ? red.brighter (0.25f) : theme::inkOn (theme::button));
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText ("MUTE", getLocalBounds(), juce::Justification::centred, false);
    }
private:
    bool followMuted = false;
};

juce::TextButton* makeToggle (juce::Component& parent, juce::OwnedArray<juce::TextButton>& list, const juce::String& text, juce::Colour on)
{
    auto* b = list.add (new juce::TextButton (text));
    b->setClickingTogglesState (true);
    b->setColour (juce::TextButton::buttonOnColourId, on);
    parent.addAndMakeVisible (b);
    return b;
}
} // namespace


/** What opens when you click (without dragging) a send dial: the level on a small fader, pre / post fader, the send's own MUTE, and up to two inserts on the send. */
class SendPanel : public juce::Component, private juce::Timer
{
public:
    using ForOthers = std::function<void (const std::function<void (GangMember&)>&)>;
    SendPanel (AppContext& a, MixerState& m, const juce::Uuid& src, const juce::Uuid& dest, std::function<void()> changed, ForOthers others = {}, bool destTrack = false)
        : app (a), mixer (m), srcId (src), destId (dest), onChanged (std::move (changed)), send (*app.project.sendsOf (m, src)->get (dest)),
          slots (a, send.slots, kSendSlots), forOthers (std::move (others)), toTrack (destTrack)
    {
        noModeSwap (fader);
        title.setText (app.project.nodeName (src) + "  >  " + app.project.nodeName (dest), juce::dontSendNotification);
        title.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        addAndMakeVisible (title);
        fader.setSliderStyle (juce::Slider::LinearVertical);
        fader.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 56, 16);
        fader.setRange (kSendOffDb, 6.0, 0.1);
        fader.setSkewFactorFromMidPoint (-18.0);
        fader.setDoubleClickReturnValue (true, 0.0);
        fader.setScrollWheelEnabled (false);                       // (a wheel never moves a fader in the mixer)
        fader.textFromValueFunction = [] (double v) { return v <= kSendOffDb + 0.05 ? juce::String ("off") : juce::String (v, 1) + " dB"; };
        fader.setValue (send.active() ? (double) send.gainDb.get() : (double) kSendOffDb, juce::dontSendNotification);
        fader.onValueChange = [this]
        {
            const float db = fader.getValue() <= kSendOffDb + 0.05 ? -100.0f : (float) fader.getValue();
            const float old = send.active() ? send.gainDb.get() : -100.0f;
            if (app.setSendLevel (mixer, srcId, destId, db) == SendResult::Refused) fader.setValue (kSendOffDb, juce::dontSendNotification);
            else linked ([&] (GangMember& o) { nudgeSend (app, mixer, o.gangId(), destId, old, db, toTrack); });
            if (onChanged) onChanged();
        };
        addAndMakeVisible (fader);
        for (auto* b : { &preButton, &postButton })
        {
            b->setClickingTogglesState (true);
            b->setRadioGroupId (4711);
            b->setColour (juce::TextButton::buttonOnColourId, theme::accent);
            addAndMakeVisible (b);
        }
        preButton.setTooltip ("Take the send BEFORE the channel fader: moving the fader does not change it");
        postButton.setTooltip ("Take the send AFTER the channel fader: it follows the fader");
        preButton.setToggleState (send.pre.get(), juce::dontSendNotification);
        postButton.setToggleState (! send.pre.get(), juce::dontSendNotification);
        preButton.onClick  = [this] { send.pre.set (true);  linkedSend ([] (SendState& o) { o.pre.set (true); });  app.project.markDirty(); if (onChanged) onChanged(); };
        postButton.onClick = [this] { send.pre.set (false); linkedSend ([] (SendState& o) { o.pre.set (false); }); app.project.markDirty(); if (onChanged) onChanged(); };
        followMute.setButtonText ("Follow mute");
        followMute.setToggleState (send.followMute.get(), juce::dontSendNotification);
        followMute.setTooltip ("Ticked: muting the channel mutes this send too, whether it is taken before or after the fader. "
                               "Not ticked: the send carries on when the channel is muted (a solo elsewhere still silences it).");
        followMute.onClick = [this]
        {
            const bool on = followMute.getToggleState();
            send.followMute.set (on); linkedSend ([on] (SendState& o) { o.followMute.set (on); });
            app.project.markDirty(); refreshMute(); if (onChanged) onChanged();
        };
        addAndMakeVisible (followMute);
        muteButton.setTooltip ("Mutes this send only (its level is kept). Lit red: muted. A red outline: the channel's own MUTE is silencing it (Follow mute is ticked).");
        muteButton.setToggleState (send.mute.get(), juce::dontSendNotification);
        muteButton.onClick = [this]
        {
            const bool on = muteButton.getToggleState();
            send.mute.set (on); linkedSend ([on] (SendState& o) { o.mute.set (on); });
            app.project.markDirty(); if (onChanged) onChanged();
        };
        addAndMakeVisible (muteButton);
        insertsCaption.setText ("Inserts on this send only", juce::dontSendNotification);
        insertsCaption.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        insertsCaption.setColour (juce::Label::textColourId, theme::dimText);
        addAndMakeVisible (insertsCaption); addAndMakeVisible (slots);
        // 3.39.0: into a surround bus - a mono or stereo channel is placed by this send's panner; a wider one goes across (the note says how)
        const auto df = app.project.busFormat (m, dest);
        if (! destTrack && surround::isSurround (df) && sourceChannels (app, m, src) <= 2)
        {
            ImmersivePanner::Options po;                                  // 4.3.0: into the encoder bus of an immersive mix - an object, or in the bed
            po.intoEncoder = isEncoderBus (app, m, dest);
            po.routingChanged = [a = &app] { a->engine.rebuildPlan(); };
            panner = std::make_unique<ImmersivePanner> (send, df, sourceChannels (app, m, src), pansOf (app, m.id, src), [this] { app.project.markDirty(); },
                                                        [a = &app, mid = m.id] { return a->findMixer (mid) != nullptr; }, std::move (po));
            addAndMakeVisible (*panner);
        }
        else if (const auto note = surroundRouteNote (app, m, src, dest); note.isNotEmpty())
        {
            routeNote.setText (note, juce::dontSendNotification);
            routeNote.setFont (juce::FontOptions (10.5f));
            routeNote.setColour (juce::Label::textColourId, theme::dimText);
            routeNote.setJustificationType (juce::Justification::topLeft);
            addAndMakeVisible (routeNote);
        }
        refreshMute();
        startTimerHz (8);                                           // (the channel's MUTE may change while this is open)
        setSize (250 + (panner != nullptr ? panner->getWidth() : 0), juce::jmax (254 + (routeNote.isVisible() ? 34 : 0), panner != nullptr ? panner->getHeight() : 0));
    }
    void paint (juce::Graphics& g) override { g.fillAll (theme::row); }
    void resized() override
    {
        auto r = getLocalBounds();
        if (panner != nullptr) panner->setBounds (r.removeFromRight (panner->getWidth()));
        r = r.reduced (8);
        if (routeNote.isVisible()) routeNote.setBounds (r.removeFromBottom (32));
        title.setBounds (r.removeFromTop (20));
        r.removeFromTop (4);
        fader.setBounds (r.removeFromLeft (70));
        r.removeFromLeft (8);
        auto pp = r.removeFromTop (28);
        preButton.setBounds (pp.removeFromLeft (pp.getWidth() / 2).reduced (1));
        postButton.setBounds (pp.reduced (1));
        r.removeFromTop (4);
        muteButton.setBounds (r.removeFromTop (28));
        r.removeFromTop (2);
        followMute.setBounds (r.removeFromTop (24));
        r.removeFromTop (6);
        insertsCaption.setBounds (r.removeFromTop (16));
        slots.setBounds (r.removeFromTop (kSendSlots * 28));
    }
private:
    /** fn on every strip linked to this one right now (Shift + Alt held), and their strips shown again afterwards. */
    void linked (const std::function<void (GangMember&)>& fn)
    {
        if (! forOthers) return;
        forOthers ([&] (GangMember& o) { fn (o); o.gangRefresh(); });
    }
    /** fn on the same send (to the same place) of every linked strip; a send to an audio track only where that strip already has one. */
    void linkedSend (const std::function<void (SendState&)>& fn)
    {
        linked ([&] (GangMember& o)
        {
            auto* l = app.project.sendsOf (mixer, o.gangId());
            if (l == nullptr || o.gangId() == destId) return;
            auto* s = toTrack ? l->find (destId) : l->get (destId);
            if (s != nullptr && (! toTrack || s->active())) fn (*s);
        });
    }
    void refreshMute()
    {
        if (muteButton.getToggleState() != send.mute.get()) muteButton.setToggleState (send.mute.get(), juce::dontSendNotification);
        muteButton.setFollowMuted (send.followMute.get() && channelMuteOn (app, mixer, srcId));
    }
    void timerCallback() override
    {
        bool alive = false;                                         // (the mixer deleted while this is open: close instead of reading it)
        for (auto& m : app.project.mixers) if (m.get() == &mixer) alive = true;
        if (! alive) { stopTimer(); if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss(); return; }
        refreshMute();
    }
    AppContext& app; MixerState& mixer; juce::Uuid srcId, destId; std::function<void()> onChanged; SendState& send;
    juce::Label title, insertsCaption; juce::Slider fader; juce::TextButton preButton { "PRE" }, postButton { "POST" };
    juce::ToggleButton followMute;
    SendMuteButton muteButton;
    SlotButtons slots;
    ForOthers forOthers; bool toTrack = false;
    std::unique_ptr<ImmersivePanner> panner;                       // 3.39.0: into a surround bus (4.3.0: the 3D panner)
    juce::Label routeNote;
};

/** A rotary dial that sends a channel to another channel: drag up / down to change the level, click once for the details.
    The arc of the dial takes the colour of the channel it sends to. */
class SendDial : public juce::Component, private juce::Timer
{
public:
    SendDial (AppContext& a, MixerState& m, const juce::Uuid& src, const juce::Uuid& dest, bool toTrack)
        : app (a), mixer (m), srcId (src), destId (dest), destName (app.project.nodeName (dest)), destIsTrack (toTrack)
    {
        noModeSwap (knob);
        pulse.what = &knob;
        styleCaption (label, {}, juce::Justification::centred);
        label.setFont (juce::FontOptions (9.0f, juce::Font::bold));
        addAndMakeVisible (label);
        styleField (value, 9.0f, false);
        addAndMakeVisible (value);
        knob.setSliderStyle (juce::Slider::RotaryVerticalDrag);
        knob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        knob.setRange (kSendOffDb, 6.0, 0.1);
        knob.onValueChange = [this]
        {
            const float db = knob.getValue() <= kSendOffDb + 0.05 ? -100.0f : (float) knob.getValue();
            showValue();
            auto* l = app.project.sendsOf (mixer, srcId);
            auto* s0 = l != nullptr ? l->find (destId) : nullptr;
            const float old = s0 != nullptr && s0->active() ? s0->gainDb.get() : -100.0f;
            if (app.setSendLevel (mixer, srcId, destId, db) == SendResult::Refused) refuse();
            else if (forOthers) forOthers ([&] (GangMember& o) { nudgeSend (app, mixer, o.gangId(), destId, old, db, destIsTrack); o.gangRefresh(); });   // linked strips (Shift + Alt)
        };
        knob.onClickWithoutDrag = [this] { openPanel(); };
        juce::Component::SafePointer<SendDial> safe (this);
        // 4.2.14 (asked for on 9 December 2026: "double clicking on the ... knob itself should make the level toggle between 0dB and -infdB. At the
        // moment it opens the type in box - that should only appear if clicking the level send display box (the black area where the number is
        // written"): a double-click on the dial switches the send off, or - when it is off - on at 0 dB. (3.43.0 had it open the box.)
        knob.onDoubleClick = [safe] { if (safe != nullptr) safe->toggleOffOrUnity(); };
        knob.setDoubleClickReturnValue (true, 0.0, juce::ModifierKeys::ctrlModifier);      // Ctrl + click: 0 dB (as the faders and pans)
        addAndMakeVisible (knob);
        valueClick = std::make_unique<valueentry::ReadoutClick> (value, false, [safe] { if (safe != nullptr) safe->askValue(); });   // a click on the number under the dial: the box to type the level in
        value.setTooltip ("Click to type the send's level in dB (or \"off\").");
        refreshFromModel();
    }
    void refreshFromModel()
    {
        auto* l = app.project.sendsOf (mixer, srcId);
        auto* s = l != nullptr ? l->find (destId) : nullptr;
        const double v = s != nullptr && s->active() ? (double) s->gainDb.get() : (double) kSendOffDb;
        if (std::abs (knob.getValue() - v) > 0.05) knob.setValue (v, juce::dontSendNotification);
        showValue();
        // 3.50.0 (asked for on 10 November 2026): the band round the dial fills with GREEN as the send is turned up. It was drawn in the colour of the
        // channel the send goes to - a navy bus on the dial's dark ring could not be seen at all, so the band seemed never to fill.
        const auto arc = (juce::int64) juce::Colour (0xff3ecf5e).getARGB();
        if ((juce::int64) knob.getProperties().getWithDefault ("arc", (juce::int64) 0) != arc) { knob.getProperties().set ("arc", arc); knob.repaint(); }
        // taken before the fader: a yellow square round the dial (the name stays the name). Its own MUTE: the whole ring pulses red (3.50.0; it went grey)
        // and the read-out says MUTE; silenced by the channel's MUTE (Follow mute ticked): a red outline round the read-out
        const bool pre = s != nullptr && s->pre.get(), own = s != nullptr && s->mute.get();
        const bool byChannel = s != nullptr && ! own && s->followMute.get() && channelMuteOn (app, mixer, srcId);
        if ((bool) knob.getProperties().getWithDefault ("pre", false) != pre || (bool) knob.getProperties().getWithDefault ("muted", false) != own)
        {
            knob.getProperties().set ("pre", pre); knob.getProperties().set ("muted", own); knob.repaint();
        }
        if (own != ownMute || byChannel != channelMute) { ownMute = own; channelMute = byChannel; showValue(); }
        if (own) pulse.startTimerHz (15); else pulse.stopTimer();                // (the pulsing ring is drawn again while the send is muted)
        if (! refused)
        {
            label.setText (destName + (s != nullptr && ! s->followMute.get() ? " *" : ""), juce::dontSendNotification);
            label.setColour (juce::Label::textColourId, s != nullptr && s->active() ? mixTheme().text : mixTheme().dim);
        }
        knob.setTooltip ("Send to " + destName + ". Drag up / down to change; double-click: off, or - when it is off - on at 0 dB; click the number under it to type a level; Ctrl + click for 0 dB; click once for pre / post fader, MUTE, inserts and a fader. "
                         + (pre ? "(Taken before the fader: the yellow square.)" : "(Taken after the fader.)")
                         + (own ? " MUTED (its own MUTE, in the panel)." : byChannel ? " Silenced by the channel's MUTE (red outline)." : "")
                         + (s != nullptr && ! s->followMute.get() ? " * = does not follow mute: it carries on when the channel is muted." : "")
                         + (! destIsTrack && app.project.faderFeeds (mixer, srcId, destId)
                                ? " NOTE: the fader already sends this channel here (its output), so this dial adds a second copy. Turned off, it is left out the next time this mixer is opened." : ""));
    }
    void resized() override
    {
        auto r = getLocalBounds();
        label.setBounds (r.removeFromTop (11));
        value.setBounds (r.removeFromBottom (12).withSizeKeepingCentre (38, 12));
        knob.setBounds (r.withSizeKeepingCentre (juce::jmin (r.getWidth(), r.getHeight()), r.getHeight()));
    }
private:
    /** One click (no drag) opens the send's panel, but only once it is clear that no second click is coming: a double-click types a level instead. */
    struct Knob : public valueentry::TypedSlider, private juce::Timer
    {
        std::function<void()> onClickWithoutDrag;
        void mouseDown (const juce::MouseEvent& e) override { if (e.getNumberOfClicks() > 1) { stopTimer(); secondClick = true; } valueentry::TypedSlider::mouseDown (e); }
        void mouseDoubleClick (const juce::MouseEvent& e) override { stopTimer(); secondClick = true; valueentry::TypedSlider::mouseDoubleClick (e); }
        void mouseUp (const juce::MouseEvent& e) override
        {
            const bool dragged = e.mouseWasDraggedSinceMouseDown();
            juce::Slider::mouseUp (e);
            if (secondClick) { secondClick = false; return; }
            if (! dragged && ! e.mods.isPopupMenu() && ! e.mods.isCtrlDown() && onClickWithoutDrag) startTimer (juce::MouseEvent::getDoubleClickTimeout() + 60);   // (3.43.0: Ctrl + click is 0 dB, not the panel)
        }
        void timerCallback() override { stopTimer(); if (onClickWithoutDrag) onClickWithoutDrag(); }
        bool secondClick = false;
    };
    /** 4.2.14: a double-click on the dial - a send that is on (at any level) goes off; one that is off comes on at 0 dB. */
    void toggleOffOrUnity()
    {
        knob.setValue (knob.getValue() <= kSendOffDb + 0.05 ? 0.0 : (double) kSendOffDb, juce::sendNotificationSync);
    }
    void askValue()
    {
        const double v = knob.getValue();
        juce::Component::SafePointer<SendDial> safe (this);
        valueentry::ask (knob, "Send level in dB (or off)", v <= kSendOffDb + 0.05 ? juce::String ("off") : juce::String (v, 1), [safe] (const juce::String& t)
        {
            double db = 0.0;
            if (safe != nullptr && valueentry::parseDb (t, (double) kSendOffDb, (double) kSendOffDb, 6.0, db)) safe->knob.setValue (db, juce::sendNotificationSync);
        });
    }
    void showValue()
    {
        const double v = knob.getValue();
        const juce::Colour red (0xffe0312b);
        value.setText (ownMute ? juce::String ("MUTE") : v <= kSendOffDb + 0.05 ? juce::String ("off") : juce::String (v, 1), juce::dontSendNotification);
        value.setColour (juce::Label::textColourId, ownMute ? red.brighter (0.2f) : v <= kSendOffDb + 0.05 ? mixTheme().dim : mixTheme().text);
        value.setColour (juce::Label::outlineColourId, channelMute ? red : mixTheme().line);
    }
    void refuse()
    {
        knob.setValue (kSendOffDb, juce::dontSendNotification);
        refused = true;
        label.setText ("no loops!", juce::dontSendNotification);
        label.setColour (juce::Label::textColourId, juce::Colour (0xffe03a2c));
        startTimer (1500);
    }
    void timerCallback() override { stopTimer(); refused = false; refreshFromModel(); }
    void openPanel()
    {
        auto* l = app.project.sendsOf (mixer, srcId);
        if (l == nullptr) return;
        auto safe = juce::Component::SafePointer<SendDial> (this);
        auto panel = std::make_unique<SendPanel> (app, mixer, srcId, destId, [safe] { if (safe != nullptr) safe->refreshFromModel(); }, forOthers, destIsTrack);
        juce::CallOutBox::launchAsynchronously (std::move (panel), getScreenBounds(), nullptr);
    }
    AppContext& app; MixerState& mixer; juce::Uuid srcId, destId; juce::String destName; bool destIsTrack = false;
    bool refused = false, ownMute = false, channelMute = false;
    juce::Label label, value; Knob knob;
    struct Pulse : juce::Timer { juce::Component* what = nullptr; void timerCallback() override { if (what != nullptr) what->repaint(); } ~Pulse() override { stopTimer(); } } pulse;     // 3.50.0: a muted send's ring pulses
    std::unique_ptr<valueentry::ReadoutClick> valueClick;      // 3.43.0: (after 'value': it goes first)
public:
    /** Set by a channel strip: runs a function on every strip linked to it right now (Shift + Alt held, see StripGang). */
    SendPanel::ForOthers forOthers;
};

// ============================================================================ strips
/** The frame every strip shares: a coloured bar on top (what kind of channel), a coloured name plate at the bottom, and between them
    recessed wells and thin section headers - all one pixel fine. Click either coloured bar to choose the channel's colour. */
class StripBase : public juce::Component, public juce::SettableTooltipClient
{
public:
    StripBase (AppContext* a, const juce::Uuid& id) : appPtr (a), nodeId (id)
    {
        if (a != nullptr) setTooltip ("Click the coloured bar to change this channel's colour (it is used in the take and edit windows too)");
        addAndMakeVisible (topPane); topPane.addAndMakeVisible (topContent);           // 3.26.0: the section above the fader line (it scrolls when it does not fit)
        topPane.setInterceptsMouseClicks (false, true); topContent.setInterceptsMouseClicks (false, true);     // (their own empty space is the strip's: its tooltip, the wheel)

        // 3.28.0: the box that renames a bus from its name plate (hidden until a double-click on the plate; see startPlateRename)
        plateEd.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        plateEd.setJustification (juce::Justification::centred);
        plateEd.setSelectAllWhenFocused (true);
        plateEd.onReturnKey = [this] { endPlateRename (true); };              // Enter: keep the new name
        plateEd.onEscapeKey = [this] { endPlateRename (false); };             // Esc: back to the old one
        plateEd.onFocusLost = [this] { endPlateRename (true); };              // a click elsewhere keeps it too (as the VCA and mixer name boxes do)
        addChildComponent (plateEd);
        plateTimer.fn = [this]
        {   // the second click of a double-click did not come: it was a single click on the plate, which picks the colour as before
            if (moveArmed && isMouseButtonDown()) { pickOnUp = plateRect(); return; }     // 3.58.0: still held - it may become a drag (see onMoveDrag)
            if (appPtr != nullptr && ! nodeId.isNull() && isShowing())
                showColourPickerAt (*appPtr, nodeId, plateRect().translated (getScreenX(), getScreenY()));
        };
    }
    ~StripBase() override
    {
        // (the box's callbacks reach this strip: they are cut before the box goes, so none can run on a half-destroyed strip)
        plateTimer.stopTimer(); plateTimer.fn = nullptr;
        plateEd.onReturnKey = nullptr; plateEd.onEscapeKey = nullptr; plateEd.onFocusLost = nullptr;
    }
    virtual void refreshFromModel() {}
    virtual void tick() {}
    virtual void resetPeaks() {}
    /** False for a strip without a fader (the METERS strip): the fader line does not cross it. */
    virtual bool hasFader() const { return true; }
    const juce::Uuid& getNodeId() const noexcept { return nodeId; }
    /** 3.58.0: set by the mixer window on a strip that can be moved sideways among the others (an Int Bus, an Ext Bus that is not a main output, a
        VCA): its coloured bar or its name plate dragged left or right moves it (phase 1: the mouse moved, 2: let go there; e is this strip's). A
        click that does not move still picks the colour, as the button comes up. */
    std::function<void (StripBase&, const juce::MouseEvent&, int phase)> onMoveDrag;
    /** 3.58.0: with onMoveDrag - the moves in the name plate's right-click menu: kMoveNext = next to the strips that feed it (a VCA: the strips it
        controls), kMoveBack = back to its usual place; isMoved says whether it has been moved. */
    static constexpr int kMoveNext = 9001, kMoveBack = 9002;
    std::function<void (int)> onMoveCommand;
    std::function<void()> onRoomView;                              // 4.3.0: the encoder bus's strip - opens the mixer's room view
    std::function<bool()> isMoved;
    static juce::String moveHint() { return ". Drag the coloured bar or the name sideways to move this strip (right-click the name: next to the strips that feed it, or back)"; }
    /** 4.2.14: every strip can be PINNED - kept in an area of its own at the left or the right of the window while the others scroll. Dragged
        there (onMoveDrag is set for every strip now; 'canMoveAmongStrips' says whether it can also change places: a bus or a VCA), or from
        the name plate's menu: kPinLeft / kPinRight / kUnpin go to onMoveCommand; pinnedWhere says where it is (0 not, 1 left, 2 right). */
    static constexpr int kPinLeft = 9003, kPinRight = 9004, kUnpin = 9005;
    static bool isMoveCommand (int r) { return r >= kMoveNext && r <= kUnpin; }
    bool canMoveAmongStrips = false;
    std::function<int()> pinnedWhere;
    static juce::String pinHint() { return ". Drag the coloured bar sideways to the left or right edge of the mixer to pin this strip there (or right-click the name)"; }
    /** 3.26.0: the mixer's layout (rows, fader height, the part of the top section in sight); resized() follows it. */
    void setLayout (const StripLayout& L) { layout = L; }
    /** 3.26.0: the section above the fader line scrolled (the same on every strip): only moved, nothing laid out again. */
    void setTopScroll (int sc)
    {
        layout.topScroll = juce::jlimit (0, juce::jmax (0, topContent.getHeight() - topPane.getHeight()), sc);
        topContent.setTopLeftPosition (topContent.getX(), -layout.topScroll);
    }

    /** The recessed wells (around the fader, the insert slots, the send dials) and the section titles with their line, in the strip's colour. */
    static void paintWells (juce::Graphics& g, const std::vector<juce::Rectangle<int>>& wellList, const std::vector<std::pair<juce::String, juce::Rectangle<int>>>& sectionList, juce::Colour c0)
    {
        const auto& t = mixTheme();
        for (auto& w : wellList) { g.setColour (t.well.interpolatedWith (c0, t.ground ? 0.13f : 0.10f)); theme::fillBox (g, w); g.setColour (t.soft.interpolatedWith (c0, 0.3f)); theme::drawBox (g, w); }
        g.setFont (juce::FontOptions (8.5f, juce::Font::bold));
        for (auto& s : sectionList)
        {
            const int tw = juce::GlyphArrangement::getStringWidthInt (juce::FontOptions (8.5f, juce::Font::bold), s.first);
            g.setColour (t.dim); g.drawText (s.first, s.second.getX(), s.second.getY(), tw + 2, s.second.getHeight(), juce::Justification::centredLeft, false);
            g.setColour (t.soft.interpolatedWith (c0, 0.3f)); g.fillRect (s.second.getX() + tw + 6, s.second.getCentreY(), juce::jmax (0, s.second.getWidth() - tw - 6), 1);
        }
    }

    juce::Colour colour() const { return appPtr != nullptr ? chan::of (appPtr->project, nodeId) : juce::Colour (0xff8a909a); }

    void paint (juce::Graphics& g) override
    {
        lastLook = lookKey();
        const auto& t = mixTheme();
        auto b = getLocalBounds();
        const auto c0 = colour();
        const float rad = 6.0f;                                                                                   // the strips have rounded corners
        g.setColour (t.strip.interpolatedWith (c0, t.ground ? 0.22f : 0.16f)); g.fillRoundedRectangle (b.toFloat(), rad);   // the strip itself is tinted with the channel colour
        paintWells (g, wells, sections, c0);
        if (! dividerRect.isEmpty())
        {   // 3.26.0: the fader line - a groove across the strip, with a grip in its middle (dragged up for taller faders)
            const int y = dividerRect.getCentreY(), x0 = dividerRect.getX() + 3, w = dividerRect.getWidth() - 6;
            g.setColour (t.line); g.fillRect (x0, y - 1, w, 1);
            g.setColour (t.soft.interpolatedWith (c0, 0.3f)); g.fillRect (x0, y, w, 1);
            g.setColour (t.dim);
            for (int k = -1; k <= 1; ++k) g.fillEllipse ((float) dividerRect.getCentreX() + (float) k * 6.0f - 1.5f, (float) y - 1.5f, 3.0f, 3.0f);
        }
        g.setColour (t.line); g.drawRoundedRectangle (b.toFloat().reduced (0.5f), rad, 1.0f);

        const auto c = c0;
        auto band = bandRect();
        {   // the coloured bar at the top follows the rounded corners
            juce::Path bp; bp.addRoundedRectangle ((float) band.getX(), (float) band.getY(), (float) band.getWidth(), (float) band.getHeight(), rad - 1.0f, rad - 1.0f,
                                                    band.getY() <= 1, band.getY() <= 1, false, false);
            g.setColour (c); g.fillPath (bp);
        }
        g.setColour (c.brighter (0.45f));        g.fillRect (band.getX() + 3, band.getY(), band.getWidth() - 6, 1);
        g.setColour (c.darker (0.45f));          g.fillRect (band.getX(), band.getBottom() - 1, band.getWidth(), 1);
        g.setColour (chan::textOn (c));          g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
        g.drawText (bandText(), band.reduced (4, 0), juce::Justification::centredLeft, true);
        if (const auto vm = vcaMask(); vm != 0 && appPtr != nullptr)            // the VCAs that control this strip: a glowing number each, at the right of the coloured bar
        {
            const int d = 12; int x = band.getRight() - 3 - d;
            for (int n = kMaxVcas; n-- > 0 && x > band.getX() + 28;)
            {
                if (! (vm & (1u << n))) continue;
                const auto* vd = appPtr->project.vcaByNumber (n + 1);
                const juce::Colour vc = vd != nullptr && vd->colour != 0 ? juce::Colour (vd->colour) : chan::automaticFor (NodeKind::Vca);
                const auto cc = juce::Rectangle<float> ((float) x, (float) band.getCentreY() - d * 0.5f, (float) d, (float) d);
                for (int k = 3; k >= 1; --k) { g.setColour (vc.withAlpha (0.16f)); g.fillEllipse (cc.expanded ((float) k * 1.3f)); }       // the glow
                g.setColour (vc.brighter (0.2f)); g.fillEllipse (cc);
                g.setColour (juce::Colours::white.withAlpha (0.9f)); g.drawEllipse (cc, 0.8f);
                g.setColour (chan::textOn (vc)); g.setFont (juce::FontOptions (n + 1 > 9 ? 7.5f : 9.0f, juce::Font::bold));
                g.drawText (juce::String (n + 1), cc.toNearestInt(), juce::Justification::centred, false);
                x -= d + 4;
            }
        }

        if (const int lat = shownLatency(); lat >= 0)
        {
            const bool zero = lat == 0;
            const auto al = alignText();
            if (al.isNotEmpty())                                                 // a spot mic lined up with the main pair: its delay, then any plug-in delay
            {
                auto lr = latencyRect();
                g.setColour (theme::accent); g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
                g.drawText (zero ? al : al + "  " + juce::String (lat) + " smp", lr, juce::Justification::centred, false);
            }
            else
            {
                g.setColour (zero ? t.dim : t.text);
                g.setFont (juce::FontOptions (9.5f, zero ? juce::Font::plain : juce::Font::bold));
                g.drawText (juce::String (lat) + (lat == 1 ? " sample" : " samples"), latencyRect(), juce::Justification::centred, false);
            }
        }
        if (appPtr != nullptr)
        {
            auto plate = plateRect();
            {   // the name plate at the bottom follows the rounded corners too (it used to be square and covered them)
                juce::Path pp; pp.addRoundedRectangle ((float) plate.getX(), (float) plate.getY(), (float) plate.getWidth(), (float) plate.getHeight(), rad - 1.0f, rad - 1.0f,
                                                        false, false, plate.getBottom() >= getHeight() - 1, plate.getBottom() >= getHeight() - 1);
                g.setColour (c); g.fillPath (pp);
            }
            g.setColour (c.brighter (0.45f));    g.fillRect (plate.getX(), plate.getY(), plate.getWidth(), 1);
            g.setColour (c.darker (0.45f));      g.fillRect (plate.getX() + (int) rad, plate.getBottom() - 1, plate.getWidth() - 2 * (int) rad, 1);
            {   // the strip's outline again over the plate, so its rounded bottom edge stays crisp
                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (plate.expanded (1, 1));
                g.setColour (t.line); g.drawRoundedRectangle (b.toFloat().reduced (0.5f), rad, 1.0f);
            }
            g.setColour (chan::textOn (c));      g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
            g.drawFittedText (plateText(), plate.reduced (3, 2), juce::Justification::centred, 2, 0.85f);
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        moveArmed = moving = false; pickOnUp = {};
        if (appPtr == nullptr || nodeId.isNull()) return;
        if (plateRect().contains (e.getPosition()) && plateClicked (e)) return;          // an audio track's name plate: selects it (see StripGang)
        const bool onPlate = plateRect().contains (e.getPosition());
        const auto area = bandRect().contains (e.getPosition()) ? bandRect() : onPlate ? plateRect() : juce::Rectangle<int>();
        if (area.isEmpty()) return;
        moveArmed = onMoveDrag != nullptr && ! e.mods.isPopupMenu();                    // 3.58.0: a drag from here moves the strip sideways
        if (onPlate && plateRenamable() && ! e.mods.isPopupMenu())
        {   // 3.28.0: a bus's name plate - a double-click renames the bus, so a single click's colour picker waits until a second click can no longer
            // come (otherwise the picker would pop up under the first click of every double-click). The coloured bar at the top still opens it at once.
            if (e.getNumberOfClicks() >= 2) { plateTimer.stopTimer(); moveArmed = false; startPlateRename(); }
            else if (plateSelects()) selectOnUp = true;                                   // 4.2.15: an Int Bus's name selects it (when let go without a drag); its colour is on the coloured bar
            else plateTimer.startTimer (juce::MouseEvent::getDoubleClickTimeout() + 20);
            return;
        }
        if (moveArmed) { pickOnUp = area; return; }                                     // (a strip that can move: the picker waits for the release)
        showColourPickerAt (*appPtr, nodeId, area.translated (getScreenX(), getScreenY()), colourAlso());
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! moveArmed || onMoveDrag == nullptr) return;
        if (! moving)
        {
            if (std::abs (e.getDistanceFromDragStartX()) < 6) return;
            moving = true; pickOnUp = {}; selectOnUp = false; plateTimer.stopTimer();
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
            juce::Component::beginDragAutoRepeat (40);                                  // (the view goes on scrolling while the mouse rests at its edge)
        }
        onMoveDrag (*this, e, 1);
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        const bool wasMoving = moving, select = selectOnUp;
        const auto pick = pickOnUp;
        moveArmed = moving = selectOnUp = false; pickOnUp = {};
        if (wasMoving)
        {
            setMouseCursor (juce::MouseCursor::NormalCursor);
            if (auto fn = onMoveDrag) fn (*this, e, 2);                                  // (the window is rebuilt afterwards, this strip with it)
            return;
        }
        if (select) { plateSelect (e.mods); return; }
        if (! pick.isEmpty() && appPtr != nullptr && ! nodeId.isNull())
            showColourPickerAt (*appPtr, nodeId, pick.translated (getScreenX(), getScreenY()), colourAlso());
    }
    /** Selected strips have an outline: thin while they are only selected, bold and orange while Shift + Alt link them. */
    void paintOverChildren (juce::Graphics& g) override
    {
        const int look = gangLook();
        if (look == 0) return;
        const auto c = look == 2 ? juce::Colour (0xffff9f1c) : juce::Colour (0xff29b6ff);
        g.setColour (c); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (look == 2 ? 1.5f : 1.0f), 6.0f, look == 2 ? 3.0f : 2.0f);
        if (look == 2) { g.setColour (c.withAlpha (0.10f)); g.fillRoundedRectangle (getLocalBounds().toFloat().reduced (2.0f), 6.0f); }
    }

protected:
    /** A click on the name plate: true if the strip dealt with it (else it is the colour picker, as on the coloured bar). */
    virtual bool plateClicked (const juce::MouseEvent&) { return false; }
    /** 3.28.0: true for a strip whose name plate renames it on a double-click (the Int and Ext Bus strips: nodeId is the bus). */
    virtual bool plateRenamable() const { return false; }
    /** 4.2.15: true for a renamable plate that SELECTS the strip on a click (an Int Bus) instead of opening the colour picker; plateSelect does it. */
    virtual bool plateSelects() const { return false; }
    virtual void plateSelect (const juce::ModifierKeys&) {}
    /** 0: not selected; 1: selected; 2: selected and linked right now (Shift + Alt held). */
    virtual int gangLook() const { return 0; }
    /** 3.58.0: the other channels that take the colour chosen from this strip's coloured bar (the strips linked to it right now). */
    virtual std::vector<juce::Uuid> colourAlso() const { return {}; }
    virtual juce::String bandText() const { return {}; }
    virtual juce::String plateText() const { return {}; }
    juce::Rectangle<int> bandRect() const  { return { 1, 1, getWidth() - 2, kBandH }; }
    juce::Rectangle<int> plateRect() const { return { 1, getHeight() - 1 - kPlateH, getWidth() - 2, kPlateH }; }

    /** The area between the two coloured bars, with a little air on each side. */
    juce::Rectangle<int> body() const { return getLocalBounds().withTrimmedTop (1 + kBandH + 3).withTrimmedBottom (1 + kPlateH + 3 + (shownLatency() >= 0 ? kLatH : 0)).reduced (4, 0); }
    /** Delay compensation: the samples this channel's plug-ins hold the sound back by (-1: this kind of strip shows nothing). */
    virtual int shownLatency() const { return -1; }
    /** A spot mic's alignment delay now in force ("+3.42 ms"), or nothing. */
    virtual juce::String alignText() const { return {}; }
    /** The VCAs that control this strip (bit n = VCA n+1): they are drawn as glowing numbers on the coloured bar. */
    virtual juce::uint32 vcaMask() const { return 0; }
    /** Everything paint() draws that can change between two refreshes. */
    juce::String lookKey() const
    {
        return juce::String ((juce::int64) colour().getARGB()) + "|" + bandText() + "|" + plateText() + "|" + juce::String ((juce::int64) vcaMask()) + "|"
             + juce::String (shownLatency()) + "|" + alignText() + "|" + juce::String (gangLook()) + (mixTheme().ground ? "|g" : "|d");
    }
    /** repaint() only when what paint() draws has changed (3.27.1: the 3 Hz pass used to repaint every strip whether or not anything had, so a big mixer
        was redrawn in full three times a second with nothing happening). A repaint asked for by anything else still happens as before. */
    void repaintIfLookChanged() { const auto k = lookKey(); if (k != lastLook) { lastLook = k; repaint(); } }
    juce::String lastLook;
    void setLatencyTip (int own, const MixerState& m)
    {
        if (appPtr == nullptr) return;
        const double sr = appPtr->engine.getSampleRate() > 0 ? appPtr->engine.getSampleRate() : 48000.0;
        setTooltip ("Click the coloured bar to change this channel's colour (it is used in the take and edit windows too)"
                    + juce::String (plateRenamable() ? ". Double-click the name at the bottom to rename it" : "") + (canMoveAmongStrips ? moveHint() : juce::String()) + (onMoveDrag ? pinHint() : juce::String()) + "\n\n"
                    "Plug-in delay of this channel: " + juce::String (own) + " samples (" + juce::String (own * 1000.0 / sr, 2) + " ms). Fermata holds the shorter paths back by the same "
                    "amount (delay compensation), so everything stays in time. Longest path in this mixer: " + juce::String (appPtr->engine.mixerLatency (&m)) + " samples.");
    }
    juce::Rectangle<int> latencyRect() const { return { 1, getHeight() - 1 - kPlateH - kLatH, getWidth() - 2, kLatH }; }

    /** 3.26.0: lays out the frame of a fader strip from 'layout': the part of the top section in sight (topPane; its controls are children of topContent
        and go in 'content' - x as in the strip, y from 0 at the top of the section), the fader line, and below it the pans, the fader, M / S and the
        rows under them. alignLat: a strip without the plug-in delay line keeps its room, so its fader lines up with the others. */
    struct Parts { juce::Rectangle<int> content, pans, ms, fader, out, post; };     // post: 3.40.0, the post-fader slot's row (empty while the project's switch is off)
    Parts layoutFrame (bool alignLat = false)
    {
        wells.clear(); sections.clear(); topWells.clear(); topSections.clear();
        auto r = body();
        if (alignLat && shownLatency() < 0) r = r.withTrimmedBottom (kLatH);
        Parts p;
        p.out = r.removeFromBottom (kOutRowH); r.removeFromBottom (3);
        if (layout.postRow) { p.post = r.removeFromBottom (kPostRowH); r.removeFromBottom (3); }    // 3.40.0: under the fader, above the output (what it feeds)
        p.ms = r.removeFromBottom (kMSH); r.removeFromBottom (3);                                    // 3.58.0: M / S under the fader (they were above it)
        p.fader = r.removeFromBottom (juce::jmin (layout.faderH, juce::jmax (0, r.getHeight()))); r.removeFromBottom (4);
        p.pans = r.removeFromBottom (layout.panRows * kPanRowH);
        dividerRect = r.removeFromBottom (kDividerH).withX (1).withWidth (getWidth() - 2);
        topPane.setBounds (1, r.getY(), getWidth() - 2, juce::jmax (0, r.getHeight()));
        const int contentH = layout.topContentH();
        layout.topScroll = juce::jlimit (0, juce::jmax (0, contentH - topPane.getHeight()), layout.topScroll);
        topContent.setBounds (-1, -layout.topScroll, getWidth(), contentH);           // (x - 1: inside the pane, x is the same as in the strip)
        p.content = juce::Rectangle<int> (r.getX(), 0, r.getWidth(), contentH);
        return p;
    }
    /** 3.40.0: the post-fader slot in its row (Parts::post) with a well around it, or hidden while the project's switch is off (layout.postRow). */
    void placePostSlot (juce::Component& c, juce::Rectangle<int> r)
    {
        c.setVisible (layout.postRow);
        if (! layout.postRow) return;
        wells.push_back (r.expanded (2, 0));
        c.setBounds (r.reduced (0, 1));
    }

    AppContext* appPtr; juce::Uuid nodeId;
    std::vector<juce::Rectangle<int>> wells;
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> sections;
    StripLayout layout;
    std::vector<juce::Rectangle<int>> topWells;                                   // the same, in the section above the line (topContent's own)
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> topSections;
    juce::Rectangle<int> dividerRect;
    /** The section above the fader line: its controls, wells and titles (it is moved up inside topPane as it scrolls). */
    struct TopContent : public juce::Component
    {
        explicit TopContent (StripBase& s) : strip (s) {}
        void paint (juce::Graphics& g) override { StripBase::paintWells (g, strip.topWells, strip.topSections, strip.colour()); }
        StripBase& strip;
    };
    juce::Component topPane;                                                      // the part of the section in sight (it clips what is scrolled away)
    TopContent topContent { *this };

private:
    /** 3.28.0: renaming a bus from its name plate. A box opens over the plate with the name in it, all selected; Enter or a click elsewhere keeps what was
        typed, Esc goes back. The name is the bus's one name - the same one the Project Designer edits - so every window shows the new one, and it is an undo
        step. Not while recording (the Project Designer's design is locked then too); an empty name is refused. */
    void startPlateRename()
    {
        if (appPtr == nullptr || appPtr->engine.isRecording()) return;
        auto* b = appPtr->project.findBus (nodeId);
        if (b == nullptr) return;
        plateEditing = true;
        plateEd.setText (b->name, juce::dontSendNotification);
        plateEd.setBounds (plateRect().reduced (3, 3));
        plateEd.setVisible (true); plateEd.toFront (false);
        plateEd.grabKeyboardFocus();
        plateEd.selectAll();
    }
    void endPlateRename (bool keep)
    {
        if (! plateEditing) return;
        plateEditing = false;                      // (first: letting go of the keyboard below calls onFocusLost, which comes back here and must do nothing)
        const auto typed = plateEd.getText().trim();
        plateEd.giveAwayKeyboardFocus();           // (Space, R and the rest work again at once)
        plateEd.setVisible (false);
        if (! keep || appPtr == nullptr || appPtr->engine.isRecording()) return;
        auto* b = appPtr->project.findBus (nodeId);
        if (b == nullptr || typed.isEmpty() || typed == b->name) return;
        b->name = typed;
        appPtr->project.structureChanged();        // every window picks the new name up (the mixers are rebuilt later, from the message loop: never inside this call)
    }
    struct PlateTimer : public juce::Timer { std::function<void()> fn; void timerCallback() override { stopTimer(); if (fn) fn(); } };
    juce::TextEditor plateEd;
    PlateTimer plateTimer;
    bool plateEditing = false;
    bool moveArmed = false, moving = false; bool selectOnUp = false;                     // 3.58.0: pressed on the bar or the plate of a strip that can move / dragging it
    juce::Rectangle<int> pickOnUp;                              // the colour picker to open as the button comes up (a click that did not move)
protected:
    /** 3.58.0: the moves of a strip that can be moved, added to its name plate's menu (nothing for one that cannot). */
    void addMoveItems (juce::PopupMenu& m, bool vca) const
    {
        if (! onMoveCommand) return;
        if (canMoveAmongStrips)
        {
            m.addSeparator();
            m.addItem (kMoveNext, vca ? "Move next to the strips it controls" : "Move next to the strips that feed it");
            m.addItem (kMoveBack, "Move back to its usual place", isMoved != nullptr && isMoved());
        }
        addPinItems (m);
    }
    /** 4.2.14: pinning, in a name plate's menu. 'several' > 1: the selected audio strips go together. */
    void addPinItems (juce::PopupMenu& m, int several = 1) const
    {
        if (! onMoveCommand) return;
        const int at = pinnedWhere != nullptr ? pinnedWhere() : 0;
        const juce::String what = several > 1 ? "the " + juce::String (several) + " selected strips" : juce::String ("this strip");
        m.addSeparator();
        m.addItem (kPinLeft, "Pin " + what + " at the left of the mixer", true, several <= 1 && at == 1);
        m.addItem (kPinRight, "Pin " + what + " at the right of the mixer", true, several <= 1 && at == 2);
        m.addItem (kUnpin, several > 1 ? "Unpin them (back among the strips)" : "Unpin (back among the strips)", several > 1 || at != 0);
    }
};

/** 3.58.0: a drop-down that says when its list opens (the output box notes then whether Shift + Alt are held: see StripOutputRow). */
struct OpenAwareBox : public juce::ComboBox
{
    std::function<void()> onOpen;
    void showPopup() override { if (onOpen) onOpen(); juce::ComboBox::showPopup(); }
};

/** The output of a strip, after its fader: an on / off button and the place it goes to ('Main' = every Ext Bus ticked as Main out, or any Int / Ext Bus).
    On an Ext Bus strip the same spot holds the tick box that makes it one of the mixer's main outputs. */
class StripOutputRow : public juce::Component
{
public:
    /** 3.58.0: set by an audio track's strip - whether the strips selected with it are linked to it right now (Shift + Alt held, see StripGang), and
        what gives them the same output: OUT on / off, or the place chosen in the box (linked when the keys were held as the box opened, or as the
        place was chosen). Empty: this strip on its own (a bus). */
    std::function<bool()> linkHeld;
    std::function<void (const std::function<void (Flag& on, juce::Uuid& dest)>&)> linkApply;
    /** 4.3.0: set by the encoder bus's strip - opens the mixer's room view. */
    std::function<void()> onRoomView;
    StripOutputRow (AppContext& a, MixerState& m, const juce::Uuid& channel, bool isTrack, bool isExt, Flag* onFlag, juce::Uuid* destPtr, SendState* outSendState = nullptr)
        : app (a), mixer (m), id (channel), ext (isExt), on (onFlag), dest (destPtr), outSend (outSendState)
    {
        // 3.39.0: the output goes into a surround bus - the round button opens its panner (where a mono or stereo channel lands there)
        panBtn.setTooltip ("Where this channel lands in the surround bus its output goes to: left to right, front to back, height, size (click to open the 3D panner)");
        panBtn.onClick = [this] { openPanner(); };
        // 4.3.0: the encoder bus of an immersive mix - the speaker layout it is heard in, and its room view, where its Main out tick would be
        monitorBox.setTooltip ("The speaker layout this immersive mix is heard in: the room's own, a smaller one (to hear what a player with fewer speakers gives), stereo, "
                               "or headphones (the room through fermata's own head model, on the room's left and right outputs). Nothing in the mix changes - only how it is played here.");
        monitorBox.onChange = [this]
        {
            if (updating) return;
            const int i = monitorBox.getSelectedId() - 1;
            if (! juce::isPositiveAndBelow (i, (int) monitors.size())) return;
            mixer.busFor (id)->monitor.store (monitors[(size_t) i]);                    // (4.4.0: the saved value itself - 0 the room's own, a layout, or headphones)
            app.engine.rebuildPlan(); app.project.markDirty();
        };
        addChildComponent (monitorBox);
        roomBtn.setButtonText ("Room");
        roomBtn.setTooltip ("Opens the room view: everything that feeds this encoder bus, where it is in the room, in three dimensions");
        roomBtn.onClick = [this] { if (onRoomView) onRoomView(); };
        addChildComponent (roomBtn);
        addChildComponent (panBtn);
        if (ext)
        {
            mainBox.setButtonText ("Main out");
            mainBox.setTooltip ("Ticked: this Ext Bus is a main output of this mixer - every strip whose output is set to 'Main' goes here, as well as whatever is "
                                "sent to it. Several Ext Buses can be ticked: each gets the main mix (plus its own extra sends, e.g. a performer's main mix with more of "
                                "themselves). None ticked: 'Main' goes nowhere.");
            mainBox.onClick = [this]
            {
                if (updating) return;
                if (! mixer.immersive && surround::isSurround (app.project.busFormat (mixer, id))) { mainBox.setToggleState (false, juce::dontSendNotification); return; }     // (3.39.0: never a surround Ext Bus - but in an immersive mix, 4.3.0)
                mixer.busFor (id)->isMain.set (mainBox.getToggleState());
                app.engine.rebuildPlan(); app.project.markDirty(); app.project.changed();
            };
            addAndMakeVisible (mainBox);
        }
        else
        {
            button.setButtonText ("OUT"); button.setClickingTogglesState (true);
            button.setTooltip ("Send the output of this strip (after the fader) to the place chosen on the right");
            button.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff2b9e6a));
            button.onClick = [this]
            {
                if (updating) return;
                const bool v = button.getToggleState();
                if (v && ! app.project.outputAllowed (mixer, id, *dest))      // 4.2.36: not into a loop (see choose)
                {
                    button.setToggleState (false, juce::dontSendNotification);
                    app.setNotice ("OUT stays off: " + app.project.nodeName (*dest) + " already feeds this strip, so its output there would go round in a circle. Choose another place for it first.");
                    return;
                }
                on->set (v);
                if (linkHeld && linkApply && linkHeld()) linkApply ([v] (Flag& o, juce::Uuid&) { o.set (v); });     // 3.58.0: the linked strips' OUT too
                app.engine.rebuildPlan(); app.project.markDirty();
            };
            box.setTooltip ("Where the output of this strip (after the fader) goes: 'Main' (every Ext Bus ticked as Main out), or any Int / Ext Bus of this mixer");
            box.onOpen = [this] { linkAtOpen = linkHeld && linkHeld(); };
            box.onChange = [this] { if (! updating) choose(); };
            addAndMakeVisible (button); addAndMakeVisible (box);
        }
        fill();
    }
    void fill()
    {
        if (ext) { refresh(); return; }                                   // (an Ext Bus: only its Main out tick to show - it used to be left unticked whatever the mixer did)
        juce::String sig;                                                  // rebuild the list only when the buses changed, so an open drop-down is not torn down 3 times a second
        for (auto& b : app.project.buses) sig << b.id.toString() << b.name << (b.external ? "E" : "I") << (int) app.project.busFormat (mixer, b.id) << "|";
        sig << id.toString();
        if (sig == lastSig && box.getNumItems() > 0) { refresh(); return; }
        lastSig = sig;
        updating = true;
        box.clear (juce::dontSendNotification);
        ids.clear();
        box.addItem ("Main", 1);
        int next = 2;
        auto kindOf = [this] (const BusDef& b) { const auto f = app.project.busFormat (mixer, b.id); return juce::String (b.external ? "  (Ext" : "  (Int") + (surround::isSurround (f) ? " " + surround::name (f) : juce::String()) + ")"; };
        for (auto& b : app.project.buses) if (! b.external && b.id != id) { ids.push_back (b.id); box.addItem (b.name + kindOf (b), next++); }     // the name first: a narrow box still shows it
        for (auto& b : app.project.buses) if (b.external)                 { ids.push_back (b.id); box.addItem (b.name + kindOf (b), next++); }
        updating = false;
        refresh();
    }
    void refresh()
    {
        updating = true;
        if (ext)
        {
            mainBox.setToggleState (mixer.busFor (id)->isMain.get(), juce::dontSendNotification);
            const bool enc = isEncoderBus (app, mixer, id);                              // 4.3.0: the encoder bus of an immersive mix has the monitor switch here
            const bool sur = ! mixer.immersive && surround::isSurround (app.project.busFormat (mixer, id));          // 3.39.0: the mixer's main outputs (and talkback) stay stereo
            mainBox.setEnabled (! sur);
            if (sur) mainBox.setTooltip ("A surround Ext Bus is never a main output: 'Main' and the talkback stay stereo. Send to it with the dials, or choose it as a strip's output.");
            if (enc)
            {
                const auto room = app.project.busFormat (mixer, id);
                const auto list = immersive::monitorCodes (room);
                if (list != monitors || room != monitorsRoom)
                {
                    monitors = list; monitorsRoom = room;
                    monitorBox.clear (juce::dontSendNotification);
                    for (size_t i = 0; i < monitors.size(); ++i)
                        monitorBox.addItem (immersive::monitorIsBinaural (monitors[i]) ? juce::String ("Headphones") : immersive::monitorName (room, monitors[i]), (int) i + 1);
                }
                const auto now = immersive::monitorCode (room, mixer.busFor (id)->monitor.load());
                for (size_t i = 0; i < monitors.size(); ++i) if (monitors[i] == now && monitorBox.getSelectedId() != (int) i + 1) monitorBox.setSelectedId ((int) i + 1, juce::dontSendNotification);
            }
            if (enc != monitorBox.isVisible()) { monitorBox.setVisible (enc); roomBtn.setVisible (enc); mainBox.setVisible (! enc); resized(); }
        }
        else
        {
            if (button.getToggleState() != on->get()) button.setToggleState (on->get(), juce::dontSendNotification);
            int want = 1;
            for (size_t i = 0; i < ids.size(); ++i) if (! dest->isNull() && ids[i] == *dest) want = (int) i + 2;
            if (box.getSelectedId() != want) box.setSelectedId (want, juce::dontSendNotification);
            const auto mains = mainNames();
            const auto goesTo = realDest (app, mixer, *dest);                             // (4.3.0: 'Main' of an immersive mix is its encoder bus)
            const auto note = (! goesTo.isNull()) ? surroundRouteNote (app, mixer, id, goesTo) : juce::String();
            box.setTooltip ("Where the output of this strip goes (after the fader). 'Main' = " + (mains.isNotEmpty() ? mains : juce::String ("nowhere: no Ext Bus is ticked as Main out"))
                            + (note.isNotEmpty() ? "\n\n" + note : juce::String()));
            const bool pan = outSend != nullptr && ! goesTo.isNull() && surround::isSurround (app.project.busFormat (mixer, goesTo)) && sourceChannels (app, mixer, id) <= 2;
            if (pan != panBtn.isVisible()) { panBtn.setVisible (pan); resized(); }
        }
        updating = false;
    }
    void resized() override
    {
        auto r = getLocalBounds();
        if (ext)
        {
            if (monitorBox.isVisible()) { roomBtn.setBounds (r.removeFromRight (juce::jmin (44, r.getWidth() / 2)).reduced (0, 1)); r.removeFromRight (2); monitorBox.setBounds (r.reduced (0, 1)); }
            else mainBox.setBounds (r);
            return;
        }
        const bool pan = panBtn.isVisible();                       // (3.39.0: the panner's button takes a little of the OUT key's room, so the box keeps its own)
        button.setBounds (r.removeFromLeft (pan ? (r.getWidth() < 70 ? 22 : 26) : (r.getWidth() < 70 ? 26 : 34)).reduced (0, 1)); r.removeFromLeft (r.getWidth() < 40 || pan ? 2 : 3);
        if (pan) { panBtn.setBounds (r.removeFromLeft (16)); r.removeFromLeft (2); }
        box.setBounds (r.reduced (0, 1));
    }
private:
    /** The Ext Buses ticked as Main out in this mixer, by name ("Main L-R, Cans 1"). */
    juce::String mainNames() const
    {
        juce::StringArray n;
        for (auto& b : app.project.buses) if (b.external && mixer.busFor (b.id)->isMain.get()) n.add (b.name);
        return n.joinIntoString (", ");
    }
    void choose()
    {
        const int sel = box.getSelectedId();
        const auto d = sel <= 1 || (size_t) sel - 2 >= ids.size() ? juce::Uuid::null() : ids[(size_t) sel - 2];
        // 4.2.36 (the whole-program check, routing): not to a bus that already leads back to this strip. The send dials have always refused a
        // loop, but only looked at other sends: a bus's output could be pointed at a bus that feeds it (or two buses at each other), and the
        // engine - which never runs a loop - left one of the paths out of the mix, with OUT lit and the box showing it as connected.
        if (on->get() && ! app.project.outputAllowed (mixer, id, d))
        {
            app.setNotice (app.project.nodeName (d) + " already feeds this strip (through a send or its own output): this strip's output cannot go there, it would go round in a circle. Left where it was.");
            linkAtOpen = false;
            refresh();
            return;
        }
        *dest = d;
        const bool link = linkAtOpen || (linkHeld && linkHeld());
        linkAtOpen = false;
        if (link && linkApply) linkApply ([d] (Flag&, juce::Uuid& o) { o = d; });     // 3.58.0: every linked strip goes to the same place
        app.engine.rebuildPlan(); app.project.markDirty();         // (the plan rebuild also gives the output's own inserts the new bus's layout: Project::applySlotLayouts)
        refresh();
    }
    void openPanner()
    {
        const auto goesTo = realDest (app, mixer, *dest);                               // (4.3.0: 'Main' of an immersive mix is its encoder bus)
        if (outSend == nullptr || goesTo.isNull()) return;
        const auto df = app.project.busFormat (mixer, goesTo);
        if (! surround::isSurround (df)) return;
        ImmersivePanner::Options po;
        po.intoEncoder = isEncoderBus (app, mixer, goesTo);
        po.routingChanged = [a = &app] { a->engine.rebuildPlan(); };
        po.sourceName = app.project.nodeName (id);
        auto p = std::make_unique<ImmersivePanner> (*outSend, df, sourceChannels (app, mixer, id), pansOf (app, mixer.id, id), [a = &app] { a->project.markDirty(); },
                                                    [a = &app, mid = mixer.id] { return a->findMixer (mid) != nullptr; }, std::move (po));
        juce::CallOutBox::launchAsynchronously (std::move (p), panBtn.getScreenBounds(), nullptr);
    }
    AppContext& app; MixerState& mixer; juce::Uuid id; bool ext; Flag* on; juce::Uuid* dest; SendState* outSend = nullptr;
    bool updating = false; juce::String lastSig;
    bool linkAtOpen = false;                                       // 3.58.0: Shift + Alt were held as the box's list opened (see linkHeld)
    juce::TextButton button; OpenAwareBox box; juce::ToggleButton mainBox; std::vector<juce::Uuid> ids;
    SurroundPanButton panBtn;
    juce::ComboBox monitorBox; juce::TextButton roomBtn; std::vector<int> monitors; BusFormat monitorsRoom = BusFormat::Stereo;      // 4.3.0: the encoder bus of an immersive mix (4.4.0: the choices as saved values)
};

class ChannelStrip : public StripBase, public GangMember
{
public:
    ChannelStrip (AppContext& a, MixerState& m, const TrackDef& t, int slotCount, StripGang* g = nullptr)
        : StripBase (&a, t.id), app (a), mixer (m), trackId (t.id), strip (*m.stripFor (t.id)), numCh (t.channelCount()),
          slots (a, strip.slots, slotCount),
          fader ([this] (float db) { const float old = strip.gainDb.get(); strip.gainDb.set (db); app.project.markDirty(); linkFader (old, db); }, strip.gainDb.get()),
          outRow (a, m, t.id, true, false, &strip.outOn, &strip.outDest, &strip.outSend),
          postSlot (a, strip.slots + kPostSlot, 1, true), gang (g)
    {
        nSlots = slotCount;
        if (gang != nullptr)
        {
            gang->members.push_back (this);
            juce::Component::SafePointer<ChannelStrip> safe (this);
            slots.gangSlots = [safe] { return safe != nullptr ? gangLinkedSlots (safe->gang, safe->trackId, 0, false) : std::vector<InsertSlot*>(); };
            slots.gangRefresh = [safe] { if (safe != nullptr && safe->gang != nullptr) for (auto* o : safe->gang->members) if (safe->gang->isSelected (o->gangId())) o->gangRefresh(); };
            postSlot.gangSlots = [safe] { return safe != nullptr ? gangLinkedSlots (safe->gang, safe->trackId, 0, true) : std::vector<InsertSlot*>(); };      // 3.40.0: linked strips' post-fader slots (a plug-in put here goes into theirs)
            postSlot.gangRefresh = slots.gangRefresh;
            // 3.58.0: the output (OUT, and where it goes), LC, polarity and the low cut's settings are linked too
            outRow.linkHeld = [safe] { return safe != nullptr && safe->gang != nullptr && safe->gang->linked (safe->trackId); };
            outRow.linkApply = [safe] (const std::function<void (Flag&, juce::Uuid&)>& fn)
            {
                if (safe == nullptr || safe->gang == nullptr) return;
                safe->gang->forSelectedOthers (safe->trackId, [&fn, safe] (GangMember& o) { const auto f = o.gangFields(); if (f.outOn != nullptr && f.outDest != nullptr) { linkedOutput (safe->app, safe->mixer, o.gangId(), *f.outOn, *f.outDest, fn); o.gangRefresh(); } });
            };
            lcKey.linkedNow = [safe]
            {
                std::vector<LowCutKey::Linked> v;
                if (safe != nullptr && safe->gang != nullptr)
                    safe->gang->forOthers (safe->trackId, [&v] (GangMember& o) { const auto f = o.gangFields(); if (f.lowCut != nullptr && f.polarity != nullptr) v.push_back ({ f.lowCut, f.polarity }); });
                return v;
            };
            lcKey.linkedRefresh = slots.gangRefresh;
        }

        addAndMakeVisible (outRow);
        addChildComponent (postSlot);                                           // (shown while the project's post-fader switch is on: see resized)
        // the ASIO input(s) of this track: the same setting as in the main window and the Project Designer
        const int nBoxes = numCh == 2 ? 2 : 1;
        for (int c = 0; c < nBoxes; ++c)
        {
            auto* cb = inBoxes.add (new juce::ComboBox());
            cb->setTooltip (numCh == 2 ? (c == 0 ? "ASIO input of the left channel (the right one follows it, change it below if needed)" : "ASIO input of the right channel")
                                       : "ASIO input of this track");
            cb->setTextWhenNothingSelected ("(no input)");
            cb->onChange = [this, c, cb]
            {
                if (updating) return;
                auto* tr = app.project.findTrack (trackId);
                if (tr == nullptr) return;
                if (app.engine.isRecording()) { showError ("Recording", "Inputs cannot be changed while recording."); refreshInputs(); return; }
                const int in = cb->getSelectedId() - 2;                       // id 1 = none
                if (c == 0) { if (in >= 0) app.project.assignInputsFrom (*tr, in); else tr->inputs[0] = -1; }
                else tr->inputs[1] = in;
                app.engine.rebuildPlan();
                app.project.changed();
                refreshInputs();
            };
            topContent.addAndMakeVisible (cb);
        }
        fillInputs();
        topContent.addAndMakeVisible (lcKey);
        topContent.addAndMakeVisible (slots);
        buildSends();

        // one pan slider per channel, with its exact position written over it (L100 .. C .. R100). A stereo track has a left AND a right one, so
        // the left channel can sit on the right (and vice versa); 3.58.0: side by side on one line, each half the strip's width, the left channel's on
        // the left (they were one above the other, each as wide as the strip).
        const int nPan = numCh == 2 ? 2 : 1;
        for (int c = 0; c < nPan; ++c)
        {
            auto* l = panLabels.add (new juce::Label());
            styleCaption (*l, c == 0 ? "PAN" : "", c == 0 && numCh == 2 ? juce::Justification::centred : juce::Justification::centredLeft);     // (a stereo track: one caption, between its two read-outs)
            if (numCh == 2) l->setBorderSize ({});                                  // (it has little room there)
            addAndMakeVisible (l);
            auto* v = panValues.add (new juce::Label());
            styleField (*v, 9.5f);
            addAndMakeVisible (v);
            auto* s = static_cast<valueentry::TypedSlider*> (pans.add (new valueentry::TypedSlider()));
            s->setSliderStyle (juce::Slider::LinearHorizontal);
            s->setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            s->setRange (-1.0, 1.0, 0.01);
            s->getProperties().set ("pan", true);
            const double def = numCh == 2 ? (c == 0 ? -1.0 : 1.0) : 0.0;
            s->setDoubleClickReturnValue (true, def, juce::ModifierKeys::ctrlModifier);          // double-click (or Ctrl + click) = home: C (a stereo track's two pans: hard left / hard right)
            {
                juce::Component::SafePointer<juce::Slider> safeS (s);
                panClicks.add (new valueentry::ReadoutClick (*v, false, [safeS]
                {
                    if (safeS == nullptr) return;
                    valueentry::ask (*safeS, "Pan (L30, C, R45 ...)", panText ((float) safeS->getValue()), [safeS] (const juce::String& t)
                    {
                        double pv = 0.0;
                        if (safeS != nullptr && valueentry::parsePan (t, pv)) safeS->setValue (pv, juce::sendNotificationSync);
                    });
                }));
                v->setTooltip (numCh == 2 ? juce::String (c == 0 ? "The LEFT channel's pan. " : "The RIGHT channel's pan. ") + "Click to type a position (L30, C, R45 ...)"
                                          : juce::String ("Click to type a position (L30, C, R45 ...)"));
            }
            Param& p = numCh == 2 ? (c == 0 ? strip.panL : strip.panR) : strip.pan;
            s->setValue (p.get(), juce::dontSendNotification);
            v->setText (panText (p.get()), juce::dontSendNotification);
            s->setTooltip (numCh == 2 ? juce::String (c == 0 ? "Where the LEFT channel of this track is placed (left .. right). " : "Where the RIGHT channel of this track is placed (left .. right). ")
                                            + "Double-click goes back to hard " + (c == 0 ? "left" : "right") + "; click the read-out above it to type a position."
                                      : juce::String ("Pan (left .. right). Double-click centres it; click the read-out beside it to type a position."));
            s->onValueChange = [this, s, v, &p, c]
            {
                const float old = p.get();
                p.set ((float) s->getValue()); v->setText (panText ((float) s->getValue()), juce::dontSendNotification); app.project.markDirty();
                linkPan (c, (float) s->getValue() - old);
            };
            noModeSwap (*s);
            addAndMakeVisible (s);
        }

        mute = makeToggle (*this, toggles, "M", juce::Colour (0xffe0312b));
        solo = makeToggle (*this, toggles, "S", juce::Colour (0xfff2c200));
        solo->setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        mute->setTooltip ("Mute (this mixer only)"); solo->setTooltip ("Solo (this mixer only)");
        mute->onClick = [this] { const bool on = mute->getToggleState(); strip.mute.set (on); linkAll ([on] (const GangFields& o) { if (o.mute != nullptr) o.mute->set (on); }); app.project.markDirty(); };
        solo->onClick = [this] { const bool on = solo->getToggleState(); strip.solo.set (on); linkAll ([on] (const GangFields& o) { if (o.solo != nullptr) o.solo->set (on); }); app.project.markDirty(); };
        mute->setToggleState (strip.mute.get(), juce::dontSendNotification);
        solo->setToggleState (strip.solo.get(), juce::dontSendNotification);
        addAndMakeVisible (fader);
        fader.noModeSwap();
        refreshFromModel();
    }
    ~ChannelStrip() override
    {
        if (gang != nullptr) gang->members.erase (std::remove (gang->members.begin(), gang->members.end(), static_cast<GangMember*> (this)), gang->members.end());
    }

    // ---- GangMember
    juce::Uuid gangId() const override { return trackId; }
    GangFields gangFields() override { return { &strip.gainDb, &strip.pan, &strip.panL, &strip.panR, &strip.mute, &strip.solo, &strip.outOn, &strip.outDest, &strip.lowCut, &strip.polarity, strip.slots }; }
    int gangChannels() const override { return numCh; }
    juce::Component& gangComponent() override { return *this; }
    void gangRefresh() override
    {
        mute->setToggleState (strip.mute.get(), juce::dontSendNotification);
        solo->setToggleState (strip.solo.get(), juce::dontSendNotification);
        for (int c = 0; c < pans.size(); ++c)
        {
            Param& p = numCh == 2 ? (c == 0 ? strip.panL : strip.panR) : strip.pan;
            if (! pans[c]->isMouseButtonDown()) pans[c]->setValue (p.get(), juce::dontSendNotification);
            panValues[c]->setText (panText (p.get()), juce::dontSendNotification);
        }
        for (auto* d : dials) d->refreshFromModel();
        slots.refresh(); postSlot.refresh();
        lcKey.refresh(); outRow.refresh();                                      // 3.58.0: LC / polarity and the output are linked too
    }

    void fillInputs()
    {
        updating = true;
        for (auto* cb : inBoxes)
        {
            cb->clear (juce::dontSendNotification);
            cb->addItem ("(none)", 1);
            for (int i = 0; i < (int) app.project.inputs.size(); ++i) cb->addItem (app.project.inputLabel (i), i + 2);
        }
        updating = false;
        refreshInputs();
    }
    void refreshInputs()
    {
        auto* tr = app.project.findTrack (trackId);
        if (tr == nullptr) return;
        updating = true;
        for (int c = 0; c < inBoxes.size(); ++c)
        {
            const int want = tr->inputOf (c) >= 0 ? tr->inputOf (c) + 2 : 1;
            if (inBoxes[c]->getSelectedId() != want) inBoxes[c]->setSelectedId (want, juce::dontSendNotification);
            inBoxes[c]->setTooltip (inBoxes[c]->getText());
        }
        updating = false;
    }

    int shownLatency() const override { return strip.lowCut.latencySamples() + slotsLatency (app, strip.slots); }
    juce::String alignText() const override
    {
        const auto* tr = app.project.findTrack (strip.trackId);
        const double sr = app.engine.getSampleRate() > 0.0 ? app.engine.getSampleRate() : 48000.0;
        const double smp = tr != nullptr ? app.project.alignSamplesFor (*tr, sr) : 0.0;
        return smp > 0.0 ? juce::String::charToString (0x0394) + " " + juce::String (smp * 1000.0 / sr, 2) + " ms" : juce::String();
    }
    juce::uint32 vcaMask() const override { return strip.vcaMask.load(); }
    void refreshFromModel() override
    {
        setLatencyTip (shownLatency(), mixer);
        if (gang != nullptr)
            setTooltip (getTooltip() + "\n\nClick the name plate to select this strip (Shift + click another: every strip in between; Ctrl + click: one more or one less). "
                        "Hold Shift + Alt and whatever you do to one selected strip happens to all of them: faders, sends and pans move by the same amount; "
                        "M, S, a send's MUTE / PRE; the output (OUT, and where it goes: hold the keys as you open its list); LC, polarity and the low cut's settings; "
                        "a send to another track (+); the colour; inserting, removing or bypassing a plug-in (hold the keys as you choose it in the menu, or drop a copy "
                        "with them held). Right-click the name plate to colour or hide strips (+ Strip shows them again).");
        repaintIfLookChanged();
        slots.refresh(); postSlot.refresh();
        lcKey.refresh();
        refreshInputs();
        outRow.fill();
        fader.setAccent (colour());
        mute->setToggleState (strip.mute.get(), juce::dontSendNotification);
        solo->setToggleState (strip.solo.get(), juce::dontSendNotification);
        for (int c = 0; c < pans.size(); ++c)
        {
            Param& p = numCh == 2 ? (c == 0 ? strip.panL : strip.panR) : strip.pan;
            if (! pans[c]->isMouseButtonDown() && std::abs (pans[c]->getValue() - p.get()) > 0.0001) pans[c]->setValue (p.get(), juce::dontSendNotification);
            panValues[c]->setText (panText (p.get()), juce::dontSendNotification);
            const auto arc = (juce::int64) colour().getARGB();
            if ((juce::int64) pans[c]->getProperties().getWithDefault ("arc", (juce::int64) 0) != arc) { pans[c]->getProperties().set ("arc", arc); pans[c]->repaint(); }
        }
        for (auto* d : dials) d->refreshFromModel();
        repaintIfLookChanged();
    }

    /** "L35", "C" or "R100": the exact pan position. */
    static juce::String panText (float pan)
    {
        const int n = (int) std::lround (juce::jlimit (-1.0f, 1.0f, pan) * 100.0f);
        return n == 0 ? juce::String ("C") : n < 0 ? "L" + juce::String (-n) : "R" + juce::String (n);
    }

    /** One dial for every Int Bus and Ext Bus except where the fader already sends (3.23.0: Project::sendDialBuses - the main Ext Bus first when the fader goes
        somewhere else), plus one for every track this channel already sends to. */
    void buildSends()
    {
        auto addDial = [this] (const juce::Uuid& dest, bool toTrack)
        {
            auto* d = dials.add (new SendDial (app, mixer, trackId, dest, toTrack));
            juce::Component::SafePointer<ChannelStrip> safe (this);
            d->forOthers = [safe] (const std::function<void (GangMember&)>& fn) { if (safe != nullptr && safe->gang != nullptr) safe->gang->forOthers (safe->trackId, fn); };
            topContent.addAndMakeVisible (d);
        };
        for (auto& b : app.project.sendDialBuses (mixer, trackId)) addDial (b, false);
        for (auto& t : app.project.tracks)
            if (t.id != trackId)
                if (auto* s = strip.sends.find (t.id)) if (s->active()) addDial (t.id, true);
        toTrackButton.setButtonText ("+");                                  // (3.26.0: on the SENDS title line, so it no longer takes a row of its own)
        toTrackButton.setTooltip ("Send this channel to another audio track of this mixer");
        toTrackButton.onClick = [this] { chooseTrack(); };
        topContent.addAndMakeVisible (toTrackButton);
    }
    void chooseTrack()
    {
        juce::PopupMenu m;
        std::vector<juce::Uuid> ids;
        for (auto& t : app.project.tracks)
        {
            if (t.id == trackId) continue;
            const bool ok = app.project.sendAllowed (mixer, trackId, t.id);
            auto* s = strip.sends.find (t.id);
            ids.push_back (t.id);
            m.addItem ((int) ids.size(), t.name + (s != nullptr && s->active() ? "  (already sent)" : ok ? "" : "  (would loop)"), ok && ! (s != nullptr && s->active()));
        }
        if (ids.empty()) m.addItem (-1, "No other audio tracks", false);
        auto* a = &app; const auto mid = mixer.id; const auto tid = trackId;       // (3.27.1: the strip may be rebuilt while the menu is open - by id, not through this)
        const auto others = gang != nullptr ? gang->othersNow (trackId) : std::vector<juce::Uuid>();     // 3.58.0: linked (Shift + Alt) as the menu opens
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&toTrackButton), [a, mid, tid, ids, others] (int r)
        {
            if (r < 1 || (size_t) r > ids.size()) return;
            auto* mx = a->findMixer (mid);
            if (mx == nullptr) return;
            const auto dest = ids[(size_t) r - 1];
            bool grew = a->setSendLevel (*mx, tid, dest, 0.0f) != SendResult::Refused;
            for (auto& o : others)                                  // the linked strips send to the same track too (one that already does keeps its level)
            {
                if (o == dest) continue;
                auto* l = a->project.sendsOf (*mx, o);
                auto* s = l != nullptr ? l->find (dest) : nullptr;
                if ((s != nullptr && s->active()) || ! a->project.sendAllowed (*mx, o, dest)) continue;
                grew = a->setSendLevel (*mx, o, dest, 0.0f) != SendResult::Refused || grew;
            }
            if (grew) a->project.structureChanged();                // the strips grow a dial
        });
    }
    int dialCount() const { return dials.size(); }

    void tick() override
    {
        if (! fader.isBeingDragged()) fader.setDb (strip.gainDb.get());          // the fader follows the level, so automation (and the Stream Deck) moves it on screen
        followModel();                                                           // (and M / S and the pans follow the control surface)
        fader.pushPeaks (strip.meterL.take(), strip.meterR.take(), strip.rmsL.get(), strip.rmsR.get());
        {   // the VCAs that control this strip: a line beside the fader to the level it really has
            const auto vm = strip.vcaMask.load (std::memory_order_relaxed);
            float add = 0.0f; bool muted = false; juce::Colour vc;
            if (vm != 0) vcaGhostFor (app, mixer, vm, add, muted, vc);
            fader.setVcaGhost (vm != 0, add, muted, vc);
        }
    }
    void resetPeaks() override { fader.resetPeaks(); }
    /** The M / S keys and the pans show what the model says (the control surface changes it without a mouse): cheap, so it runs on every meter tick. */
    void followModel()
    {
        if (mute->getToggleState() != strip.mute.get()) mute->setToggleState (strip.mute.get(), juce::dontSendNotification);
        if (solo->getToggleState() != strip.solo.get()) solo->setToggleState (strip.solo.get(), juce::dontSendNotification);
        for (int c = 0; c < pans.size(); ++c)
        {
            const Param& p = numCh == 2 ? (c == 0 ? strip.panL : strip.panR) : strip.pan;
            if (! pans[c]->isMouseButtonDown() && std::abs (pans[c]->getValue() - p.get()) > 0.0001)
            {
                pans[c]->setValue (p.get(), juce::dontSendNotification);
                panValues[c]->setText (panText (p.get()), juce::dontSendNotification);
            }
        }
    }

    void resized() override
    {
        const auto p = layoutFrame();                                           // 3.26.0: the frame (see StripLayout): the section above the line scrolls
        outRow.setBounds (p.out);
        wells.push_back (p.fader.expanded (2, 0));
        fader.setBounds (p.fader);
        placePostSlot (postSlot, p.post);
        auto ms = p.ms;
        mute->setBounds (ms.removeFromLeft (ms.getWidth() / 2).reduced (1, 0));
        solo->setBounds (ms.reduced (1, 0));
        {
            auto row = p.pans.withHeight (kPanRowH);
            auto head = row.removeFromTop (14);
            if (pans.size() == 1)
            {
                panLabels[0]->setBounds (head.removeFromLeft (head.getWidth() / 2));
                panValues[0]->setBounds (head.removeFromRight (36).reduced (0, 1));
                pans[0]->setBounds (row);                                       // the whole width of the strip
            }
            else if (pans.size() == 2)
            {   // 3.58.0: a stereo track's two pans side by side, each under its read-out; the caption between the read-outs when there is room
                const int gap = 4, half = (row.getWidth() - gap) / 2;
                const int box = juce::jlimit (24, 32, (head.getWidth() - 22) / 2);
                panValues[0]->setBounds (head.withWidth (box).reduced (0, 1));
                panValues[1]->setBounds (head.withTrimmedLeft (head.getWidth() - box).reduced (0, 1));
                const auto mid = head.withTrimmedLeft (box + 1).withTrimmedRight (box + 1);
                panLabels[0]->setBounds (mid.getWidth() >= 18 ? mid : juce::Rectangle<int>());
                panLabels[1]->setBounds ({});
                pans[0]->setBounds (row.withWidth (half));
                pans[1]->setBounds (row.withTrimmedLeft (row.getWidth() - half));
            }
        }

        // the section above the line (in topContent): the inputs (one row, or two when the mixer has a stereo track), LC, the inserts, the sends
        auto t = p.content;
        for (int c = 0; c < inBoxes.size(); ++c)
            inBoxes[c]->setBounds (c < layout.inputRows ? t.withHeight (kInputRowH).translated (0, c * kInputRowH).reduced (0, 1) : juce::Rectangle<int>());
        t.removeFromTop (layout.inputRows * kInputRowH);
        t.removeFromTop (3);
        lcKey.setBounds (t.removeFromTop (kLcRowH));
        t.removeFromTop (2);
        topSections.push_back ({ "INSERTS", t.removeFromTop (kSecH) });
        auto slotArea = t.removeFromTop (nSlots * kSlotH + 2);
        topWells.push_back (slotArea.expanded (2, 0));
        slots.setBounds (slotArea.reduced (0, 1));
        t.removeFromTop (4);
        auto hdr = t.removeFromTop (kSendHdrH);
        toTrackButton.setBounds (hdr.removeFromRight (18).reduced (0, 1));
        topSections.push_back ({ "SENDS", hdr.withTrimmedRight (2) });
        auto sendArea = t.removeFromTop (layout.sendRows * kSendCellH);          // (no row at all when no strip of this mixer has a send dial)
        if (layout.sendRows > 0) topWells.push_back (sendArea.expanded (2, 0));
        const int cw = sendArea.getWidth() / 2;
        for (int k = 0; k < dials.size(); ++k)
            dials[k]->setBounds (juce::Rectangle<int> (sendArea.getX() + (k % 2) * cw, sendArea.getY() + (k / 2) * kSendCellH, cw, kSendCellH));
        topContent.repaint();
    }
    int inputBoxes() const { return inBoxes.size(); }

protected:
    juce::String bandText() const override { return numCh == 1 ? "AUDIO  MONO" : numCh == 2 ? "AUDIO  STEREO" : "AUDIO  " + juce::String (numCh) + " CH"; }
    juce::String plateText() const override { auto* t = app.project.findTrack (trackId); return t != nullptr ? t->name : juce::String(); }
    int gangLook() const override { return gang == nullptr || ! gang->isSelected (trackId) ? 0 : gang->linked (trackId) ? 2 : 1; }
    std::vector<juce::Uuid> colourAlso() const override { return gang != nullptr ? gang->othersNow (trackId) : std::vector<juce::Uuid>(); }
    bool plateClicked (const juce::MouseEvent& e) override
    {
        if (gang == nullptr) return false;
        if (e.mods.isPopupMenu()) { plateMenu(); return true; }
        // 3.58.0: with the link keys held (Shift + Alt), a click (or double-click) on a strip that is selected keeps the selection - Shift alone
        // would make it the run from the last strip clicked to this one, and the change made next is meant for all of them
        if (e.mods.isShiftDown() && e.mods.isAltDown() && gang->isSelected (trackId) && gang->selected.size() > 1) return true;
        gang->click (trackId, e.mods);
        return true;
    }

private:
    // (4.2.15: what these do is in gangLinkFader / gangLinkPan / gangLinkAll, shared with the Int Bus strips)
    void linkFader (float oldDb, float newDb) { gangLinkFader (gang, trackId, oldDb, newDb); }
    void linkPan (int side, float d) { gangLinkPan (gang, trackId, numCh == 2 ? 2 : 1, side, d); }
    void linkAll (const std::function<void (const GangFields&)>& fn) { gangLinkAll (gang, trackId, fn); }
    /** Right-click on the name plate: colour, select, and hide strips from this mixer. */
    void plateMenu()
    {
        juce::PopupMenu m;
        const bool sel = gang->isSelected (trackId);
        const int n = sel ? (int) gang->selected.size() : 1;
        m.addItem (1, n > 1 ? "Colour of the " + juce::String (n) + " selected strips..." : juce::String ("Colour..."));
        m.addSeparator();
        int nt = 0;                                                         // (4.2.15: the audio strips among them - a selected Int Bus is not hidden)
        if (sel) for (auto& sid : gang->selected) if (app.project.findTrack (sid) != nullptr) ++nt;
        m.addItem (2, nt > 1 ? "Hide the " + juce::String (nt) + " selected audio strips from this mixer" : "Hide this strip from this mixer");
        m.addSeparator();
        m.addItem (3, "Select every audio strip");
        m.addItem (4, "Select none", ! gang->selected.empty());
        addPinItems (m, n);                                                 // 4.2.14
        juce::Component::SafePointer<ChannelStrip> safe (this);
        const auto where = plateRect().translated (getScreenX(), getScreenY());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (where), [safe, where] (int r)
        {
            if (safe == nullptr || r == 0) return;
            auto& self = *safe;
            if (StripBase::isMoveCommand (r)) { if (auto cmd = self.onMoveCommand) cmd (r); return; }      // 4.2.14: pin / unpin (the window is rebuilt: 'self' is gone after this)
            if (r == 1)
            {
                std::vector<juce::Uuid> also;                               // 3.58.0: a selected strip's menu colours every selected strip
                if (self.gang->isSelected (self.trackId)) for (auto& id : self.gang->selected) if (id != self.trackId) also.push_back (id);
                showColourPickerAt (self.app, self.trackId, where, also);
                return;
            }
            if (r == 3) { self.gang->selectAll(); return; }
            if (r == 4) { self.gang->clear(); return; }
            if (r == 2)
            {
                std::vector<juce::Uuid> ids;
                if (self.gang->isSelected (self.trackId)) { for (auto& sid : self.gang->selected) if (self.app.project.findTrack (sid) != nullptr) ids.push_back (sid); }      // (4.2.15: a selected Int Bus is not hidden - only audio strips can be)
                else ids.push_back (self.trackId);
                hideStrips (self.app, self.mixer, ids);            // (the window is rebuilt: 'self' is gone after this)
            }
        });
    }
public:
    /** Takes audio tracks out of mixer m: no strips in its window, nothing of them in its mix (a solo on them is let go of first). The + Strip button
        shows them again. */
    static void hideStrips (AppContext& app, MixerState& m, const std::vector<juce::Uuid>& ids)
    {
        for (auto& id : ids)
        {
            auto* st = m.stripFor (id);
            if (st == nullptr) continue;                           // (not an audio strip)
            if (! m.isStripHidden (id)) m.hiddenStrips.push_back (id);
            st->solo.set (false);
        }
        app.engine.rebuildPlan();
        app.project.markDirty();
        app.project.structureChanged();
    }
private:
    AppContext& app; MixerState& mixer; juce::Uuid trackId; StripState& strip; int numCh;
    bool updating = false;
    int nSlots = kNumSlots;
    LowCutKey lcKey { app, strip.lowCut, [this] { auto* tr = app.project.findTrack (trackId); return tr != nullptr ? tr->name : juce::String(); }, &strip.polarity };
    juce::OwnedArray<juce::ComboBox> inBoxes;
    juce::OwnedArray<SendDial> dials;
    juce::TextButton toTrackButton;
    juce::OwnedArray<juce::Slider> pans; juce::OwnedArray<juce::Label> panLabels, panValues;
    juce::OwnedArray<valueentry::ReadoutClick> panClicks;            // (after panValues: they go first)
    juce::OwnedArray<juce::TextButton> toggles;
    juce::TextButton *mute = nullptr, *solo = nullptr;
    SlotButtons slots; FaderBlock fader; StripOutputRow outRow;
    SlotButtons postSlot;                                                       // 3.40.0: the post-fader slot, under the fader
    StripGang* gang = nullptr;
};

/** An Int Bus (fed by dials on audio tracks and other buses; goes on through its own dials)
    or an Ext Bus (fed the same way; its only way out is a pair of driver outputs, or nowhere). */
class BusStrip : public StripBase, public GangMember
{
public:
    /** 'g' (4.2.15): the mixer window's selection - given for an Int Bus, which can then be selected by its name plate and linked with the other
        selected strips (audio strips and Int Buses alike) while Shift + Alt are held: fader, balance, M, S, sends, inserts, LC / polarity, output. */
    BusStrip (AppContext& a, MixerState& m, const BusDef& def, int slotCount, StripGang* g = nullptr)
        : StripBase (&a, def.id), app (a), mixer (m), busId (def.id), st (*m.busFor (def.id)), external (def.external), slots (a, st.slots, slotCount),
          fader ([this] (float db) { const float old = st.gainDb.get(); st.gainDb.set (db); app.project.markDirty(); gangLinkFader (gang, busId, old, db); }, st.gainDb.get()),
          outRow (a, m, def.id, false, def.external, &st.outOn, &st.outDest, &st.outSend),
          postSlot (a, st.slots + kPostSlot, 1, true)
    {
        nSlots = slotCount;
        format = a.project.busFormat (m, def.id);                                   // (4.3.0: the bus's format in THIS mixer)
        outRow.onRoomView = [this] { if (onRoomView) onRoomView(); };
        fader.setMeterFormat (format);                                              // 3.39.0: a meter per channel for a surround bus
        topContent.addAndMakeVisible (slots); addAndMakeVisible (fader); addAndMakeVisible (outRow);
        addChildComponent (postSlot);                                               // 3.40.0: under the fader while the project's post-fader switch is on
        mute = makeToggle (*this, toggles, "M", juce::Colour (0xffe0312b));
        mute->setToggleState (st.mute.get(), juce::dontSendNotification);
        mute->setTooltip ("Mute (this mixer only)");
        mute->onClick = [this] { const bool on = mute->getToggleState(); st.mute.set (on); gangLinkAll (gang, busId, [on] (const GangFields& o) { if (o.mute != nullptr) o.mute->set (on); }); app.project.markDirty(); };
        if (! external)
        {
            lcKey = std::make_unique<LowCutKey> (a, st.lowCut, [this] { auto* b = app.project.findBus (busId); return b != nullptr ? b->name : juce::String(); }, &st.polarity);
            topContent.addAndMakeVisible (*lcKey);
            solo = makeToggle (*this, toggles, "S", juce::Colour (0xfff2c200));
            solo->setColour (juce::TextButton::textColourOnId, juce::Colours::black);
            solo->setToggleState (st.solo.get(), juce::dontSendNotification);
            solo->setTooltip ("Solo this bus (this mixer only): everything that feeds it stays open, the rest is silenced");
            solo->onClick = [this] { const bool on = solo->getToggleState(); st.solo.set (on); gangLinkAll (gang, busId, [on] (const GangFields& o) { if (o.solo != nullptr) o.solo->set (on); }); app.project.markDirty(); };
        }
        if (! external && ! surround::isSurround (format))                          // an Int Bus has a pan (balance of its stereo pair) like a track (3.39.0: a stereo one)
        {
            styleCaption (panLabel, "PAN"); addAndMakeVisible (panLabel);
            styleField (panValue, 9.5f); addAndMakeVisible (panValue);
            panSlider.setSliderStyle (juce::Slider::LinearHorizontal);
            panSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
            panSlider.setRange (-1.0, 1.0, 0.01);
            panSlider.getProperties().set ("pan", true);
            panSlider.setDoubleClickReturnValue (true, 0.0, juce::ModifierKeys::ctrlModifier);       // double-click (or Ctrl + click) = C
            juce::Component::SafePointer<juce::Slider> safeS (&panSlider);          // (3.27.1: as the track strips do - the box outlives a rebuilt strip)
            panClick = std::make_unique<valueentry::ReadoutClick> (panValue, false, [safeS]
            {
                if (safeS == nullptr) return;
                valueentry::ask (*safeS, "Balance (L30, C, R45 ...)", ChannelStrip::panText ((float) safeS->getValue()), [safeS] (const juce::String& t)
                { double pv = 0.0; if (safeS != nullptr && valueentry::parsePan (t, pv)) safeS->setValue (pv, juce::sendNotificationSync); });
            });
            panValue.setTooltip ("Click to type a position (L30, C, R45 ...)");
            panSlider.setValue (st.pan.get(), juce::dontSendNotification);
            panValue.setText (ChannelStrip::panText (st.pan.get()), juce::dontSendNotification);
            panSlider.setTooltip ("Balance of this bus's stereo pair: moving it turns the opposite side down. Double-click centres it; click the read-out beside it to type a position. Automatable.");
            noModeSwap (panSlider);                                                 // (4.2.15: Alt is held while strips are linked)
            panSlider.onValueChange = [this] { const float oldPan = st.pan.get(); st.pan.set ((float) panSlider.getValue()); gangLinkPan (gang, busId, 1, 0, (float) panSlider.getValue() - oldPan); panValue.setText (ChannelStrip::panText ((float) panSlider.getValue()), juce::dontSendNotification); app.project.markDirty(); };
            addAndMakeVisible (panSlider);
        }
        if (external)
        {
            outBox.addItem ("(nowhere)", 1);
            const int n = (int) app.project.outputs.size();
            if (! surround::isSurround (format))
            {
                for (int i = 0; i + 1 < n; i += 2) outBox.addItem ("Out " + juce::String (i + 1) + "-" + juce::String (i + 2), i + 2);     // (3.26.0: "Out": it may be shown without its title)
                outBox.setTooltip ("The driver outputs this Ext Bus goes to: an Ext Bus must go to a stereo pair of driver outputs, or nowhere");
            }
            else
            {   // 3.39.0: a surround Ext Bus - one driver output per speaker channel, in order (L R C LFE ... as its meters), from the first one chosen
                const int w = surround::speakerChannels (format);
                for (int i = 0; i + w <= n; ++i) outBox.addItem ("Out " + juce::String (i + 1) + "-" + juce::String (i + w), i + 2);
                juce::StringArray names;
                for (int c = 0; c < w; ++c) names.add (surround::channelLabel (format, c));
                outBox.setTooltip ("The driver outputs this " + surround::name (format) + " Ext Bus goes to: " + juce::String (w) + " outputs in a row, one per speaker, in this order: "
                                   + names.joinIntoString (" ") + (n < w ? ". (The audio driver has only " + juce::String (n) + " outputs.)" : juce::String()));
                if (surround::isMonitorFormat (format))
                {   // and its headphone pair (the Dolby Atmos Composer plays it after the speakers)
                    hpBox.addItem ("(nowhere)", 1);
                    for (int i = 0; i + 1 < n; ++i) hpBox.addItem ("Phones " + juce::String (i + 1) + "-" + juce::String (i + 2), i + 2);
                    hpBox.setTooltip ("The pair of driver outputs the headphone channels of this bus go to (the Dolby Atmos Composer's binaural output, when its headphone monitoring is on)");
                    hpBox.onChange = [this] { if (! updating) { st.hpFirst.store (hpBox.getSelectedId() <= 1 ? -1 : hpBox.getSelectedId() - 2); app.project.markDirty(); app.project.changed(); } };
                    topContent.addAndMakeVisible (hpBox);
                }
            }
            outBox.onChange = [this] { if (! updating) { st.outFirst.store (outBox.getSelectedId() <= 1 ? -1 : outBox.getSelectedId() - 2); app.project.markDirty(); app.project.changed(); } };
            topContent.addAndMakeVisible (outBox);
            note.setText (surround::isSurround (format)
                              ? "A " + surround::name (format) + " Ext Bus: its channels go to the driver outputs chosen above, one each. It is never a main output (Main and the talkback stay stereo). Right-click the name for its format."
                              : "An Ext Bus is how sound leaves the mixer: pick the pair of driver outputs above (or nowhere). Tick Main out below to make this the bus that strips send to by default.", juce::dontSendNotification);
            note.setFont (juce::FontOptions (9.5f));
            note.setColour (juce::Label::textColourId, mixTheme().dim);
            note.setJustificationType (juce::Justification::topLeft);
            topContent.addAndMakeVisible (note);
        }
        else
        {
            for (auto& b : app.project.sendDialBuses (mixer, busId)) { auto* d = dials.add (new SendDial (app, mixer, busId, b, false)); topContent.addAndMakeVisible (d); }     // (3.23.0: not where its fader sends)
            for (auto& t : app.project.tracks)
                if (auto* s = st.sends.find (t.id)) if (s->active()) { auto* d = dials.add (new SendDial (app, mixer, busId, t.id, true)); topContent.addAndMakeVisible (d); }
            toTrackButton.setButtonText ("+");                              // (3.26.0: on the SENDS title line)
            toTrackButton.setTooltip ("Send this bus to an audio track of this mixer");
            toTrackButton.onClick = [this] { chooseTrack(); };
            topContent.addAndMakeVisible (toTrackButton);
        }
        // 4.2.15: an Int Bus is one of the strips that can be selected and linked (see StripGang; what is linked is what an audio strip links)
        if (g != nullptr && ! external)
        {
            gang = g;
            gang->members.push_back (this);
            juce::Component::SafePointer<BusStrip> safe (this);
            const int kind = gangSurround();
            slots.gangSlots = [safe, kind] { return safe != nullptr ? gangLinkedSlots (safe->gang, safe->busId, kind, false) : std::vector<InsertSlot*>(); };
            slots.gangRefresh = [safe] { if (safe != nullptr && safe->gang != nullptr) for (auto* o : safe->gang->members) if (safe->gang->isSelected (o->gangId())) o->gangRefresh(); };
            postSlot.gangSlots = [safe, kind] { return safe != nullptr ? gangLinkedSlots (safe->gang, safe->busId, kind, true) : std::vector<InsertSlot*>(); };
            postSlot.gangRefresh = slots.gangRefresh;
            outRow.linkHeld = [safe] { return safe != nullptr && safe->gang != nullptr && safe->gang->linked (safe->busId); };
            outRow.linkApply = [safe] (const std::function<void (Flag&, juce::Uuid&)>& fn)
            {
                if (safe == nullptr || safe->gang == nullptr) return;
                safe->gang->forSelectedOthers (safe->busId, [&fn, safe] (GangMember& o) { const auto f = o.gangFields(); if (f.outOn != nullptr && f.outDest != nullptr) { linkedOutput (safe->app, safe->mixer, o.gangId(), *f.outOn, *f.outDest, fn); o.gangRefresh(); } });
            };
            if (lcKey != nullptr)
            {
                lcKey->linkedNow = [safe]
                {
                    std::vector<LowCutKey::Linked> v;
                    if (safe != nullptr && safe->gang != nullptr)
                        safe->gang->forOthers (safe->busId, [&v] (GangMember& o) { const auto f = o.gangFields(); if (f.lowCut != nullptr && f.polarity != nullptr) v.push_back ({ f.lowCut, f.polarity }); });
                    return v;
                };
                lcKey->linkedRefresh = slots.gangRefresh;
            }
            for (auto* d : dials)
                d->forOthers = [safe] (const std::function<void (GangMember&)>& fn) { if (safe != nullptr && safe->gang != nullptr) safe->gang->forOthers (safe->busId, fn); };
        }
        refreshFromModel();
    }
    ~BusStrip() override
    {
        if (gang != nullptr) gang->members.erase (std::remove (gang->members.begin(), gang->members.end(), static_cast<GangMember*> (this)), gang->members.end());
    }
    // ---- GangMember (4.2.15: an Int Bus)
    juce::Uuid gangId() const override { return busId; }
    bool gangIsBus() const override { return true; }
    int gangSurround() const override { return surround::isSurround (format) ? 1 + (int) format : 0; }
    int gangChannels() const override { return 1; }                           // (one pan: its balance)
    juce::Component& gangComponent() override { return *this; }
    GangFields gangFields() override
    {
        return { &st.gainDb, surround::isSurround (format) ? nullptr : &st.pan, nullptr, nullptr, &st.mute, &st.solo, &st.outOn, &st.outDest, &st.lowCut, &st.polarity, st.slots };
    }
    void gangRefresh() override
    {
        refreshFromModel();
        if (panSlider.isVisible())
        {
            if (! panSlider.isMouseButtonDown()) panSlider.setValue (st.pan.get(), juce::dontSendNotification);
            panValue.setText (ChannelStrip::panText (st.pan.get()), juce::dontSendNotification);
        }
    }
    int dialCount() const { return dials.size(); }
    int shownLatency() const override { return st.lowCut.latencySamples() + slotsLatency (app, st.slots); }
    juce::uint32 vcaMask() const override { return st.vcaMask.load(); }
    void refreshFromModel() override
    {
        setLatencyTip (shownLatency(), mixer);
        repaintIfLookChanged();
        slots.refresh(); postSlot.refresh();
        if (lcKey != nullptr) lcKey->refresh();
        outRow.fill();
        fader.setAccent (colour());
        mute->setToggleState (st.mute.get(), juce::dontSendNotification);
        if (solo != nullptr) solo->setToggleState (st.solo.get(), juce::dontSendNotification);
        if (external)
        {
            updating = true;
            const int f = st.outFirst.load();
            outBox.setSelectedId (f < 0 ? 1 : f + 2, juce::dontSendNotification);
            if (hpBox.getNumItems() > 0) { const int h = st.hpFirst.load(); hpBox.setSelectedId (h < 0 ? 1 : h + 2, juce::dontSendNotification); }
            updating = false;
        }
        for (auto* d : dials) d->refreshFromModel();
        repaintIfLookChanged();
    }
    void tick() override
    {
        if (! fader.isBeingDragged()) fader.setDb (st.gainDb.get());
        if (mute->getToggleState() != st.mute.get()) mute->setToggleState (st.mute.get(), juce::dontSendNotification);          // (the control surface)
        if (solo != nullptr && solo->getToggleState() != st.solo.get()) solo->setToggleState (st.solo.get(), juce::dontSendNotification);
        if (! external && ! panSlider.isMouseButtonDown() && std::abs (panSlider.getValue() - st.pan.get()) > 0.0001)
        {
            panSlider.setValue (st.pan.get(), juce::dontSendNotification);
            panValue.setText (ChannelStrip::panText (st.pan.get()), juce::dontSendNotification);
        }
        if (! external)
        {   // an Int Bus controlled by VCAs: the same ghost line
            const auto vm = st.vcaMask.load (std::memory_order_relaxed);
            float add = 0.0f; bool muted = false; juce::Colour vc;
            if (vm != 0) vcaGhostFor (app, mixer, vm, add, muted, vc);
            fader.setVcaGhost (vm != 0, add, muted, vc);
        }
        if (surround::isSurround (format))
        {   // 3.39.0: each channel's own meter (the engine fills them: BusState::chPeak); meterL / meterR are only for what shows two
            float pk[kMaxBusChannels], rm[kMaxBusChannels];
            for (int c = 0; c < surround::channels (format); ++c) { pk[c] = st.chPeak[c].take(); rm[c] = st.chRms[c].get(); }
            st.meterL.take(); st.meterR.take();
            fader.pushChannelPeaks (pk, rm);
        }
        else fader.pushPeaks (st.meterL.take(), st.meterR.take(), st.rmsL.get(), st.rmsR.get());
    }
    void resetPeaks() override { fader.resetPeaks(); }
    void resized() override
    {
        const auto p = layoutFrame();                                           // 3.26.0: the same frame as the audio track strips (see StripLayout)
        outRow.setBounds (p.out);
        wells.push_back (p.fader.expanded (2, 0));
        fader.setBounds (p.fader);
        placePostSlot (postSlot, p.post);
        auto ms = p.ms;
        mute->setBounds (ms.removeFromLeft (ms.getWidth() / 2).reduced (1, 0));
        if (solo != nullptr) solo->setBounds (ms.reduced (1, 0));
        if (! external)
        {
            auto row = p.pans.withHeight (kPanRowH);
            auto head = row.removeFromTop (14);
            panLabel.setBounds (head.removeFromLeft (head.getWidth() / 2));
            panValue.setBounds (head.removeFromRight (36).reduced (0, 1));
            panSlider.setBounds (row);
        }

        auto t = p.content;                                                    // the section above the line, as on the audio track strips
        auto top = t.removeFromTop (layout.inputRows * kInputRowH);            // where audio track strips have their input selectors
        if (external)
        {
            if (layout.inputRows >= 2 && hpBox.getNumItems() == 0) topSections.push_back ({ "DRIVER OUTPUTS", top.removeFromTop (kSecH) });       // (one row: the box alone - its items say "Out")
            outBox.setBounds (top.removeFromTop (kInputRowH).reduced (0, 1));
            if (hpBox.getNumItems() > 0 && layout.inputRows >= 2) hpBox.setBounds (top.removeFromTop (kInputRowH).reduced (0, 1));     // (3.39.0: a monitor format's headphone pair, in the second row)
        }
        t.removeFromTop (3);
        auto lcRow = t.removeFromTop (kLcRowH);
        if (lcKey != nullptr) lcKey->setBounds (lcRow);
        t.removeFromTop (2);
        topSections.push_back ({ "INSERTS", t.removeFromTop (kSecH) });
        auto slotArea = t.removeFromTop (nSlots * kSlotH + 2);
        topWells.push_back (slotArea.expanded (2, 0));
        slots.setBounds (slotArea.reduced (0, 1));
        t.removeFromTop (4);
        if (external)
        {
            const auto row = t.removeFromTop (22);
            note.placeRightOf (row);
            if (hpBox.getNumItems() > 0 && layout.inputRows < 2) hpBox.setBounds (row.withTrimmedRight (24).reduced (0, 2));      // (one input row: under the inserts, beside the note)
            topContent.repaint(); return;
        }
        auto hdr = t.removeFromTop (kSendHdrH);
        toTrackButton.setBounds (hdr.removeFromRight (18).reduced (0, 1));
        topSections.push_back ({ "SENDS", hdr.withTrimmedRight (2) });
        auto sendArea = t.removeFromTop (layout.sendRows * kSendCellH);
        if (layout.sendRows > 0) topWells.push_back (sendArea.expanded (2, 0));
        const int cw = sendArea.getWidth() / 2;
        for (int k = 0; k < dials.size(); ++k)
            dials[k]->setBounds (juce::Rectangle<int> (sendArea.getX() + (k % 2) * cw, sendArea.getY() + (k / 2) * kSendCellH, cw, kSendCellH));
        topContent.repaint();
    }
protected:
    juce::String bandText() const override
    {
        if (! surround::isSurround (format)) return external ? "EXT BUS" : "INT BUS";
        return (external ? "EXT " : "INT ") + surround::key (format).toUpperCase();                    // 3.39.0: "INT 9.1.6", "EXT 9.1.6+HP"
    }
    juce::String plateText() const override { auto* b = app.project.findBus (busId); return b != nullptr ? b->name : juce::String(); }
    bool plateRenamable() const override { return true; }                    // 3.28.0: double-click the name plate to rename the bus
    // 4.2.15: an Int Bus's name plate selects it, as an audio strip's does (a click; Shift + click: every strip from the last one clicked to this
    // one; Ctrl + click: one more or one less). When the mouse is let go without having dragged - the plate also moves the bus.
    bool plateSelects() const override { return gang != nullptr; }
    void plateSelect (const juce::ModifierKeys& mods) override
    {
        if (gang == nullptr) return;
        if (mods.isShiftDown() && mods.isAltDown() && gang->isSelected (busId) && gang->selected.size() > 1) return;      // (the link keys held: the selection stays, as on an audio strip)
        gang->click (busId, mods);
    }
    int gangLook() const override { return gang == nullptr || ! gang->isSelected (busId) ? 0 : gang->linked (busId) ? 2 : 1; }
    std::vector<juce::Uuid> colourAlso() const override { return gang != nullptr ? gang->othersNow (busId) : std::vector<juce::Uuid>(); }
    /** 3.39.0: right-click the name plate - the bus's channel format (stereo or a surround format). */
    bool plateClicked (const juce::MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu()) return false;
        juce::PopupMenu m, f;
        // 4.3.0: in an immersive mix a bus's format is the mix's own - the encoder bus's room, an Int Bus converted to surround ("Convert to
        // surround bus", asked for on 29 December 2026) - and the project's (every other mixer's) is left alone
        const bool ownFormats = mixer.immersive;
        const bool encoder = isEncoderBus (app, mixer, busId);
        const auto list = ownFormats ? immersive::roomFormats() : surround::offered (external);
        for (size_t i = 0; i < list.size(); ++i)
        {
            if (list[i] == BusFormat::S714Hp) f.addSeparator();
            f.addItem ((int) i + 1, surround::name (list[i]) + "  (" + juce::String (surround::channels (list[i])) + (surround::channels (list[i]) == 1 ? " channel)" : " channels)"),
                       true, list[i] == format);
        }
        m.addSectionHeader (plateText());
        if (! ownFormats) m.addSubMenu ("Format", f);
        else if (encoder)
        {
            m.addSubMenu ("The room: this mix's speakers", f);
            m.addItem (9201, "Room view...");
        }
        else if (! external)
        {
            m.addSubMenu (surround::isSurround (format) ? "A surround bus in this mix" : "Convert to surround bus (in this mix)", f);
            m.addItem (9202, "Back to stereo (as in the stereo mix)", surround::isSurround (format) && ! surround::isSurround (app.project.busFormat (busId)));
        }
        if (gang != nullptr)                                                      // 4.2.15
        {
            m.addSeparator();
            m.addItem (9101, "Select every Int Bus");
            m.addItem (9102, "Select none", ! gang->selected.empty());
        }
        addMoveItems (m, false);                                                  // 3.58.0
        auto* a = &app; const auto id = busId;                                    // (by id: the strip is rebuilt when the format changes)
        auto cmd = onMoveCommand;
        auto room = onRoomView;
        const auto mid = mixer.id;
        juce::Component::SafePointer<BusStrip> safeMe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [a, id, mid, list, cmd, room, ownFormats, safeMe] (int r)
        {
            if (r == 9101 || r == 9102) { if (safeMe != nullptr && safeMe->gang != nullptr) { if (r == 9101) safeMe->gang->selectAll (true); else safeMe->gang->clear(); } return; }
            if (r == 9201) { if (room) room(); return; }
            if (r == 9202) { a->setNotice (a->setMixBusFormat (mid, id, a->project.busFormat (id))); return; }
            if (StripBase::isMoveCommand (r)) { if (cmd) cmd (r); return; }
            if (r < 1 || (size_t) r > list.size()) return;
            if (ownFormats) a->setNotice (a->setMixBusFormat (mid, id, list[(size_t) r - 1]));
            else changeBusFormat (*a, id, list[(size_t) r - 1]);
        });
        return true;
    }
private:
    void chooseTrack()
    {
        juce::PopupMenu m;
        std::vector<juce::Uuid> ids;
        for (auto& t : app.project.tracks)
        {
            const bool ok = app.project.sendAllowed (mixer, busId, t.id);
            auto* s = st.sends.find (t.id);
            ids.push_back (t.id);
            m.addItem ((int) ids.size(), t.name + (s != nullptr && s->active() ? "  (already sent)" : ok ? "" : "  (would loop)"), ok && ! (s != nullptr && s->active()));
        }
        if (ids.empty()) m.addItem (-1, "No audio tracks", false);
        auto* a = &app; const auto mid = mixer.id; const auto bid = busId;         // (3.27.1: by id, not through this - the strip may be rebuilt while the menu is open)
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&toTrackButton), [a, mid, bid, ids] (int r)
        {
            if (r < 1 || (size_t) r > ids.size()) return;
            if (auto* mx = a->findMixer (mid))
                if (a->setSendLevel (*mx, bid, ids[(size_t) r - 1], 0.0f) != SendResult::Refused) a->project.structureChanged();
        });
    }
    StripGang* gang = nullptr;                    // 4.2.15: the window's selection (an Int Bus only)
    AppContext& app; MixerState& mixer; juce::Uuid busId; BusState& st; bool external; SlotButtons slots; FaderBlock fader; StripOutputRow outRow;
    SlotButtons postSlot;                                                // 3.40.0: the post-fader slot, under the fader
    bool updating = false; int nSlots = kNumSlots;
    BusFormat format = BusFormat::Stereo;                                // 3.39.0
    juce::ComboBox hpBox;                                                // 3.39.0: a monitor format's headphone pair
    std::unique_ptr<LowCutKey> lcKey;                                   // Int Buses only
    InfoNote note; juce::ComboBox outBox;
    juce::OwnedArray<SendDial> dials; juce::TextButton toTrackButton;
    juce::OwnedArray<juce::TextButton> toggles; juce::TextButton *mute = nullptr, *solo = nullptr;
    juce::Label panLabel, panValue; valueentry::TypedSlider panSlider;
    std::unique_ptr<valueentry::ReadoutClick> panClick;
};

/** Which audio tracks and Int Buses a VCA controls in one mixer: a tick box for each. Opens from the strip's Assign button; every tick takes effect at once. */
class VcaAssignPanel : public juce::Component
{
public:
    VcaAssignPanel (AppContext& a, MixerState& m, const VcaDef& d) : app (a), mixer (m), vcaId (d.id)
    {
        title.setText ("VCA " + d.label() + " controls:", juce::dontSendNotification);
        title.setFont (juce::FontOptions (13.0f, juce::Font::bold)); title.setColour (juce::Label::textColourId, mixTheme().text);
        addAndMakeVisible (title);
        allBtn.setButtonText ("All tracks"); noneBtn.setButtonText ("None");
        allBtn.onClick  = [this] { setAll (true); };
        noneBtn.onClick = [this] { setAll (false); };
        addAndMakeVisible (allBtn); addAndMakeVisible (noneBtn);
        auto add = [this, &d] (const juce::Uuid& id, const juce::String& name)
        {
            auto* b = boxes.add (new juce::ToggleButton (name));
            b->setToggleState (app.project.isVcaMember (mixer, d, id), juce::dontSendNotification);
            b->setColour (juce::ToggleButton::textColourId, mixTheme().text);
            b->onClick = [this, id, b]
            {
                if (auto* v = app.project.findVca (vcaId)) { app.project.setVcaMember (mixer, *v, id, b->getToggleState()); app.project.changed(); }
            };
            ids.add (id);
            content.addAndMakeVisible (b);
        };
        for (auto& t : app.project.tracks) add (t.id, t.name);
        for (auto& b : app.project.buses) if (! b.external) add (b.id, b.name + "   (Int Bus)");
        empty.setText ("There are no audio tracks or Int Buses.", juce::dontSendNotification);
        empty.setColour (juce::Label::textColourId, mixTheme().dim);
        addChildComponent (empty); empty.setVisible (boxes.isEmpty());
        viewport.setViewedComponent (&content, false);
        viewport.setScrollBarsShown (true, false);
        addAndMakeVisible (viewport);
        setSize (260, juce::jlimit (150, 460, 70 + boxes.size() * 24));
    }
    void paint (juce::Graphics& g) override { g.fillAll (mixTheme().strip); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (8);
        title.setBounds (r.removeFromTop (22));
        auto row = r.removeFromTop (24);
        allBtn.setBounds (row.removeFromLeft (90)); row.removeFromLeft (6); noneBtn.setBounds (row.removeFromLeft (70));
        r.removeFromTop (4);
        viewport.setBounds (r);
        const int w = viewport.getWidth() - (viewport.isVerticalScrollBarShown() ? viewport.getScrollBarThickness() : 0);
        content.setSize (w, juce::jmax (24, boxes.size() * 24));
        for (int i = 0; i < boxes.size(); ++i) boxes[i]->setBounds (0, i * 24, w, 24);
        empty.setBounds (r.withHeight (22));
    }
private:
    void setAll (bool on)
    {
        auto* v = app.project.findVca (vcaId);
        if (v == nullptr) return;
        for (int i = 0; i < boxes.size(); ++i)
        {
            if (app.project.kindOf (ids[i]) != NodeKind::Track && on) continue;                  // "All tracks" ticks the audio tracks only
            boxes[i]->setToggleState (on, juce::dontSendNotification);
            app.project.setVcaMember (mixer, *v, ids[i], on);
        }
        app.project.changed();
    }
    AppContext& app; MixerState& mixer; juce::Uuid vcaId;
    juce::Label title, empty; juce::TextButton allBtn, noneBtn;
    juce::Viewport viewport; juce::Component content;
    juce::OwnedArray<juce::ToggleButton> boxes; juce::Array<juce::Uuid> ids;
};

/** A VCA strip: just a fader (and M / S). It carries no audio: it moves the faders of the strips it controls by the same amount, without touching their own faders. */
class VcaStrip : public StripBase
{
public:
    VcaStrip (AppContext& a, MixerState& m, const VcaDef& def)
        : StripBase (&a, def.id), app (a), mixer (m), vcaId (def.id), number (def.number), st (m.vcas[juce::jlimit (0, kMaxVcas - 1, def.number - 1)]),
          fader ([this] (float db) { st.gainDb.set (db); app.project.markDirty(); }, st.gainDb.get())
    {
        addAndMakeVisible (fader);
        mute = makeToggle (*this, toggles, "M", juce::Colour (0xffe0312b));
        mute->setTooltip ("Mute everything this VCA controls (this mixer only)");
        mute->onClick = [this] { st.mute.set (mute->getToggleState()); app.project.markDirty(); };
        solo = makeToggle (*this, toggles, "S", juce::Colour (0xfff2c200));
        solo->setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        solo->setTooltip ("Solo everything this VCA controls: those strips stay open, the rest is silenced (this mixer only)");
        solo->onClick = [this] { st.solo.set (solo->getToggleState()); app.project.markDirty(); };
        assignBtn.setButtonText ("Assign...");
        assignBtn.setTooltip ("Choose the audio tracks and Int Buses this VCA controls. Each one gets a glowing number on its strip.");
        assignBtn.onClick = [this] { openAssign(); };
        topContent.addAndMakeVisible (assignBtn);
        countLabel.setJustificationType (juce::Justification::centred); styleField (countLabel, 9.5f);
        topContent.addAndMakeVisible (countLabel);
        nameEd.setTextToShowWhenEmpty ("name (optional)", mixTheme().dim);
        nameEd.setFont (juce::FontOptions (11.0f));
        nameEd.setTooltip ("Type a name: the strip shows  " + juce::String (number) + " - name");
        nameEd.onReturnKey = [this] { commitName(); nameEd.giveAwayKeyboardFocus(); };      // Enter: done, and the box lets go of the keyboard (Space / R work again)
        nameEd.onEscapeKey = [this] { if (auto* v = app.project.findVca (vcaId)) nameEd.setText (v->name, juce::dontSendNotification); nameEd.giveAwayKeyboardFocus(); };
        nameEd.onFocusLost = [this] { commitName(); };
        topContent.addAndMakeVisible (nameEd);
        removeBtn.setButtonText ("Remove strip");
        removeBtn.setTooltip ("Takes this VCA's strip out of this mixer (the VCA itself stays in the project, and its settings here are kept); add it again with + Strip");
        removeBtn.onClick = [this]
        {
            const auto id = vcaId; auto* mx = &mixer; auto* ap = &app;
            juce::MessageManager::callAsync ([ap, mx, id] { if (auto* v = ap->project.findVca (id)) ap->project.showVca (*mx, *v, false); });
        };
        addAndMakeVisible (removeBtn);
        refreshFromModel();
    }
    void refreshFromModel() override
    {
        mute->setToggleState (st.mute.get(), juce::dontSendNotification);
        solo->setToggleState (st.solo.get(), juce::dontSendNotification);
        fader.setAccent (colour());
        int n = 0;
        for (auto& s : mixer.stripPool) if (s->vcaMask.load() & (1u << (number - 1))) ++n;
        for (auto& b : mixer.busPool)   if (b->vcaMask.load() & (1u << (number - 1))) ++n;
        countLabel.setText (n == 0 ? juce::String ("controls nothing") : n == 1 ? juce::String ("controls 1 strip") : "controls " + juce::String (n) + " strips", juce::dontSendNotification);
        if (auto* v = app.project.findVca (vcaId); v != nullptr && ! nameEd.hasKeyboardFocus (false)) nameEd.setText (v->name, juce::dontSendNotification);
        repaintIfLookChanged();
    }
    void tick() override
    {
        if (! fader.isBeingDragged()) fader.setDb (st.gainDb.get());
        if (mute->getToggleState() != st.mute.get()) mute->setToggleState (st.mute.get(), juce::dontSendNotification);          // (the control surface)
        if (solo->getToggleState() != st.solo.get()) solo->setToggleState (st.solo.get(), juce::dontSendNotification);
    }
    void resized() override
    {
        const auto p = layoutFrame (true);       // (the other strips keep a line for the plug-in delay above the name plate: the same room here, so M / S, the fader,
        removeBtn.setBounds (p.out);              //  its meter and level line up with theirs; a VCA has no pan: that room stays empty)
        wells.push_back (p.fader.expanded (2, 0));
        fader.setBounds (p.fader);
        auto ms = p.ms;
        mute->setBounds (ms.removeFromLeft (ms.getWidth() / 2).reduced (1, 0));
        solo->setBounds (ms.reduced (1, 0));
        auto t = p.content;                       // above the line, scrolling with the other strips
        topSections.push_back ({ "CONTROLS", t.removeFromTop (kSecH) });
        assignBtn.setBounds (t.removeFromTop (26).reduced (0, 1));
        countLabel.setBounds (t.removeFromTop (16));
        t.removeFromTop (6);
        topSections.push_back ({ "NAME", t.removeFromTop (kSecH) });
        nameEd.setBounds (t.removeFromTop (22).reduced (0, 1));
        topContent.repaint();
    }
protected:
    juce::String bandText() const override { return "VCA " + juce::String (number); }
    juce::String plateText() const override { auto* v = app.project.findVca (vcaId); return v != nullptr ? v->label() : juce::String(); }
    /** 3.58.0: right-click the name plate - its colour, and moving the strip (a click picks the colour, as on the coloured bar). */
    bool plateClicked (const juce::MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu()) return false;
        juce::PopupMenu m;
        m.addSectionHeader (plateText());
        m.addItem (1, "Colour...");
        addMoveItems (m, true);
        auto* a = &app; const auto id = vcaId; auto cmd = onMoveCommand;
        const auto where = plateRect().translated (getScreenX(), getScreenY());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [a, id, where, cmd] (int r)
        {
            if (r == 1) showColourPickerAt (*a, id, where);
            else if (StripBase::isMoveCommand (r) && cmd) cmd (r);
        });
        return true;
    }
private:
    void commitName()
    {
        auto* v = app.project.findVca (vcaId);
        if (v == nullptr) return;
        const auto t = nameEd.getText().trim();
        if (t == v->name) return;
        v->name = t; app.project.markDirty(); app.project.changed();         // (only a refresh: this editor must not be rebuilt while it is being used)
    }
    void openAssign()
    {
        auto* v = app.project.findVca (vcaId);
        if (v == nullptr) return;
        auto panel = std::make_unique<VcaAssignPanel> (app, mixer, *v);
        juce::CallOutBox::launchAsynchronously (std::move (panel), assignBtn.getScreenBounds(), nullptr);
    }
    AppContext& app; MixerState& mixer; juce::Uuid vcaId; int number; VcaState& st; FaderBlock fader;
    juce::OwnedArray<juce::TextButton> toggles; juce::TextButton *mute = nullptr, *solo = nullptr;
    juce::TextButton assignBtn, removeBtn; juce::Label countLabel; juce::TextEditor nameEd;
};

/** The last strip: what the level meters show and how they move (shared by all mixers and remembered), plus the phase scope. */
class MeterSettingsStrip : public StripBase
{
public:
    MeterSettingsStrip (AppContext& a, juce::Uuid mixerId, std::function<void()> resetFn)
        : StripBase (nullptr, juce::Uuid::null()), app (a), mixer (mixerId), onReset (std::move (resetFn))
    {
        resetButton.setButtonText ("Reset peaks");
        resetButton.setTooltip ("Clears all the peak-hold markers and numbers in this mixer. Peaks above -2 dBFS stay marked until you press this.");
        resetButton.onClick = [this] { if (onReset) onReset(); };
        addAndMakeVisible (resetButton);

        {
            int sel = 1;
            if (auto* mx = mixerState()) sel = mx->ditherBits.load() == 0 ? 0 : mx->ditherBits.load() == 16 ? 2 : 1;
            setup (ditherBox, ditherCap, "OUTPUT DITHER", { "Off", "24 bit", "16 bit" }, sel,
                   "Dither on this mixer's outputs to the interface, added just before the audio goes to the driver (TPDF, 1 LSB). "
                   "24 bit: for a 24-bit converter (the normal choice). 16 bit: when this mixer feeds a 16-bit device or recorder. "
                   "Off: none. Files are dithered separately whenever they are written (bounce, repairs, DDP).");
            ditherBox.onChange = [this]
            {
                if (auto* mx = mixerState())
                {
                    const int id = ditherBox.getSelectedId();
                    mx->ditherBits.store (id == 1 ? 0 : id == 3 ? 16 : 24);
                    app.project.markDirty();
                }
            };
        }
        const auto& ms = meterSettings();
        setup (modeBox, modeCap, "METER SHOWS", { "Peak", "RMS", "Peak + RMS" }, ms.mode,
               "Peak: the highest sample. RMS: the average energy (about 300 ms), closer to how loud it sounds. Peak + RMS: a bright RMS bar inside a dim peak bar.");
        setup (riseBox, riseCap, "RISE", { "Instant", "Fast", "Medium", "Slow" }, ms.rise, "How quickly the bar climbs when the level goes up: at once, or over 10, 50 or 300 ms. The lighter cap on the bar is always the sample peak, at once.");
        setup (fallBox, fallCap, "FALL", { "Fast", "Medium", "Slow", "Very slow" }, ms.fall, "How quickly the bar drops when the level goes down: 90, 25, 12 or 6 dB a second. The cap drops at 60 dB a second.");
        setup (holdBox, holdCap, "PEAK HOLD", { "Off", "1 second", "3 seconds", "10 seconds", "30 seconds", "Until reset" }, ms.hold,
               "How long the white peak marker stays before it drops. Peaks above -2 dBFS always stay until 'Reset peaks'.");
        auto change = [this]
        {
            auto& m = meterSettings();
            m.mode = modeBox.getSelectedId() - 1; m.rise = riseBox.getSelectedId() - 1; m.fall = fallBox.getSelectedId() - 1; m.hold = holdBox.getSelectedId() - 1;
            if (auto* st = app.props.getUserSettings())
            {
                st->setValue ("meterMode", m.mode); st->setValue ("meterRise", m.rise); st->setValue ("meterFall", m.fall); st->setValue ("meterHold", m.hold);
                app.props.saveIfNeeded();
            }
        };
        for (auto* b : { &modeBox, &riseBox, &fallBox, &holdBox }) b->onChange = change;

        scopeButton.setButtonText ("Phase scope...");
        scopeButton.setTooltip ("Open a stereo phase scope (goniometer) for any audio track, Int Bus or Ext Bus of this mixer");
        scopeButton.onClick = [this] { if (app.showScope) app.showScope (mixer); };
        addAndMakeVisible (scopeButton);
        // 3.42.0: only in an edit's own mixer, once the edit has a frozen version: every setting that differs from the mixer as it was then, each with Put back
        if (auto* mx = mixerState(); mx != nullptr && ! mx->editId.isNull())
        {
            changesButton.setButtonText ("Changes...");
            changesButton.setTooltip ("The settings of this mixer that differ from how it was when a version of the edit was frozen (Edit 1, Edit 2 ...): every fader to 0.1 dB, pan, mute, send, low cut and plug-in, "
                                      "each with a Put back key. Also puts the whole mix back. (Versions: the tabs above the edit's timeline.)");
            changesButton.onClick = [this] { showMixChangesPanel (app, mixer); };
            addAndMakeVisible (changesButton);
        }
        monoButton.setButtonText ("Mono");
        monoButton.setClickingTogglesState (true);
        monoButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffe8a317));
        monoButton.setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        monoButton.setTooltip ("Mono check: this mixer's outputs to the interface carry the stereo pair added together (L+R)/2 on both sides, "
                               "so you can hear phase and mono-compatibility problems. Lit = mono. It only changes what you hear, never files or bounces, and is off again when the project opens.");
        if (auto* mx = mixerState()) monoButton.setToggleState (mx->monoCheck.load(), juce::dontSendNotification);
        monoButton.onClick = [this] { if (auto* mx = mixerState()) mx->monoCheck.store (monoButton.getToggleState()); };
        addAndMakeVisible (monoButton);
        addStripButton.setButtonText ("+ Strip...");
        addStripButton.setTooltip ("Add a strip to the project: an Int Bus, an Ext Bus or a VCA (a fader that controls the level of other strips). Int and Ext Buses are added to the whole project (every mixer); a VCA is added to this mixer. Audio strips hidden from this mixer are shown again from here too.");
        addStripButton.onClick = [this] { chooseNewStrip(); };
        addAndMakeVisible (addStripButton);
        // 3.20.0: only in an edit's own mixer - its strips made to match the edit's tracks, or all shown again (one click each; nothing keeps following)
        if (auto* mx = mixerState(); mx != nullptr && ! mx->editId.isNull())
        {
            matchButton.setButtonText ("Match edit");
            matchButton.setTooltip ("Makes this mixer's audio strips match the edit's tracks: the strips of tracks that are not in the edit are hidden, "
                                    "and those of tracks in the edit that were hidden come back. Once, now - press it again after changing the edit's tracks.");
            matchButton.onClick = [this] { matchEdit(); };
            showAllButton.setButtonText ("Show all strips");
            showAllButton.setTooltip ("Shows every audio strip this mixer has hidden");
            showAllButton.onClick = [this] { showAllStrips(); };
            addAndMakeVisible (matchButton); addAndMakeVisible (showAllButton);
        }
        styleCaption (widthCap, "STRIP WIDTH"); addAndMakeVisible (widthCap);
        narrowerButton.setButtonText ("-"); widerButton.setButtonText ("+");
        narrowerButton.setTooltip ("Make every strip narrower (fits more strips in the window)");
        widerButton.setTooltip ("Make every strip wider");
        narrowerButton.onClick = [this] { stepWidth (-1); };
        widerButton.onClick = [this] { stepWidth (+1); };
        addAndMakeVisible (narrowerButton); addAndMakeVisible (widerButton);
        showWidth();
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (4, 0);
        r.removeFromTop (kBandH + 6);
        auto place = [&] (juce::Label& cap, juce::ComboBox& box)
        {
            cap.setBounds (r.removeFromTop (12));
            box.setBounds (r.removeFromTop (22).reduced (0, 1));
            r.removeFromTop (6);
        };
        place (ditherCap, ditherBox);
        place (modeCap, modeBox); place (riseCap, riseBox); place (fallCap, fallBox); place (holdCap, holdBox);
        r.removeFromTop (4);
        resetButton.setBounds (r.removeFromTop (26).reduced (0, 1));            // 3.58.0: just above the phase scope (it was at the top of the strip)
        scopeButton.setBounds (r.removeFromTop (26).reduced (0, 1));
        if (changesButton.isVisible()) changesButton.setBounds (r.removeFromTop (26).reduced (0, 1));
        monoButton.setBounds (r.removeFromTop (26).reduced (0, 1));
        r.removeFromTop (8);
        addStripButton.setBounds (r.removeFromTop (26).reduced (0, 1));
        if (matchButton.isVisible())
        {
            matchButton.setBounds (r.removeFromTop (26).reduced (0, 1));
            showAllButton.setBounds (r.removeFromTop (26).reduced (0, 1));
        }
        r.removeFromTop (8);
        widthCap.setBounds (r.removeFromTop (12));
        auto row = r.removeFromTop (26).reduced (0, 1);
        narrowerButton.setBounds (row.removeFromLeft (row.getWidth() / 2).reduced (0, 0).withTrimmedRight (2));
        widerButton.setBounds (row.withTrimmedLeft (2));
    }
    bool hasFader() const override { return false; }
protected:
    juce::String bandText() const override { return "METERS"; }
private:
    void showWidth()
    {
        widthCap.setText ("STRIP WIDTH " + juce::String (stripWidthLevel() + 1) + " / 6", juce::dontSendNotification);
        narrowerButton.setEnabled (stripWidthLevel() > 0); widerButton.setEnabled (stripWidthLevel() < 5);
    }
    void stepWidth (int d)
    {
        const int lv = juce::jlimit (0, 5, stripWidthLevel() + d);
        if (lv == stripWidthLevel()) return;
        stripWidthLevel() = lv; ++stripWidthGen();
        if (auto* st = app.props.getUserSettings()) { st->setValue ("mixerStripWidth", lv); app.props.saveIfNeeded(); }
        showWidth();
    }
    /** 3.20.0: Match edit (Project::matchMixerToEdit). Rebuilds the mixer window, so nothing of 'this' is used after it. */
    void matchEdit()
    {
        auto* mx = mixerState();
        if (mx == nullptr || mx->editId.isNull()) return;
        const auto* e = app.project.findEdit (mx->editId);
        if (e == nullptr) return;
        const auto [hidden, shown] = app.project.matchMixerToEdit (*mx, *e);     // (the edit's tracks: every project track while it has no rows of its own)
        auto& appRef = app;
        appRef.setNotice (hidden == 0 && shown == 0 ? juce::String ("The mixer already matches the edit.")
                                                    : "The mixer now matches the edit: " + juce::String (hidden) + " strip(s) hidden, " + juce::String (shown) + " shown again.");
        if (hidden + shown > 0) { appRef.engine.rebuildPlan(); appRef.project.markDirty(); appRef.project.structureChanged(); }
    }
    /** 3.20.0: Show all strips - every audio strip this mixer has hidden comes back (as + Strip > Show a hidden audio strip again > All of them). */
    void showAllStrips()
    {
        auto* mx = mixerState();
        if (mx == nullptr) return;
        if (mx->hiddenStrips.empty()) { app.setNotice ("No strips are hidden in this mixer."); return; }
        auto& appRef = app;
        appRef.setNotice ("Showing all " + juce::String ((int) mx->hiddenStrips.size()) + " hidden strip(s) again.");
        mx->hiddenStrips.clear();
        appRef.engine.rebuildPlan(); appRef.project.markDirty(); appRef.project.structureChanged();
    }
    void chooseNewStrip()
    {
        auto* mx = mixerState();
        if (mx == nullptr) return;
        juce::PopupMenu m, vca, intFormats, extFormats;
        const auto intList = surround::offered (false), extList = surround::offered (true);       // 3.39.0: stereo, or a surround format
        for (size_t i = 0; i < intList.size(); ++i) intFormats.addItem (1000 + (int) i, surround::name (intList[i]) + (i == 0 ? "" : "  (" + juce::String (surround::channels (intList[i])) + " channels)"));
        for (size_t i = 0; i < extList.size(); ++i)
        {
            if (extList[i] == BusFormat::S714Hp) extFormats.addSeparator();
            extFormats.addItem (2000 + (int) i, surround::name (extList[i]) + (i == 0 ? "" : "  (" + juce::String (surround::channels (extList[i])) + " channels)"));
        }
        m.addSubMenu ("Int Bus", intFormats);
        m.addSubMenu ("Ext Bus", extFormats);
        vca.addItem (10, "New VCA");
        std::vector<juce::Uuid> hidden;
        for (auto& v : app.project.vcas)
            if (! (mx->vcaShown.load() & (1u << (v.number - 1)))) { hidden.push_back (v.id); vca.addItem (100 + (int) hidden.size() - 1, "VCA " + v.label() + "  (already in the project)"); }
        m.addSubMenu ("VCA", vca);
        juce::PopupMenu shows;                                     // audio tracks hidden from this mixer (right-click a name plate: Hide)
        std::vector<juce::Uuid> hiddenTracks;
        for (auto& t : app.project.tracks) if (mx->isStripHidden (t.id)) { hiddenTracks.push_back (t.id); shows.addItem (500 + (int) hiddenTracks.size() - 1, t.name); }
        if (! hiddenTracks.empty()) { shows.addSeparator(); shows.addItem (499, "All of them (" + juce::String ((int) hiddenTracks.size()) + ")"); }
        m.addSeparator();
        m.addSubMenu ("Show a hidden audio strip again", shows, ! hiddenTracks.empty());
        const auto mid = mixer;
        auto* a = &app;                                                            // (3.27.1: the METERS strip may be rebuilt while the menu is open: nothing of this is used)
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addStripButton), [a, mid, hidden, hiddenTracks] (int r)
        {
            auto& app = *a;
            if (r <= 0) return;
            MixerState* mx2 = nullptr;
            for (auto& mm : app.project.mixers) if (mm->id == mid) mx2 = mm.get();
            if (mx2 == nullptr) return;
            if (r == 499 || (r >= 500 && (size_t) (r - 500) < hiddenTracks.size()))
            {
                auto& h = mx2->hiddenStrips;
                if (r == 499) h.clear();
                else h.erase (std::remove (h.begin(), h.end(), hiddenTracks[(size_t) (r - 500)]), h.end());
                app.engine.rebuildPlan(); app.project.markDirty(); app.project.structureChanged();
                return;
            }
            if (app.engine.isRecording()) { showError ("Recording", "Strips cannot be added while recording."); return; }
            if ((r >= 1000 && r < 1000 + 16) || (r >= 2000 && r < 2000 + 16))
            {
                const bool ext = r >= 2000;
                const auto list = surround::offered (ext);
                const int k = r - (ext ? 2000 : 1000);
                if (k >= (int) list.size()) return;
                const auto f = list[(size_t) k];
                const juce::String kind = ext ? "Ext bus" : "Int bus";
                app.project.addBus (kind + " " + juce::String ((int) app.project.busIndices (ext).size() + 1) + (surround::isSurround (f) ? " (" + surround::name (f) + ")" : juce::String()), ext, f);
            }
            else if (r == 10)
            {
                if (auto* v = app.project.addVca ({}, false)) app.project.showVca (*mx2, *v, true);
                else showError ("VCAs", "There can be at most " + juce::String (kMaxVcas) + " VCAs.");
            }
            else if (r >= 100 && (size_t) (r - 100) < hidden.size())
                if (auto* v = app.project.findVca (hidden[(size_t) (r - 100)])) app.project.showVca (*mx2, *v, true);
        });
    }
    void setup (juce::ComboBox& box, juce::Label& cap, const juce::String& title, const juce::StringArray& items, int sel, const juce::String& tip)
    {
        styleCaption (cap, title);
        addAndMakeVisible (cap);
        for (int i = 0; i < items.size(); ++i) box.addItem (items[i], i + 1);
        box.setSelectedId (juce::jlimit (0, items.size() - 1, sel) + 1, juce::dontSendNotification);
        box.setTooltip (tip);
        addAndMakeVisible (box);
    }
    MixerState* mixerState() const
    {
        for (auto& m : app.project.mixers) if (m->id == mixer) return m.get();
        return nullptr;
    }
    AppContext& app; juce::Uuid mixer; std::function<void()> onReset;
    juce::TextButton resetButton, scopeButton, monoButton, addStripButton, narrowerButton, widerButton;
    juce::TextButton matchButton, showAllButton;            // (3.20.0: an edit's own mixer only)
    juce::TextButton changesButton;                         // (3.42.0: an edit's own mixer only: the changes since a frozen version)
    juce::Label widthCap;
    juce::ComboBox ditherBox, modeBox, riseBox, fallBox, holdBox;
    juce::Label ditherCap, modeCap, riseCap, fallCap, holdCap;
};

/** 3.26.0: the fader line over every strip (above the pans): drag it up for taller faders - the section above it (inputs, inserts, sends) is covered and
    scrolls - or down for shorter ones; double-click for the normal size again. Each strip draws its own groove; this only takes the mouse, and lights up. */
class FaderLine : public juce::Component, public juce::SettableTooltipClient
{
public:
    FaderLine()
    {
        setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
        setRepaintsOnMouseActivity (true);
        setTooltip ("Drag up for taller faders (the inserts and sends above are covered and get a scroll bar), down for shorter ones. Double-click: back to the normal size.");
    }
    std::function<void()> onStart, onEnd, onReset;
    std::function<void (int)> onDrag;                       // how far the mouse has moved down since it was pressed
    /** 4.2.24: the stretches of it (x in its parent) that lie over a strip without a fader - the METERS strip, which can be anywhere among the
        strips now: there the line is not, for the eye or for the mouse (the strip's own buttons are under it). */
    std::vector<juce::Range<int>> holes;
    bool hitTest (int x, int) override { for (auto& h : holes) if (h.contains (x + getX())) return false; return true; }
    void paint (juce::Graphics& g) override
    {
        if (! isMouseOverOrDragging()) return;
        juce::RectangleList<int> line (getLocalBounds().withSizeKeepingCentre (getWidth(), 3));
        for (auto& h : holes) line.subtract (juce::Rectangle<int> (h.getStart() - getX(), 0, h.getLength(), getHeight()));
        g.setColour (theme::accent.withAlpha (0.45f)); g.fillRectList (line);
    }
    void mouseDown (const juce::MouseEvent&) override { if (onStart) onStart(); }
    void mouseDrag (const juce::MouseEvent& e) override { if (onDrag) onDrag (e.getDistanceFromDragStartY()); }
    void mouseUp (const juce::MouseEvent&) override { if (onEnd) onEnd(); }
    void mouseDoubleClick (const juce::MouseEvent&) override { if (onReset) onReset(); }
};

class MixerStripsHolder : public juce::Component
{
public:
    static constexpr int kEdge = 6;                       // the dark border above and below the strips: as wide as the one on the left
    MixerStripsHolder() { addChildComponent (faderLine); }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (mixTheme().bg);
        // 4.2.14 (asked for on 9 December 2026: "a more defined edge between each strip ... Perhaps a dark black line between each strip (not too
        // thick though)"): a black line down the middle of the gap between two strips, the whole height of the strips
        g.setColour (juce::Colours::black);
        for (int i = 1; i < strips.size(); ++i)
            g.fillRect (strips[i]->getX() - (kGap + 1) / 2, strips[i]->getY(), 1, strips[i]->getHeight());
    }
    static constexpr int kGap = 5;                        // between two strips (4.2.14: 5, the black line in its middle; it was 3)
    void clear() { strips.clear(); widths.clear(); dropGap = -1; movingId = juce::Uuid::null(); }
    /** 4.2.14: the drag left this holder (the strip is over another area now): its gap line and veil go. */
    void cancelDrag() { if (dropGap >= 0 || ! movingId.isNull()) { dropGap = -1; movingId = juce::Uuid::null(); repaint(); } }
    bool has (const StripBase& s) const { return strips.contains (const_cast<StripBase*> (&s)); }      // (the widths too: they used to be kept, so a rebuilt strip took the OLD strip's width; a strip leaves its parent as it goes, the fader line stays)
    /** 3.58.0: a bus or VCA strip dragged sideways (StripBase::onMoveDrag): the gap it would go into shows as a bright line, and the view scrolls at
        its edges; let go, and onDrop is told the strip and the strip it now comes after (null: first). */
    std::function<void (const juce::Uuid& strip, const juce::Uuid& after)> onDrop;
    void moveDrag (StripBase& s, const juce::MouseEvent& e, int phase)
    {
        const int x = e.getEventRelativeTo (this).x;
        if (phase == 1)
        {
            if (auto* vp = findParentComponentOfClass<juce::Viewport>())
            {
                const auto p = e.getEventRelativeTo (vp).getPosition();
                vp->autoScroll (p.x, p.y, 48, 18);
            }
            const int g = gapAt (e.getEventRelativeTo (this).x);
            if (g != dropGap || movingId != s.getNodeId()) { dropGap = g; movingId = s.getNodeId(); repaint(); }
            return;
        }
        const int g = gapAt (x);
        const auto id = s.getNodeId();
        dropGap = -1; movingId = juce::Uuid::null(); repaint();
        auto after = juce::Uuid::null();                    // the strip left of the gap (not the one moved, nor the METERS strip - it is no strip to come after), or none: first
        for (int i = juce::jmin (g, strips.size()) - 1; i >= 0; --i)
            if (strips[i] != &s && strips[i]->hasFader()) { after = strips[i]->getNodeId(); break; }
        if (onDrop) onDrop (id, after);
    }
    void paintOverChildren (juce::Graphics& g) override
    {
        const int n = strips.size();
        if (dropGap < 0 || n == 0) return;
        for (int i = 0; i < n; ++i)                         // the strip being moved: a veil over it
            if (strips[i]->hasFader() && strips[i]->getNodeId() == movingId) { g.setColour (theme::accent.withAlpha (0.16f)); g.fillRoundedRectangle (strips[i]->getBounds().toFloat(), 6.0f); }
        const int x = dropGap <= 0 ? strips[0]->getX() - 4
                    : dropGap >= n ? strips[n - 1]->getRight() + 1
                                   : strips[dropGap - 1]->getRight() + 1;
        g.setColour (theme::accent);
        g.fillRoundedRectangle (juce::Rectangle<float> ((float) x, (float) strips[0]->getY() - 2.0f, 3.0f, (float) strips[0]->getHeight() + 4.0f), 1.5f);
    }
    void add (StripBase* s, int width = -1) { strips.add (s); widths.add (width < 0 ? stripWidth() : width); addAndMakeVisible (s); }
    /** Every strip 'height' high, laid out by L (3.26.0); the fader line across the strips that have a fader. */
    void layout (int height, const StripLayout& L)
    {
        int x = 6, faderRight = 6;
        faderLine.holes.clear();
        for (int i = 0; i < strips.size(); ++i)
        {
            strips[i]->setLayout (L);
            strips[i]->setBounds (x, kEdge, widths[i], height);
            strips[i]->resized();                             // (also when its size stayed: the layout may have changed)
            if (! strips[i]->hasFader()) faderLine.holes.push_back ({ x - 2, x + widths[i] + 2 });      // (4.2.24: the METERS strip, wherever it is)
            x += widths[i] + kGap;
            if (strips[i]->hasFader()) faderRight = x - kGap;
        }
        naturalW = strips.isEmpty() ? 0 : x + 1; naturalH = height + 2 * kEdge;      // (4.2.14: an area with no strips has no width)
        setSize (juce::jmax (naturalW, minW), juce::jmax (naturalH, minH));
        faderLine.setBounds (6, kEdge + kTopMargin + L.topShown, juce::jmax (0, faderRight - 6), kDividerH);
        faderLine.setVisible (faderRight > 6);
        faderLine.toFront (false);
    }
    void setTopScroll (int sc) { for (auto* s : strips) s->setTopScroll (sc); }
    FaderLine faderLine;
    /** Keeps the dark ground behind the strips filling the whole window. */
    void setMinimumSize (int w, int h) { minW = w; minH = h; setSize (juce::jmax (naturalW, minW), juce::jmax (naturalH, minH)); }
    /** The width the strips need. (4.2.14: worked out from the strips, so it is right before they are first laid out - the pinned areas are
        sized from it - and 0 for an area with none.) */
    int getNaturalWidth() const noexcept  { if (strips.isEmpty()) return 0; int x = 6; for (int w : widths) x += w + kGap; return x + 1; }
    int getNumStrips() const noexcept { return strips.size(); }
    void refreshFromModel() { for (auto* s : strips) s->refreshFromModel(); }
    void tick() { gang.tick(); for (auto* s : strips) s->tick(); }
    void resetPeaks() { for (auto* s : strips) s->resetPeaks(); }
    /** After a rebuild: a selected strip that is no longer there (hidden, its track deleted) is no longer selected. */
    void pruneGang()
    {
        auto& sel = gang.selected;
        sel.erase (std::remove_if (sel.begin(), sel.end(), [this] (const juce::Uuid& id)
        {
            for (auto* mm : gang.members) if (mm->gangId() == id) return false;
            return true;
        }), sel.end());
    }
    StripGang gang;                                        // (declared before the strips: it outlives them)
    /** 4.2.24, for the checks: the strips' node ids in the order they stand ("METERS" for the strip without a fader). */
    juce::StringArray orderText() const { juce::StringArray a; for (auto* s : strips) a.add (s->hasFader() ? s->getNodeId().toString() : juce::String ("METERS")); return a; }
private:
    /** The gap nearest x: 0 = before the first strip, n = after the last. (4.2.24: the METERS strip - the one without a fader - stands right
        after the Main strip wherever that is, so it can be anywhere among the strips; there is no gap between the two: the one in front of the
        METERS strip counts as the one after it.) */
    int gapAt (int x) const
    {
        const int n = strips.size();
        int g = n;
        for (int i = 0; i < n; ++i) if (x < strips[i]->getBounds().getCentreX()) { g = i; break; }
        if (g < n && ! strips[g]->hasFader()) ++g;
        return g;
    }
    juce::OwnedArray<StripBase> strips;
    juce::Array<int> widths;
    int naturalW = 0, naturalH = 0, minW = 0, minH = 0;
    int dropGap = -1; juce::Uuid movingId = juce::Uuid::null();       // 3.58.0: a strip being dragged sideways
};

/** 4.2.14: the bar between a pinned area and the middle of the mixer: dragged sideways it makes the area narrower or wider. */
class PinSplitter : public juce::Component, public juce::SettableTooltipClient
{
public:
    static constexpr int kWidth = 7;
    PinSplitter()
    {
        setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
        setRepaintsOnMouseActivity (true);
        setTooltip ("The edge of the pinned strips. Drag it sideways to make their area narrower (it gets a scroll bar of its own) or wider (never wider than its strips). Double-click: as wide as its strips.");
    }
    std::function<void (int phase, int dx)> onDrag;         // phase 0 = pressed, 1 = dragged by dx, 2 = let go, 3 = double-click
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black);
        g.setColour (isMouseOverOrDragging() ? theme::accent : mixTheme().dim.withAlpha (0.55f));
        g.fillRect (getLocalBounds().withSizeKeepingCentre (isMouseOverOrDragging() ? 3 : 1, getHeight()));
    }
    void mouseDown (const juce::MouseEvent&) override { if (onDrag) onDrag (0, 0); }
    void mouseDrag (const juce::MouseEvent& e) override { if (onDrag) onDrag (1, e.getDistanceFromDragStartX()); }
    void mouseUp (const juce::MouseEvent&) override { if (onDrag) onDrag (2, 0); }
    void mouseDoubleClick (const juce::MouseEvent&) override { if (onDrag) onDrag (3, 0); }
};
constexpr int kAreaMin = 60;         // the least width of a pinned area
constexpr int kMiddleMin = 140;      // what the pinned areas leave the middle when the window is narrow
constexpr int kPinBand = 26;         // where there is no pinned area yet: the band at that edge a dragged strip is dropped on to start one

// ============================================================================ window
MixerComponent::MixerComponent (AppContext& a, const juce::Uuid& id)
    : app (a), mixerId (id), holder (new MixerStripsHolder()), leftHolder (new MixerStripsHolder()), rightHolder (new MixerStripsHolder())
{
    app.wakeMixer (mixerId);                                // 4.2.26: an Edit's mixer starts its plug-ins the first time it is called on (not while a take records: then at
    wakeOnClick = std::make_unique<WakeOnClick> (*this, [this] { app.wakeMixer (this->mixerId); });     //  the next click in this window once it has stopped)
    setMixDark (theme::isDark());                           // the mixers follow the program-wide dark / light look
    shownDark = mixTheme().dark; shownGen = theme::generation();
    mixLook.apply();
    viewport.setLookAndFeel (&mixLook);

    addAndMakeVisible (statusLabel);
    statusLabel.setFont (juce::FontOptions (12.0f));
    statusLabel.setColour (juce::Label::textColourId, theme::warn);
    // 4.3.0 (docs/IMMERSIVE.md; asked for on 29 December 2026: "a button somewhere that makes sense ... 'Generate Immersive Mixer'. Perhaps the
    // best place for that is in the Edit Window's mixer"): an Edit's mixer makes its immersive mix here, and - once it has one - switches
    // between its stereo mix and its immersive one, and opens the room view
    generateButton.setButtonText ("Generate Immersive Mixer");
    generateButton.setTooltip ("Makes this edit's immersive mix (Dolby Atmos) from its stereo mix: the same strips, levels, plug-ins and automation, with the main output as a surround bus - "
                               "the encoder bus. The stereo mix is kept exactly as it is, and nothing done to the immersive mix changes it. You choose the room (the speakers) next.");
    generateButton.onClick = [this] { askGenerateImmersive(); };
    addChildComponent (generateButton);
    for (auto* b : { &stereoMixButton, &immersiveMixButton })
    {
        b->setClickingTogglesState (false);
        b->setColour (juce::TextButton::buttonOnColourId, theme::accent);
        addChildComponent (*b);
    }
    stereoMixButton.setButtonText ("Stereo"); immersiveMixButton.setButtonText ("Immersive");
    stereoMixButton.setConnectedEdges (juce::Button::ConnectedOnRight); immersiveMixButton.setConnectedEdges (juce::Button::ConnectedOnLeft);
    stereoMixButton.setTooltip ("This edit's stereo mix. Click to load it into this mixer (its plug-ins start again: a moment). The immersive mix rests as it was left. "
                                "Right-click: remove the immersive mix.");
    immersiveMixButton.setTooltip ("This edit's immersive mix (Dolby Atmos). Click to load it into this mixer (its plug-ins start again: a moment). The stereo mix rests as it was left. "
                                   "Right-click: remove the immersive mix.");
    stereoMixButton.onClick = [this] { switchMix (false); };
    immersiveMixButton.onClick = [this] { switchMix (true); };
    stereoMixButton.addMouseListener (this, false); immersiveMixButton.addMouseListener (this, false);
    roomButton.setButtonText ("Room");
    roomButton.setTooltip ("The room view: everything that feeds the immersive mix's encoder bus, where it is in the room, in three dimensions");
    roomButton.onClick = [this] { showRoomView(); };
    addChildComponent (roomButton);
    addChildComponent (atmosButton);                         // 3.39.0: shown while the project has a Dolby Atmos Composer
    atmosButton.setTooltip ("Plays the edit you were last in (its window) from 3 s before its first sound to 10 s after its last, through the mixers, so the "
                            "Dolby Atmos Composer can write its Atmos file: it writes while the piece plays through it, from its in-point to its out-point - set those "
                            "to the edit's start and end in the Composer. Space stops it.");
    atmosButton.onClick = [this]
    {
        if (auto* t = ToolWindow::lastTransportWindow())
            if (auto* ew = dynamic_cast<EditWindowComponent*> (t->getContentComponent()))
            {
                if (const auto err = ew->playAtmosPass(); err.isNotEmpty()) showError ("Atmos pass", err);
                return;
            }
        showError ("Atmos pass", "Open the edit's window first (the pass plays the edit window you were last in).");
    };
    if (auto* st = app.props.getUserSettings())              // the meter settings are shared by all mixers
    {
        auto& m = meterSettings();
        m.mode = st->getIntValue ("meterMode", m.mode); m.rise = st->getIntValue ("meterRise", m.rise);
        m.fall = st->getIntValue ("meterFall", m.fall); m.hold = st->getIntValue ("meterHold", m.hold);
        stripWidthLevel() = juce::jlimit (0, 5, st->getIntValue ("mixerStripWidth", stripWidthLevel()));
        mixerFaderPref() = juce::jlimit (0, 4000, st->getIntValue ("mixerFaderHeight", mixerFaderPref()));       // 3.26.0
    }
    shownWidthGen = stripWidthGen();
    shownFaderGen = faderPrefGen();
    topBar.setLookAndFeel (&mixLook);
    topBar.setAutoHide (false);
    topBar.addListener (this);
    addChildComponent (topBar);
    viewport.onWheel  = [this] (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) { return wheelOverTop (*holder, e, w); };
    leftView.onWheel  = [this] (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) { return wheelOverTop (*leftHolder, e, w); };
    rightView.onWheel = [this] (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) { return wheelOverTop (*rightHolder, e, w); };
    for (auto* hh : { holder.get(), leftHolder.get(), rightHolder.get() })       // (4.2.14: the fader line runs through all three areas)
    {
        hh->faderLine.onStart = [this] { dragFader = lastFaderH; lineDragging = true; };
        hh->faderLine.onDrag = [this] (int dy)                      // up = taller faders: the section above the line is covered, and scrolls
        {
            mixerFaderPref() = juce::jmax (kFaderMin, dragFader - dy);
            shownFaderGen = ++faderPrefGen();
            layoutView();
        };
        hh->faderLine.onEnd = [this]
        {
            lineDragging = false;
            layoutView();                                           // (the empty insert slots a tall window shows, held while dragging)
            saveFaderPref();
        };
        hh->faderLine.onReset = [this] { mixerFaderPref() = 0; shownFaderGen = ++faderPrefGen(); layoutView(); saveFaderPref(); };
        hh->onDrop = [this] (const juce::Uuid& strip, const juce::Uuid& after) { moveStrip (strip, after); };      // 3.58.0
    }

    themeButton.setTooltip ("Switch the whole program between the light look and the dark look (the same colours, a shade darker)");
    themeButton.onClick = [] { if (themeSwitchHook()) themeSwitchHook() (! theme::isDark()); };
    addAndMakeVisible (themeButton);

    auditionButton.setClickingTogglesState (false);
    auditionButton.onClick = [this] { if (auto* m = mixer()) { app.setAudition (m->id); if (app.isAuditioning (m->id) && app.showMixer) app.showMixer (m->id); } };
    addChildComponent (auditionButton);
    altButton.setTooltip ("Make this the Alt Mixer: the one the second Mixer key of the Stream Deck opens and closes. Lit = it is. (With none chosen, the first cue mixer is used.)");
    altButton.onClick = [this] { if (auto* m = mixer()) { app.project.altMixer = app.project.altMixer == m->id ? juce::Uuid::null() : m->id; app.project.markDirty(); app.project.sendChangeMessage(); } };
    addChildComponent (altButton);
    copyButton.setTooltip ("Copy this mixer: tick faders, sends, pan and inserts, then copy it (to Paste in another mixer) or send it straight to any mixer");
    pasteButton.setButtonText ("Paste");
    pasteButton.onClick = [this] { pasteHere(); };
    addChildComponent (pasteButton);
    copyButton.onClick = [this] { showCopyMenu(); };
    addAndMakeVisible (copyButton);
    deleteButton.setTooltip ("Delete this cue mixer (the processing mixer cannot be deleted)");
    deleteButton.onClick = [this]
    {
        auto* m = mixer();
        if (m == nullptr || app.isEngineerMixer (m->id)) return;
        const auto id = m->id;
        confirmAsync ("Delete cue mixer", "Delete the cue mixer '" + m->name + "'?\n\nIts levels, sends and plug-ins are lost. Nothing else is touched.", "Delete",
                      [a = &app, id] { a->deleteMixer (id); });                       // (3.27.1: the window can be closed from the control port while the box is up)
    };
    addChildComponent (deleteButton);

    followBox.setTooltip ("Ticked: this cue mixer plays exactly what the processing mixer sends to its main output (plug-ins, automation and all), on every one of "
                          "this mixer's Ext Bus outputs. This mixer's own mix is kept as it is, untouched, and comes back the moment you untick it.");
    followBox.setColour (juce::ToggleButton::textColourId, theme::text);
    followBox.onClick = [this]
    {
        if (auto* m = mixer()) { m->followProcessing.set (followBox.getToggleState()); app.project.markDirty(); }
        updateFollow();
    };
    addChildComponent (followBox);

    nameCaption.setText ("Mixer name:", juce::dontSendNotification);
    addAndMakeVisible (nameCaption);
    nameEditor.setTooltip ("Type a new name and press Enter to rename this mixer");
    if (auto* m = mixer()) nameEditor.setText (m->name, juce::dontSendNotification);
    auto commitName = [this]
    {
        auto* m = mixer();
        const auto t = nameEditor.getText().trim();
        if (m == nullptr || t.isEmpty() || t == m->name) { if (m != nullptr) nameEditor.setText (m->name, juce::dontSendNotification); return; }
        if (! m->editId.isNull())                  // an Edit's mixer carries the name of its Edit: renaming one renames the other
        { if (auto* e = app.project.findEdit (m->editId)) e->name = t; }
        m->name = t;
        app.project.syncEditMixers();
        app.project.structureChanged();            // titles and menus pick the new name up
    };
    nameEditor.onReturnKey = [this, commitName] { commitName(); nameEditor.giveAwayKeyboardFocus(); };     // Enter: done, and the box lets go of the keyboard
    nameEditor.onFocusLost = commitName;
    addAndMakeVisible (nameEditor);

    // 3.43.0: the transport row, right of the name box (the keys of the window this mixer plays: see transportKey)
    tStart.setIcon (Icon::Start, "Back to the start"); tBack.setIcon (Icon::Rewind, "Back 5 seconds"); tPlay.setIcon (Icon::Play, "Play / Stop");
    tFwd.setIcon (Icon::Forward, "Forward 5 seconds"); tEnd.setIcon (Icon::End, "To the end");
    tStart.onClick = [this] { transportKey (AppContext::TransportKey::Start); };
    tBack.onClick  = [this] { transportKey (AppContext::TransportKey::Back); };
    tPlay.onClick  = [this] { transportKey (AppContext::TransportKey::PlayStop); };
    tFwd.onClick   = [this] { transportKey (AppContext::TransportKey::Forward); };
    tEnd.onClick   = [this] { transportKey (AppContext::TransportKey::End); };
    for (auto* b : { &tStart, &tBack, &tPlay, &tFwd, &tEnd }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (b); }     // (the mixer's keys still go on to the take / edit window)
    updateTransport (true);

    viewport.setViewedComponent (holder.get(), false);
    viewport.setScrollBarsShown (true, true);
    viewport.setScrollBarThickness (12);
    addAndMakeVisible (viewport);
    // 4.2.14: the two pinned areas (shown while strips are pinned there) and the bars between them and the middle
    for (int side = 1; side <= 2; ++side)
    {
        auto& v = side == 1 ? leftView : rightView;
        v.setLookAndFeel (&mixLook);
        v.setViewedComponent ((side == 1 ? leftHolder : rightHolder).get(), false);
        v.setScrollBarsShown (false, false);
        v.setScrollBarThickness (12);
        addChildComponent (v);
        auto split = std::make_unique<PinSplitter>();
        split->onDrag = [this, side] (int phase, int dx) { splitDrag (side, phase, dx); };
        addChildComponent (*split);
        (side == 1 ? leftSplit : rightSplit) = std::move (split);
    }
    rebuild();
    updateAuditionButton();
    app.project.structure.addChangeListener (this);
    app.project.addChangeListener (this);
    startTimerHz (30);
    if (auto it = app.project.windowBounds.find (viewKey()); it != app.project.windowBounds.end())      // 4.2.19: where this mixer's strips were left
    {
        const auto t = juce::StringArray::fromTokens (it->second, " ", "");
        wantView = { juce::jmax (0, t[0].getIntValue()), juce::jmax (0, t[1].getIntValue()) };
        wantLeftX = juce::jmax (0, t[2].getIntValue()); wantRightX = juce::jmax (0, t[3].getIntValue());
        viewText = it->second;
    }
    viewSettle = 12;
    setSize (naturalContentW(), naturalContentH());
}

/** 4.2.19: the strips where they were left - the middle, and each pinned area that is there - as far as each can be scrolled now. */
void MixerComponent::applyView()
{
    viewport.setViewPosition (wantView);
    if (leftView.isVisible())  leftView.setViewPosition (wantLeftX, viewport.getViewPositionY());
    if (rightView.isVisible()) rightView.setViewPosition (wantRightX, viewport.getViewPositionY());
}

/** 4.2.19: where the strips are scrolled to now is what is kept for next time (a pinned area that is not there keeps what it had). */
void MixerComponent::keepView()
{
    const auto v = viewport.getViewPosition();
    const int l = leftView.isVisible() ? leftView.getViewPositionX() : wantLeftX, r = rightView.isVisible() ? rightView.getViewPositionX() : wantRightX;
    if (v == wantView && l == wantLeftX && r == wantRightX) return;           // (asked 30 times a second: nothing is written while nothing moves)
    wantView = v; wantLeftX = l; wantRightX = r;
    viewText = juce::String (v.x) + " " + juce::String (v.y) + " " + juce::String (l) + " " + juce::String (r);
    app.project.windowBounds[viewKey()] = viewText;
}

MixerComponent::~MixerComponent()
{
    app.project.removeChangeListener (this);
    app.project.structure.removeChangeListener (this);
    viewport.setLookAndFeel (nullptr); leftView.setLookAndFeel (nullptr); rightView.setLookAndFeel (nullptr);
    topBar.removeListener (this);
    topBar.setLookAndFeel (nullptr);
}

int MixerComponent::topBarMinWidth() const
{
    auto* m = mixer();
    const bool other = m != nullptr && ! app.isEngineerMixer (m->id);
    return 84 + 180 + kTransportW + 76 + 140 + (other ? 600 : 0);  // name, the transport row (3.43.0), the two icons, a little room for messages (a cue mixer: audition, delete, follow)
}

// ----------------------------------------------------------------------------- 3.43.0: the transport row
namespace
{
/** The window (open, or down in the bar) whose contents are a C that 'match'es, or null. */
template <typename C, typename F> C* findWindowContent (F&& match)
{
    auto& d = juce::Desktop::getInstance();
    for (int i = 0; i < d.getNumComponents(); ++i)
        if (auto* w = dynamic_cast<juce::DocumentWindow*> (d.getComponent (i)))
            if (auto* c = dynamic_cast<C*> (w->getContentComponent())) if (match (*c)) return c;
    return nullptr;
}
/** The take window the processing and cue mixers play: the one playing now, else the take window used most recently, else the one recorded into last,
    else the first. Null when the project has none. */
juce::Uuid takeWindowOfMixers (AppContext& app)
{
    if (app.isPlaying() && app.playInfo.kind == AppContext::PlayInfo::Kind::Take && app.project.findTakeWindow (app.playInfo.windowId) != nullptr) return app.playInfo.windowId;
    if (auto* t = ToolWindow::lastTransportWindowWhere ([] (ToolWindow& w) { return dynamic_cast<TakeWindowComponent*> (w.getContentComponent()) != nullptr; }))
        if (auto* tw = dynamic_cast<TakeWindowComponent*> (t->getContentComponent())) if (app.project.findTakeWindow (tw->getWindowId()) != nullptr) return tw->getWindowId();
    if (app.project.findTakeWindow (app.recordTarget) != nullptr) return app.recordTarget;
    return app.project.takeWindows.empty() ? juce::Uuid::null() : app.project.takeWindows.front()->id;
}
/** Where a key takes a playhead now at 'now' (seconds) on a timeline 'length' long. */
double transportTo (AppContext::TransportKey k, double now, double length)
{
    using K = AppContext::TransportKey;
    switch (k)
    {
        case K::Start:   return 0.0;
        case K::Back:    return juce::jmax (0.0, now - 5.0);
        case K::Forward: return now + 5.0;
        case K::End:     return juce::jmax (0.0, length);
        case K::PlayStop: break;
    }
    return now;
}
/** The keys for an edit whose window is closed: the same, through the project (the edit's own playhead), as its window would do them. */
void editTransportClosed (AppContext& app, const juce::Uuid& editId, AppContext::TransportKey k)
{
    auto* e = app.project.findEdit (editId);
    if (e == nullptr) return;
    if (k == AppContext::TransportKey::PlayStop)
    {
        if (app.isPlaying()) { app.stopPlayback (true); return; }
        if (const auto err = app.playEdit (editId, e->playheadSeconds); err.isNotEmpty()) showError ("Play", err);
        return;
    }
    const bool here = app.isPlaying() && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == editId;
    const double to = transportTo (k, here ? juce::jmax (0.0, app.playheadSeconds()) : e->playheadSeconds, e->lengthSeconds());
    e->playheadSeconds = to;
    if (here) if (const auto err = app.playEdit (editId, to); err.isNotEmpty()) showError ("Play", err);
    app.project.changed();
}
/** The same for a take window that is closed. */
void takeTransportClosed (AppContext& app, const juce::Uuid& windowId, AppContext::TransportKey k)
{
    auto* w = app.project.findTakeWindow (windowId);
    if (w == nullptr) return;
    if (k == AppContext::TransportKey::PlayStop)
    {
        if (app.isPlaying()) { app.stopPlayback (true); return; }
        if (const auto err = app.playTakeWindow (windowId, w->playheadSeconds); err.isNotEmpty()) showError ("Play", err);
        return;
    }
    const bool here = app.isPlaying() && app.playInfo.kind == AppContext::PlayInfo::Kind::Take && app.playInfo.windowId == windowId;
    const double to = transportTo (k, here && app.playInfo.windowTimeline ? juce::jmax (0.0, app.playheadSeconds()) : w->playheadSeconds, w->endSeconds());
    w->setPlayhead (to);
    if (here) if (const auto err = app.playTakeWindow (windowId, to); err.isNotEmpty()) showError ("Play", err);
    app.project.changed();
}
} // namespace

/** A transport key of this mixer: pressed in the window whose audio it plays, as if it had been pressed there (so loop, the guide's solo and the window's
    playhead behave exactly as there); with that window closed, the same through the project. Not while recording. */
void MixerComponent::transportKey (AppContext::TransportKey k)
{
    auto* m = mixer();
    if (m == nullptr || app.engine.isRecording()) return;
    if (! m->editId.isNull())
    {
        const auto id = m->editId;
        if (auto* ew = findWindowContent<EditWindowComponent> ([&id] (EditWindowComponent& c) { return c.getEditId() == id; })) ew->transportKey (k);
        else editTransportClosed (app, id, k);
    }
    else
    {
        const auto id = takeWindowOfMixers (app);
        if (id.isNull()) { app.setNotice ("There is no take window for this mixer to play."); return; }
        if (auto* tw = findWindowContent<TakeWindowComponent> ([&id] (TakeWindowComponent& c) { return c.getWindowId() == id; })) tw->transportKey (k);
        else takeTransportClosed (app, id, k);
    }
    updateTransport (true);
}

void MixerComponent::updateTransport (bool full)
{
    if (full)
    {
        juce::String target;
        if (auto* m = mixer())
        {
            if (! m->editId.isNull()) { if (auto* e = app.project.findEdit (m->editId)) target = "the edit '" + e->versionTitle (e->versionNumber()) + "'"; }
            else if (auto* w = app.project.findTakeWindow (takeWindowOfMixers (app))) target = "the take window '" + w->name + "'";
        }
        if (target != transportTarget)
        {
            transportTarget = target;
            const auto of = target.isEmpty() ? juce::String ("Nothing to play: this mixer has no take or edit window yet.")
                                             : "For " + target + (mixer() != nullptr && mixer()->editId.isNull() ? " (the one playing, or the take window used last)" : juce::String()) + ", as its own keys do.";
            tStart.setTooltip ("The playhead back to the start (it plays on from there if it was playing). " + of);
            tBack.setTooltip ("The playhead back 5 seconds. " + of);
            tPlay.setTooltip ("Play from the playhead, or stop. " + of + " (Space does the same from this window.)");
            tFwd.setTooltip ("The playhead forward 5 seconds. " + of);
            tEnd.setTooltip ("The playhead to the end. " + of);
        }
    }
    const bool usable = transportTarget.isNotEmpty() && ! app.engine.isRecording();
    for (auto* b : { &tStart, &tBack, &tPlay, &tFwd, &tEnd }) if (b->isEnabled() != usable) b->setEnabled (usable);
    const juce::String playText (app.isPlaying() ? "Stop" : "Play");
    if (tPlay.getButtonText() != playText) tPlay.setButtonText (playText);       // (the icon: a square while anything plays)
}
/** 3.23.0: where every strip's fader sends (its output on / off and its place) and which Ext Buses are ticked Main out: what decides which send dials the
    strips show (Project::sendDialBuses). When it changes the strips are built again. (A send's own level is not in it, so automation never rebuilds.) */
juce::String MixerComponent::routeSignature()
{
    juce::String sig;
    auto* m = mixer();
    if (m == nullptr) return sig;
    sig << (m->immersive ? "I" : "S");                                 // (4.3.0: which of an Edit's two mixes is loaded, and each bus's format in it)
    for (auto& t : app.project.tracks) { auto* st = m->stripFor (t.id); sig << (st->outOn.get() ? "1" : "0") << st->outDest.toString() << ","; }
    for (auto& b : app.project.buses)
    {
        auto* bs = m->busFor (b.id);
        sig << (int) app.project.busFormat (*m, b.id);
        if (b.external) sig << (bs->isMain.get() ? "M" : "-");
        else sig << (bs->outOn.get() ? "1" : "0") << bs->outDest.toString();
        sig << ";";
    }
    return sig;
}

int MixerComponent::slotsNeeded()
{
    auto* m = mixer();
    int highest = -1;                                              // the highest insert slot in use anywhere in this mixer
    if (m != nullptr)
    {
        for (auto& s : m->stripPool) for (int i = 0; i < kNumSlots; ++i) if (s->slots[i].mightBeLoaded()) highest = juce::jmax (highest, i);
        for (auto& b : m->busPool)   for (int i = 0; i < kNumSlots; ++i) if (b->slots[i].mightBeLoaded()) highest = juce::jmax (highest, i);
    }
    slotsBase = juce::jlimit (1, kNumSlots, highest + 2);          // always one free slot beyond the last used
    return juce::jlimit (1, kNumSlots, slotsBase + extraSlots);    // (a big window shows more empty slots)
}
namespace
{
StripLayout makeLayout (int inputRows, int panRows, int sendRows, int slots, bool postRow)
{
    StripLayout L; L.inputRows = inputRows; L.panRows = panRows; L.sendRows = sendRows; L.slots = slots; L.postRow = postRow;
    return L;
}
} // namespace

int MixerComponent::naturalContentW() const
{
    int w = holder->getNaturalWidth();
    for (int side = 1; side <= 2; ++side) if (const int a = areaWanted (side); a > 0) w += a + PinSplitter::kWidth;      // (4.2.14: the pinned areas beside it)
    return juce::jmax (topBarMinWidth(), w);
}
int MixerComponent::areaNatural (int side) const { return (side == 1 ? leftHolder : rightHolder)->getNaturalWidth(); }
int MixerComponent::areaWanted (int side) const
{
    const int nat = areaNatural (side);
    if (nat <= 0) return 0;
    auto* m = mixer();
    const int w = m != nullptr ? (side == 1 ? m->pinLeftWidth : m->pinRightWidth) : 0;
    return w > 0 ? juce::jlimit (juce::jmin (kAreaMin, nat), nat, w) : nat;
}
bool MixerComponent::anyAreaScrolls() const
{
    return holder->getNaturalWidth() > viewport.getWidth()
        || (leftView.isVisible() && leftHolder->getNaturalWidth() > leftView.getWidth())
        || (rightView.isVisible() && rightHolder->getNaturalWidth() > rightView.getWidth());
}
/** 4.2.14: the three areas across 'area': the pinned ones at the width they want, the middle with the rest. In a window too narrow for that the
    pinned areas give way (in proportion), so the middle keeps kMiddleMin (or all it needs, if that is less). */
void MixerComponent::placeAreas (juce::Rectangle<int> area)
{
    int lw = areaWanted (1), rw = areaWanted (2);
    const int bars = (lw > 0 ? PinSplitter::kWidth : 0) + (rw > 0 ? PinSplitter::kWidth : 0);
    const int room = juce::jmax (0, area.getWidth() - bars - juce::jmin (kMiddleMin, holder->getNaturalWidth()));
    if (lw + rw > room)
    {
        const int l2 = lw > 0 ? lw * room / (lw + rw) : 0, r2 = rw > 0 ? room - l2 : 0;
        lw = lw > 0 ? juce::jmax (juce::jmin (kAreaMin, lw), l2) : 0;
        rw = rw > 0 ? juce::jmax (juce::jmin (kAreaMin, rw), r2) : 0;
    }
    leftView.setVisible (lw > 0); leftSplit->setVisible (lw > 0); rightView.setVisible (rw > 0); rightSplit->setVisible (rw > 0);
    if (lw > 0) { leftView.setBounds (area.removeFromLeft (lw)); leftSplit->setBounds (area.removeFromLeft (PinSplitter::kWidth)); }
    if (rw > 0) { rightView.setBounds (area.removeFromRight (rw)); rightSplit->setBounds (area.removeFromRight (PinSplitter::kWidth)); }
    viewport.setBounds (area);
}
/** The bar of a pinned area dragged: the area's width (MixerState::pinLeftWidth / pinRightWidth; as wide as its strips = 0, "follow them"). */
void MixerComponent::splitDrag (int side, int phase, int dx)
{
    auto* m = mixer();
    if (m == nullptr) return;
    auto& w = side == 1 ? m->pinLeftWidth : m->pinRightWidth;
    const int nat = areaNatural (side);
    if (phase == 0) { splitStartW = (side == 1 ? leftView : rightView).getWidth(); return; }
    if (phase == 1)
    {
        const int want = juce::jlimit (juce::jmin (kAreaMin, nat), nat, splitStartW + (side == 1 ? dx : -dx));
        w = want >= nat ? 0 : want;
        layoutView();
        return;
    }
    if (phase == 3) w = 0;
    layoutView();
    app.project.markDirty();
    updateWindowLimits();
}

/** The height the strips like to have: everything in sight, the fader at its full size. (3.26.0: the fader line's own setting does not make windows grow:
    dragging it only shares out the room the window has.) */
int MixerComponent::naturalContentH() const
{
    const auto L = makeLayout (lyInputRows, lyPanRows, lySendRows, slotCount, lyPostRow);
    return 30 + juce::jmax (L.fixedH() + L.topContentH() + kFaderH, kMetersMinH) + 2 * MixerStripsHolder::kEdge;
}
/** The least height before the whole view needs a scroll bar: the fader at its smallest, the least of the section above the fader line in sight (3.26.0: below
    the natural height the section above the line scrolls on its own, and the faders keep their size). */
int MixerComponent::minContentH() const
{
    const auto L = makeLayout (lyInputRows, lyPanRows, lySendRows, slotCount, lyPostRow);
    return 30 + juce::jmax (L.fixedH() + kMinTopShown + kFaderMin, kMetersMinH) + 2 * MixerStripsHolder::kEdge;
}

/** Gives the strips the height of the window: more height = more empty insert slots and a taller fader; less = (3.26.0) the section above the fader line
    scrolls and the fader keeps its height (the normal one, or the one chosen with the fader line), down to kFaderMin only in a very short window. */
void MixerComponent::applyHeight()
{
    // the room under the strips: less the horizontal scroll bar when the strips are wider than the window (the bar sits over the bottom of the view, so the
    // strips used to run on under it, hiding their rounded bottom corners and name plates)
    const bool needH = anyAreaScrolls();                                    // (4.2.14: any of the three areas - their strips stay in line)
    const int availH = viewport.getHeight() - (needH ? viewport.getScrollBarThickness() : 0) - 2 * MixerStripsHolder::kEdge;
    auto L = makeLayout (lyInputRows, lyPanRows, lySendRows, slotCount, lyPostRow);
    int h = juce::jmax (L.fixedH() + L.topContentH() + kFaderH, kMetersMinH);
    if (availH > 0)
    {
        const auto base = makeLayout (lyInputRows, lyPanRows, lySendRows, slotsBase, lyPostRow);
        const int surplus = availH - (base.fixedH() + base.topContentH() + juce::jmax (kFaderH, mixerFaderPref()));
        const int want = juce::jlimit (0, kNumSlots - slotsBase, surplus > 0 ? (surplus * 2 / 5) / kSlotH : 0);
        if (want != extraSlots && ! inApply && ! lineDragging)          // (not while the fader line is dragged: the strips would be made again under the mouse)
        {
            extraSlots = want; inApply = true; rebuild(); inApply = false; return;
        }
        h = juce::jmax (juce::jmax (L.fixedH() + kMinTopShown + kFaderMin, kMetersMinH), availH);
    }
    L.topScroll = topScroll;
    fitStrip (L, h, mixerFaderPref());
    topScroll = L.topScroll;
    lastTopShown = L.topShown; lastTopContent = L.topContentH(); lastFaderH = L.faderH;
    holder->layout (h, L); leftHolder->layout (h, L); rightHolder->layout (h, L);
}

/** 3.26.0: the view and the strips at the window's size. When the section above the fader line is not all in sight, its scroll bar takes a strip at the right
    of the window and the view is laid out again without it (less room can only need the bar more, so this settles at once). */
void MixerComponent::layoutView()
{
    auto r = getLocalBounds().withTrimmedTop (30);
    stripsArea = r;
    placeAreas (r);
    // (4.2.24: any of the three areas - the middle used to have the METERS strip whatever else was pinned; that strip goes with the Main strip
    // now, so with every strip pinned the middle is empty, and the strips of the pinned areas were never given their height)
    const bool anyStrips = holder->getNumStrips() + leftHolder->getNumStrips() + rightHolder->getNumStrips() > 0;
    if (anyStrips)
    {
        applyHeight();
        if (lastTopShown < lastTopContent) { placeAreas (r.withTrimmedRight (kTopBarW)); applyHeight(); }
    }
    const bool bar = anyStrips && lastTopShown < lastTopContent;
    topBar.setVisible (bar);
    topBarX = r.getRight() - kTopBarW;                                         // (4.2.14: at the right of the window, past a pinned area there)
    if (bar)
    {
        topBar.setRangeLimits (0.0, (double) lastTopContent, juce::dontSendNotification);
        topBar.setCurrentRange ((double) topScroll, (double) lastTopShown, juce::dontSendNotification);
        topBar.setSingleStepSize ((double) kSlotH);
    }
    placeTopBar();
    updateBars();
    if (viewSettle > 0) applyView();                                           // (4.2.19: while the window opens, after each step of its sizing)
}

/** The top section's scroll bar beside it, at the right of the view (following the view when the whole mixer is scrolled up or down in a very short window). */
void MixerComponent::placeTopBar()
{
    lastViewY = viewport.getViewPositionY();
    for (auto* v : { &leftView, &rightView })                                  // 4.2.14: in a very short window the pinned areas go up and down with the middle
        if (v->isVisible() && v->getViewPositionY() != lastViewY) v->setViewPosition (v->getViewPositionX(), lastViewY);
    if (! topBar.isVisible()) return;
    const int y0 = viewport.getY() + MixerStripsHolder::kEdge + kTopMargin - lastViewY;
    const auto column = juce::Rectangle<int> (topBarX, viewport.getY(), kTopBarW, viewport.getHeight());
    topBar.setBounds (juce::Rectangle<int> (topBarX, y0, kTopBarW, lastTopShown).getIntersection (column));
}

void MixerComponent::scrollBarMoved (juce::ScrollBar* bar, double newRangeStart)
{
    if (bar != &topBar) return;
    topScroll = juce::jlimit (0, juce::jmax (0, lastTopContent - lastTopShown), juce::roundToInt (newRangeStart));
    holder->setTopScroll (topScroll); leftHolder->setTopScroll (topScroll); rightHolder->setTopScroll (topScroll);
}

/** 3.26.0: the mouse wheel over the section above the fader line (when it scrolls) moves it up and down; Shift + wheel, and the wheel anywhere else, still move the
    strips left and right. */
bool MixerComponent::wheelOverTop (MixerStripsHolder& under, const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    if (! topBar.isVisible() || e.mods.isShiftDown() || std::abs (w.deltaY) <= std::abs (w.deltaX)) return false;
    const auto pos = e.getEventRelativeTo (&under).getPosition();
    const int top = MixerStripsHolder::kEdge + kTopMargin;
    if (pos.y < top || pos.y >= top + lastTopShown || pos.x >= under.faderLine.getRight()) return false;
    int step = juce::roundToInt (w.deltaY * 300.0f);
    if (step == 0) step = w.deltaY > 0.0f ? 1 : -1;
    topBar.setCurrentRangeStart (topBar.getCurrentRangeStart() - step, juce::sendNotificationSync);
    return true;
}

void MixerComponent::saveFaderPref()
{
    if (auto* st = app.props.getUserSettings()) { st->setValue ("mixerFaderHeight", mixerFaderPref()); app.props.saveIfNeeded(); }
}

/** Windows applies the biggest-size limit to the whole window, frame and title bar included, while the sizes here are for the inside: with the limit set exactly to
    the strips' size, the window was cut short by the width of the frame (about 14 x 37 points) and scroll bars appeared. The limit is therefore a little looser; the
    window is still made exactly the strips' size by the code (and snaps back to it when it grows too big). */
static constexpr int kLimitSlack = 120;

/** The biggest inside size the window can have where it is: no wider than its display (its frame included), and no taller than the room from its top
    down to the bottom of the display, so its bottom edge - where the horizontal scroll bar is - is always on the screen. */
static juce::Point<int> roomOnScreen (const juce::DocumentWindow& win)
{
    const auto area = juce::Desktop::getInstance().getDisplays().getDisplayForRect (win.getBounds())->userArea;
    int frameLR = 16, frameBottom = 8;
    if (auto* peer = win.getPeer()) if (peer->getFrameSizeIfPresent()) { const auto f = *peer->getFrameSizeIfPresent(); frameLR = f.getLeftAndRight(); frameBottom = f.getBottom(); }
    return { juce::jmax (300, area.getWidth() - frameLR), juce::jmax (260, area.getBottom() - frameBottom - juce::jmax (win.getY(), area.getY())) };
}

/** The limits for resizing the window by hand: never narrower than the top bar; as wide as the strips need, even past the edge of the display (only
    a drag takes it there: Fermata itself never opens or fits a mixer wider than its display); taller is free (a tall window shows more empty insert
    slots). 'fullW' / 'fullH' are the size that shows everything within the display, 'stripsW' the strips' whole width (frame included). */
static void setMixerLimits (juce::DocumentWindow& win, int minW, int fullW, int fullH, int stripsW)
{
    const auto area = juce::Desktop::getInstance().getDisplays().getDisplayForRect (win.getBounds())->userArea;
    if (auto* c = win.getConstrainer())
    {
        c->setMinimumSize (juce::jmin (minW, fullW), juce::jmin (260, fullH));
        c->setMaximumSize (juce::jmax (stripsW + kLimitSlack, area.getWidth() + 40), juce::jmax (fullH + kLimitSlack, area.getHeight() + 40));
    }
}

/** A window that showed every strip keeps showing every strip when they change (another insert slot, a strip more or less, the strip width) - but
    never wider than the display, nor so tall that its bottom edge is off the screen: then the strips scroll. A smaller window keeps its size. */
void MixerComponent::updateWindowLimits()
{
    auto* win = dynamic_cast<juce::DocumentWindow*> (getTopLevelComponent());
    if (win == nullptr || win->getContentComponent() != this || getWidth() <= 0) return;
    // The frame around the strips, from the window itself (not from sizes that may not be settled yet: while the window is first being fitted to this
    // content its own size is still a placeholder, which used to make the limits - and so the window - tiny).
    const auto frame = win->getContentComponentBorder();
    const int borderW = frame.getLeftAndRight(), borderH = frame.getTopAndBottom();
    // The biggest the window may be: what the strips need (so there is no scroll bar at all at that size), within the room on the screen. (It used to
    // be the strips' whole width even when that was wider than the display: the window grew off the edge, the scroll bar went, and a change of strip
    // width left the view at the first strip with the METERS strip somewhere off the screen.)
    const auto area = juce::Desktop::getInstance().getDisplays().getDisplayForRect (win->getBounds())->userArea;
    const auto room = roomOnScreen (*win);
    const int maxW = juce::jmin (naturalContentW() + borderW, room.x);
    const int maxH = juce::jmin (naturalContentH() + borderH, room.y);
    setMixerLimits (*win, topBarMinWidth() + borderW, maxW, maxH, naturalContentW() + borderW);
    const bool firstTime = lastMaxW == 0 || lastMaxH == 0;          // a window that has never been fitted opens showing everything
    const bool wasFullW = firstTime || win->getWidth() == lastMaxW, wasFullH = firstTime || win->getHeight() == lastMaxH;
    lastMaxW = maxW; lastMaxH = maxH;
    const int w = wasFullW ? maxW : win->getWidth();                // (a window dragged wider than the display by hand keeps that width)
    const int h = wasFullH ? maxH : win->getHeight();
    if ((w != win->getWidth() || h != win->getHeight()) && ! win->isFullScreen())
    {
        win->setSize (w, h);
        if (win->getY() < area.getY()) win->setTopLeftPosition (win->getX(), area.getY());
    }
}

void MixerComponent::fitWindowToStrips (juce::Rectangle<int> remembered)
{
    auto* win = dynamic_cast<juce::DocumentWindow*> (getTopLevelComponent());
    if (win == nullptr || win->getContentComponent() != this || win->isFullScreen()) return;
    const auto area = juce::Desktop::getInstance().getDisplays().getDisplayForRect (win->getBounds())->userArea;
    if (remembered.isEmpty() && win->getY() < area.getY() + 44) win->setTopLeftPosition (win->getX(), area.getY() + 44);   // a new window opens below the menu bar
    const auto frame = win->getContentComponentBorder();
    const auto room = roomOnScreen (*win);                          // (from where its top now is)
    const int fullW = juce::jmin (naturalContentW() + frame.getLeftAndRight(), room.x);
    const int fullH = juce::jmin (naturalContentH() + frame.getTopAndBottom(), room.y);
    int w = fullW, h = fullH;
    if (! remembered.isEmpty())                                     // the size it had when it was last closed, within the same limits
    {
        w = juce::jlimit (juce::jmin (topBarMinWidth() + frame.getLeftAndRight(), fullW), fullW, remembered.getWidth());
        h = juce::jlimit (juce::jmin (260, room.y), room.y, remembered.getHeight());
    }
    setMixerLimits (*win, topBarMinWidth() + frame.getLeftAndRight(), fullW, fullH, naturalContentW() + frame.getLeftAndRight());
    lastMaxW = fullW; lastMaxH = fullH;
    win->setSize (w, h);
    if (win->getRight() > area.getRight()) win->setTopLeftPosition (juce::jmax (area.getX(), area.getRight() - win->getWidth()), win->getY());   // all of it on its display
}

void MixerComponent::parentHierarchyChanged() { updateWindowLimits(); }

MixerState* MixerComponent::mixer() const
{
    for (auto& m : app.project.mixers) if (m->id == mixerId) return m.get();
    return nullptr;
}

void MixerComponent::selectStrip (const juce::Uuid& trackId)
{
    for (auto* mm : holder->gang.members) if (mm->gangId() == trackId) { holder->gang.click (trackId, juce::ModifierKeys()); return; }
}
bool MixerComponent::isStripSelected (const juce::Uuid& trackId) const { return holder->gang.isSelected (trackId); }

void MixerComponent::rebuild()
{
    leftHolder->clear(); rightHolder->clear();                     // (4.2.14)
    holder->clear();
    dragFrom = pinHover = -1;
    auto* m = mixer();
    if (m == nullptr) return;
    if (! nameEditor.hasKeyboardFocus (true)) nameEditor.setText (m->name, juce::dontSendNotification);
    app.project.syncMixers();
    slotCount = slotsNeeded();
    routeSig = routeSignature();
    int maxDials = 0;
    juce::Array<ChannelStrip*> chans; juce::Array<BusStrip*> busStrips;
    juce::Array<VcaStrip*> vcaStrips;
    juce::Component::SafePointer<MixerComponent> safe (this);
    const auto mid = m->id;
    // 3.58.0: in the order the window shows them - the audio tracks in the project's order, then the Int Buses, the Ext Buses and the VCAs, each in its
    // usual place unless it has been moved among the strips (MixerState::stripPlaces, StripOrder.h)
    bool metersPlaced = false;
    auto addMeters = [&] (MixerStripsHolder* to)
    {
        auto* ms = new MeterSettingsStrip (app, mixerId, [this] { holder->resetPeaks(); leftHolder->resetPeaks(); rightHolder->resetPeaks(); });
        to->add (ms, 112);
        metersStrip = ms; metersPlaced = true;
    };
    for (auto& it : striporder::order (striporder::itemsOf (app.project, *m), m->stripPlaces))
    {
        if (! it.shown) continue;                                 // a track taken out of this mixer (+ Strip shows it again); a VCA not in it
        StripBase* made = nullptr;
        const int pin = m->pinOf (it.id);                         // 4.2.14: the area it is in - pinned left, pinned right, or the middle
        auto* area = pin == 1 ? leftHolder.get() : pin == 2 ? rightHolder.get() : holder.get();
        if (it.kind == NodeKind::Track)
        {
            auto* t = app.project.findTrack (it.id);
            if (t == nullptr) continue;
            auto* cs = new ChannelStrip (app, *m, *t, slotCount, &holder->gang);       // (one gang for all three areas)
            chans.add (cs); maxDials = juce::jmax (maxDials, cs->dialCount());
            area->add (cs); made = cs;
        }
        else if (it.kind == NodeKind::IntBus || it.kind == NodeKind::ExtBus)
        {
            auto* b = app.project.findBus (it.id);
            if (b == nullptr) continue;
            auto* bs = new BusStrip (app, *m, *b, slotCount, &holder->gang);       // (4.2.15: an Int Bus can be selected and linked)
            busStrips.add (bs); maxDials = juce::jmax (maxDials, bs->dialCount());
            area->add (bs, stripWidth() + FaderBlock::extraWidthFor (app.project.busFormat (*m, b->id)));     // (3.39.0: a surround bus is wider: a meter per channel)
            made = bs;
            // 4.2.24 (asked for on 18 December 2026: "I want the meters strip to actually be kept with the Main strip at all times. So if I put
            // the Main strip in the side allocation or simply reorder it in the centre, the meters strip goes with it"): the METERS strip stands
            // right after the Main strip - the first one, when a mixer has several main outputs - in whichever area that strip is
            if (it.kind == NodeKind::ExtBus && ! metersPlaced)
                if (auto* st = m->busFor (it.id); st != nullptr && st->isMain.get()) addMeters (area);
        }
        else if (it.kind == NodeKind::Vca)
        {
            auto* v = app.project.findVca (it.id);
            if (v == nullptr) continue;
            auto* vs = new VcaStrip (app, *m, *v);
            vcaStrips.add (vs); area->add (vs); made = vs;
        }
        if (made == nullptr) continue;
        const auto id = it.id;                                    // (by id: the strips are rebuilt after a move)
        // 4.2.14: every strip can be dragged - to be pinned; a bus or a VCA also to change places (3.58.0) - and has the pin commands in its menu
        made->canMoveAmongStrips = it.movable;
        made->setTooltip (made->getTooltip() + (it.movable ? StripBase::moveHint() : juce::String()) + StripBase::pinHint());
        made->onMoveDrag = [safe] (StripBase& s, const juce::MouseEvent& e, int phase) { if (safe != nullptr) safe->stripDrag (s, e, phase); };
        made->onMoveCommand = [safe, id] (int what) { if (safe != nullptr) safe->moveCommand (id, what); };
        made->onRoomView = [safe] { if (safe != nullptr) safe->showRoomView(); };
        made->pinnedWhere = [safe, id, mid] { auto* mx = safe != nullptr ? safe->app.findMixer (mid) : nullptr; return mx != nullptr ? mx->pinOf (id) : 0; };
        if (! it.movable) continue;
        made->isMoved = [safe, id, mid]
        {
            auto* mx = safe != nullptr ? safe->app.findMixer (mid) : nullptr;
            if (mx == nullptr) return false;
            for (auto& p : mx->stripPlaces) if (p.strip == id) return true;
            return false;
        };
    }
    holder->pruneGang();
    {   // 3.26.0: the rows every strip lays out - two inputs only when a stereo track is here, as many send rows as the busiest strip needs (none when no strip has a dial)
        bool anyStereo = false;
        for (auto* c : chans) anyStereo = anyStereo || c->inputBoxes() > 1;
        lyInputRows = anyStereo ? 2 : 1; lyPanRows = 1;           // (3.58.0: a stereo track's two pans share one row)
        lySendRows = (maxDials + 1) / 2;
        lyPostRow = app.project.postFaderSlots;                   // 3.40.0: the post-fader slot's row under every fader (Project menu > Post-fader slots)
        juce::ignoreUnused (busStrips, vcaStrips);
    }
    if (! metersPlaced) addMeters (holder.get());                 // (a mixer with no Main strip: at the end of the middle, where it always was)
    {   // no fader, pan or send dial in a mixer turns with the mouse wheel: it passes the wheel on to the view, which moves the strips left / right
        std::function<void (juce::Component&)> noWheel = [&noWheel] (juce::Component& c)
        {
            if (auto* s = dynamic_cast<juce::Slider*> (&c)) s->setScrollWheelEnabled (false);
            for (auto* ch : c.getChildren()) noWheel (*ch);
        };
        noWheel (*holder); noWheel (*leftHolder); noWheel (*rightHolder);
    }
    layoutView();
    updateWindowLimits();
    checkAtmos();
}

/** For tools/fit-check (4.2.24): see MixerWindow.h. */
void MixerComponent::checkMeters()
{
    auto* m = mixer();
    if (m == nullptr) return;
    juce::Uuid mainId = juce::Uuid::null();
    for (auto& it : striporder::order (striporder::itemsOf (app.project, *m), m->stripPlaces))
        if (it.shown && it.kind == NodeKind::ExtBus && mainId.isNull())
            if (auto* st = m->busFor (it.id); st != nullptr && st->isMain.get()) mainId = it.id;
    // where the METERS strip stands now: the area, its place in it, and whether the strip right before it is the Main strip
    auto look = [this, mainId] (int& area, int& index)
    {
        area = -1; index = -1;
        MixerStripsHolder* hs[3] = { holder.get(), leftHolder.get(), rightHolder.get() };
        for (int a = 0; a < 3; ++a)
        {
            const auto order = hs[a]->orderText();
            const int at = order.indexOf ("METERS");
            if (at < 0) continue;
            area = a; index = at;
            return mainId.isNull() ? at == order.size() - 1 : (at > 0 && order[at - 1] == mainId.toString());
        }
        return false;
    };
    int a0 = -1, i0 = -1;
    const bool ok0 = look (a0, i0);
    if (mainId.isNull())
    {
        juce::Logger::writeToLog (juce::String ("check: mixer meters - this mixer has no Main strip: the METERS strip is the last of the middle: ") + (ok0 && a0 == 0 ? "yes: as it should be" : "NO: WRONG"));
        return;
    }
    const auto placesWas = m->stripPlaces; const int pinWas = m->pinOf (mainId);
    juce::Component::SafePointer<MixerComponent> self (this);
    moveStrip (mainId, juce::Uuid::null());                                // the Main strip dragged to first place among the strips
    juce::Timer::callAfterDelay (350, [self, look, mainId, placesWas, pinWas, ok0, a0]
    {
        if (self == nullptr) return;
        int a1 = -1, i1 = -1;
        const bool ok1 = look (a1, i1) && a1 == 0 && i1 == 1;
        self->pinStrips ({ mainId }, 1);                                   // ... and pinned at the left of the mixer
        juce::Timer::callAfterDelay (350, [self, look, mainId, placesWas, pinWas, ok0, a0, ok1]
        {
            if (self == nullptr) return;
            int a2 = -1, i2 = -1;
            const bool ok2 = look (a2, i2) && a2 == 1;
            const bool lineClear = self->metersStrip != nullptr && self->metersStrip->isShowing();
            if (auto* mx = self->mixer()) { mx->stripPlaces = placesWas; mx->setPin (mainId, pinWas); }      // as it was
            self->rebuild(); self->resized();
            int a3 = -1, i3 = -1;
            const bool ok3 = look (a3, i3) && a3 == a0;
            juce::Logger::writeToLog (juce::String ("check: mixer meters - the METERS strip stands right after the Main strip: as the mixer opens ") + (ok0 ? "yes" : "NO")
                                      + "; with the Main strip dragged to first place " + (ok1 ? "yes (Main, METERS, then the rest)" : "NO")
                                      + "; with it pinned at the left " + (ok2 ? "yes, in the pinned area with it" : "NO") + "; put back " + (ok3 ? "yes" : "NO")
                                      + (ok0 && ok1 && ok2 && ok3 && lineClear ? ": as it should be" : ": WRONG"));
        });
    });
}

void MixerComponent::moveStrip (const juce::Uuid& strip, const juce::Uuid& after)
{
    auto* m = mixer();
    if (m == nullptr || ! striporder::moveAfter (m->stripPlaces, striporder::itemsOf (app.project, *m), strip, after)) return;
    app.project.markDirty();
    juce::Component::SafePointer<MixerComponent> safe (this);
    juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->rebuild(); });     // (not from inside the strip's own mouse-up: it is one of those rebuilt)
}

/** 4.2.14: strips pinned at the left (1) or the right (2) of the window, or let go (0); the window is made again. */
void MixerComponent::pinStrips (const std::vector<juce::Uuid>& ids, int where)
{
    auto* m = mixer();
    if (m == nullptr) return;
    bool any = false;
    for (auto& id : ids) any = m->setPin (id, where) || any;
    if (! any) return;
    app.project.markDirty();
    juce::Component::SafePointer<MixerComponent> safe (this);
    juce::MessageManager::callAsync ([safe] { if (safe != nullptr) { safe->rebuild(); safe->resized(); } });      // (not from inside the strip's own mouse-up or menu: it is one of those rebuilt)
}

/** Where a strip being dragged is dropped to go to an area: the area itself, or - for a pinned area that is not there yet - a band at that edge. */
juce::Rectangle<int> MixerComponent::zoneRect (int zone) const
{
    auto r = stripsArea;
    if (topBar.isVisible()) r.removeFromRight (kTopBarW);
    const auto left = leftView.isVisible() ? leftView.getBounds().getUnion (leftSplit->getBounds()) : r.withWidth (kPinBand);
    const auto right = rightView.isVisible() ? rightView.getBounds().getUnion (rightSplit->getBounds()) : r.withTrimmedLeft (juce::jmax (0, r.getWidth() - kPinBand));
    if (zone == 1) return left;
    if (zone == 2) return right;
    return r.withLeft (left.getRight()).withRight (juce::jmax (left.getRight(), right.getX()));
}

/** Every strip's sideways drag (its coloured bar; a bus's or a VCA's name too). Over another area than its own: that area lights up, and letting go
    pins the strip there (or, over the middle, lets it go). Within its own area a bus or a VCA changes places, as since 3.58.0. */
void MixerComponent::stripDrag (StripBase& s, const juce::MouseEvent& e, int phase)
{
    auto* m = mixer();
    if (m == nullptr) return;
    const auto id = s.getNodeId();
    const int at = m->pinOf (id);
    auto* own = at == 1 ? leftHolder.get() : at == 2 ? rightHolder.get() : holder.get();
    const auto p = e.getEventRelativeTo (this).getPosition();
    const int over = p.x < zoneRect (1).getRight() ? 1 : p.x >= zoneRect (2).getX() ? 2 : 0;
    if (phase == 1)
    {
        if (over == at) { if (s.canMoveAmongStrips) own->moveDrag (s, e, 1); }
        else own->cancelDrag();
        const int hover = over == at ? -1 : over;
        if (dragFrom != at || pinHover != hover) { dragFrom = at; pinHover = hover; repaint(); }
        return;
    }
    dragFrom = pinHover = -1; repaint();
    if (over == at) { if (s.canMoveAmongStrips) own->moveDrag (s, e, 2); else own->cancelDrag(); return; }
    own->cancelDrag();
    std::vector<juce::Uuid> ids { id };
    if (holder->gang.isSelected (id) && holder->gang.selected.size() > 1) ids = holder->gang.selected;      // (selected audio strips go together)
    pinStrips (ids, over);
}

void MixerComponent::paint (juce::Graphics& g)
{
    g.setColour (mixTheme().bg); g.fillRect (stripsArea);         // (4.2.14: behind the three areas, should one ever be smaller than its room)
}

/** While a strip is dragged: the areas it can be dropped on - faint, and the one under the mouse bright. */
void MixerComponent::paintOverChildren (juce::Graphics& g)
{
    if (dragFrom < 0) return;
    for (int z = 0; z <= 2; ++z)
    {
        if (z == dragFrom) continue;
        const auto rc = zoneRect (z);
        if (rc.isEmpty()) continue;
        const bool on = z == pinHover;
        if (z == 0 && ! on) continue;                             // (the middle only shows when a pinned strip is over it: "let it go here")
        g.setColour (theme::accent.withAlpha (on ? 0.30f : 0.14f)); g.fillRect (rc);
        g.setColour (theme::accent.withAlpha (on ? 1.0f : 0.5f)); g.drawRect (rc, on ? 2 : 1);
        if (on && rc.getWidth() >= 70)
        {
            g.setColour (juce::Colours::white); g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
            g.drawFittedText (z == 0 ? "Let go: back among the strips" : "Pin here", rc.withHeight (40).translated (0, 8), juce::Justification::centred, 2);
        }
    }
}

void MixerComponent::moveCommand (const juce::Uuid& strip, int what)
{
    auto* m = mixer();
    if (m == nullptr) return;
    if (what == StripBase::kPinLeft || what == StripBase::kPinRight || what == StripBase::kUnpin)       // 4.2.14
    {
        std::vector<juce::Uuid> ids { strip };
        if (holder->gang.isSelected (strip) && holder->gang.selected.size() > 1) ids = holder->gang.selected;
        pinStrips (ids, what == StripBase::kPinLeft ? 1 : what == StripBase::kPinRight ? 2 : 0);
        return;
    }
    const auto items = striporder::itemsOf (app.project, *m);
    const int at = striporder::indexOf (items, strip);
    if (at < 0) return;
    const auto kind = items[(size_t) at].kind;
    if (what == StripBase::kMoveBack)
    {
        if (! striporder::backToUsual (m->stripPlaces, items, strip)) return;
        app.project.markDirty();
        juce::Component::SafePointer<MixerComponent> safe (this);
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->rebuild(); });
        return;
    }
    // next to the strips that feed it (a bus: their output goes to it, or a send; a VCA: the strips it controls) - right after the last of them
    auto feeds = [&] (const juce::Uuid& from) -> bool
    {
        if (kind == NodeKind::Vca)
        {
            const auto* v = app.project.findVca (strip);
            if (v == nullptr || v->number < 1 || v->number > kMaxVcas) return false;
            const auto bit = 1u << (v->number - 1);
            for (auto& s : m->stripPool) if (s->trackId == from) return (s->vcaMask.load() & bit) != 0;
            for (auto& b : m->busPool)   if (b->busId == from)   return (b->vcaMask.load() & bit) != 0;
            return false;
        }
        auto* l = app.project.sendsOf (*m, from);
        if (auto* sd = l != nullptr ? l->find (strip) : nullptr; sd != nullptr && sd->active()) return true;
        for (auto& s : m->stripPool) if (s->trackId == from) return s->outOn.get() && s->outDest == strip;
        for (auto& b : m->busPool)   if (b->busId == from)   return b->outOn.get() && b->outDest == strip;
        return false;
    };
    const auto cur = striporder::order (items, m->stripPlaces);
    auto last = juce::Uuid::null(); bool any = false;
    for (auto& it : cur)
        if (it.shown && it.id != strip && it.kind != NodeKind::Vca && it.kind != NodeKind::ExtBus && feeds (it.id)) { last = it.id; any = true; }
    const auto* bd = app.project.findBus (strip);
    if (! any)
    {
        app.setNotice (kind == NodeKind::Vca ? juce::String ("This VCA controls no strip of this mixer.")
                                             : "Nothing in this mixer feeds " + (bd != nullptr ? bd->name : juce::String ("this bus")) + ".");
        return;
    }
    if (! striporder::moveAfter (m->stripPlaces, items, strip, last)) { app.setNotice ("It is next to them already."); return; }
    app.project.markDirty();
    juce::Component::SafePointer<MixerComponent> safe (this);
    juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->rebuild(); });
}

void MixerComponent::checkAtmos()
{
    auto* me = mixer();
    int composers = 0; bool mine = false;
    auto look = [&] (const InsertSlot* sl, int count, bool here)
    {
        for (int i = 0; i < count; ++i)
        {
            const auto* pr = sl[i].getProcessorUnsafe();
            const auto d = pr != nullptr ? pr->getDescription() : sl[i].savedDescription;
            if (d.isNotEmpty() && Project::atmosLinkOf (d) == Project::AtmosLink::Composer) { ++composers; mine = mine || here; }
        }
    };
    for (auto& m : app.project.mixers)
    {
        for (auto& st : m->stripPool) look (st->slots, kChanSlots, m.get() == me);     // (3.40.0: a post-fader slot's too)
        for (auto& bs : m->busPool)   look (bs->slots, kChanSlots, m.get() == me);
    }
    juce::String note;
    const double sr = app.engine.getSampleRate();
    if (composers > 1)
        note = "Two Dolby Atmos Composers are loaded: only one can run on a computer (its manual) - keep one, in one mixer.";
    else if (composers == 1 && sr > 0.0 && std::abs (sr - 48000.0) > 1.0 && std::abs (sr - 96000.0) > 1.0)
        note = "The Dolby Atmos Composer works at 48 or 96 kHz only: this project runs at " + juce::String (sr / 1000.0, 1) + " kHz.";
    else if (mine && me != nullptr)
    {
        bool goes = false;                                       // (the engine runs the Composer's mixer whatever its Ext Buses go to: the Composer may monitor on its own)
        for (auto& b : app.project.buses) if (b.external && (me->busFor (b.id)->outFirst.load() >= 0 || me->busFor (b.id)->hpFirst.load() >= 0)) goes = true;
        if (! goes) note = "This mixer's Ext Buses go to no driver outputs: nothing of it is heard from fermata (the Dolby Atmos Composer in it still runs).";
    }
    atmosNote = note;
    if (const bool show = composers > 0; show != atmosButton.isVisible()) { atmosButton.setVisible (show); resized(); }
}

/** Decides which scroll bars are really needed and gives the holder exactly the visible size as its minimum (never more, or a bar would appear
    just because the other bar took some room). */
void MixerComponent::updateBars()
{
    const int bar = viewport.getScrollBarThickness();
    const int w = viewport.getWidth(), h = viewport.getHeight();
    const int nw = holder->getNaturalWidth(), nh = minContentH() - 30;
    // 4.2.14: each area has its own horizontal bar when its strips do not fit; the room for it is left in all of them, so the strips stay in line
    const bool leftH = leftView.isVisible() && leftHolder->getNaturalWidth() > leftView.getWidth();
    const bool rightH = rightView.isVisible() && rightHolder->getNaturalWidth() > rightView.getWidth();
    bool needV = h < nh, midH = (w - (needV ? bar : 0)) < nw;
    needV = (h - ((midH || leftH || rightH) ? bar : 0)) < nh;
    midH = (w - (needV ? bar : 0)) < nw;
    viewport.setScrollBarsShown (needV, midH);
    holder->setMinimumSize (w - (needV ? bar : 0), h - (midH ? bar : 0));
    leftView.setScrollBarsShown (false, leftH);   leftHolder->setMinimumSize (leftView.getWidth(), h - (leftH ? bar : 0));
    rightView.setScrollBarsShown (false, rightH); rightHolder->setMinimumSize (rightView.getWidth(), h - (rightH ? bar : 0));
}

void MixerComponent::changeListenerCallback (juce::ChangeBroadcaster* source)
{
    if (source == &app.project)                                   // a colour, a level or a name changed somewhere: refresh what is drawn
    {
        for (auto* hh : { holder.get(), leftHolder.get(), rightHolder.get() }) { hh->refreshFromModel(); hh->repaint(); }
        return;
    }
    rebuild(); updateAuditionButton(); resized();
}

// ----------------------------------------------------------------------------- 4.3.0: the immersive mix (docs/IMMERSIVE.md)
void MixerComponent::updateImmersiveKeys()
{
    auto* m = mixer();
    const bool edit = m != nullptr && ! m->editId.isNull();
    const bool has = edit && app.project.hasImmersiveMix (m->editId);
    const bool on = has && m->immersive;
    const bool changed = generateButton.isVisible() != (edit && ! has) || stereoMixButton.isVisible() != has;
    generateButton.setVisible (edit && ! has);
    stereoMixButton.setVisible (has); immersiveMixButton.setVisible (has); roomButton.setVisible (has);
    roomButton.setEnabled (on);
    stereoMixButton.setToggleState (has && ! on, juce::dontSendNotification);
    immersiveMixButton.setToggleState (on, juce::dontSendNotification);
    if (roomWindow != nullptr && roomWindow->isVisible() && ! on) roomWindow->setVisible (false);      // (the room view is the immersive mix's)
    if (changed) resized();
}

void MixerComponent::askGenerateImmersive()
{
    auto* m = mixer();
    if (m == nullptr || m->editId.isNull()) return;
    juce::PopupMenu menu;
    menu.addSectionHeader ("The room: the speakers this immersive mix is made on");
    const auto list = immersive::roomFormats();
    for (size_t i = 0; i < list.size(); ++i)
        menu.addItem ((int) i + 1, surround::name (list[i]) + "  (" + juce::String (surround::channels (list[i])) + " speakers)");
    menu.addSeparator();
    menu.addItem (-1, "(It can be changed later: right-click the main output's name. A mix made in a bigger room can always be heard in a smaller one.)", false);
    juce::Component::SafePointer<MixerComponent> safe (this);
    const auto editId = m->editId;
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&generateButton), [safe, editId, list] (int r)
    {
        if (safe == nullptr || r < 1 || (size_t) r > list.size()) return;
        safe->statusLabel.setText (safe->app.generateImmersiveMix (editId, list[(size_t) r - 1]), juce::dontSendNotification);
        safe->statusFlash = 400;
        safe->updateImmersiveKeys();
    });
}

void MixerComponent::switchMix (bool immersive)
{
    auto* m = mixer();
    if (m == nullptr || m->editId.isNull() || m->immersive == immersive) { updateImmersiveKeys(); return; }
    statusLabel.setText (app.setImmersive (m->editId, immersive), juce::dontSendNotification);
    statusFlash = 240;
    updateImmersiveKeys();
}

void MixerComponent::askRemoveImmersive()
{
    auto* m = mixer();
    if (m == nullptr || m->editId.isNull() || ! app.project.hasImmersiveMix (m->editId)) return;
    juce::Component::SafePointer<MixerComponent> safe (this);
    const auto editId = m->editId;
    confirmAsync ("Remove the immersive mix", "Remove the immersive mix of \"" + m->name + "\"?\n\nIts levels, positions, plug-in settings and automation are gone for good. "
                  "The stereo mix is not touched.", "Yes, remove it", [safe, editId]
    {
        if (safe == nullptr) return;
        safe->statusLabel.setText (safe->app.removeImmersiveMix (editId), juce::dontSendNotification);
        safe->statusFlash = 240;
        safe->updateImmersiveKeys();
    });
}

void MixerComponent::mouseDown (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu() || (e.eventComponent != &stereoMixButton && e.eventComponent != &immersiveMixButton)) return;
    juce::PopupMenu menu;
    menu.addItem (1, "Remove this edit's immersive mix...");
    juce::Component::SafePointer<MixerComponent> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (e.eventComponent), [safe] (int r) { if (safe != nullptr && r == 1) safe->askRemoveImmersive(); });
}

void MixerComponent::showRoomView()
{
    auto* m = mixer();
    if (m == nullptr || app.project.encoderBus (*m) == nullptr) { statusLabel.setText ("The room view is the immersive mix's: load it first.", juce::dontSendNotification); statusFlash = 200; return; }
    if (roomWindow == nullptr)
    {
        auto w = std::make_unique<ToolWindow> ("Room view", [] (ToolWindow* t) { t->setVisible (false); });
        auto* a = &app; const auto mid = mixerId;
        auto* view = new RoomView (app.project, [a, mid] { return a->findMixer (mid); },
                                   [a, mid] (int heardAs)
                                   {
                                       auto* mx = a->findMixer (mid);
                                       auto* enc = mx != nullptr ? a->project.encoderBus (*mx) : nullptr;
                                       if (enc == nullptr) return;
                                       enc->monitor.store (heardAs);
                                       a->engine.rebuildPlan(); a->project.markDirty();
                                   },
                                   [a] { a->engine.rebuildPlan(); a->project.markDirty(); });       // (4.4.0: one of Dolby's settings was changed)
        w->setContentOwned (view, true);
        w->setResizeLimits (620, 420, 4000, 3000);
        w->centreAroundComponent (this, w->getWidth(), w->getHeight());
        roomWindow = std::move (w);
    }
    roomWindow->setName ("Room view - " + m->name);
    roomWindow->setVisible (true);
    roomWindow->toFront (true);
}

void MixerComponent::updateAuditionButton()
{
    auto* m = mixer();
    const bool other = m != nullptr && ! app.isEngineerMixer (m->id) && m->editId.isNull();      // (an Edit's mixer is not a cue mixer: no audition, no delete)
    const bool on = m != nullptr && app.isAuditioning (m->id);
    auditionButton.setVisible (other);
    deleteButton.setVisible (other);
    updateImmersiveKeys();                                         // 4.3.0
    if (followBox.isVisible() != other) { followBox.setVisible (other); resized(); }
    if (m != nullptr && (followBox.getToggleState() != m->followProcessing.get() || (followCover != nullptr) != (other && m->followProcessing.get()))) updateFollow();
    altButton.setVisible (other);
    altButton.setGlow (other && m != nullptr && app.project.altMixer == m->id);
    auditionButton.setButtonText ((on ? "AUDITIONING: " : "") + (m != nullptr ? m->name : juce::String()) + " Audition");
    auditionButton.setToggleState (on, juce::dontSendNotification);
    auditionButton.setColour (juce::TextButton::buttonColourId, theme::button);
    auditionButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffd9822b));
    auditionButton.setTooltip ("Listen to this mixer on your own outputs, and edit it, until you press this again");
    {
        const bool showPaste = app.canPasteMix();
        pasteButton.setTooltip (showPaste ? "Paste \"" + app.mixClipLabel() + "\" here (the parts you ticked when you copied it)" : juce::String());
        if (pasteButton.isVisible() != showPaste) { pasteButton.setVisible (showPaste); resized(); }
    }
    themeButton.setDarkLook (mixTheme().dark);
    themeButton.setTooltip (mixTheme().dark ? "Dark look is on (the desk a shade darker). Click for the light look." : "Light look is on. Click for the dark look (the same colours, a shade darker).");
}

/** While a cue mixer follows the processing mixer: a cover over its strips, which rest (kept as they were) until the box is unticked. */
namespace
{
class FollowCover : public juce::Component
{
public:
    FollowCover() { setInterceptsMouseClicks (true, true); }      // (the strips under it can't be touched while they rest)
    void paint (juce::Graphics& g) override
    {
        g.fillAll (mixTheme().bg.withAlpha (0.82f));
        auto r = getLocalBounds().reduced (24).withSizeKeepingCentre (juce::jmin (620, getWidth() - 48), 120);
        g.setColour (theme::accent.withAlpha (0.18f)); g.fillRoundedRectangle (r.toFloat(), 8.0f);
        g.setColour (theme::accent); g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 8.0f, 1.5f);
        g.setColour (mixTheme().text);
        g.setFont (juce::FontOptions (17.0f, juce::Font::bold));
        g.drawText ("Following the processing mixer", r.removeFromTop (48).withTrimmedTop (14), juce::Justification::centred, false);
        g.setFont (juce::FontOptions (13.0f));
        g.drawFittedText ("Every Ext Bus output of this mixer plays the processing mixer's main mix.\nThis mixer's own mix is kept as it was: untick \"Follow Processing Mixer\" to use it again.",
                          r.reduced (16, 4), juce::Justification::centredTop, 3);
    }
};
}

void MixerComponent::updateFollow()
{
    auto* m = mixer();
    const bool other = m != nullptr && ! app.isEngineerMixer (m->id) && m->editId.isNull();
    const bool on = other && m->followProcessing.get();
    followBox.setToggleState (on, juce::dontSendNotification);
    if (on && followCover == nullptr) { followCover = std::make_unique<FollowCover>(); addAndMakeVisible (*followCover); followCover->setBounds (stripsArea); }
    if (! on && followCover != nullptr) followCover.reset();      // (the engine reads the flag at every block: nothing else to do)
}

namespace
{
/** The panel that opens from a mixer's copy button: tick what to take, then copy it (to paste into another mixer) or send it straight to a mixer. */
struct CopyMixPanel : public juce::Component
{
    // choice: -1 = copy only (paste it elsewhere), -2 = all other mixers, -3 = undo, 0.. = the mixer at that place in the list
    std::function<void (const Project::MixParts&, int)> onChoose;
    CopyMixPanel (const juce::String& from, const Project::MixParts& start, const std::vector<juce::String>& others, bool canUndo)
    {
        title.setText ("Copy mixer \"" + from + "\"", juce::dontSendNotification);
        title.setFont (juce::FontOptions (15.0f, juce::Font::bold)); title.setColour (juce::Label::textColourId, juce::Colours::white);
        addAndMakeVisible (title);
        const char* names[4] = { "Faders (levels, mutes, solos, output buttons)", "Sends", "Pan", "Inserts (plug-ins with their settings)" };
        const bool on[4] = { start.faders, start.sends, start.pan, start.inserts };
        for (int k = 0; k < 4; ++k)
        {
            ticks[k].setButtonText (names[k]); ticks[k].setToggleState (on[k], juce::dontSendNotification);
            ticks[k].setColour (juce::ToggleButton::textColourId, juce::Colours::white);
            addAndMakeVisible (ticks[k]);
        }
        copyBtn.setButtonText ("Copy (then press Paste in another mixer)");
        copyBtn.onClick = [this] { choose (-1); };
        addAndMakeVisible (copyBtn);
        sendLbl.setText ("Or send it straight to:", juce::dontSendNotification);
        sendLbl.setColour (juce::Label::textColourId, juce::Colours::white.withAlpha (0.8f));
        addAndMakeVisible (sendLbl);
        for (size_t k = 0; k < others.size(); ++k)
        {
            auto b = std::make_unique<juce::TextButton> (others[k]);
            b->onClick = [this, k] { choose ((int) k); };
            addAndMakeVisible (*b); sendBtns.push_back (std::move (b));
        }
        if (others.size() > 1)
        {
            allBtn.setButtonText ("All other mixers"); allBtn.onClick = [this] { choose (-2); };
            addAndMakeVisible (allBtn);
        }
        undoBtn.setButtonText ("Undo last copy / paste"); undoBtn.setEnabled (canUndo);
        undoBtn.onClick = [this] { choose (-3); };
        addAndMakeVisible (undoBtn);
        setSize (330, 12 + 24 + 4 * 24 + 8 + 30 + 8 + 20 + (int) sendBtns.size() * 28 + (others.size() > 1 ? 28 : 0) + 8 + 28 + 12);
    }
    Project::MixParts parts() const { return { ticks[0].getToggleState(), ticks[1].getToggleState(), ticks[2].getToggleState(), ticks[3].getToggleState() }; }
    void choose (int c)
    {
        if (c != -3 && ! (ticks[0].getToggleState() || ticks[1].getToggleState() || ticks[2].getToggleState() || ticks[3].getToggleState())) return;   // nothing ticked
        auto cb = onChoose; const auto p = parts();
        if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss();
        if (cb) cb (p, c);
    }
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff2a2d33)); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (12, 12);
        title.setBounds (r.removeFromTop (24));
        for (auto& t : ticks) t.setBounds (r.removeFromTop (24));
        r.removeFromTop (8);
        copyBtn.setBounds (r.removeFromTop (30)); r.removeFromTop (8);
        sendLbl.setBounds (r.removeFromTop (20));
        for (auto& b : sendBtns) { b->setBounds (r.removeFromTop (26)); r.removeFromTop (2); }
        if (allBtn.getButtonText().isNotEmpty()) { allBtn.setBounds (r.removeFromTop (26)); r.removeFromTop (2); }
        r.removeFromTop (6);
        undoBtn.setBounds (r.removeFromTop (26));
    }
    juce::Label title, sendLbl;
    juce::ToggleButton ticks[4];
    juce::TextButton copyBtn, allBtn, undoBtn;
    std::vector<std::unique_ptr<juce::TextButton>> sendBtns;
};
}

void MixerComponent::showCopyMenu()
{
    auto* me = mixer();
    if (me == nullptr || app.project.mixers.empty()) return;
    const auto myId = me->id;
    std::vector<juce::Uuid> ids; std::vector<juce::String> names;
    for (auto& m : app.project.mixers) if (m->id != myId) { ids.push_back (m->id); names.push_back (m->name); }
    auto panel = std::make_unique<CopyMixPanel> (me->name, app.mixClipParts, names, app.canUndoCopyMix());
    juce::Component::SafePointer<MixerComponent> self (this);
    panel->onChoose = [self, myId, ids] (const Project::MixParts& p, int c)
    {
        if (self == nullptr) return;
        auto& app = self->app;
        app.mixClipParts = p;
        juce::String msg;
        if (c == -3) msg = app.undoCopyMix();
        else if (c == -1)
        {
            msg = app.copyMixToClipboard (myId, p);
        }
        else if (c == -2) msg = app.copyMix (myId, {}, p);
        else if (juce::isPositiveAndBelow (c, (int) ids.size())) msg = app.copyMix (myId, ids[(size_t) c], p);
        else return;
        self->statusLabel.setText (msg, juce::dontSendNotification);
        self->statusFlash = 120;
        self->updateAuditionButton();
    };
    juce::CallOutBox::launchAsynchronously (std::move (panel), copyButton.getScreenBounds(), nullptr);
}

void MixerComponent::pasteHere()
{
    auto* me = mixer();
    if (me == nullptr) return;
    statusLabel.setText (app.pasteMix (me->id), juce::dontSendNotification);
    statusFlash = 120;
    updateAuditionButton();
}

void MixerComponent::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (30);
    themeButton.setBounds (top.removeFromRight (34).withSizeKeepingCentre (28, 24));
    top.removeFromRight (2 + 32);                                    // room for the pin button, which sits just left of the sun / moon in the window's own title strip
    copyButton.setBounds (top.removeFromRight (34).withSizeKeepingCentre (28, 24));
    if (pasteButton.isVisible()) { pasteButton.setBounds (top.removeFromRight (64).reduced (2, 3)); }
    if (altButton.isVisible()) { altButton.setBounds (top.removeFromRight (34).withSizeKeepingCentre (30, 24)); top.removeFromRight (2); }
    if (deleteButton.isVisible()) deleteButton.setBounds (top.removeFromRight (150).reduced (3));
    if (followBox.isVisible()) followBox.setBounds (top.removeFromRight (190).reduced (2, 3));
    if (auditionButton.isVisible()) auditionButton.setBounds (top.removeFromRight (260).reduced (3));
    if (atmosButton.isVisible()) atmosButton.setBounds (top.removeFromRight (100).reduced (3));
    nameCaption.setBounds (top.removeFromLeft (84).reduced (4, 0));
    nameEditor.setBounds (top.removeFromLeft (180).reduced (0, 3));
    {   // 3.43.0: the transport row, right of the name box
        auto row = top.removeFromLeft (kTransportW).withTrimmedLeft (10);
        for (auto* b : { &tStart, &tBack, &tPlay, &tFwd, &tEnd }) { b->setBounds (row.removeFromLeft (30).withSizeKeepingCentre (30, 24)); row.removeFromLeft (2); }
    }
    {   // 4.3.0: an Edit's mixer - Generate Immersive Mixer, or (once it has one) Stereo | Immersive and the room view
        const bool any = generateButton.isVisible() || stereoMixButton.isVisible();
        if (any)
        {
            auto row = top.removeFromLeft (kImmersiveW).withTrimmedLeft (8).reduced (0, 3);
            if (generateButton.isVisible()) generateButton.setBounds (row);
            else
            {
                roomButton.setBounds (row.removeFromRight (54)); row.removeFromRight (6);
                stereoMixButton.setBounds (row.removeFromLeft (row.getWidth() / 2)); immersiveMixButton.setBounds (row);
            }
        }
    }
    statusLabel.setBounds (top.reduced (8, 0));
    // Big enough for every strip: no scroll bars at all (never one that is only there because the other one takes some room). Smaller: bars.
    if (followCover != nullptr) followCover->setBounds (r);
    if (! inApply) layoutView();
    else { viewport.setBounds (r); updateBars(); }
    if (! inLimits) { inLimits = true; updateWindowLimits(); inLimits = false; }
}

void MixerComponent::timerCallback()
{ BusyLabel busyLabelHere ("a mixer window keeping up (its timer)");
    if (shownDark != mixTheme().dark || shownGen != theme::generation() || shownWidthGen != stripWidthGen())   // the look, the desk colour or the strip width changed (here or in another window)
    {
        const bool widthChanged = shownWidthGen != stripWidthGen();
        shownDark = mixTheme().dark; shownGen = theme::generation(); shownWidthGen = stripWidthGen();
        // a strip width change keeps the meter strip (the last one, with the - / + buttons) where it is: the window keeps its right edge, and the view
        // keeps the same distance from the right end of the strips, so - / + can be pressed again and again without the strip moving away
        auto* win = dynamic_cast<juce::DocumentWindow*> (getTopLevelComponent());
        const int oldRight = win != nullptr ? win->getRight() : 0;
        const int rightGap = juce::jmax (0, holder->getWidth() - (viewport.getViewPositionX() + viewport.getViewWidth()));
        const int metersWas = metersStrip != nullptr && metersStrip->isShowing() ? metersStrip->getScreenX() : -1;      // (4.2.24: it need not be the last strip any more)
        mixLook.apply();
        rebuild(); updateAuditionButton(); resized();       // (a window that showed every strip takes their new width; a smaller one keeps its size)
        if (widthChanged)
        {
            if (win != nullptr && win->getContentComponent() == this && ! win->isFullScreen())
            {
                const auto area = juce::Desktop::getInstance().getDisplays().getDisplayForRect (win->getBounds())->userArea;
                win->setTopLeftPosition (juce::jmax (area.getX(), oldRight - win->getWidth()), win->getY());     // growing / shrinking to the left
            }
            viewport.setViewPosition (juce::jmax (0, holder->getWidth() - viewport.getViewWidth() - rightGap), viewport.getViewPositionY());
            // 4.2.24: ... and when the METERS strip is not at the right-hand end (it stands by the Main strip, which may have been moved or
            // pinned), the area it is in is scrolled so that it is where it was - as far as that area can be scrolled
            if (metersWas >= 0 && metersStrip != nullptr && metersStrip->isShowing())
                if (auto* vp = metersStrip->findParentComponentOfClass<juce::Viewport>())
                    if (const int dx = metersStrip->getScreenX() - metersWas; dx != 0)
                        vp->setViewPosition (juce::jmax (0, vp->getViewPositionX() + dx), vp->getViewPositionY());
        }
        viewport.sendLookAndFeelChange(); leftView.sendLookAndFeelChange(); rightView.sendLookAndFeelChange();
        repaint();
    }
    if (shownFaderGen != faderPrefGen()) { shownFaderGen = faderPrefGen(); layoutView(); }      // 3.26.0: the fader line was moved in another mixer
    if (viewSettle > 0) { if (isShowing()) { applyView(); --viewSettle; } }                      // 4.2.19: the view where it was left, while the window opens ...
    else keepView();                                                                             // ... and from then on, where it is scrolled to is remembered
    if (viewport.getViewPositionY() != lastViewY) placeTopBar();
    holder->tick(); leftHolder->tick(); rightHolder->tick();
    const auto scan = app.plugins.scanStatus();
    if (statusFlash > 0) --statusFlash;
    else statusLabel.setText (app.plugins.isScanning() ? scan : atmosNote, juce::dontSendNotification);
    if (refreshCounter % 90 == 0) checkAtmos();                // (every 3 s: a plug-in loaded or the sample rate changed)
    updateAuditionButton();
    if (auditionButton.isVisible() && auditionButton.getWidth() == 0) resized();
    updateTransport (refreshCounter % 10 == 0);             // 3.43.0: Play / Stop every tick; the window it plays, 3 times a second
    if (++refreshCounter % 10 == 0)                         // 3 Hz: plug-in names, solo / mute changes
    {
        app.engine.checkLatency();                          // a plug-in's delay changed (loaded, bypassed ...): line the paths up again
        if (slotsNeeded() != slotCount || lyPostRow != app.project.postFaderSlots) { rebuild(); resized(); }   // an insert was used (or removed): every strip gets the new number of slots (3.40.0: or the post-fader slots were switched on / off)
        else if (routeSignature() != routeSig) { rebuild(); resized(); }  // 3.23.0: a strip's output (or a Main out tick) changed: its send dials change with it
        else { holder->refreshFromModel(); leftHolder->refreshFromModel(); rightHolder->refreshFromModel(); }
    }
}
} // namespace td
