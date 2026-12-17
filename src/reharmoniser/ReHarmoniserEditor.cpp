#include "ReHarmoniserEditor.h"
#include "../core/SpectralPicture.h"        // 3.37.0: fermata's sharp (ReTouch) picture, and the count of the cores it may use
#include "../ui/KeyMap.h"                 // 3.69.0: the ReHarmoniSer's keys can be changed (HotKeys)
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <numeric>
#include <thread>

namespace rehar
{
namespace
{
// sage-green chrome with dark picture and amber LCD readouts, like the original Re-HarmoniSer
const juce::Colour cBg (0xff171d14), cPanel (0xffa8b1a2), cPanel2 (0xffc9ccc5), cDark (0xff241f18), cAmber (0xffffb43c), cAmberDim (0xff9a6c1c), cText (0xff1c2119), cLight (0xffe9dcc3),
                   cLine (0xff6f786a), cGreen (0xff62d27e), cRed (0xffff5a4a), cKeyW (0xffe6dcc6), cKeyB (0xff2a251c),
                   cWarn (0xff8a1f14);                    // (3.87.0: a warning written on the sage panel itself)

juce::Font lcdFont (float h) { return juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), h, juce::Font::plain)); }
juce::Font uiFont (float h, bool bold = false) { return juce::Font (juce::FontOptions (h, bold ? juce::Font::bold : juce::Font::plain)); }

int textHeight (const juce::Label& l, int width, int minH)         // the height a wrapped label needs for its text
{
    juce::AttributedString as; as.append (l.getText(), l.getFont(), l.findColour (juce::Label::textColourId)); as.setWordWrap (juce::AttributedString::byWord);
    juce::TextLayout tl; tl.createLayout (as, (float) juce::jmax (40, width - 4));
    return juce::jmax (minH, (int) std::ceil (tl.getHeight()) + 8);
}

juce::String fmtTime (double s)
{
    const int m = (int) (s / 60.0); const double r = s - m * 60.0;
    return m > 0 ? juce::String (m) + ":" + juce::String (r, 1).paddedLeft ('0', 4) : juce::String (r, 2) + " s";
}

juce::String centsText (double c)            // "+29 c", "-3 c", "0 c"
{
    const int r = (int) std::lround (c);
    return (r > 0 ? "+" : "") + juce::String (r) + " c";
}
juce::String secsText (double s) { return s < 9.95 ? juce::String (s, 1) + " s" : juce::String ((int) std::lround (s)) + " s"; }

const char* kNames[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
bool isBlackKey (int midi) { const int n = ((midi % 12) + 12) % 12; return n == 1 || n == 3 || n == 6 || n == 8 || n == 10; }

void styleButton (juce::TextButton& b, juce::Colour c = cPanel2)
{
    b.setColour (juce::TextButton::buttonColourId, c); b.setColour (juce::TextButton::textColourOffId, cText); b.setColour (juce::TextButton::textColourOnId, cText); b.setColour (juce::TextButton::buttonOnColourId, cAmber);
    b.setWantsKeyboardFocus (false);
}
void styleLabel (juce::Label& l, juce::Colour c = cText, float size = 13.0f) { l.setColour (juce::Label::textColourId, c); l.setFont (uiFont (size)); l.setMinimumHorizontalScale (0.8f); }
void styleSlider (juce::Slider& s, double lo, double hi, double step, double v, const juce::String& suffix = {})
{
    s.setSliderStyle (juce::Slider::LinearHorizontal); s.setRange (lo, hi, step); s.setValue (v, juce::dontSendNotification); s.setScrollWheelEnabled (false);
    s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 62, 20); s.setTextValueSuffix (suffix);
    s.setColour (juce::Slider::trackColourId, cBg); s.setColour (juce::Slider::thumbColourId, cPanel2); s.setColour (juce::Slider::textBoxTextColourId, cText);
    s.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack); s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack); s.setColour (juce::Slider::backgroundColourId, cBg);
    s.setWantsKeyboardFocus (false);
}

/** The look of the original Re-HarmoniSer: light rounded buttons, dark slider tracks with a light grip, dark amber readouts. */
class SageLook : public juce::LookAndFeel_V4
{
public:
    SageLook() { setColour (juce::PopupMenu::backgroundColourId, cBg); setColour (juce::PopupMenu::textColourId, cAmber); setColour (juce::PopupMenu::highlightedBackgroundColourId, cAmberDim);
                 setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white); setColour (juce::TooltipWindow::backgroundColourId, cBg); setColour (juce::TooltipWindow::textColourId, cAmber); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return uiFont (13.0f, true); }
    juce::Font getComboBoxFont (juce::ComboBox&) override { return lcdFont (14.0f); }
    int getSliderThumbRadius (juce::Slider&) override { return 9; }
    juce::Label* createSliderTextBox (juce::Slider& s) override { auto* l = juce::LookAndFeel_V4::createSliderTextBox (s); l->setFont (lcdFont (13.0f)); l->setJustificationType (juce::Justification::centredRight); return l; }
    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg, bool hi, bool down) override
    {
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        auto base = bg; if (! b.isEnabled()) base = base.withAlpha (0.5f);
        if (down) base = base.darker (0.15f); else if (hi) base = base.brighter (0.08f);
        if (base.getBrightness() < 0.55f) { g.setColour (base); g.fillRoundedRectangle (r, 6.0f); }
        else { g.setGradientFill (juce::ColourGradient (base.brighter (0.45f), 0.0f, r.getY(), base.darker (0.06f), 0.0f, r.getBottom(), false)); g.fillRoundedRectangle (r, 6.0f); }
        g.setColour (cLine.darker (0.2f)); g.drawRoundedRectangle (r, 6.0f, 1.0f);
    }
    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool hi, bool down) override
    {
        const auto t = b.getButtonText();
        if (t == "dn" || t == "up")
        {
            juce::Path p; const auto c = b.getLocalBounds().toFloat().getCentre(); const float s = 7.0f;
            if (t == "dn") p.addTriangle (c.x - s, c.y - s * 0.6f, c.x + s, c.y - s * 0.6f, c.x, c.y + s * 0.8f); else p.addTriangle (c.x - s, c.y + s * 0.6f, c.x + s, c.y + s * 0.6f, c.x, c.y - s * 0.8f);
            g.setColour (cText.withAlpha (b.isEnabled() ? 1.0f : 0.35f)); g.fillPath (p); return;
        }
        if (t == "Play" || t == "Stop" || t == "|<" || t == ">|" || t == "Loop")          // the transport buttons are pictures, not words
        {
            const auto c = b.getLocalBounds().toFloat().getCentre(); const float h = juce::jmin (7.0f, b.getHeight() * 0.28f);
            auto col = b.findColour (b.getToggleState() ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId);
            g.setColour (col.withAlpha (b.isEnabled() ? 1.0f : 0.35f));
            juce::Path p;
            if (t == "Play") p.addTriangle (c.x - h * 0.7f, c.y - h, c.x - h * 0.7f, c.y + h, c.x + h, c.y);
            else if (t == "Stop") p.addRectangle (c.x - h * 0.85f, c.y - h * 0.85f, h * 1.7f, h * 1.7f);
            else if (t == "|<") { p.addRectangle (c.x - h, c.y - h, h * 0.4f, h * 2.0f); p.addTriangle (c.x + h, c.y - h, c.x + h, c.y + h, c.x - h * 0.45f, c.y); }
            else if (t == ">|") { p.addRectangle (c.x + h * 0.6f, c.y - h, h * 0.4f, h * 2.0f); p.addTriangle (c.x - h, c.y - h, c.x - h, c.y + h, c.x + h * 0.45f, c.y); }
            else   // Loop: two arrows chasing round a rounded rectangle
            {
                juce::Path r; r.addRoundedRectangle (c.x - h * 1.3f, c.y - h * 0.7f, h * 2.6f, h * 1.4f, h * 0.6f);
                g.strokePath (r, juce::PathStrokeType (1.8f));
                p.addTriangle (c.x + h * 0.2f, c.y - h * 1.35f, c.x + h * 0.2f, c.y - h * 0.05f, c.x + h * 1.0f, c.y - h * 0.7f);
                p.addTriangle (c.x - h * 0.2f, c.y + h * 1.35f, c.x - h * 0.2f, c.y + h * 0.05f, c.x - h * 1.0f, c.y + h * 0.7f);
            }
            g.fillPath (p);
            return;
        }
        juce::LookAndFeel_V4::drawButtonText (g, b, hi, down);
    }
    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox&) override
    {
        auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h).reduced (0.5f);
        g.setColour (cBg); g.fillRoundedRectangle (r, 6.0f); g.setColour (cLine.darker (0.3f)); g.drawRoundedRectangle (r, 6.0f, 1.0f);
        juce::Path p; p.startNewSubPath ((float) w - 22.0f, (float) h * 0.5f - 3.0f); p.lineTo ((float) w - 16.0f, (float) h * 0.5f + 2.5f); p.lineTo ((float) w - 10.0f, (float) h * 0.5f - 3.0f);
        g.setColour (cAmber); g.strokePath (p, juce::PathStrokeType (2.0f));
    }
    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float mn, float mx, juce::Slider::SliderStyle st, juce::Slider& s) override
    {
        if (st != juce::Slider::LinearHorizontal) { juce::LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, mn, mx, st, s); return; }
        const float cy = (float) y + (float) h * 0.5f;
        g.setColour (s.findColour (juce::Slider::trackColourId)); g.fillRoundedRectangle ((float) x, cy - 2.5f, (float) w, 5.0f, 2.5f);
        const float tw = 17.0f, th = juce::jmin (24.0f, (float) h - 2.0f);
        juce::Rectangle<float> t (pos - tw * 0.5f, cy - th * 0.5f, tw, th);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xfff2f3ef), 0.0f, t.getY(), juce::Colour (0xffb5b9b0), 0.0f, t.getBottom(), false)); g.fillRoundedRectangle (t, 4.0f);
        g.setColour (cLine.darker (0.5f)); g.drawRoundedRectangle (t, 4.0f, 1.0f);
        g.setColour (cLine.withAlpha (0.8f)); for (int i = -1; i <= 1; ++i) g.drawVerticalLine ((int) (pos + i * 3), t.getY() + 6.0f, t.getBottom() - 6.0f);
    }
};
} // namespace

// ================================================================================================== the background worker
/** One job on a thread of its own (3.45.1). The editor keeps the job it started last and lets go of it with release() - when it starts the next job, and
    when it closes: the work is asked to stop, what it would report is dropped, and the job deletes itself once its thread has finished (at once if it
    has). So the main thread never waits for a job. Before, closing the window - or starting a job while one ran - waited on the main thread, up to a
    minute, for the running job to notice that it should stop; an analysis that looks at that only now and then froze Fermata until it did (a freeze
    report of 9 November 2026). A new job still never runs beside the one before it: its thread first waits, on its own, for that one to end. */
class ReHarmoniserEditor::Worker : private juce::Thread
{
public:
    using Work = std::function<juce::String (Worker&)>;
    using Done = std::function<void (const juce::String&)>;
    /** Starts the work on a new thread, after 'previous' (the job started before it, or null) has ended. Message thread. */
    static Worker* launch (Work w, Done d, const Worker* previous)
    {
        auto* j = new Worker (std::move (w), std::move (d), previous != nullptr ? previous->ended : nullptr);
        j->startThread();
        return j;
    }
    /** The editor lets go of the job: see the class. Message thread. */
    void release()
    {
        cancelFlag = true; *wanted = false;
        const juce::ScopedLock sl (endLock);
        released = true;
        if (finished || ! isThreadRunning()) deleteSoon();
    }
    void cancel() { cancelFlag = true; }
    bool cancelled() const { return cancelFlag.load(); }
    double progress() const { return frac.load(); }
    juce::String stage() const { juce::ScopedLock l (lock); return stageText; }
    Hooks hooks()
    {
        Hooks h;
        h.progress = [this] (const char* s, double f) { { juce::ScopedLock l (lock); stageText = s; } frac = f; };
        h.cancelled = [this] { return cancelFlag.load(); };
        return h;
    }
private:
    Worker (Work w, Done d, std::shared_ptr<juce::WaitableEvent> before)
        : juce::Thread ("Re-HarmoniSer job"), work (std::move (w)), done (std::move (d)), previous (std::move (before)) {}
    ~Worker() override { cancelFlag = true; stopThread (10000); }        // (only once run() has returned, or never ran: see release)
    void run() override
    {
        juce::String err;
        if (previous != nullptr && ! previous->wait (0))                  // the job before this one is let go but may still be stopping: it ends first -
        {                                                                 // always, even when this one is let go too (or the one after would not wait)
            { juce::ScopedLock l (lock); stageText = "Waiting for the last job to stop"; }
            previous->wait (-1);
        }
        previous = nullptr;
        if (cancelFlag.load()) err = "Cancelled.";
        else
        {
            try { err = work (*this); }
            catch (const Cancelled&) { err = "Cancelled."; }
            catch (const std::exception& e) { err = e.what(); }
            catch (...) { err = "Something went wrong."; }
        }
        auto w = wanted; auto cb = done;
        juce::MessageManager::callAsync ([w, cb, err] { if (w->load() && cb) cb (err); });     // (dropped when the editor has let go of this job)
        ended->signal();
        const juce::ScopedLock sl (endLock);
        finished = true;
        if (released) deleteSoon();                                       // (the editor has let go: nothing else will)
    }
    void deleteSoon() { juce::MessageManager::callAsync ([this] { delete this; }); }
    Work work; Done done;
    std::shared_ptr<juce::WaitableEvent> previous, ended = std::make_shared<juce::WaitableEvent> (true);
    std::shared_ptr<std::atomic<bool>> wanted = std::make_shared<std::atomic<bool>> (true);
    std::atomic<bool> cancelFlag { false }, finished { false }; std::atomic<double> frac { 0.0 };
    juce::CriticalSection lock; juce::String stageText;
    juce::CriticalSection endLock; bool released = false;                // (release() and the end of run(): whichever comes second deletes the job)
};

// ================================================================================================== the spectrogram view
const juce::uint32 kVoiceCols[] = { 0xffff6b6b, 0xffffd166, 0xff06d6a0, 0xff4cc9f0, 0xffc77dff, 0xfff4a261, 0xffa8dadc, 0xffe5989b };

/** One voice found on the note (3.87.0: two lines - the track it stands out on and how far it is from the target; then what it is and what a move
    leaves of it. 3.88.0: a ticked voice has a third - how far it goes and how much of its wobble it keeps. 3.89.0: and how much of its drift). */
struct ReHarmoniserEditor::VoiceRowC : public juce::Component, public juce::SettableTooltipClient
{
    static constexpr int kHeight = 36, kOpenHeight = 58;
    juce::ToggleButton tick; juce::Slider farBar, wob, drift; juce::Colour col; juce::String name, text, desc; double strength = 0.0; bool warn = false, open = false;
    VoiceRowC()
    {
        tick.setWantsKeyboardFocus (false); tick.setColour (juce::ToggleButton::tickColourId, cAmber); addAndMakeVisible (tick);
        auto bar = [this] (juce::Slider& sl, double hi, const char* word, const juce::String& tip, double start = 100.0)
        {
            sl.setSliderStyle (juce::Slider::LinearBar); sl.setRange (0.0, hi, 5.0); sl.setValue (start, juce::dontSendNotification);
            sl.setScrollWheelEnabled (false); sl.setWantsKeyboardFocus (false); sl.setTextBoxIsEditable (false); sl.setDoubleClickReturnValue (true, start);
            sl.textFromValueFunction = [word] (double v) { return juce::String (word) + " " + juce::String ((int) std::lround (v)) + " %"; };
            sl.setColour (juce::Slider::backgroundColourId, cBg); sl.setColour (juce::Slider::trackColourId, cAmberDim); sl.setColour (juce::Slider::textBoxTextColourId, cLight);
            sl.setColour (juce::Slider::textBoxOutlineColourId, cLine);
            sl.setTooltip (tip); sl.updateText(); addChildComponent (sl);
        };
        bar (farBar, 100.0, "How far", "How much of the way to the target this voice is moved. 100 % puts it dead on the target; a little less (85 to 95 %) leaves it a few cents off, as a player would be. Drag; double-click for 100 %.");
        bar (wob, 200.0, "Wobble", "How much of this voice's own pitch wobble (its vibrato) the moved voice keeps: 100 % as played, 0 % a straight line, 200 % twice as wide. Its loudness wobble always stays as played. Drag; double-click for 100 %.");
        bar (drift, 100.0, "Drift", "How much of this voice's own slow drift the moved voice keeps: where its pitch goes as the note is played, its vibrato left out (a note that comes in low and climbs, one that goes sharp as it is held). "
                                    "0 % brings it to the target at every moment; 100 % moves the whole note by one amount, so it drifts as it did. Drag; double-click for 0 %.", 0.0);
    }
    int height() const { return open ? kOpenHeight : kHeight; }
    void setOpen (bool o) { open = o; farBar.setVisible (o); wob.setVisible (o); drift.setVisible (o); }
    void resized() override
    {
        tick.setBounds (0, 0, 26, 22);
        const int w3 = juce::jmax (30, (getWidth() - 50 - 2 * 4 - 2) / 3);
        farBar.setBounds (50, kHeight, w3, 18); wob.setBounds (50 + w3 + 4, kHeight, w3, 18); drift.setBounds (50 + 2 * (w3 + 4), kHeight, w3, 18);
    }
    void paint (juce::Graphics& g) override
    {
        const int w = getWidth(), barW = 40, centsW = 58;
        g.setColour (col); g.fillRoundedRectangle (30.0f, 5.0f, 14.0f, 12.0f, 3.0f);
        g.setColour (cAmberDim); g.fillRect (w - barW, 8, (int) (4 + (barW - 6) * juce::jlimit (0.0, 1.0, strength)), 6);       // how strong the voice is
        g.setColour (cText); g.setFont (lcdFont (12.5f)); g.drawText (text, w - barW - 6 - centsW, 0, centsW, 22, juce::Justification::centredRight, false);
        g.setFont (uiFont (13.0f, true)); g.drawText (name, 50, 0, juce::jmax (20, w - 50 - barW - 6 - centsW - 4), 22, juce::Justification::centredLeft, true);
        g.setColour (warn ? cWarn : cText.withAlpha (0.85f)); g.setFont (uiFont (11.5f)); g.drawFittedText (desc, 50, 19, juce::jmax (20, w - 52), kHeight - 20, juce::Justification::topLeft, 1, 0.8f);
    }
};

/** A colour wheel that picks a hue smoothly: drag round the ring (double-click puts it back to the original amber). */
class HueWheel : public juce::Component, public juce::SettableTooltipClient
{
public:
    std::function<void (double)> onHue;
    double hue = 0.083;
    void set (double h) { hue = h; repaint(); if (onHue) onHue (hue); }
    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat().reduced (3.0f);
        const auto c = b.getCentre(); const float rOut = juce::jmin (b.getWidth(), b.getHeight()) * 0.5f, thick = juce::jmax (6.0f, rOut * 0.34f), rMid = rOut - thick * 0.5f;
        for (int i = 0; i < 180; ++i)                                                       // the ring: every hue, side by side
        {
            const float a0 = juce::MathConstants<float>::twoPi * (float) i / 180.0f, a1 = juce::MathConstants<float>::twoPi * (float) (i + 1) / 180.0f + 0.01f;
            juce::Path seg; seg.addCentredArc (c.x, c.y, rMid, rMid, 0.0f, a0, a1, true);
            g.setColour (juce::Colour::fromHSV ((float) i / 180.0f, 0.95f, 1.0f, 1.0f));
            g.strokePath (seg, juce::PathStrokeType (thick, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        }
        g.setColour (juce::Colour::fromHSV ((float) hue, 0.93f, 0.8f, 1.0f)); g.fillEllipse (c.x - rMid + thick * 0.6f, c.y - rMid + thick * 0.6f, (rMid - thick * 0.6f) * 2.0f, (rMid - thick * 0.6f) * 2.0f);   // the middle shows the colour chosen
        const float ang = (float) hue * juce::MathConstants<float>::twoPi;
        const juce::Point<float> hp (c.x + std::sin (ang) * rMid, c.y - std::cos (ang) * rMid);
        g.setColour (juce::Colours::white); g.drawEllipse (hp.x - 5.0f, hp.y - 5.0f, 10.0f, 10.0f, 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f)); g.drawEllipse (hp.x - 6.5f, hp.y - 6.5f, 13.0f, 13.0f, 1.0f);
    }
    void mouseDown (const juce::MouseEvent& e) override { if (e.getNumberOfClicks() >= 2) set (0.083); else setFrom (e); }
    void mouseDrag (const juce::MouseEvent& e) override { setFrom (e); }
private:
    void setFrom (const juce::MouseEvent& e)
    {
        const auto c = getLocalBounds().toFloat().getCentre();
        const float dx = (float) e.x - c.x, dy = (float) e.y - c.y;
        if (dx == 0.0f && dy == 0.0f) return;
        double h = (std::atan2 ((double) dx, (double) -dy)) / juce::MathConstants<double>::twoPi;      // 0 at the top, clockwise
        set (h - std::floor (h));
    }
};

class ReHarmoniserEditor::View : public juce::Component
{
public:
    static constexpr int kKeys = 58, kRuler = 22;
    static constexpr double kDefaultHue = 0.083;                // the amber of the original (0..1 round the colour wheel)
    explicit View (ReHarmoniserEditor& o) : ed (o) { setHue (kDefaultHue, false); sharpTimer.v = this; }
    ~View() override { sharpTimer.stopTimer(); if (sharpCancel != nullptr) sharpCancel->store (true); }
    /** The colour scheme of the picture, from one hue (the wheel in the View block): quiet = nearly black with a tint of the hue, loud = the hue at full
        strength and then almost white. Any hue is possible, it moves smoothly. */
    void setHue (double hue, bool redraw = true)
    {
        hue = hue - std::floor (hue);
        const double sx[] = { 0.0, 0.28, 0.55, 0.8, 1.0 };
        const float h0 = (float) hue, h1 = (float) ((hue + 0.017) - std::floor (hue + 0.017));                 // the bright end leans a little towards the next hue, as amber does towards yellow
        const juce::Colour sc[] = { juce::Colour::fromHSV (h0, 0.30f, 0.045f, 1.0f), juce::Colour::fromHSV (h0, 0.82f, 0.23f, 1.0f), juce::Colour::fromHSV (h0, 0.93f, 0.66f, 1.0f),
                                    juce::Colour::fromHSV (h1, 0.81f, 1.0f, 1.0f), juce::Colour::fromHSV (h1, 0.16f, 1.0f, 1.0f) };
        for (int i = 0; i < 256; ++i)
        {
            const double u = i / 255.0; int k = 0; while (k < 3 && u > sx[k + 1]) ++k;
            const double f = juce::jlimit (0.0, 1.0, (u - sx[k]) / (sx[k + 1] - sx[k]));
            lut[(size_t) i] = sc[k].interpolatedWith (sc[k + 1], (float) f);
        }
        if (redraw) { dirty = true; repaint(); }
    }
    double vt0 = 0.0, vt1 = 10.0, vm0 = 43.0, vm1 = 88.0;      // what is in view: seconds, and pitch as MIDI numbers (bottom, top)
    double lineOp = 0.18, gainDb = 0.0, opacity = 0.85, contrast = 1.0;
    bool hasSel = false; double sT0 = 0, sT1 = 0, sM0 = 0, sM1 = 0;      // the box: seconds, MIDI (fractional)
    bool dirty = true;

    juce::Rectangle<int> plot() const { return getLocalBounds().withTrimmedLeft (kKeys).withTrimmedTop (kRuler); }
    double xT (int x) const { auto p = plot(); return vt0 + (double) (x - p.getX()) / juce::jmax (1, p.getWidth()) * (vt1 - vt0); }
    int tX (double t) const { auto p = plot(); return p.getX() + (int) std::lround ((t - vt0) / juce::jmax (1.0e-9, vt1 - vt0) * p.getWidth()); }
    double yM (int y) const { auto p = plot(); return vm0 + (double) (p.getBottom() - y) / juce::jmax (1, p.getHeight()) * (vm1 - vm0); }
    int mY (double m) const { auto p = plot(); return p.getBottom() - (int) std::lround ((m - vm0) / (vm1 - vm0) * p.getHeight()); }
    double hzM (double hz) const { return midiOf (juce::jmax (1.0, hz), ed.a4); }

    void clampView()
    {
        const double dur = juce::jmax (0.1, ed.dur);
        double span = juce::jlimit (juce::jmin (0.2, dur), dur, vt1 - vt0);
        vt0 = juce::jlimit (0.0, juce::jmax (0.0, dur - span), vt0); vt1 = vt0 + span;
        double ps = juce::jlimit (6.0, 96.0, vm1 - vm0);
        vm0 = juce::jlimit (12.0, 108.0 - ps, vm0); vm1 = vm0 + ps;
        dirty = true; repaint();
    }
    void zoomTime (double factor, double anchorT)
    {
        const double span = (vt1 - vt0) * factor, f = (anchorT - vt0) / juce::jmax (1.0e-9, vt1 - vt0);
        vt0 = anchorT - f * span; vt1 = vt0 + span; clampView();
    }
    void zoomPitch (double factor, double anchorM)
    {
        const double span = (vm1 - vm0) * factor, f = (anchorM - vm0) / juce::jmax (1.0e-9, vm1 - vm0);
        vm0 = anchorM - f * span; vm1 = vm0 + span; clampView();
    }
    void fitAll() { vt0 = 0; vt1 = ed.dur; clampView(); }
    /** The playhead went past the right edge: turn a page. */
    void follow (double t)
    {
        if (t < vt0 || t > vt1) { const double span = vt1 - vt0; vt0 = t - 0.05 * span; vt1 = vt0 + span; clampView(); }
    }
    void showNote (double t0, double t1, double hz)
    {
        const double pad = juce::jmax (1.0, (t1 - t0) * 0.6);
        if (t0 - 0.5 < vt0 || t1 + 0.5 > vt1) { const double span = juce::jmax (vt1 - vt0, t1 - t0 + 2 * pad); vt0 = t0 - pad; vt1 = vt0 + span; }
        const double m = hzM (hz);
        if (m + 8 > vm1 || m - 8 < vm0) { const double ps = vm1 - vm0; vm0 = m - ps / 2; vm1 = vm0 + ps; }
        clampView();
    }
    void setSelection (double t0, double t1, double m0, double m1) { hasSel = true; sT0 = t0; sT1 = t1; sM0 = m0; sM1 = m1; repaint(); }
    void clearSelection() { hasSel = false; repaint(); }

    void paint (juce::Graphics& g) override;

    void rebuildImage (juce::Rectangle<int> pl);
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    ReHarmoniserEditor& ed; juce::Image image; std::array<juce::Colour, 256> lut;

    // ---- 3.37.0: the sharp picture - fermata's ReTouch picture ("reassigned": every bit of the sound moved to the moment and the pitch it belongs to,
    //      so notes are thin lines and attacks sharp), made for exactly what is in view at the size it is shown, from the channels at the analysis rate,
    //      added up at the See mixer's levels as the quick one is. The quick picture (made once for the whole audio) shows until it is ready.
    struct SharpKey
    {
        double t0 = 0, t1 = 0, m0 = 0, m1 = 0, a4 = 0; int w = 0, h = 0, detail = 0; Vec gains; const void* src = nullptr;
        bool operator== (const SharpKey& o) const
        {
            return t0 == o.t0 && t1 == o.t1 && m0 == o.m0 && m1 == o.m1 && a4 == o.a4 && w == o.w && h == o.h && detail == o.detail && gains == o.gains && src == o.src;
        }
    };
    static constexpr float kSharpLift = 0.0f;     // (dB, on top of the quick picture's scale)
    static constexpr double kSharpSoftenY = 1.0, kSharpSoftenX = 0.6;         // (pixels: see softenSharp)
    SharpKey keyNow (juce::Rectangle<int> pl) const
    {
        SharpKey k; k.t0 = vt0; k.t1 = vt1; k.m0 = vm0; k.m1 = vm1; k.a4 = ed.a4; k.w = pl.getWidth(); k.h = pl.getHeight(); k.detail = ed.detailMode;
        k.gains = ed.pictureGainsLin(); k.src = ed.spec.get();                 // (4.2.21: a channel not analysed yet has no audio here to draw from)
        return k;
    }
    /** 3.38.0: the same view but for its time (moved along, the same span): the picture's shared columns can move with it. */
    static bool sameButTime (const SharpKey& a, const SharpKey& b)
    {
        return std::abs ((a.t1 - a.t0) - (b.t1 - b.t0)) <= 1.0e-9 * (b.t1 - b.t0) && a.m0 == b.m0 && a.m1 == b.m1 && a.a4 == b.a4 && a.w == b.w && a.h == b.h
            && a.detail == b.detail && a.gains == b.gains && a.src == b.src;
    }
    void carrySharp (const SharpKey& key);
    void startSharp();
    td::DetailPicture sharp, sharpRaw; SharpKey sharpKey, wantKey; bool haveSharp = false;     // (sharpRaw: before softenSharp - 3.38.0, so a strip can join it)
    int staleC0 = 0, staleC1 = 0;                // 3.38.0: the sharp picture's columns still to make (the quick picture shows there meanwhile)
    std::shared_ptr<std::atomic<bool>> sharpCancel;
    struct SharpTimer : juce::Timer { View* v = nullptr; void timerCallback() override { stopTimer(); if (v != nullptr) v->startSharp(); } } sharpTimer;

    enum class Mode { none, box, edge, keys, ruler, rulerPan, brush } mode = Mode::none;
    juce::Point<int> downPos, lastStroke; double anchorT = 0, anchorM = 0, panM0 = 0, panM1 = 0, panT0 = 0, panT1 = 0; bool moved = false;
    /** 3.43.0: on the playhead's white triangle in the ruler (it drags the playhead; the rest of the ruler drags the view along). */
    bool onCueHandle (int x) const { return ed.cueT >= vt0 && ed.cueT <= vt1 && std::abs (x - tX (ed.cueT)) <= 7; }
    /** 3.43.0: zoomed in, so there is somewhere to move along to. */
    bool canPanTime() const { return vt1 - vt0 < juce::jmax (0.1, ed.dur) - 1.0e-6; }
    /** The box's edge handles: which edge(s) of the note box the mouse is on (bit 1 left, 2 right, 4 top, 8 bottom), or 0. */
    int edgeAt (juce::Point<int> p) const;
    int edgeDrag = 0;                             // the edge(s) being dragged
};

void ReHarmoniserEditor::View::rebuildImage (juce::Rectangle<int> pl)
{
    dirty = false;
    const int W = pl.getWidth(), H = pl.getHeight();
    if (ed.mix == nullptr || W < 2 || H < 2) { image = juce::Image(); return; }
    const auto& mx = *ed.mix;
    image = juce::Image (juce::Image::RGB, W, H, false);
    juce::Image::BitmapData bd (image, juce::Image::BitmapData::writeOnly);
    const float add = (float) (gainDb / 70.0 * 255.0);
    // 3.37.0: the sharp picture of exactly this view, when it is ready (on the same scale as the quick one: 0..255 over the 70 dB below its top)
    const auto key = keyNow (pl);
    if (haveSharp && ! (sharpKey == key) && sameButTime (sharpKey, key)) carrySharp (key);      // 3.38.0: moved along - the shared columns go with it
    const bool useSharp = haveSharp && sharpKey == key && sharp.valid() && sharp.w == W && sharp.h == H;
    const bool complete = useSharp && staleC1 <= staleC0;
    if (useSharp)
    {
        const float lo = (float) (ed.refDb - 70.0);
        for (int y = 0; y < H; ++y)
        {
            const float* row = sharp.db.data() + (size_t) y * (size_t) W;
            for (int x = 0; x < W; ++x)
            {
                if (x >= staleC0 && x < staleC1) continue;                         // (still to make: the quick picture, below)
                const float v = (row[x] + kSharpLift - lo) / 70.0f * 255.0f;
                bd.setPixelColour (x, y, lut[(size_t) juce::jlimit (0, 255, (int) ((juce::jlimit (0.0f, 255.0f, v) - 128.0f) * (float) contrast + 128.0f + add))]);
            }
        }
        if (complete) return;
    }
    if (! complete && ! (wantKey == key)) { wantKey = key; sharpTimer.startTimer (180); }        // (asked for once the view has stopped moving)
    std::vector<int> b0 ((size_t) H); std::vector<float> fr ((size_t) H);
    for (int y = 0; y < H; ++y)
    {
        const double m = vm0 + (double) (H - 1 - y) / (double) (H - 1) * (vm1 - vm0);
        const double bp = midiHz (m, ed.a4) / mx.df;
        if (bp < 0.0 || bp >= (double) mx.nb - 1.0) { b0[(size_t) y] = -1; continue; }
        b0[(size_t) y] = (int) bp; fr[(size_t) y] = (float) (bp - std::floor (bp));
    }
    for (int x = 0; x < W; ++x)
    {
        if (useSharp && ! (x >= staleC0 && x < staleC1)) continue;                 // (3.38.0: the sharp picture is there)
        const double t = vt0 + ((double) x + 0.5) / (double) W * (vt1 - vt0);
        const size_t f = (size_t) juce::jlimit (0, (int) mx.nf - 1, (int) (t / mx.hopSec));
        const uint8_t* col = mx.v.data() + f * mx.nb;
        for (int y = 0; y < H; ++y)
        {
            const int b = b0[(size_t) y];
            float v = 0.0f;
            if (b >= 0) v = (float) col[b] * (1.0f - fr[(size_t) y]) + (float) col[b + 1] * fr[(size_t) y];
            bd.setPixelColour (x, y, lut[(size_t) juce::jlimit (0, 255, (int) ((v - 128.0f) * (float) contrast + 128.0f + add))]);
        }
    }
}

/** 3.37.0: the sharp picture softened a little (its energy spread over a pixel or two, more up and down than across). It is made one pixel per point,
    and with 15 to 25 rows to a semitone here its lines would be one row thin - too faint to read at a glance (the ReTouch window's pitch scale has a
    few rows to a semitone). Low down the analysis points are several rows apart, and an attack would show as a row of beads: there it is spread over
    a part of that gap ('binHz' apart, the picture's pitch scale even semitones from fLo to fHi). The pitch still shows to a few cents. */
static void softenSharp (td::DetailPicture& p, double binHz, double sigmaY, double sigmaX)
{
    const int W = p.w, H = p.h;
    std::vector<float> a ((size_t) W * (size_t) H), b (a.size());
    for (size_t i = 0; i < a.size(); ++i) a[i] = p.db[i] <= -199.0f ? 0.0f : std::pow (10.0f, p.db[i] / 10.0f);
    auto kernel = [] (double sigma)                                              // (a Gaussian, summing to 1)
    {
        const int r = juce::jmax (1, (int) std::ceil (3.0 * sigma));
        std::vector<float> k ((size_t) (2 * r + 1)); float sum = 0.0f;
        for (int i = -r; i <= r; ++i) { k[(size_t) (i + r)] = (float) std::exp (-0.5 * i * i / (sigma * sigma)); sum += k[(size_t) (i + r)]; }
        for (auto& v : k) v /= sum;
        return k;
    };
    const double lnSpan = std::log (juce::jmax (1.0001, p.axis.fHi / p.axis.fLo));
    for (int y = 0; y < H; ++y)                                                  // up and down: each row its own spread
    {
        const double hz = p.axis.fLo * std::exp ((1.0 - (double) y / (double) juce::jmax (1, H - 1)) * lnSpan);
        const double rowsPerBin = binHz * (double) (H - 1) / (hz * lnSpan);
        const auto ky = kernel (juce::jlimit (sigmaY, 3.5, 0.4 * rowsPerBin));
        const int ry = (int) ky.size() / 2;
        for (int x = 0; x < W; ++x)
        {
            float v = 0.0f;
            for (int i = -ry; i <= ry; ++i) { const int yy = juce::jlimit (0, H - 1, y + i); v += ky[(size_t) (i + ry)] * a[(size_t) yy * (size_t) W + (size_t) x]; }
            b[(size_t) y * (size_t) W + (size_t) x] = v;
        }
    }
    const auto kx = kernel (sigmaX); const int rx = (int) kx.size() / 2;
    for (int y = 0; y < H; ++y)                                                  // across
    {
        const float* row = b.data() + (size_t) y * (size_t) W;
        for (int x = 0; x < W; ++x)
        {
            float v = 0.0f;
            for (int i = -rx; i <= rx; ++i) v += kx[(size_t) (i + rx)] * row[juce::jlimit (0, W - 1, x + i)];
            p.db[(size_t) y * (size_t) W + (size_t) x] = v > 1.0e-20f ? 10.0f * std::log10 (v) : -200.0f;
        }
    }
}

/** 3.38.0: the view moved along (the same span): the picture's columns it shares with the new view move with it (exactly as they would be made again -
    td::picture::firstColumn), and only the strip it uncovers is made (startSharp). */
void ReHarmoniserEditor::View::carrySharp (const SharpKey& key)
{
    const int W = sharp.w, H = sharp.h;
    const juce::int64 k = td::picture::firstColumn (key.t0, key.t1, W) - td::picture::firstColumn (sharpKey.t0, sharpKey.t1, W);
    if (k <= -W || k >= W || ! sharpRaw.valid()) { haveSharp = false; return; }       // (nothing shared: made again)
    if (k != 0)
    {
        const int n = W - (int) std::abs (k);
        for (auto* p : { &sharp, &sharpRaw })
            for (int r = 0; r < H; ++r)
            {
                float* row = p->db.data() + (size_t) r * (size_t) W;
                if (k > 0) std::copy (row + k, row + W, row); else std::copy_backward (row, row + n, row + W);
            }
        if (staleC1 > staleC0) { staleC0 = juce::jlimit (0, W, staleC0 - (int) k); staleC1 = juce::jlimit (0, W, staleC1 - (int) k); }
        const int a = k > 0 ? n : 0, b = k > 0 ? W : (int) -k;
        if (staleC1 <= staleC0) { staleC0 = a; staleC1 = b; } else { staleC0 = juce::jmin (staleC0, a); staleC1 = juce::jmax (staleC1, b); }
    }
    sharp.t0 = sharpRaw.t0 = key.t0; sharp.t1 = sharpRaw.t1 = key.t1;
    sharpKey = key;
}

void ReHarmoniserEditor::View::startSharp()
{
    auto sp = ed.spec;
    const auto key = wantKey;
    if (sp == nullptr || sp->low.empty() || sp->sr2 < 8000 || key.w < 2 || key.h < 2 || key.src != sp.get()) return;
    // 3.38.0: only the strip a move uncovered, when the rest of the picture is this view's: it joins the picture before (made without the softening)
    const bool part = haveSharp && sharpKey == key && sharpRaw.valid() && staleC1 > staleC0;
    auto base = part ? std::make_shared<td::DetailPicture> (sharpRaw) : nullptr;
    td::picture::RenderPart rp; if (part) { rp.c0 = staleC0; rp.c1 = staleC1; }
    if (sharpCancel != nullptr) sharpCancel->store (true);
    auto cancel = std::make_shared<std::atomic<bool>> (false); sharpCancel = cancel;
    td::PictureAxis ax; ax.fLo = midiHz (key.m0, key.a4); ax.fHi = midiHz (key.m1, key.a4); ax.warp = 1.0; ax.mel = false;   // (even semitones, as this picture is)
    td::PictureOptions opt; opt.sumTracks = true;
    opt.detail = key.detail == 0 ? 0.0 : (key.detail == 2 ? 1.0 : 0.5);              // the Detail box: Pitch = a longer window, Time = a shorter one
    for (double g : key.gains) opt.trackGain.push_back ((float) g);
    juce::Component::SafePointer<View> self (this);
    std::thread ([sp, key, ax, opt, cancel, self, base, rp]
    {
        try                                                                      // (nothing may escape a thread: out of memory leaves the quick picture)
        {
            auto raw = std::make_shared<td::DetailPicture> (td::picture::render (sp->low, (double) sp->sr2, key.t0, key.t1, key.w, key.h, ax, opt, [cancel] { return cancel->load(); }, {}, rp));
            if (cancel->load() || ! raw->valid()) return;
            if (base != nullptr)                                                 // (the strip into the picture there was)
            {
                const int c0 = raw->c0, c1 = raw->c1 < 0 ? raw->w : raw->c1;
                for (int r = 0; r < raw->h; ++r)
                    std::copy (raw->db.begin() + (std::ptrdiff_t) ((size_t) r * (size_t) raw->w + (size_t) c0), raw->db.begin() + (std::ptrdiff_t) ((size_t) r * (size_t) raw->w + (size_t) c1),
                               base->db.begin() + (std::ptrdiff_t) ((size_t) r * (size_t) raw->w + (size_t) c0));
                raw = base; raw->c0 = 0; raw->c1 = -1;
            }
            auto pic = std::make_shared<td::DetailPicture> (*raw);
            const double binHz = (double) sp->sr2 / (double) td::picture::fftSize (td::picture::windowSigma ((double) sp->sr2, key.t1 - key.t0, key.w, opt));
            softenSharp (*pic, binHz, kSharpSoftenY, kSharpSoftenX);
            if (cancel->load()) return;
            juce::MessageManager::callAsync ([self, pic, raw, key]
            {
                if (self == nullptr || ! (self->wantKey == key)) return;                // (the view has moved on since)
                self->sharp = std::move (*pic); self->sharpRaw = std::move (*raw); self->sharpKey = key; self->haveSharp = true;
                self->staleC0 = self->staleC1 = 0; self->dirty = true; self->repaint();
            });
        }
        catch (...) {}
    }).detach();
}

void ReHarmoniserEditor::View::paint (juce::Graphics& g)
{
    g.fillAll (cBg);
    auto pl = plot();
    if (ed.mix == nullptr)
    {
        g.setColour (cAmber); g.setFont (lcdFont (15.0f));
        g.drawText (ed.analysing ? "Analysing the audio..." : "No audio loaded", pl, juce::Justification::centred);
    }
    else
    {
        if (dirty || image.getWidth() != pl.getWidth() || image.getHeight() != pl.getHeight()) rebuildImage (pl);
        if (image.isValid()) { juce::Graphics::ScopedSaveState ssv (g); g.setOpacity ((float) opacity); g.drawImageAt (image, pl.getX(), pl.getY()); }
        if (ed.host.heardGain)
        {   // 3.41.0, an OUT / IN stream: what of this take is heard - a green layer as strong as the take's own fade at each moment (one column per
            // pixel; neighbouring columns of the same strength are filled together)
            constexpr float kStrongest = 0.24f;
            constexpr int kSteps = 48;
            const auto green = juce::Colour (0xff2fd36a);
            int runStart = pl.getX(), runLevel = -1;
            auto fillRun = [&] (int x1) { if (runLevel > 0 && x1 > runStart) { g.setColour (green.withAlpha (kStrongest * (float) runLevel / (float) kSteps)); g.fillRect (runStart, pl.getY(), x1 - runStart, pl.getHeight()); } };
            for (int x = pl.getX(); x < pl.getRight(); ++x)
            {
                const double t = vt0 + ((double) (x - pl.getX()) + 0.5) / juce::jmax (1, pl.getWidth()) * (vt1 - vt0);
                const int level = (int) std::lround (juce::jlimit (0.0f, 1.0f, ed.host.heardGain (t)) * (float) kSteps);
                if (level != runLevel) { fillRun (x); runStart = x; runLevel = level; }
            }
            fillRun (pl.getRight());
        }
    }
    {
        juce::Graphics::ScopedSaveState ss (g);
        g.reduceClipRegion (pl);
        // the piano-note lines
        for (int m = (int) std::ceil (vm0); m <= (int) std::floor (vm1); ++m)
        {
            const int y = mY ((double) m);
            const float a = (float) juce::jmin (0.9, lineOp * (m % 12 == 0 ? 2.2 : 1.0));
            if (m == 69) g.setColour (cAmber.withAlpha ((float) juce::jmin (0.9, lineOp * 2.5 + 0.1))); else g.setColour (juce::Colours::white.withAlpha (a));
            g.drawHorizontalLine (y, (float) pl.getX(), (float) pl.getRight());
        }
        // applied corrections: a thin green frame round each
        for (auto& e : ed.edits)
        {
            if (! e.enabled) continue;
            const int x0 = tX (e.t0), x1 = tX (e.t1), y0 = mY (hzM (e.fHi)), y1 = mY (hzM (e.fLo));
            g.setColour (cGreen.withAlpha (0.8f)); g.drawRect (juce::Rectangle<int> (x0, y0, juce::jmax (2, x1 - x0), juce::jmax (2, y1 - y0)), 1);
        }
        // the measured line (white) and the planned line (green) of the note being worked on, with the first overtones fainter
        if (ed.cand.has && ! ed.cand.ts.empty())
        {
            const auto& c = ed.cand;
            for (int h = 1; h <= 4; ++h)
            {
                juce::Path meas, plan; bool first = true;
                for (size_t i = 0; i < c.ts.size(); ++i)
                {
                    const float x = (float) tX (c.ts[i]);
                    const float y1 = (float) mY (hzM (c.f0[i] * h)), y2 = (float) mY (hzM (c.f0[i] * std::pow (2.0, c.plan.off[i] / 1200.0) * h));
                    if (first) { meas.startNewSubPath (x, y1); plan.startNewSubPath (x, y2); first = false; } else { meas.lineTo (x, y1); plan.lineTo (x, y2); }
                }
                g.setColour (juce::Colours::white.withAlpha (h == 1 ? 0.95f : 0.35f)); g.strokePath (meas, juce::PathStrokeType (h == 1 ? 1.6f : 1.0f));
                g.setColour (cGreen.withAlpha (h == 1 ? 0.95f : 0.4f)); g.strokePath (plan, juce::PathStrokeType (h == 1 ? 1.6f : 1.0f));
            }
        }
        // the box being drawn / the note box
        if (hasSel)
        {
            const int x0 = tX (juce::jmin (sT0, sT1)), x1 = tX (juce::jmax (sT0, sT1)), y0 = mY (juce::jmax (sM0, sM1)), y1 = mY (juce::jmin (sM0, sM1));
            const juce::Rectangle<int> r (x0, y0, juce::jmax (2, x1 - x0), juce::jmax (2, y1 - y0));
            g.setColour (cAmber.withAlpha (0.12f)); g.fillRect (r);
            g.setColour (cAmber); g.drawRect (r, 1);
            if (ed.cand.has && mode != Mode::box)                 // the handles: drag a side to make the box longer / shorter (or taller), a corner for both
            {
                const int hw = 5;
                g.setColour (cAmber.withAlpha (0.9f));
                g.fillRect (r.getX() - hw / 2, r.getCentreY() - 7, hw, 14); g.fillRect (r.getRight() - hw / 2 - 1, r.getCentreY() - 7, hw, 14);
                g.fillRect (r.getCentreX() - 7, r.getY() - hw / 2, 14, hw); g.fillRect (r.getCentreX() - 7, r.getBottom() - hw / 2 - 1, 14, hw);
                g.setColour (juce::Colours::black.withAlpha (0.6f));
                g.drawRect (r.getX() - hw / 2, r.getCentreY() - 7, hw, 14, 1); g.drawRect (r.getRight() - hw / 2 - 1, r.getCentreY() - 7, hw, 14, 1);
                g.drawRect (r.getCentreX() - 7, r.getY() - hw / 2, 14, hw, 1); g.drawRect (r.getCentreX() - 7, r.getBottom() - hw / 2 - 1, 14, hw, 1);
            }
        }
        // the voices found on the note
        if (ed.vcand.has)
        {
            const auto& vs = ed.vcand.vs;
            {   // 3.87.0: where the ticked voices are going - a dashed line along the note (the picture's own note lines are counted from the reference A4, which may not be it)
                const double at = voiceTargetCents (vs, ed.voiceTargetNow());
                const float ty = (float) mY (hzM (vs.fT * std::pow (2.0, at / 1200.0) * ed.partial)), xa = (float) tX (vs.t0), xb = (float) tX (vs.t1);
                juce::Path line, dashed; line.startNewSubPath (xa, ty); line.lineTo (xb, ty);
                const float dl[] = { 6.0f, 4.0f }; juce::PathStrokeType (1.4f).createDashedStroke (dashed, line, dl, 2);
                g.setColour (juce::Colours::white.withAlpha (0.9f)); g.fillPath (dashed);
                const juce::Rectangle<int> r ((int) xa - 50, (int) ty - 8, 46, 16);
                g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRect (r);
                g.setColour (juce::Colours::white); g.setFont (uiFont (12.0f, true)); g.drawText ("target", r, juce::Justification::centred, false);
            }
            struct Tag { float x, y; juce::String text; juce::Colour col; }; std::vector<Tag> tags;
            for (size_t j = 0; j < vs.C.size(); ++j)
            {
                juce::Path pth; bool first = true; float ex = 0, ey = 0;
                for (size_t k = 0; k < vs.ts.size() && k < vs.C[j].size(); ++k)
                {
                    ex = (float) tX (vs.ts[k]); ey = (float) mY (hzM (vs.fT * std::pow (2.0, vs.C[j][k] / 1200.0) * ed.partial));
                    if (first) { pth.startNewSubPath (ex, ey); first = false; } else pth.lineTo (ex, ey);
                }
                g.setColour (juce::Colour (kVoiceCols[j % 8])); g.strokePath (pth, juce::PathStrokeType (j < vs.strength.size() && vs.strength[j] > 0.8 ? 3.0f : 2.0f));
                if (! first && j < ed.voiceRows.size()) tags.push_back ({ ex, ey, ed.voiceRows[j]->name + "  " + ed.voiceRows[j]->text, juce::Colour (kVoiceCols[j % 8]) });
            }
            // 3.87.0: each line's name and cents at its end. Voices a few cents apart are a few pixels apart, so the tags are spread out (in order) to stay readable
            std::stable_sort (tags.begin(), tags.end(), [] (const Tag& a, const Tag& b) { return a.y < b.y; });
            if (tags.size() > 1)
            {
                const float gap = 16.0f; float before = 0.0f, after = 0.0f;
                for (auto& t : tags) before += t.y;
                for (size_t i = 1; i < tags.size(); ++i) if (tags[i].y - tags[i - 1].y < gap) tags[i].y = tags[i - 1].y + gap;
                for (auto& t : tags) after += t.y;
                for (auto& t : tags) t.y += (before - after) / (float) tags.size();         // (pushed apart round where they were, not all downwards)
            }
            g.setFont (uiFont (12.0f, true));
            for (auto& t : tags)
            {
                const int tw = juce::jmin (220, juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), t.text) + 8);
                const juce::Rectangle<int> r ((int) t.x + 6, (int) t.y - 8, tw, 16);
                g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRect (r);
                g.setColour (t.col); g.drawText (t.text, r.reduced (4, 0), juce::Justification::centredLeft, true);
            }
        }
        // erase strokes: the pending one, and (faint) the ones already applied
        {
            auto drawStroke = [&] (const Brush& b, float alpha)
            {
                const double ppm = (double) pl.getHeight() / juce::jmax (1.0, vm1 - vm0), pps = (double) pl.getWidth() / juce::jmax (1.0e-6, vt1 - vt0);
                const float rx = (float) (b.rt * pps), ry = (float) (b.rc / 100.0 * ppm);
                juce::Path line; bool first = true; juce::Point<float> last (-1000.0f, -1000.0f);
                g.setColour (cRed.withAlpha (alpha * 0.35f));
                for (auto& pt : b.pts)
                {
                    const float x = (float) tX (pt.first), y = (float) mY (hzM (pt.second));
                    if (first) { line.startNewSubPath (x, y); first = false; } else line.lineTo (x, y);
                    if (std::abs (x - last.x) + std::abs (y - last.y) > juce::jmax (4.0f, ry * 0.5f)) { g.fillEllipse (x - rx, y - ry, 2.0f * rx, 2.0f * ry); last = { x, y }; }
                }
                g.setColour (cRed.withAlpha (alpha)); g.strokePath (line, juce::PathStrokeType (1.6f));
            };
            for (auto& e : ed.edits) if (e.isBrush && e.enabled) drawStroke (e.brush, 0.35f);
            if (ed.bcand.has || ! ed.bcand.b.pts.empty()) drawStroke (ed.bcand.b, 0.95f);
        }
        // loop markers, the cue and the playhead
        if (ed.loopIn >= 0 && ed.loopOut > ed.loopIn)
        {
            g.setColour (cGreen.withAlpha (0.12f)); g.fillRect (juce::Rectangle<int> (tX (ed.loopIn), pl.getY(), tX (ed.loopOut) - tX (ed.loopIn), pl.getHeight()));
        }
        auto mark = [&] (double t, juce::Colour c) { if (t >= vt0 && t <= vt1) { g.setColour (c); g.drawVerticalLine (tX (t), (float) pl.getY(), (float) pl.getBottom()); } };
        if (ed.loopIn >= 0) mark (ed.loopIn, cGreen);
        if (ed.loopOut >= 0) mark (ed.loopOut, cGreen);
        mark (ed.cueT, juce::Colours::white);
        if (ed.cueT >= vt0 && ed.cueT <= vt1) { g.setColour (juce::Colours::white.withAlpha (0.5f)); g.drawVerticalLine (tX (ed.cueT) + 1, (float) pl.getY(), (float) pl.getBottom()); }
        if (ed.playT >= 0) mark (ed.playT, cRed);
    }
    // the ruler
    g.setColour (cDark); g.fillRect (0, 0, getWidth(), kRuler);
    if (ed.cueT >= vt0 && ed.cueT <= vt1)                       // the playhead's handle: grab it (or click anywhere on the picture) to start playing from there
    {
        const float x = (float) tX (ed.cueT); juce::Path tri; tri.addTriangle (x - 6.0f, 1.0f, x + 7.0f, 1.0f, x + 0.5f, (float) kRuler - 2.0f);
        g.setColour (juce::Colours::white); g.fillPath (tri);
    }
    {
        const double span = vt1 - vt0; const double steps[] = { 0.05, 0.1, 0.2, 0.5, 1, 2, 5, 10, 15, 30, 60, 120, 300 };
        double st = steps[12]; for (double s : steps) if (s / span * pl.getWidth() >= 70.0) { st = s; break; }
        g.setFont (lcdFont (11.0f));
        for (double t = std::ceil (vt0 / st) * st; t <= vt1; t += st)
        {
            const int x = tX (t); g.setColour (cLine); g.drawVerticalLine (x, (float) kRuler - 6, (float) kRuler);
            g.setColour (cAmber); g.drawText (fmtTime (t), x + 3, 0, 80, kRuler, juce::Justification::centredLeft, false);
        }
    }
    // the keys
    g.setColour (cDark); g.fillRect (0, kRuler, kKeys, getHeight() - kRuler);
    {
        juce::Graphics::ScopedSaveState ss (g); g.reduceClipRegion (juce::Rectangle<int> (0, kRuler, kKeys, getHeight() - kRuler));
        for (int m = (int) std::floor (vm0) - 1; m <= (int) std::ceil (vm1) + 1; ++m)
        {
            const int yt = mY ((double) m + 0.5), yb = mY ((double) m - 0.5);
            const juce::Rectangle<int> r (0, yt, isBlackKey (m) ? kKeys - 18 : kKeys - 2, juce::jmax (1, yb - yt));
            g.setColour (isBlackKey (m) ? cKeyB : cKeyW); g.fillRect (r.reduced (0, 0));
            g.setColour (cLine); g.drawHorizontalLine (yb, 0.0f, (float) kKeys);
            if (! isBlackKey (m) && r.getHeight() >= 11)
            {
                g.setColour (juce::Colour (0xff3a3326)); g.setFont (lcdFont (10.0f));
                if (m % 12 == 0 || r.getHeight() >= 16) g.drawText (kNames[((m % 12) + 12) % 12] + juce::String (m / 12 - 1), r.withTrimmedLeft (2), juce::Justification::centredLeft, false);
            }
        }
    }
}

void ReHarmoniserEditor::View::mouseDown (const juce::MouseEvent& e)
{
    downPos = e.getPosition(); moved = false; ed.grabKeyboardFocus();
    if (e.x < kKeys && e.y >= kRuler) { mode = Mode::keys; panM0 = vm0; panM1 = vm1; anchorM = yM (e.y); return; }
    if (e.y < kRuler)
    {   // 3.43.0: zoomed in, the ruler is a handle on the view: drag it to move along (the picture follows the mouse); a click without moving puts the
        // playhead there (on the mouse-up). The playhead's own triangle still drags the playhead, and so does the whole ruler when everything is in view.
        if (canPanTime() && ! onCueHandle (e.x)) { mode = Mode::rulerPan; panT0 = vt0; panT1 = vt1; setMouseCursor (juce::MouseCursor::DraggingHandCursor); return; }
        mode = Mode::ruler; ed.cueT = juce::jlimit (0.0, ed.dur, xT (e.x)); repaint(); return;
    }
    if (ed.brushMode() && ed.mix != nullptr)
    {
        mode = Mode::brush; ed.strokeBegin(); lastStroke = e.getPosition();
        ed.strokePoint (juce::jlimit (0.0, ed.dur, xT (e.x)), midiHz (yM (e.y), ed.a4));
        return;
    }
    if (hasSel && ed.cand.has && ! ed.brushMode())
        if (const int edge = edgeAt (e.getPosition()); edge != 0)
        {   // a side (or corner) of the box: drag it to lengthen / shorten the selection without drawing it again
            mode = Mode::edge; edgeDrag = edge;
            if (sT0 > sT1) std::swap (sT0, sT1);
            if (sM0 > sM1) std::swap (sM0, sM1);
            return;
        }
    mode = Mode::box; anchorT = xT (e.x); anchorM = yM (e.y);
}

int ReHarmoniserEditor::View::edgeAt (juce::Point<int> p) const
{
    if (! hasSel) return 0;
    const int x0 = tX (juce::jmin (sT0, sT1)), x1 = tX (juce::jmax (sT0, sT1)), y0 = mY (juce::jmax (sM0, sM1)), y1 = mY (juce::jmin (sM0, sM1));
    const int grab = 6;
    const bool inY = p.y >= y0 - grab && p.y <= y1 + grab, inX = p.x >= x0 - grab && p.x <= x1 + grab;
    int edge = 0;
    if (inY && std::abs (p.x - x0) <= grab) edge |= 1;
    if (inY && std::abs (p.x - x1) <= grab) edge |= 2;
    if (inX && std::abs (p.y - y0) <= grab) edge |= 4;
    if (inX && std::abs (p.y - y1) <= grab) edge |= 8;
    if ((edge & 3) == 3) edge &= ~(x1 - p.x < p.x - x0 ? 1 : 2);     // a very narrow box: the nearer side
    if ((edge & 12) == 12) edge &= ~(y1 - p.y < p.y - y0 ? 4 : 8);
    return edge;
}

void ReHarmoniserEditor::View::mouseDrag (const juce::MouseEvent& e)
{
    if (e.getDistanceFromDragStart() > 3) moved = true;
    if (mode == Mode::keys)
    {
        const double dm = (double) (e.y - downPos.y) / juce::jmax (1, plot().getHeight()) * (panM1 - panM0);
        vm0 = panM0 + dm; vm1 = panM1 + dm; clampView();
    }
    else if (mode == Mode::ruler) { ed.cueT = juce::jlimit (0.0, ed.dur, xT (e.x)); repaint(); }
    else if (mode == Mode::rulerPan && moved)
    {   // the picture follows the mouse: drag right to go back in time, left to go on (as the keys move the pitch)
        const double dt = (double) (e.x - downPos.x) / juce::jmax (1, plot().getWidth()) * (panT1 - panT0);
        vt0 = panT0 - dt; vt1 = panT1 - dt; clampView();
    }
    else if (mode == Mode::brush)
    {
        if (e.getPosition().getDistanceFrom (lastStroke) >= 3) { lastStroke = e.getPosition(); ed.strokePoint (juce::jlimit (0.0, ed.dur, xT (e.x)), midiHz (yM (e.y), ed.a4)); }
    }
    else if (mode == Mode::box && moved)
    {
        hasSel = true; sT0 = anchorT; sT1 = juce::jlimit (0.0, ed.dur, xT (e.x)); sM0 = anchorM; sM1 = yM (e.y); repaint();
    }
    else if (mode == Mode::edge && moved)
    {
        const double t = juce::jlimit (0.0, ed.dur, xT (e.x)), mm = yM (e.y);
        if (edgeDrag & 1) sT0 = juce::jmin (t, sT1 - 0.15);
        if (edgeDrag & 2) sT1 = juce::jmax (t, sT0 + 0.15);
        if (edgeDrag & 4) sM1 = juce::jmax (mm, sM0 + 0.2);
        if (edgeDrag & 8) sM0 = juce::jmin (mm, sM1 - 0.2);
        repaint();
    }
}

void ReHarmoniserEditor::View::mouseMove (const juce::MouseEvent& e)
{
    if (mode != Mode::none) return;
    if (e.y < kRuler)                                             // 3.43.0: the ruler: a hand where it moves the view along, arrows on the playhead's triangle
    {
        setMouseCursor (onCueHandle (e.x) ? juce::MouseCursor::LeftRightResizeCursor : canPanTime() ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        return;
    }
    int cur = 0;
    if (hasSel && ed.cand.has && ! ed.brushMode()) cur = edgeAt (e.getPosition());
    setMouseCursor (cur == 0 ? (e.x < kKeys && e.y >= kRuler ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor)
                    : (cur & 3) && (cur & 12) ? juce::MouseCursor::CrosshairCursor : (cur & 3) ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::UpDownResizeCursor);
}

void ReHarmoniserEditor::View::mouseUp (const juce::MouseEvent& e)
{
    if (mode == Mode::keys && ! moved)
    {
        const int m = (int) std::lround (anchorM);
        if (ed.host.playTone) ed.host.playTone (midiHz (m, ed.a4), ed.keyRow.s.getValue());
    }
    else if (mode == Mode::brush) ed.strokeEnd();
    else if (mode == Mode::rulerPan && ! moved) { ed.cueT = juce::jlimit (0.0, ed.dur, xT (e.x)); repaint(); }                  // 3.43.0: a click on the ruler (no drag) puts the playhead there
    else if (mode == Mode::box && ! moved && e.x >= kKeys) { ed.cueT = juce::jlimit (0.0, ed.dur, xT (e.x)); repaint(); }       // a click puts the playhead there
    else if ((mode == Mode::box || mode == Mode::edge) && moved && hasSel)
    {
        ed.selectBox (juce::jmin (sT0, sT1), juce::jmax (sT0, sT1), midiHz (juce::jmin (sM0, sM1), ed.a4), midiHz (juce::jmax (sM0, sM1), ed.a4));
    }
    const bool wasPan = mode == Mode::rulerPan;
    mode = Mode::none; edgeDrag = 0;
    if (wasPan) mouseMove (e);                                     // (the hand again, or the arrows if it was let go over the playhead's triangle)
}

void ReHarmoniserEditor::View::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.y < kRuler) fitAll(); else if (e.x >= kKeys) { ed.deselect(); ed.cueT = juce::jlimit (0.0, ed.dur, xT (e.x)); repaint(); }
}

void ReHarmoniserEditor::View::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const double d = w.deltaY != 0 ? w.deltaY : w.deltaX;
    if (e.mods.isCtrlDown()) zoomPitch (d > 0 ? 0.8 : 1.25, yM (e.y));
    else if (e.mods.isShiftDown() || w.deltaX != 0) { const double span = vt1 - vt0; vt0 -= d * span * 0.5; vt1 = vt0 + span; clampView(); }
    else zoomTime (d > 0 ? 0.8 : 1.25, xT (e.x));
}

// ================================================================================================== Corrected Notes list
class ReHarmoniserEditor::EditsList : public juce::Component
{
public:
    explicit EditsList (ReHarmoniserEditor& o) : ed (o) {}
    void rebuild()
    {
        rows.clear(); removeAllChildren();
        for (auto& e : ed.edits)
        {
            auto r = std::make_unique<RowC>(); const int id = e.id;
            r->on.setToggleState (e.enabled, juce::dontSendNotification); r->on.setColour (juce::ToggleButton::textColourId, cText); r->on.setColour (juce::ToggleButton::tickColourId, cAmber);
            r->on.setButtonText ({}); r->on.setTooltip ("Switch this correction off and on to compare");
            r->on.onClick = [this, id, p = &r->on]
            {
                for (auto& x : ed.edits) if (x.id == id) x.enabled = p->getToggleState();
                ed.undone.clear(); ed.renderAndSet (false); ed.updateButtons(); ed.view->repaint();
            };
            r->txt.setText (e.label, juce::dontSendNotification); styleLabel (r->txt, cText, 12.0f); r->txt.setInterceptsMouseClicks (false, false);
            r->edit.setButtonText ("Edit"); r->rem.setButtonText ("X"); styleButton (r->edit); styleButton (r->rem);
            r->edit.setTooltip ("Takes it back out of Corrected Notes so you can change it, then Apply correction again");
            r->rem.setTooltip ("Removes this correction");
            r->edit.onClick = [this, id]
            {
                for (size_t i = 0; i < ed.edits.size(); ++i) if (ed.edits[i].id == id)
                { auto copy = ed.edits[i]; ed.edits.erase (ed.edits.begin() + (long) i); if (copy.isVoices) ed.loadVoicesAsPending (copy); else if (copy.isBrush) ed.loadBrushAsPending (copy); else ed.loadAsPending (copy); return; }
            };
            r->rem.onClick = [this, id]
            {
                for (size_t i = 0; i < ed.edits.size(); ++i) if (ed.edits[i].id == id) { ed.edits.erase (ed.edits.begin() + (long) i); break; }
                ed.undone.clear(); ed.rebuildEditsList(); ed.renderAndSet (false); ed.updateButtons(); ed.view->repaint();
            };
            addAndMakeVisible (r->on); addAndMakeVisible (r->txt); addAndMakeVisible (r->edit); addAndMakeVisible (r->rem);
            rows.push_back (std::move (r));
        }
        setSize (getWidth(), juce::jmax (30, (int) rows.size() * 30 + 4));
        resized();
    }
    void resized() override
    {
        for (size_t i = 0; i < rows.size(); ++i)
        {
            auto b = juce::Rectangle<int> (0, (int) i * 30 + 2, getWidth(), 28);
            rows[i]->on.setBounds (b.removeFromLeft (26)); rows[i]->rem.setBounds (b.removeFromRight (28).reduced (0, 2)); b.removeFromRight (4);
            rows[i]->edit.setBounds (b.removeFromRight (42).reduced (0, 2)); rows[i]->txt.setBounds (b);
        }
    }
    void paint (juce::Graphics& g) override
    {
        if (rows.empty()) { g.setColour (cText); g.setFont (uiFont (12.0f)); g.drawText ("None yet.", getLocalBounds().reduced (4, 2), juce::Justification::topLeft); }
    }
private:
    struct RowC { juce::ToggleButton on; juce::Label txt; juce::TextButton edit, rem; };
    ReHarmoniserEditor& ed; std::vector<std::unique_ptr<RowC>> rows;
};

std::shared_ptr<ReHarmoniserEditor::Mix> ReHarmoniserEditor::makeMix (const Spectrogram& sp)
{
    auto m = std::make_shared<Mix>(); m->nf = sp.nf; m->nb = sp.nb; m->df = sp.df; m->hopSec = (double) sp.hop / sp.sr2; m->v.resize (sp.nf * sp.nb);
    const double range = 70.0; std::vector<float> d;
    for (size_t f = 0; f < sp.nf; ++f)
    {
        sp.combineFrame (f, d);
        for (size_t b = 0; b < sp.nb; ++b) m->v[f * sp.nb + b] = (uint8_t) juce::jlimit (0.0, 255.0, ((double) d[b] - (sp.ref - range)) / range * 255.0);
    }
    return m;
}

/** The choir's pitch through the whole recording (cents from A=440), shown over the picture. */
class ReHarmoniserEditor::ChartPanel : public juce::Component
{
public:
    std::vector<RefSeriesPoint> series; double durSec = 1.0, curA4 = 440.0, wholeA4 = 440.0; std::function<void()> onClose;
    juce::TextButton closeBtn { "Close" };
    ChartPanel() { styleButton (closeBtn); closeBtn.onClick = [this] { if (onClose) onClose(); }; addAndMakeVisible (closeBtn); }
    void resized() override { closeBtn.setBounds (getWidth() - 76, 6, 66, 24); }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (cDark); g.setColour (cLight.withAlpha (0.3f)); g.drawRect (getLocalBounds(), 1);
        g.setColour (cAmber); g.setFont (uiFont (15.0f, true)); g.drawText ("Choir pitch through the recording", 12, 6, getWidth() - 100, 24, juce::Justification::centredLeft, false);
        const int L = 56, B = 30, T = 40, R = 14, infoH = 44;
        const juce::Rectangle<int> pl (L, T, getWidth() - L - R, getHeight() - T - B - infoH);
        g.setColour (cBg); g.fillRect (pl);
        double lo = -60, hi = 20; for (auto& p : series) { lo = juce::jmin (lo, p.cents - 10); hi = juce::jmax (hi, p.cents + 10); }
        auto X = [&] (double t) { return (float) pl.getX() + (float) (t / juce::jmax (1.0, durSec) * pl.getWidth()); };
        auto Y = [&] (double c) { return (float) pl.getY() + (float) ((hi - c) / (hi - lo) * pl.getHeight()); };
        g.setFont (lcdFont (11.0f));
        for (int c = (int) std::ceil (lo / 20.0) * 20; c <= hi; c += 20)
        {
            g.setColour (c == 0 ? juce::Colours::white.withAlpha (0.45f) : juce::Colours::white.withAlpha (0.1f)); g.drawHorizontalLine ((int) Y (c), (float) pl.getX(), (float) pl.getRight());
            g.setColour (cLight.withAlpha (0.8f)); g.drawText ((c > 0 ? "+" : "") + juce::String (c) + "c", 4, (int) Y (c) - 8, L - 8, 16, juce::Justification::centredLeft, false);
        }
        const double step = juce::jmax (5.0, std::round (durSec / 8.0 / 5.0) * 5.0);
        for (double t = 0; t <= durSec; t += step)
        {
            g.setColour (cLight.withAlpha (0.8f)); g.drawText (juce::String ((int) (t / 60)) + ":" + juce::String ((int) std::round (std::fmod (t, 60.0))).paddedLeft ('0', 2), (int) X (t) - 20, pl.getBottom() + 4, 40, 16, juce::Justification::centred, false);
        }
        const double cur = 1200.0 * std::log2 (curA4 / 440.0);
        { juce::Path d; d.startNewSubPath ((float) pl.getX(), Y (cur)); d.lineTo ((float) pl.getRight(), Y (cur));
          juce::Path dashed; const float dl[] = { 5.0f, 4.0f }; juce::PathStrokeType (1.2f).createDashedStroke (dashed, d, dl, 2);
          g.setColour (cAmber); g.fillPath (dashed); }
        juce::Path line; bool first = true;
        for (auto& p : series) { if (first) { line.startNewSubPath (X (p.t), Y (p.cents)); first = false; } else line.lineTo (X (p.t), Y (p.cents)); }
        g.setColour (cGreen); g.strokePath (line, juce::PathStrokeType (1.8f));
        for (auto& p : series) g.fillEllipse (X (p.t) - 2.5f, Y (p.cents) - 2.5f, 5.0f, 5.0f);
        g.setColour (cLight); g.setFont (uiFont (12.0f));
        g.drawFittedText ("Green: the choir's pitch in stretches of the recording (0 c = A=440). Amber dashes: the reference A4 now in the box (" + juce::String (curA4, 1)
                          + " Hz). Whole recording: A4 = " + juce::String (wholeA4, 1) + " Hz.", 12, getHeight() - infoH - 2, getWidth() - 24, infoH, juce::Justification::topLeft, 3);
    }
};

/** A flat bold heading with a small triangle (right = closed, down = open) and a thin line under it, like the original. */
class ReHarmoniserEditor::SectionHeader : public juce::Button
{
public:
    SectionHeader() : juce::Button ({}) { setWantsKeyboardFocus (false); setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    bool isOpen = false; bool rule = true; juce::Colour tri = cText.withAlpha (0.7f);
    void paintButton (juce::Graphics& g, bool over, bool) override
    {
        const float w = (float) getWidth(), h = (float) getHeight();
        if (over) { g.setColour (juce::Colours::white.withAlpha (0.12f)); g.fillRect (0.0f, 0.0f, w, h - 1.0f); }
        juce::Path p; const float cx = 15.0f, cy = (h - 1.0f) * 0.5f, k = 4.5f;
        if (isOpen) p.addTriangle (cx - k, cy - k * 0.6f, cx + k, cy - k * 0.6f, cx, cy + k * 0.8f); else p.addTriangle (cx - k * 0.6f, cy - k, cx - k * 0.6f, cy + k, cx + k * 0.9f, cy);
        g.setColour (tri); g.fillPath (p);
        g.setColour (cText); g.setFont (uiFont (18.0f, true)); g.drawText (getButtonText(), 34, 0, (int) w - 36, (int) h - 1, juce::Justification::centredLeft, true);
        if (rule) { g.setColour (cLine); g.drawHorizontalLine ((int) h - 1, 0.0f, w); }
    }
};

struct ReHarmoniserEditor::Section
{
    juce::String title; SectionHeader header; std::vector<juce::Component*> kids; int bodyH = 100;
};

// ================================================================================================== the editor
ReHarmoniserEditor::ReHarmoniserEditor() : bar (progressValue)
{
    td::keymap::KeyMap::setSection (*this, "ReHarmoniSer");      // 3.69.0: its keys are the "ReHarmoniSer" list's (HotKeysLines.h, KeyMap.h)
    look = std::make_unique<SageLook>(); setLookAndFeel (look.get());
    setWantsKeyboardFocus (true);
    view = std::make_unique<View> (*this); addAndMakeVisible (*view);
    editsList = std::make_unique<EditsList> (*this); editsView.setViewedComponent (editsList.get(), false); editsView.setScrollBarsShown (true, false);
    addAndMakeVisible (editsView);
    bar.setColour (juce::ProgressBar::foregroundColourId, cAmber); bar.setColour (juce::ProgressBar::backgroundColourId, cBg); addChildComponent (bar);
    styleLabel (status, cAmber, 13.0f); status.setFont (lcdFont (12.5f)); status.setColour (juce::Label::backgroundColourId, cBg); status.setJustificationType (juce::Justification::centredLeft); addAndMakeVisible (status);
    styleLabel (noteInfo, cAmber, 12.0f); noteInfo.setFont (lcdFont (12.0f)); noteInfo.setColour (juce::Label::backgroundColourId, cBg); noteInfo.setJustificationType (juce::Justification::topLeft); noteInfo.setMinimumHorizontalScale (0.7f); addAndMakeVisible (noteInfo);
    styleLabel (tipLabel, cText, 12.0f); tipLabel.setJustificationType (juce::Justification::topLeft); addChildComponent (tipLabel);
    for (auto* b : { &startBtn, &endBtn, &isoBtn, &playBtn, &stopBtn, &loopBtn, &originalBtn, &cancelBtn, &downBtn, &upBtn, &remeasureBtn, &togetherBtn, &tipUse, &tipIgnore, &detectBtn, &auditionBtn, &applyBtn, &deselectBtn, &clearBtn, &undoBtn, &redoBtn,
                     &zoomTIn, &zoomTOut, &zoomPIn, &zoomPOut, &loopClearBtn }) { styleButton (*b); addAndMakeVisible (b); }
    styleButton (writeBtn, juce::Colour (0xff1f7a46)); addAndMakeVisible (writeBtn);
    styleButton (applyBtn, juce::Colour (0xff8a5a10)); styleButton (playBtn, juce::Colour (0xff8a5a10));
    for (auto* b : { &applyBtn, &playBtn, &writeBtn }) { b->setColour (juce::TextButton::textColourOffId, juce::Colours::white); b->setColour (juce::TextButton::textColourOnId, juce::Colours::white); }
    tipUse.setVisible (false); tipIgnore.setVisible (false);
    loopBtn.setClickingTogglesState (true); originalBtn.setClickingTogglesState (true); isoBtn.setClickingTogglesState (true);
    startBtn.setTooltip ("To the beginning: puts the playhead at the start"); endBtn.setTooltip ("To the end: puts the playhead at the end");
    playBtn.setTooltip ("Play from the playhead (the white line: click the picture or the ruler to move it, or drag its triangle). Space does the same. Zoomed in, drag the ruler to move along."); stopBtn.setTooltip ("Stop"); loopBtn.setTooltip ("Loop between the green loop markers (keys 1 and 2 set them, 5 clears them)");
    startBtn.onClick = [this] { cueT = 0.0; view->follow (0.0); view->repaint(); };
    endBtn.onClick = [this] { cueT = juce::jmax (0.0, dur - 0.05); view->follow (cueT); view->repaint(); };
    isoBtn.setTooltip ("Isolate: Audition and Play then give just the picked note, with some of the music before and after it (see the lead-in and tail in Note ReShape, Advanced). The rest of the sound under the note is taken away. Needs a note picked first.");
    isoBtn.onClick = [this]
    {
        isolating = isoBtn.getToggleState();
        if (cand.has && ! busy) renderAndSet (true, [this] { setStatus (isolating ? "Isolate is on: press Space (or Play) to hear just the picked note." : "Isolate is off: the whole picture is heard again."); });
        else setStatus (isolating ? "Isolate is on: pick a note first, then press Space (or Play)." : "Isolate is off.");
    };
    

    nameBox.setFont (lcdFont (14.0f)); nameBox.setColour (juce::TextEditor::backgroundColourId, cBg); nameBox.setColour (juce::TextEditor::textColourId, cAmber);
    nameBox.setColour (juce::TextEditor::outlineColourId, cLine); nameBox.setText ("", false); nameBox.setTooltip ("The note it should be, for example F5, Ab4, C#4, Bb3");
    nameBox.onReturnKey = [this] { const int m = parseNote (nameBox.getText()); if (m > 0 && cand.has) { cand.midi = m; midiLocked = true; replan(); } updateInfo(); };
    nameBox.onFocusLost = nameBox.onReturnKey;
    addAndMakeVisible (nameBox); styleLabel (nameCap, cText, 12.0f); addAndMakeVisible (nameCap);
    downBtn.onClick = [this] { if (cand.has) { --cand.midi; midiLocked = true; replan(); } };
    upBtn.onClick = [this] { if (cand.has) { ++cand.midi; midiLocked = true; replan(); } };
    remeasureBtn.onClick = [this] { if (cand.has) selectBox (cand.t0, cand.t1, cand.fLo, cand.fHi); };
    togetherBtn.setTooltip ("fermata found another voice on this note and will leave it where it is. If it is really one sound - or they should all move - "
                            "press this: it ticks \"Tune it all together\" and measures the note again, with nothing kept apart.");
    togetherBtn.onClick = [this] { if (cand.has && ! busy && ! params.oneVoice) oneVoiceBox.triggerClick(); };
    togetherBtn.setVisible (false);                         // (shown by updateInfo while voices were kept apart)
    tipUse.onClick = [this] { if (cand.hint > 1) { partial = cand.hint; partialBox.setSelectedId (partial, juce::dontSendNotification); measure(); } };
    tipIgnore.onClick = [this] { cand.hint = 1; updateInfo(); };

    // sections: Ensemble ReCentre, Note ReShape, Corrected Notes
    const char* titles[] = { "Ensemble ReCentre", "Note ReShape", "Section ReFinement", "Erase ReBrush", "See mixer", "Corrected Notes" };
    for (int i = 0; i < 6; ++i)
    {
        auto s = std::make_unique<Section>(); s->title = titles[i]; s->header.setButtonText (titles[i]); addAndMakeVisible (s->header);
        const int idx = i; s->header.onClick = [this, idx] { openSection (openIdx == idx ? -1 : idx); };
        sections.push_back (std::move (s));
    }
    // -- Ensemble ReCentre
    styleLabel (a4Cap, cText, 12.0f); addAndMakeVisible (a4Cap);
    a4Box.setFont (lcdFont (14.0f)); a4Box.setColour (juce::TextEditor::backgroundColourId, cBg); a4Box.setColour (juce::TextEditor::textColourId, cAmber); a4Box.setColour (juce::TextEditor::outlineColourId, cLine);
    a4Box.setInputRestrictions (7, "0123456789."); a4Box.setText ("440.0", false);
    a4Box.setTooltip ("The pitch the written notes sit at. Choirs often drift away from A=440 and are tuned to themselves, so measure it from the singing.");
    a4Box.onReturnKey = [this] { const double v = a4Box.getText().getDoubleValue(); if (v > 400 && v < 480) { a4 = v; refMeasured = false; refInfo.setText ("Typed: A4 " + juce::String (a4, 1) + " Hz", juce::dontSendNotification); refMode.setSelectedId (3, juce::dontSendNotification); refModeId = 3; if (cand.has && ! midiLocked) cand.midi = (int) std::lround (midiOf (median (cand.f0), a4)); replan(); view->dirty = true; view->repaint();
                                         if (vcand.has) { VoiceTarget t; t.a4 = a4; rebuildVoiceTargets (&t); voiceTargetChanged(); } } };      // (3.87.0: voices already found can be moved to the note at the A4 just typed)
    a4Box.onFocusLost = [this] { a4Box.setText (juce::String (a4, 1), false); };
    addAndMakeVisible (a4Box); detectBtn.onClick = [this] { detectReference(); };
    refMode.addItem ("Around each note (+/- 10 s)", 1); refMode.addItem ("Whole audio", 2); refMode.addItem ("Typed by hand", 3); refMode.setSelectedId (1, juce::dontSendNotification);
    refMode.onChange = [this] { refModeId = refMode.getSelectedId(); };
    refMode.setColour (juce::ComboBox::backgroundColourId, cBg); refMode.setColour (juce::ComboBox::textColourId, cAmber); refMode.setColour (juce::ComboBox::outlineColourId, cLine);
    addAndMakeVisible (refMode); styleLabel (refInfo, cAmber, 12.0f); refInfo.setFont (lcdFont (12.0f)); refInfo.setColour (juce::Label::backgroundColourId, cBg); addAndMakeVisible (refInfo);
    chartBtn.setTooltip ("How far the choir's pitch sits from A=440 through the recording"); styleButton (chartBtn); chartBtn.onClick = [this] { showChart(); }; addChildComponent (chartBtn);
    sections[0]->kids = { &a4Cap, &a4Box, &detectBtn, &refMode, &refInfo, &chartBtn }; sections[0]->bodyH = 120;
    // -- Note ReShape
    auto row = [this] (Row& r, const juce::String& cap, double lo, double hi, double step, double v, const juce::String& suffix, const juce::String& tip)
    {
        r.cap.setText (cap, juce::dontSendNotification); styleLabel (r.cap, cText, 12.0f); r.cap.setTooltip (tip); styleSlider (r.s, lo, hi, step, v, suffix);
        r.s.setTooltip (tip); r.s.onValueChange = [this] { sliderChanged(); }; addAndMakeVisible (r.cap); addAndMakeVisible (r.s);
    };
    row (moveRow, "Move whole note", -100, 100, 1, 0, " c", "Moves the whole note up or down by this many cents (hundredths of a semitone).");
    row (snapRow, "Snap to note", 0, 100, 1, 0, " %", "0% = leave as sung, 100% = dead on the written note.");
    row (strengthRow, "Strength", 0, 100, 5, 100, " %", "Overall amount of the planned change that is applied.");
    row (keepRow, "Keep wobble", 0, 100, 5, 0, " %", "When snapping: how much of the natural wobble (vibrato) stays. 0% = straight line.");
    row (smoothRow, "Wobble faster than", 0.05, 1.5, 0.05, 0.25, " s", "Slower drift than this is treated as pitch; faster is treated as wobble.");
    row (easeRow, "Ease in", 0, 1, 0.05, 0.1, " s", "The correction fades in over this time after the start of the box.");
    row (holdRow, "Tail hold", 0, 1.5, 0.05, 0.25, " s", "Keep correcting the room's ring-out for this long after the end of the box.");
    row (bwRow, "Band width", 20, 120, 5, 45, " Hz", "Width of the band taken around each overtone. Wider removes more of the old pitch but can catch neighbouring voices. (Where other voices are found beside the note they are kept apart from it separately, so this matters less there.)");
    partialBox.addItem ("Box is round: the note itself", 1); partialBox.addItem ("its 2nd line (octave up)", 2); partialBox.addItem ("its 3rd line", 3); partialBox.addItem ("its 4th line", 4);
    partialBox.setSelectedId (1, juce::dontSendNotification); partialBox.onChange = [this] { partial = partialBox.getSelectedId(); if (cand.has) measure(); };
    partialBox.setColour (juce::ComboBox::backgroundColourId, cBg); partialBox.setColour (juce::ComboBox::textColourId, cAmber); partialBox.setColour (juce::ComboBox::outlineColourId, cLine);
    partialBox.setTooltip ("Which overtone you drew the box round. Leave on the note itself if you drew round the lowest line of the note.");
    addAndMakeVisible (partialBox);
    matchBox.setToggleState (true, juce::dontSendNotification); matchBox.setColour (juce::ToggleButton::textColourId, cText); matchBox.setColour (juce::ToggleButton::tickColourId, cAmber);
    matchBox.onClick = [this] { sliderChanged(); }; matchBox.setWantsKeyboardFocus (false); addAndMakeVisible (matchBox);
    advancedBtn.setColour (juce::ToggleButton::textColourId, cText); advancedBtn.setColour (juce::ToggleButton::tickColourId, cAmber); advancedBtn.setWantsKeyboardFocus (false);
    advancedBtn.onClick = [this] { layoutSections(); }; addAndMakeVisible (advancedBtn);
    // "One voice only": the user knows there is just one singer / instrument on the note, so nothing is looked for beside it and nothing is kept apart from it;
    // the whole note (all its overtones, and the room's ring-out) moves together. Stays as it was for the next note.
    static bool oneVoiceLast = false;
    params.oneVoice = oneVoiceLast;
    oneVoiceBox.setToggleState (oneVoiceLast, juce::dontSendNotification);
    oneVoiceBox.setColour (juce::ToggleButton::textColourId, cText); oneVoiceBox.setColour (juce::ToggleButton::tickColourId, cAmber); oneVoiceBox.setWantsKeyboardFocus (false);
    // 3.80.0 (the user, 28 November 2026: a note it split in two sounded "like two voices, one tuned and one untuned ... Can we have the ability to
    // ignore the window trying to split the voices so it tunes all the sounds there?" - this tick box was that all along, under a name that did not say so)
    oneVoiceBox.setTooltip ("Tick to tune EVERYTHING in the box together: fermata does not look for separate voices on the note and keeps nothing apart, so the "
                            "whole note, all its overtones and the room's ring-out move as one. Use it for a solo, for singers in unison, for a doubled part - and "
                            "whenever a correction sounds like two voices, one tuned and one left behind (fermata took the note for two voices and moved only one). "
                            "Leave it off when another part is close beside the note and must stay where it is. It is also the quicker measurement.");
    oneVoiceBox.onClick = [this]
    {
        oneVoiceLast = oneVoiceBox.getToggleState();
        params.oneVoice = oneVoiceLast;
        if (cand.has && ! busy) measure();                 // measured again: with or without the voices beside it
        else replan();
    };
    addAndMakeVisible (oneVoiceBox);
    auditionBtn.setTooltip ("Hears the correction you are working on (the note, the voices or the brush stroke) from the playhead, without applying it. Original compares."); auditionBtn.onClick = [this] { auditionAny(); };
    applyBtn.onClick = [this] { applyCorrection(); }; deselectBtn.onClick = [this] { deselect(); }; clearBtn.onClick = [this] { clearChanges(); };
    undoBtn.onClick = [this] { undoStep(); }; redoBtn.onClick = [this] { redoStep(); };
    // -- View
    row (linesRow, "Note lines", 0, 100, 5, 18, " %", "How clearly the horizontal lines for each piano note show on the picture (the C lines are a little stronger).");
    row (gainRow, "Colour gain", -40, 40, 1, 0, " dB", "Brighter / darker picture.");
    linesRow.s.onValueChange = [this] { view->lineOp = linesRow.s.getValue() / 100.0; view->repaint(); };
    gainRow.s.onValueChange = [this] { view->gainDb = gainRow.s.getValue(); view->dirty = true; view->repaint(); };
    zoomTIn.onClick = [this] { view->zoomTime (0.7, 0.5 * (view->vt0 + view->vt1)); }; zoomTOut.onClick = [this] { view->zoomTime (1.4, 0.5 * (view->vt0 + view->vt1)); };
    zoomPIn.onClick = [this] { view->zoomPitch (0.7, 0.5 * (view->vm0 + view->vm1)); }; zoomPOut.onClick = [this] { view->zoomPitch (1.4, 0.5 * (view->vm0 + view->vm1)); };
    loopClearBtn.onClick = [this] { loopIn = loopOut = -1.0; view->repaint(); };
    styleLabel (zoomCap, cText, 12.0f); addAndMakeVisible (zoomCap);
    sections[1]->kids = { &moveRow.cap, &moveRow.s, &snapRow.cap, &snapRow.s, &advancedBtn, &oneVoiceBox, &applyBtn, &deselectBtn, &clearBtn, &undoBtn, &redoBtn };
    sections[5]->kids = { &editsView };
    // -- See mixer: what the picture shows (not what you hear)
    seeView.setViewedComponent (&seeHolder, false); seeView.setScrollBarsShown (true, false); addChildComponent (seeView);
    sections[4]->kids = { &seeView };
    // -- the original's Note Selection title, from / to, and the rest of the View block
    styleLabel (noteSelTitle, cText, 19.0f); noteSelTitle.setFont (uiFont (19.0f, true)); addAndMakeVisible (noteSelTitle);
    styleLabel (fromCap, cText, 13.0f); styleLabel (toCap, cText, 13.0f); addAndMakeVisible (fromCap); addAndMakeVisible (toCap);
    for (auto* e : { &fromBox, &toBox })
    {
        e->setFont (lcdFont (14.0f)); e->setColour (juce::TextEditor::backgroundColourId, cBg); e->setColour (juce::TextEditor::textColourId, cAmber); e->setColour (juce::TextEditor::outlineColourId, cLine);
        e->setColour (juce::TextEditor::focusedOutlineColourId, cAmber); e->setInputRestrictions (10, "0123456789.:"); e->setTooltip ("Start and end of the box, in seconds (or minutes:seconds). Press Set to change the box."); addAndMakeVisible (e);
    }
    styleButton (setBtn); addAndMakeVisible (setBtn);
    setBtn.onClick = [this]
    {
        if (! cand.has || busy) return;
        auto pt = [] (juce::String t) { t = t.trim(); return t.containsChar (':') ? t.upToFirstOccurrenceOf (":", false, false).getDoubleValue() * 60.0 + t.fromFirstOccurrenceOf (":", false, false).getDoubleValue() : t.getDoubleValue(); };
        selectBox (pt (fromBox.getText()), pt (toBox.getText()), cand.fLo * partial, cand.fHi * partial);
    };
    row (isoPreRow, "Isolate lead-in", 0, 30, 0.5, 3, " s", "Isolate plays this much music before the picked note.");
    row (isoPostRow, "Isolate tail", 0, 30, 0.5, 3, " s", "Isolate plays this much music after the picked note.");
    isoPreRow.s.onValueChange = [this] {}; isoPostRow.s.onValueChange = [this] {};
    row (opacityRow, "Spectrogram", 10, 100, 5, 85, " %", "How strongly the picture shows over the dark background.");
    row (contrastRow, "Colour contrast", 25, 300, 5, 100, " %", "Makes the difference between loud and quiet parts of the picture stronger or weaker.");
    styleLabel (hueCap, cText, 12.0f); hueCap.setTooltip ("Drag round the wheel to change the colour of the spectrogram. Double-click for the original amber.");
    { auto hw = std::make_unique<HueWheel>(); hw->onHue = [this] (double hh) { view->setHue (hh); }; hw->setTooltip (hueCap.getTooltip()); hueWheel = std::move (hw); }
    addChildComponent (hueCap); addChildComponent (*hueWheel);
    opacityRow.s.onValueChange = [this] { view->opacity = opacityRow.s.getValue() / 100.0; view->repaint(); };
    contrastRow.s.onValueChange = [this] { view->contrast = contrastRow.s.getValue() / 100.0; view->dirty = true; view->repaint(); };
    styleLabel (pitchCap, cText, 12.0f); styleLabel (loopCap, cText, 12.0f); styleLabel (detailCap, cText, 12.0f);
    addAndMakeVisible (pitchCap); addAndMakeVisible (loopCap); addAndMakeVisible (detailCap);
    detailBox.addItem ("Pitch (sharper notes)", 1); detailBox.addItem ("Balanced", 2); detailBox.addItem ("Time (sharper timing)", 3); detailBox.setSelectedId (2, juce::dontSendNotification);
    detailBox.setColour (juce::ComboBox::textColourId, cAmber); detailBox.setColour (juce::ComboBox::outlineColourId, cLine);
    detailBox.setTooltip ("Pitch makes the notes sharper on the picture, Time makes the beginnings and endings sharper. The picture is worked out again when you change it.");
    detailBox.onChange = [this] { detailMode = detailBox.getSelectedId() - 1; if (orig != nullptr && ! busy) startAnalysis(); };
    addAndMakeVisible (detailBox);
    viewHeader = std::make_unique<SectionHeader>(); viewHeader->setButtonText ("View"); viewHeader->tri = cAmber; viewHeader->rule = false; viewHeader->isOpen = true; addAndMakeVisible (*viewHeader);
    viewHeader->onClick = [this] { viewAuto = false; viewOpen = ! viewOpen; viewHeader->isOpen = viewOpen; resized(); repaint(); };
    // -- Key level
    row (keyRow, "Key level", -50, 0, 1, -20, " dB", "How loud the piano-key notes are when you click a key on the left of the picture.");
    // -- Erase ReBrush
    brushHelp.setText ("Paint over a sound you want gone (a cough, a squeak, one stray voice): hold the mouse down and drag along it on the picture. Then Audition, and Erase (apply).", juce::dontSendNotification);
    styleLabel (brushHelp, cText, 11.5f); brushHelp.setMinimumHorizontalScale (1.0f); addChildComponent (brushHelp);
    row (brushTRow, "Time radius", 0.05, 1.0, 0.01, 0.2, " s", "How far along the time the brush reaches either side of the line you painted.");
    row (brushCRow, "Pitch radius", 20, 300, 5, 60, " c", "How far up and down (in cents) the brush reaches from the line you painted. 100 cents = one semitone.");
    row (brushAmtRow, "Amount", 5, 100, 5, 100, " %", "How much of the sound is taken out. 100% = as much as possible.");
    for (auto* r : { &brushTRow, &brushCRow, &brushAmtRow }) { r->cap.setVisible (false); r->s.setVisible (false); r->s.onValueChange = [this] { brushChanged(); }; }
    brushHarm.setToggleState (true, juce::dontSendNotification); brushHarm.setColour (juce::ToggleButton::textColourId, cText); brushHarm.setColour (juce::ToggleButton::tickColourId, cAmber);
    brushHarm.setWantsKeyboardFocus (false); brushHarm.onClick = [this] { brushChanged(); }; addChildComponent (brushHarm);
    for (auto* b : { &brushAuditionBtn, &brushApplyBtn, &brushDiscardBtn }) { styleButton (*b); addChildComponent (b); }
    brushAuditionBtn.onClick = [this] { if (bcand.has && ! busy) renderAndSet (true, [this] { setStatus ("Playing the stroke erased. Press Original to hear it without the changes."); afterAudition(); }); };
    brushApplyBtn.onClick = [this] { applyBrush(); }; brushDiscardBtn.onClick = [this] { discardBrush(); };
    // -- Section ReFinement
    voiceHelp.setText ("Several players or singers on one note, and some are out of tune: draw a box round the note, press Find voices, choose what to move to, tick the voices to move, hear it with Audition, then Apply correction. Voices closer than about 10 cents cannot be told apart.", juce::dontSendNotification);
    styleLabel (voiceHelp, cText, 11.5f); voiceHelp.setMinimumHorizontalScale (1.0f); addChildComponent (voiceHelp);
    // 3.87.0: what the ticked voices are moved to - the written note at A = 440, at the A4 measured or typed, or where one of the voices is. (It was "the written
    // note" or "the strongest voice", with nothing to say which A4 the written note was counted from: the user's first note was moved to an A4 of 445.6 Hz,
    // measured from five seconds that were mostly that note.)
    voiceTarget.setColour (juce::ComboBox::backgroundColourId, cBg); voiceTarget.setColour (juce::ComboBox::textColourId, cAmber); voiceTarget.setColour (juce::ComboBox::outlineColourId, cLine);
    voiceTarget.setTooltip ("What the ticked voices are moved to: the written note (at A = 440, or at the A4 measured from the music or typed in Ensemble ReCentre), or where one of the voices is now. The cents beside each voice are counted from it.");
    voiceTarget.onChange = [this] { voiceTargetChanged(); };
    addChildComponent (voiceTarget);
    styleLabel (voiceInfo, cText, 11.5f); voiceInfo.setMinimumHorizontalScale (1.0f); voiceInfo.setJustificationType (juce::Justification::topLeft); addChildComponent (voiceInfo);
    styleLabel (voiceWarn, cWarn, 11.5f); voiceWarn.setMinimumHorizontalScale (1.0f); voiceWarn.setJustificationType (juce::Justification::topLeft); addChildComponent (voiceWarn);
    voiceWarn.setTooltip ("A move follows one line per voice and takes what lies on it. A voice that is too close to the voice beside it to be told from it (under about 20 cents), or whose vibrato is too wide to follow there, is only partly on its line: that part moves, the rest stays where it was, and the two are heard together. Moving the voices that do move whole to it avoids that.");
    styleButton (voiceSteerBtn); addChildComponent (voiceSteerBtn);
    voiceSteerBtn.setTooltip ("Leaves that voice where it is and moves the others to it: they move whole, so nothing is left behind.");
    voiceSteerBtn.onClick = [this]
    {
        if (! vcand.has || voiceSteerTo < 0) return;
        for (size_t i = 0; i < vcand.targets.size(); ++i)
            if (vcand.targets[i].voice == voiceSteerTo) { voiceTarget.setSelectedId ((int) i + 1, juce::dontSendNotification); voiceTargetChanged(); return; }
    };
    voiceRowsView.setViewedComponent (&voiceRowsHolder, false); voiceRowsView.setScrollBarsShown (true, false); voiceRowsView.setScrollBarThickness (10); addChildComponent (voiceRowsView);
    for (auto* b : { &voiceFindBtn, &voicePreviewBtn, &voiceApplyBtn, &voiceDiscardBtn }) { styleButton (*b); addChildComponent (b); }
    voiceFindBtn.setTooltip ("Pick a note first (draw a box round it). Finds the separate voices on it (needs about half a second or more), the track each one stands out on, and how much of each a move would leave behind.");
    voicePreviewBtn.setTooltip ("Hear the ticked voices moved (the others are left alone). Press Apply correction to keep it.");
    voiceFindBtn.onClick = [this] { findVoices(); }; voicePreviewBtn.onClick = [this] { previewVoices(); };
    voiceApplyBtn.onClick = [this] { applyVoices(); }; voiceDiscardBtn.onClick = [this] { discardVoices(); };
    sections[2]->kids = { &voiceHelp, &voiceTarget, &voiceFindBtn, &voiceApplyBtn, &voiceDiscardBtn };      // (and, laid out by hand: voiceInfo, the rows, voiceWarn, voiceSteerBtn)
    sections[3]->kids = { &brushHelp, &brushTRow.cap, &brushTRow.s, &brushCRow.cap, &brushCRow.s, &brushAmtRow.cap, &brushAmtRow.s, &brushHarm, &brushApplyBtn, &brushDiscardBtn };
    // transport
    playBtn.onClick = [this] { togglePlay(); }; stopBtn.onClick = [this] { if (host.stop) host.stop(); };
    loopBtn.onClick = [this] { looping = loopBtn.getToggleState(); };
    originalBtn.setTooltip ("Plays the audio with none of the changes. Press again to hear them. Greyed out until something has been changed.");
    originalBtn.onClick = [this] { toggleOriginal(); };
    writeBtn.onClick = [this] { writeBack(); }; cancelBtn.onClick = [this] { if (worker != nullptr) worker->cancel(); if (host.cancel) host.cancel(); };
    writeBtn.setTooltip (host.leaveUnchangedOk ? "Puts all the corrected notes back into the clip and closes this window. In an Out / In pair, press it on a stream you did not change too: that stream is simply left as it is." : "Puts all the corrected notes back into the clip and closes this window");
    // the drop-downs do not take the keyboard when clicked (the buttons and sliders already do not): the arrows keep zooming and Enter keeps applying
    // the correction after a click on one, instead of changing the drop-down (3.1.2)
    for (auto* cb : { &refMode, &voiceTarget, &partialBox, &detailBox }) cb->setWantsKeyboardFocus (false);
    openSection (-1); updateButtons(); updateInfo();
    setSize (1280, 800);
    startTimerHz (30);
}

void ReHarmoniserEditor::restoreViewSettings()
{
    if (! host.loadSetting) return;
    auto num = [this] (const char* k, juce::Slider& s)
    {
        const auto v = host.loadSetting (k); if (v.isEmpty()) return;
        s.setValue (juce::jlimit (s.getMinimum(), s.getMaximum(), v.getDoubleValue()), juce::sendNotificationSync);
    };
    num ("rh.opacity", opacityRow.s); num ("rh.contrast", contrastRow.s); num ("rh.isoPre", isoPreRow.s); num ("rh.isoPost", isoPostRow.s); num ("rh.key", keyRow.s);
    num ("rh.gain", gainRow.s); num ("rh.lines", linesRow.s);
    const auto hv = host.loadSetting ("rh.hue");
    if (hv.isNotEmpty() && hueWheel != nullptr) static_cast<HueWheel*> (hueWheel.get())->set (hv.getDoubleValue());
    const auto dv = host.loadSetting ("rh.detail");
    if (dv.isNotEmpty()) { const int id = juce::jlimit (1, 3, dv.getIntValue()); if (id != detailBox.getSelectedId()) { detailBox.setSelectedId (id, juce::dontSendNotification); detailMode = id - 1; } }
}

void ReHarmoniserEditor::saveViewSettings()
{
    if (! host.saveSetting) return;
    auto put = [this] (const char* k, double v) { host.saveSetting (k, juce::String (v, 4)); };
    put ("rh.opacity", opacityRow.s.getValue()); put ("rh.contrast", contrastRow.s.getValue()); put ("rh.isoPre", isoPreRow.s.getValue()); put ("rh.isoPost", isoPostRow.s.getValue());
    put ("rh.key", keyRow.s.getValue()); put ("rh.gain", gainRow.s.getValue()); put ("rh.lines", linesRow.s.getValue());
    if (hueWheel != nullptr) put ("rh.hue", static_cast<HueWheel*> (hueWheel.get())->hue);
    host.saveSetting ("rh.detail", juce::String (detailBox.getSelectedId()));
}

ReHarmoniserEditor::~ReHarmoniserEditor() {
    saveViewSettings(); setLookAndFeel (nullptr); stopTimer();
    if (worker != nullptr) { worker->release(); worker = nullptr; }      // (3.45.1: asked to stop, never waited for: see Worker)
}

int ReHarmoniserEditor::appliedCount() const { int n = 0; for (auto& e : edits) if (e.enabled) ++n; return n; }
bool ReHarmoniserEditor::hasAppliedChanges() const { return appliedCount() > 0; }
juce::String ReHarmoniserEditor::noteName (int midi) const { return juce::String (kNames[((midi % 12) + 12) % 12]) + juce::String (midi / 12 - 1); }

int ReHarmoniserEditor::parseNote (const juce::String& s)
{
    auto t = s.trim(); if (t.isEmpty()) return -1;
    const char c = (char) juce::CharacterFunctions::toUpperCase (t[0]);
    static const int base[] = { 9, 11, 0, 2, 4, 5, 7 };        // A B C D E F G
    if (c < 'A' || c > 'G') return -1;
    int n = base[c - 'A']; int i = 1;
    if (i < t.length() && (t[i] == '#')) { ++n; ++i; } else if (i < t.length() && (t[i] == 'b' || t[i] == 'B') && i + 1 < t.length()) { --n; ++i; }
    const auto oct = t.substring (i); if (oct.isEmpty() || ! oct.containsOnly ("-0123456789")) return -1;
    return 12 * (oct.getIntValue() + 1) + n;
}

void ReHarmoniserEditor::setStatus (const juce::String& m, bool error)
{
    lastStatus = m; status.setText (m, juce::dontSendNotification); status.setColour (juce::Label::textColourId, error ? cRed : cAmber);
    if (error && host.log) host.log ("Re-HarmoniSer: " + m);
}

void ReHarmoniserEditor::startJob (const juce::String& stage, std::function<juce::String (Worker&)> work, std::function<void (const juce::String&)> done)
{
    // 3.37.0: every core fermata may use (those not kept for its audio) - it stopped at 8. 4.2.18: asked afresh for every job, so it follows the
    // cores as they are kept and given back (CoreReservationSettings::when - with no track armed that is every core of the PC but one); the helper
    // threads run a step below the windows; and how long each job took, on how many threads, goes to the log.
    const int threads = td::workers::threadsFor (1 << 20);
    setParallelThreads (threads);
    setParallelThreadStart ([] { td::CoreReservation::lowerThisThread(); });
    busy = true; progressValue = 0.0; bar.setVisible (true); setStatus (stage + "  (" + td::workers::coresLine() + ")"); updateButtons();
    juce::Component::SafePointer<ReHarmoniserEditor> self (this);
    auto* previous = worker;
    const auto began = juce::Time::getHighResolutionTicks();
    worker = Worker::launch (std::move (work), [self, done, stage, threads, began] (const juce::String& err)
    {
        if (self == nullptr) return;
        if (self->host.log) self->host.log ("Fix timing: ReHarmoniSer - " + stage + ", on up to " + juce::String (threads) + (threads == 1 ? " thread: " : " threads: ") + td::workers::secondsSince (began)
                                            + (err.isNotEmpty() ? "  (" + err + ")" : juce::String()));
        self->busy = false; self->bar.setVisible (false);
        if (done) done (err);
        self->updateButtons();
    }, previous);
    if (previous != nullptr) previous->release();                       // (it ends on its own; the new job starts once it has)
}

// ---------------------------------------------------------------------------------------------------- loading and analysis
void ReHarmoniserEditor::setAudio (std::shared_ptr<const Block> audio, int sampleRate)
{
    orig = std::move (audio); sr = sampleRate;
    if (orig == nullptr || orig->empty() || (*orig)[0].empty() || sr <= 0) { setStatus ("There is no audio to work on.", true); return; }
    dur = (double) (*orig)[0].size() / sr;
    ltcCh.assign (orig->size(), 0);
    { int nl = 0; for (size_t c = 0; c < orig->size(); ++c) if (looksLikeTimecode ({ (*orig)[c].data(), (*orig)[c].size() }, sr)) { ltcCh[c] = 1; ++nl; }
      if (nl >= (int) orig->size()) std::fill (ltcCh.begin(), ltcCh.end(), (char) 0);          // (never leave nothing to listen to)
    }
    rebuildSeeStrips(); spec = nullptr;
    view->vt0 = 0; view->vt1 = dur; view->vm0 = 43; view->vm1 = 88; view->clampView();
    startAnalysis();
}

void ReHarmoniserEditor::startAnalysis()
{
    analysing = true; mix = nullptr; view->repaint();
    auto audio = orig; const int rate = sr; const auto detail = detailMode == 0 ? Spectrogram::Detail::Pitch : detailMode == 2 ? Spectrogram::Detail::Time : Spectrogram::Detail::Balanced;
    auto result = std::make_shared<std::pair<std::shared_ptr<Mix>, double>>();
    auto specOut = std::make_shared<std::shared_ptr<Spectrogram>>();
    const Vec seeLin = seeGainsLin();
    const auto shown = shownChannels();                                 // 4.2.21: only the channels the See mixer shows are analysed now
    const int nShown = (int) std::count_if (shown.begin(), shown.end(), [] (char c) { return c != 0; }), nAll = (int) shown.size();
    startJob (nShown < nAll ? "Analysing " + juce::String (nShown) + " of the " + juce::String (nAll) + " channels (the See mixer hides the others)" : juce::String ("Analysing the audio"),
              [audio, rate, detail, result, specOut, seeLin, shown] (Worker& w) -> juce::String
    {
        auto sp = std::make_shared<Spectrogram>(); sp->build (spansOf (*audio), rate, detail, w.hooks(), &shown);
        if (! seeLin.empty()) sp->setGains (seeLin);
        *result = { makeMix (*sp), sp->ref }; *specOut = sp;
        return {};
    },
    [this, result, specOut, nShown, nAll] (const juce::String& err)
    {
        analysing = false;
        if (err.isEmpty()) { spec = *specOut; if (seeDirty) seeDirtyAt = 0; }
        if (err.isNotEmpty()) { setStatus (err == "Cancelled." ? err : "Could not analyse the audio: " + err, err != "Cancelled."); view->repaint(); return; }
        mix = result->first; refDb = result->second; view->dirty = true; view->repaint();
        setStatus (juce::String (nShown < nAll ? "The picture shows " + juce::String (nShown) + " of the " + juce::String (nAll) + " channels (See mixer: M hides, S shows alone, Show all brings them back). A correction still goes to every channel. " : juce::String())
                   + "Drag a box round a note on the picture (time across, pitch up). Space plays; click the ruler to put the playhead, drag it to move along when zoomed in.");
        updateInfo();
    });
}

// ---------------------------------------------------------------------------------------------------- Note Selection
void ReHarmoniserEditor::selectBox (double t0, double t1, double fLo, double fHi)
{
    if (orig == nullptr || busy) return;
    t0 = juce::jmax (0.0, t0); t1 = juce::jmin (dur, t1);
    if (t1 - t0 < 0.15) { setStatus ("That box is too short. Draw it at least 0.15 s wide.", true); view->clearSelection(); return; }
    fLo /= partial; fHi /= partial;
    if (fHi / fLo < 1.03) { const double m = std::sqrt (fHi * fLo); fLo = m / std::sqrt (1.03); fHi = m * std::sqrt (1.03); }
    if (fHi / fLo > 2.2) { setStatus ("That box covers more than an octave. Draw it closer round the note.", true); view->clearSelection(); return; }
    cand = Cand(); cand.t0 = t0; cand.t1 = t1; cand.fLo = fLo; cand.fHi = fHi;
    midiLocked = false; measure();
}

void ReHarmoniserEditor::measure()
{
    if (orig == nullptr) return;
    const double t0 = cand.t0, t1 = cand.t1, fLo = cand.fLo, fHi = cand.fHi; const int mode = refModeId, part = partial; const double a4in = a4; const Vec vis = seeGainsDb();
    const bool lookForOthers = ! params.oneVoice;
    auto audio = orig; const int rate = sr; const double total = dur;
    struct Res { Vec ts, f0; std::vector<Vec> nb, nbActive; int hint = 1; double a4 = 440.0; bool refFound = false; double refSpan = 0.0; };
    auto res = std::make_shared<Res>();
    measuring = true; tipLabel.setVisible (false); tipUse.setVisible (false); tipIgnore.setVisible (false);
    startJob ("Measuring the note", [=] (Worker& w) -> juce::String
    {
        auto slice = [&] (double a, double b, double& s0)
        {
            const size_t n = (*audio)[0].size();
            const size_t i0 = (size_t) juce::jmax (0.0, std::floor (a * rate)), i1 = juce::jmin (n, (size_t) std::floor (b * rate));
            Block o (audio->size()); for (size_t c = 0; c < audio->size(); ++c) o[c].assign ((*audio)[c].begin() + (long) i0, (*audio)[c].begin() + (long) i1);
            s0 = (double) i0 / rate; return o;
        };
        auto h = w.hooks(); res->a4 = a4in;
        if (mode == 1 || mode == 2)
        {
            double r0 = mode == 1 ? juce::jmax (0.0, t0 - 10.0) : 0.0, r1 = mode == 1 ? juce::jmin (total, t1 + 10.0) : total;
            if (r1 - r0 >= 2.0)
            {
                double s0r; Block b = slice (r0, r1, s0r);
                try { const auto rp = refPoints (spansOf (b), rate, s0r, vis, 4, h); const auto st = refStats (rp.D, rp.W); if (st.ok) { res->a4 = st.a4; res->refFound = true; res->refSpan = r1 - r0; } }
                catch (const Cancelled&) { throw; } catch (...) {}
            }
        }
        h.report ("Measuring the note", 0.1);
        double s0; Block seg = slice (t0 - 0.8, t1 + 0.8, s0);
        const auto tk = trackingInputs (spansOf (seg), rate, fLo, fHi, vis);
        std::vector<Span> chans; for (int c : tk.channels) chans.push_back ({ seg[(size_t) c].data(), seg[(size_t) c].size() });
        const auto nm = measureNote (chans, tk.weights, rate, s0, t0, t1, fLo, fHi, h, 20.0, lookForOthers);
        res->f0 = nm.f0; res->ts = nm.ts; res->nb = nm.nb; res->nbActive = nm.nbActive;
        res->hint = part == 1 ? detectPartial (chans, tk.weights, rate, s0, res->ts, res->f0) : 1;
        return {};
    },
    [this, res, lookForOthers] (const juce::String& err)
    {
        measuring = false;
        if (err.isNotEmpty()) { cand.has = false; view->clearSelection(); setStatus (err == "Cancelled." ? err : err, err != "Cancelled."); updateInfo(); view->repaint(); return; }
        cand.ts = res->ts; cand.f0 = res->f0; cand.nb = res->nb; cand.nbActive = res->nbActive; cand.hint = res->hint;
        if (res->refFound)
        {
            a4 = res->a4; a4Box.setText (juce::String (a4, 1), false); view->dirty = true;
            refMeasured = true; refSpan = res->refSpan; refNote = cand.t1 - cand.t0;        // 3.87.0: how much music it was measured from, and how much of that is the note itself
            refInfo.setText ("Measured: A4 " + juce::String (a4, 1) + " Hz from " + secsText (refSpan) + (referenceIsWeak (refSpan, refNote) ? " - too little" : ""), juce::dontSendNotification);
        }
        if (! midiLocked) cand.midi = (int) std::lround (midiOf (median (cand.f0), a4));
        cand.has = true; inHistory = true; syncSliders(); inHistory = false; hist.clear(); hist.push_back ({ params }); histPos = 0;
        replan(); view->setSelection (cand.t0, cand.t1, midiOf (cand.fLo * partial, a4), midiOf (cand.fHi * partial, a4));
        view->showNote (cand.t0, cand.t1, cand.f0.empty() ? cand.fLo : median (cand.f0));
        auditionStale = true; openSection (1); setStatus (juce::String ("Measured") + (! lookForOthers ? " (all tuned together: the whole note moves, all its overtones and its room's ring-out with it)"
                                                                                  : res->nb.empty() ? " (no other voice beside it: the whole note moves, its room's ring-out with it)" : " (" + juce::String ((int) res->nb.size()) + (res->nb.size() == 1 ? " other voice" : " other voices") + " found beside it, they will be left as they are)") + ". Change Move whole note or Snap to note, then Audition (it gets ready; press Space to listen) and Apply correction.");
    });
}

void ReHarmoniserEditor::replan()
{
    if (! cand.has) { updateInfo(); updateButtons(); return; }
    params.a4 = a4;
    cand.plan = planCurve (cand.ts, cand.f0, params, cand.midi);
    nameBox.setText (noteName (cand.midi), false);
    if (hostState == HostState::CorrectedWithPending) auditionStale = true;
    updateInfo(); updateButtons(); view->repaint();
}

void ReHarmoniserEditor::updateInfo()
{
    if (! fromBox.hasKeyboardFocus (false) && ! toBox.hasKeyboardFocus (false))
    { fromBox.setText (cand.has ? juce::String (cand.t0, 2) : juce::String(), false); toBox.setText (cand.has ? juce::String (cand.t1, 2) : juce::String(), false); }
    setBtn.setEnabled (cand.has && ! busy);
    togetherBtn.setVisible (orig != nullptr && ! measuring && cand.has && ! params.oneVoice && ! cand.nb.empty());      // 3.80.0: only while voices were kept apart
    if (orig == nullptr) { noteInfo.setText ("", juce::dontSendNotification); return; }
    if (measuring) { noteInfo.setText ("Measuring the note...", juce::dontSendNotification); return; }
    if (! cand.has) { noteInfo.setText ("Drag a box round a note\non the picture.", juce::dontSendNotification); return; }
    const double med = median (cand.plan.c), after = median (cand.plan.planned);
    Vec wob = cand.plan.wob; double wmax = 0; for (double v : wob) wmax = juce::jmax (wmax, std::abs (v));
    juce::String t = noteName (cand.midi) + "  " + juce::String (midiHz (cand.midi, a4), 1) + " Hz   (" + fmtTime (cand.t0) + " - " + fmtTime (cand.t1) + ")\n"
                   + "Sung " + juce::String (med, 1) + " c   Wobble +/-" + juce::String ((int) std::lround (wmax)) + " c\n"       // (3.80.0: juce::String (x, 0) is "as many places as it takes" - it read "+/-51.1485 c")
                   + "Planned " + juce::String (after, 1) + " c   (A4 " + juce::String (a4, 1) + " Hz)\n"
                   + (refMeasured && referenceIsWeak (refSpan, refNote) ? "A4 measured from only " + secsText (refSpan) + ": check it\n" : juce::String())
                   + (params.oneVoice ? juce::String ("All tuned together: the whole note and its room move as one")
                      : cand.nb.empty() ? juce::String ("On its own: the whole note and its room move together")
                                      : juce::String ((int) cand.nb.size()) + (cand.nb.size() == 1 ? " voice beside it, kept apart" : " voices beside it, kept apart"));
    if (cand.plan.warning.size() > 0) t += "\n" + juce::String (cand.plan.warning);
    noteInfo.setText (t, juce::dontSendNotification);
    const bool tip = cand.hint > 1 && partial == 1;
    tipLabel.setVisible (tip); tipUse.setVisible (tip); tipIgnore.setVisible (tip);
    if (tip) { tipLabel.setText ("This looks like its " + juce::String (cand.hint) + (cand.hint == 2 ? "nd" : cand.hint == 3 ? "rd" : "th") + " line, not the note itself.", juce::dontSendNotification); tipUse.setButtonText ("Use the note"); }
}

void ReHarmoniserEditor::detectReference()
{
    if (orig == nullptr || busy) return;
    auto audio = orig; const int rate = sr; const Vec vis = seeGainsDb();
    auto res = std::make_shared<RefStats>();
    startJob ("Measuring the choir's pitch", [audio, rate, res, vis] (Worker& w) -> juce::String
    {
        const auto rp = refPoints (spansOf (*audio), rate, 0.0, vis, 4, w.hooks()); *res = refStats (rp.D, rp.W); return {};
    },
    [this, res] (const juce::String& err)
    {
        if (err.isNotEmpty()) { setStatus (err, err != "Cancelled."); refInfo.setText ("", juce::dontSendNotification); return; }
        if (! res->ok) { setStatus ("Could not find enough steady notes to measure the pitch.", true); return; }
        a4 = res->a4; a4Box.setText (juce::String (a4, 1), false); refMode.setSelectedId (3, juce::dontSendNotification); refModeId = 3;
        refMeasured = true; refSpan = dur; refNote = 0.0;
        refInfo.setText ("Measured: A4 " + juce::String (a4, 1) + " Hz from " + secsText (refSpan) + (referenceIsWeak (refSpan, refNote) ? " - too little" : ""), juce::dontSendNotification);
        if (cand.has && ! midiLocked) cand.midi = (int) std::lround (midiOf (median (cand.f0), a4));
        view->dirty = true; replan(); setStatus ("The choir's A4 is " + juce::String (a4, 1) + " Hz. Notes are now measured from that.");
    });
}

void ReHarmoniserEditor::closeChart()
{
    if (chartPanel == nullptr) return;
    removeChildComponent (chartPanel.get()); chartPanel.reset(); grabKeyboardFocus();
}

void ReHarmoniserEditor::closeChartSoon()
{
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<ReHarmoniserEditor> (this)] { if (safe != nullptr) safe->closeChart(); });
}

void ReHarmoniserEditor::showChart()
{
    if (orig == nullptr || busy) return;
    auto audio = orig; const int rate = sr; const Vec vis = seeGainsDb();
    auto ser = std::make_shared<std::vector<RefSeriesPoint>>(); auto st = std::make_shared<RefStats>();
    startJob ("Measuring the choir's pitch", [audio, rate, ser, st, vis] (Worker& w) -> juce::String
    {
        const auto rp = refPoints (spansOf (*audio), rate, 0.0, vis, 4, w.hooks());
        *ser = refSeries (rp); *st = refStats (rp.D, rp.W); return {};
    },
    [this, ser, st] (const juce::String& err)
    {
        if (err.isNotEmpty()) { setStatus (err, err != "Cancelled."); return; }
        if (ser->empty()) { setStatus ("Could not find enough steady notes to draw the choir's pitch.", true); return; }
        closeChart();
        chartPanel = std::make_unique<ChartPanel>();
        chartPanel->series = *ser; chartPanel->durSec = dur; chartPanel->curA4 = a4; chartPanel->wholeA4 = st->ok ? st->a4 : 440.0;
        chartPanel->onClose = [this] { closeChartSoon(); };
        addAndMakeVisible (*chartPanel); resized(); chartPanel->toFront (false);
        setStatus ("The choir's pitch through the recording. Press Esc or Close to go back.");
    });
}

void ReHarmoniserEditor::sliderChanged()
{
    if (inHistory) return;
    params.move = moveRow.s.getValue(); params.snap = snapRow.s.getValue() / 100.0; params.strength = strengthRow.s.getValue() / 100.0;
    params.keep = keepRow.s.getValue() / 100.0; params.smooth = smoothRow.s.getValue(); params.ease = easeRow.s.getValue(); params.hold = holdRow.s.getValue();
    params.bw = bwRow.s.getValue(); params.match = matchBox.getToggleState();
    if (cand.has) { hist.resize (histPos + 1); hist.push_back ({ params }); histPos = hist.size() - 1; }
    replan();
}

void ReHarmoniserEditor::syncSliders()
{
    moveRow.s.setValue (params.move, juce::dontSendNotification); snapRow.s.setValue (params.snap * 100.0, juce::dontSendNotification);
    strengthRow.s.setValue (params.strength * 100.0, juce::dontSendNotification); keepRow.s.setValue (params.keep * 100.0, juce::dontSendNotification);
    smoothRow.s.setValue (params.smooth, juce::dontSendNotification); easeRow.s.setValue (params.ease, juce::dontSendNotification);
    holdRow.s.setValue (params.hold, juce::dontSendNotification); bwRow.s.setValue (params.bw, juce::dontSendNotification);
    matchBox.setToggleState (params.match, juce::dontSendNotification);
    oneVoiceBox.setToggleState (params.oneVoice, juce::dontSendNotification);
}

// ---------------------------------------------------------------------------------------------------- rendering and the host
void ReHarmoniserEditor::renderAndSet (bool withPending, std::function<void()> then)
{
    if (orig == nullptr || (busy && analysing)) return;
    std::vector<NoteEdit> list;
    for (auto& e : edits) if (e.enabled) list.push_back (e);
    if (withPending && vcand.has && vcand.preview)
    {
        NoteEdit p; if (makeVoiceEdit (p)) list.push_back (std::move (p));
    }
    if (withPending && bcand.has)
    {
        NoteEdit p; p.isBrush = true; p.brush = bcand.b; list.push_back (std::move (p));
    }
    if (withPending && cand.has)
    {
        NoteEdit p; p.t0 = cand.t0; p.t1 = cand.t1; p.fLo = cand.fLo; p.fHi = cand.fHi; p.midi = cand.midi; p.a4 = a4; p.params = params; p.ts = cand.ts; p.f0 = cand.f0; p.nb = cand.nb; p.nbActive = cand.nbActive; p.off = cand.plan.off;
        list.push_back (std::move (p));
    }
    originalMode = false; originalBtn.setToggleState (false, juce::dontSendNotification);
    if (list.empty())
    {
        hostState = HostState::Original;
        if (host.setCorrected) host.setCorrected (nullptr, [this, then] (const juce::String& err) { if (err.isNotEmpty()) setStatus (err, true); else if (then) then(); });
        else if (then) then();
        return;
    }
    // Isolate: the picked note on its own (as it would sound after the planned correction), the music around it unchanged
    auto corr = std::make_shared<Correction>();
    corr->list = std::move (list); corr->leave = ltcCh;
    if (isolating && withPending && cand.has && ! cand.ts.empty() && cand.plan.off.size() == cand.f0.size() && cand.f0.size() == cand.ts.size())
    {
        corr->isoTs = cand.ts; corr->isoF.resize (cand.f0.size());
        for (size_t i = 0; i < corr->isoF.size(); ++i) corr->isoF[i] = cand.f0[i] * std::pow (2.0, cand.plan.off[i] / 1200.0);
        corr->isoP = params;
    }
    const auto newState = withPending && (cand.has || bcand.has || (vcand.has && vcand.preview)) ? HostState::CorrectedWithPending : HostState::Corrected;
    if (host.setCorrected)
    {
        hostBusy = true; updateButtons();
        host.setCorrected (corr, [this, then, newState] (const juce::String& e2)
        {
            hostBusy = false; updateButtons();
            if (e2.isNotEmpty()) { setStatus (e2 == "Cancelled." ? e2 : e2, e2 != "Cancelled."); return; }
            hostState = newState; auditionStale = false;
            if (then) then();
        });
    }
    else { hostState = newState; auditionStale = false; if (then) then(); }
}

bool correctionReaches (const Correction& c, double t0, double t1)
{
    auto hit = [&] (double a, double b) { return a < t1 && b > t0; };
    for (auto& e : c.list)
    {
        if (e.isVoices) { if (hit (e.vs.t0 - 0.8, e.vs.t1 + 0.8)) return true; continue; }
        if (e.isBrush) { const auto rg = brushRegion (e.brush); if (hit (rg.first - 0.3, rg.second + 0.3)) return true; continue; }
        if (! e.ts.empty() && hit (e.ts.front() - 0.45, e.ts.back() + e.params.hold + e.params.fadeOut + ((e.params.lone && e.nb.empty()) || e.params.oneVoice ? e.params.tailMax : 0.0) + 0.3)) return true;
    }
    return ! c.isoTs.empty() && hit (c.isoTs.front() - 0.5, c.isoTs.back() + 0.5);
}

/** 3.89.0: what a voice move found on the way, as a line for the log (so a sound that comes out wrong can be traced: where each voice was heard to
    start and stop, how far it drifts, on how many of its own tracks its loudness was read, at how many harmonics it was moved). The same move is
    made again for every audition and every piece of the clip, so a line is only written when it is not the one written last. */
static void logVoiceMove (const NoteEdit& e, const std::vector<VoiceMoved>& told, int rate)
{
    if (told.empty()) return;
    juce::String l = "Re-HarmoniSer: voice move at " + juce::String (e.vs.t0, 2) + " s (" + juce::String (voiceMoveOvertones (e.vs.fT, rate)) + " harmonics):";
    for (size_t j = 0; j < told.size(); ++j)
    {
        const auto& t = told[j];
        l << (j > 0 ? ";" : "") << " voice " << (int) (j + 1) << (t.moved ? " moved" : " stays") << ", starts " << (t.starts >= 0.0 ? juce::String (t.starts, 3) + " s" : juce::String ("before the box"))
          << ", ends " << (t.ends >= 0.0 ? juce::String (t.ends, 3) + " s" : juce::String ("after the box"));
        if (! t.moved) continue;
        int most = 0; for (int n : t.channelsAt) most = juce::jmax (most, n);
        l << ", drift " << juce::String (t.driftLo, 1) << " to " << juce::String (t.driftHi, 1) << " c round its middle (comes in at " << juce::String (t.entry, 1) << "), kept "
          << (int) std::lround (100.0 * (j < e.vdrift.size() ? e.vdrift[j] : 1.0)) << " %, its own sound shifted on " << t.ownLoud << " tracks, moved at " << t.overtones << " harmonics (on up to " << most << " channels)";
    }
    static juce::CriticalSection lock; static juce::String last;
    const juce::ScopedLock sl (lock);
    if (l == last) return;
    last = l; juce::Logger::writeToLog (l);
}

void renderCorrection (const Correction& c, Block& out, int rate, double origin, const Hooks& h)
{
    if (out.empty() || out[0].empty() || rate <= 0) return;
    const size_t len = out[0].size();
    const double lo = origin, hi = origin + (double) len / (double) rate;
    auto cut = [&] (double a, double b, size_t& i0, size_t& i1)       // the stretch [a, b] seconds as frames of the block; false when it is empty
    {
        a = juce::jmax (lo, a); b = juce::jmin (hi, b);
        if (b <= a) return false;
        i0 = (size_t) std::floor ((a - origin) * rate); i1 = juce::jmin (len, (size_t) std::floor ((b - origin) * rate));
        return i1 > i0 + 16;
    };
    std::vector<size_t> use;                                         // the channels that are worked on (a timecode channel is left exactly as it is)
    for (size_t ch = 0; ch < out.size(); ++ch) if (! (ch < c.leave.size() && c.leave[ch])) use.push_back (ch);
    if (use.empty()) return;
    auto take = [&] (size_t i0, size_t i1) { Block sg (use.size()); for (size_t k = 0; k < sg.size(); ++k) sg[k].assign (out[use[k]].begin() + (long) i0, out[use[k]].begin() + (long) i1); return sg; };
    auto put = [&] (const Block& done, size_t i0) { for (size_t k = 0; k < done.size() && k < use.size(); ++k) std::copy (done[k].begin(), done[k].end(), out[use[k]].begin() + (long) i0); };
    const size_t n = c.list.size();
    for (size_t k = 0; k < n; ++k)
    {
        const auto& e = c.list[k];
        Hooks sub; sub.cancelled = h.cancelled;
        sub.progress = [&] (const char*, double f) { h.report ("Correcting the notes", ((double) k + f) / (double) juce::jmax ((size_t) 1, n)); };
        size_t i0 = 0, i1 = 0;
        if (e.isVoices)
        {
            if (! cut (e.vs.t0 - 0.8, e.vs.t1 + 0.8, i0, i1)) continue;
            const Block sg = take (i0, i1);
            Vec visUse; if (! e.vis.empty()) for (size_t k = 0; k < use.size(); ++k) visUse.push_back (use[k] < e.vis.size() ? e.vis[use[k]] : 0.0);         // (the See gains of the channels that are worked on)
            const auto trk = voiceInputs (spansOf (sg), rate, e.vs.fT, visUse);
            VoiceMoveOptions how; how.wobble = e.vwob;                                       // 3.88.0: each voice's wobble; and its own tracks, as channels of sg
            {
                const auto own = voiceOwnTracks (e.vs); how.own.resize (own.size());
                for (size_t j = 0; j < own.size(); ++j) for (int ch : own[j]) for (size_t q = 0; q < use.size(); ++q) if ((int) use[q] == ch) how.own[j].push_back ((int) q);
            }
            // 3.89.0: each voice's start is read on the tracks it is heard clearest on, a moved voice keeps only the share of its drift it was given
            // (1 for a voice that is not ticked: a drift under 1 would make it a moved voice), and every harmonic up to 8 kHz is moved
            auto asUsed = [&] (const std::vector<std::vector<int>>& of) { std::vector<std::vector<int>> o (of.size()); for (size_t j = 0; j < of.size(); ++j) for (int ch : of[j]) for (size_t q = 0; q < use.size(); ++q) if ((int) use[q] == ch) o[j].push_back ((int) q); return o; };
            how.heard = asUsed (voiceHeardTracks (e.vs));
            how.drift.assign (e.vs.C.size(), 1.0); for (size_t j = 0; j < how.drift.size() && j < e.vdrift.size(); ++j) how.drift[j] = e.vdrift[j];
            std::vector<VoiceMoved> told; how.told = &told;
            put (retuneVoices (sg, rate, origin + (double) i0 / rate, e.vs.fT, e.vs.ts, e.vs.C, e.offs, e.vs.t0, e.vs.t1, trk, sub, voiceMoveOvertones (e.vs.fT, rate), 45.0, 0.15, 0.8, true, &how), i0);
            logVoiceMove (e, told, rate);
            continue;
        }
        if (e.isBrush)
        {
            const auto rg = brushRegion (e.brush);
            if (! cut (rg.first - 0.3, rg.second + 0.3, i0, i1)) continue;
            put (brushSegment (take (i0, i1), rate, origin + (double) i0 / rate, e.brush, 10, sub), i0);
            continue;
        }
        if (e.ts.empty() || ! cut (e.ts.front() - 0.15 - 0.3, e.ts.back() + e.params.hold + e.params.fadeOut + ((e.params.lone && e.nb.empty()) || e.params.oneVoice ? e.params.tailMax : 0.0) + 0.3, i0, i1)) continue;    // (a voice on its own: room for the ring-out)
        put (retuneSegment (take (i0, i1), rate, origin + (double) i0 / rate, e.ts, e.f0, e.off, e.params, sub, e.nb, e.nbActive), i0);
    }
    size_t i0 = 0, i1 = 0;
    if (! c.isoTs.empty() && cut (c.isoTs.front() - 0.5, c.isoTs.back() + 0.5, i0, i1))
        put (soloSegment (take (i0, i1), rate, origin + (double) i0 / rate, c.isoTs, c.isoF, c.isoP, c.isoTs.front(), c.isoTs.back()), i0);
}

void ReHarmoniserEditor::applyCorrection()
{
    if (! cand.has || busy) return;
    NoteEdit e; e.id = nextId++; e.t0 = cand.t0; e.t1 = cand.t1; e.fLo = cand.fLo; e.fHi = cand.fHi; e.midi = cand.midi; e.a4 = a4;
    e.params = params; e.ts = cand.ts; e.f0 = cand.f0; e.nb = cand.nb; e.nbActive = cand.nbActive; e.off = cand.plan.off;
    e.label = noteName (e.midi) + " at " + fmtTime (e.t0) + "   " + juce::String (median (cand.plan.c), 1) + " > " + juce::String (median (cand.plan.planned), 1) + " c";
    edits.push_back (e); undone.clear();
    cand = Cand(); view->clearSelection(); nameBox.setText ("", false); hist.clear(); histPos = 0;
    rebuildEditsList(); updateInfo();
    renderAndSet (false, [this] { setStatus ("Applied and added to Corrected Notes. Press Space to listen; Original compares."); });
}

// ---------------------------------------------------------------------------------------------------- Section ReFinement
juce::String ReHarmoniserEditor::channelName (int c) const
{
    return c >= 0 && c < chanNames.size() && chanNames[c].isNotEmpty() ? chanNames[c] : "Ch " + juce::String (c + 1);
}

juce::String ReHarmoniserEditor::voiceName (const VoiceSet& vs, size_t j) const
{
    const juce::String num = "Voice " + juce::String ((int) j + 1);
    if (j >= vs.info.size() || vs.info[j].channel < 0) return num;
    return vs.info[j].named ? channelName (vs.info[j].channel) : num + " (" + channelName (vs.info[j].channel) + ")";       // (not its own track: two voices share it, or it is half of what is there)
}

VoiceTarget ReHarmoniserEditor::voiceTargetNow() const
{
    const int i = voiceTarget.getSelectedId() - 1;
    if (i >= 0 && i < (int) vcand.targets.size()) return vcand.targets[(size_t) i];
    VoiceTarget t; t.a4 = vcand.vs.a4; return t;
}

void ReHarmoniserEditor::rebuildVoiceTargets (const VoiceTarget* select)
{
    vcand.targets.clear(); voiceTarget.clear (juce::dontSendNotification);
    if (! vcand.has) return;
    const auto& vs = vcand.vs;
    const juce::String note = noteName (vs.midi);
    auto addNote = [&] (double a, const juce::String& how)
    {
        VoiceTarget t; t.a4 = a; vcand.targets.push_back (t);
        voiceTarget.addItem ("To " + note + " at A = " + juce::String (a, 1) + " Hz" + how, (int) vcand.targets.size());
    };
    addNote (440.0, {});
    if (std::abs (vs.a4 - 440.0) >= 0.05) addNote (vs.a4, vcand.ref.measured ? ", measured" : ", as set");
    if (select != nullptr && select->voice < 0 && std::abs (select->a4 - 440.0) >= 0.05 && std::abs (select->a4 - vs.a4) >= 0.05) addNote (select->a4, {});
    for (size_t j = 0; j < vs.C.size(); ++j)
    {
        VoiceTarget t; t.voice = (int) j; t.a4 = vs.a4; vcand.targets.push_back (t);
        voiceTarget.addItem ("To where " + voiceName (vs, j) + " is now", (int) vcand.targets.size());
    }
    VoiceTarget want;
    if (select != nullptr) want = *select; else want.a4 = voiceStartA4 (vs, vcand.ref.measured && vcand.ref.weak);
    int pick = 0;
    for (size_t i = 0; i < vcand.targets.size(); ++i)
    {
        const auto& t = vcand.targets[i];
        if (want.voice >= 0 ? t.voice == want.voice : (t.voice < 0 && std::abs (t.a4 - want.a4) < 0.05)) { pick = (int) i; break; }
    }
    voiceTarget.setSelectedId (pick + 1, juce::dontSendNotification);
}

void ReHarmoniserEditor::rebuildVoiceRows()
{
    voiceRows.clear();
    if (! vcand.has) { vcand.targets.clear(); voiceTarget.clear (juce::dontSendNotification); }
    else
    {
        const auto ticks = voiceDefaultTicks (vcand.vs, voiceTargetNow());
        for (size_t j = 0; j < vcand.vs.C.size(); ++j)
        {
            auto r = std::make_unique<VoiceRowC>();
            r->col = juce::Colour (kVoiceCols[j % 8]); r->strength = j < vcand.vs.strength.size() ? vcand.vs.strength[j] : 0.5;
            r->name = voiceName (vcand.vs, j);
            r->tick.setToggleState (j < ticks.size() && ticks[j], juce::dontSendNotification);
            r->tick.onClick = [this] { if (vcand.preview) auditionStale = true; updateVoiceTexts(); updateButtons(); resized(); };
            r->farBar.onValueChange = [this] { if (vcand.preview) auditionStale = true; updateVoiceTexts(); };
            r->wob.onValueChange = [this] { if (vcand.preview) auditionStale = true; updateVoiceTexts(); };
            r->drift.onValueChange = [this] { if (vcand.preview) auditionStale = true; updateVoiceTexts(); };
            voiceRowsHolder.addAndMakeVisible (*r);
            voiceRows.push_back (std::move (r));
        }
    }
    updateVoiceTexts();
    resized(); view->repaint();
}

void ReHarmoniserEditor::voiceTargetChanged()
{
    if (! vcand.has) return;
    const auto ticks = voiceDefaultTicks (vcand.vs, voiceTargetNow());             // (the ticks start again: "more than 6 cents from it" is about the new target)
    for (size_t j = 0; j < voiceRows.size() && j < ticks.size(); ++j) voiceRows[j]->tick.setToggleState (ticks[j], juce::dontSendNotification);
    if (vcand.preview) auditionStale = true;
    updateVoiceTexts(); updateButtons(); resized(); view->repaint();
}

void ReHarmoniserEditor::updateVoiceTexts()
{
    voiceSteerTo = -1;
    if (! vcand.has || voiceRows.size() != vcand.vs.C.size())
    {
        voiceInfo.setText ({}, juce::dontSendNotification); voiceWarn.setText ({}, juce::dontSendNotification);
        return;
    }
    const auto& vs = vcand.vs; const auto tgt = voiceTargetNow();
    const Vec cents = voiceCentsFromTarget (vs, tgt), means = vs.means();
    std::vector<bool> ticks; Vec farOf; for (auto& r : voiceRows) { ticks.push_back (r->tick.getToggleState()); farOf.push_back (r->farBar.getValue() / 100.0); }
    if (tgt.voice >= 0 && (size_t) tgt.voice < ticks.size()) ticks[(size_t) tgt.voice] = false;
    const Vec offs = voiceOffsets (vs, tgt, ticks, farOf);
    // the rows: how far each voice is from the target, what it is, and what a move leaves of it
    juce::StringArray wide; double worst = 0.0;
    for (size_t j = 0; j < voiceRows.size(); ++j)
    {
        auto& r = *voiceRows[j];
        const bool isTarget = tgt.voice == (int) j;
        r.text = isTarget ? juce::String ("target") : centsText (cents[j]);
        r.tick.setEnabled (! isTarget);                                           // (the voice the others are moved to stays where it is)
        if (isTarget) r.tick.setToggleState (false, juce::dontSendNotification);
        r.setOpen (ticks[j]);                                                     // (3.88.0: a ticked voice shows how far it goes and how much of its wobble it keeps; 3.89.0: and of its drift)
        const bool moving = std::abs (offs[j]) >= 0.5 || (ticks[j] && (std::abs (r.wob.getValue() - 100.0) > 0.5 || r.drift.getValue() < 99.5));      // (3.89.0: a ticked voice whose drift is not kept whole is moved too, wherever it is)
        juce::String d, tip = r.name + ": " + (isTarget ? juce::String ("the others are moved to where it is now.") : std::abs (cents[j]) < 0.5 ? juce::String ("on the target.")
                                                                  : juce::String (std::abs (cents[j]), 1) + (cents[j] > 0 ? " cents above the target." : " cents below the target."));
        bool partly = false;
        if (j < vs.info.size() && vs.info[j].channel >= 0)
        {
            const auto& inf = vs.info[j];
            const double own = std::sqrt (juce::jmax (0.0, inf.width * inf.width - inf.wobble * inf.wobble));       // (the width its own line's swing does not account for)
            d = own < 8.0 ? juce::String ("a single line") : "about " + juce::String ((int) std::lround (inf.width)) + " c wide";
            partly = inf.partly();
            if (inf.left >= 0.0) d += partly ? ": a move leaves " + juce::String (fractionWords (inf.left)) + " behind" : juce::String (": moves whole");
            tip << " It stands out most on " << channelName (inf.channel) << " (" << (int) std::lround (100.0 * inf.share) << " % of the voices' sound there). About "
                << (int) std::lround (inf.width) << " cents wide; the line a move follows swings " << (int) std::lround (inf.wobble) << " cents.";
            if (inf.left >= 0.0) tip << " A trial move on its own tracks left " << (inf.left < 0.095 ? juce::String (100.0 * inf.left, 1) : juce::String ((int) std::lround (100.0 * inf.left))) << " % of it at the old pitch.";
            if (inf.followOwn) tip << " When it is moved, its pitch is followed on its own tracks, where it is nearly alone.";
        }
        if (ticks[j] && std::abs (offs[j]) >= 0.5 && farOf[j] < 0.995)
            tip << " At " << (int) std::lround (100.0 * farOf[j]) << " % of the way it ends " << juce::String (std::abs (cents[j] + offs[j]), 1) << (cents[j] + offs[j] > 0 ? " cents above the target." : " cents below the target.");
        if (moving && partly) { wide.add (r.name); worst = juce::jmax (worst, vs.info[j].left); }
        r.desc = d; r.warn = moving && partly; r.setTooltip (tip); r.repaint();
    }
    // the target, said in full
    juce::String t;
    if (tgt.voice >= 0 && (size_t) tgt.voice < means.size())
    {
        const double m = means[(size_t) tgt.voice];
        t = "Target: where " + voiceName (vs, (size_t) tgt.voice) + " is now, " + juce::String (vs.fT * std::pow (2.0, m / 1200.0), 1) + " Hz (" + noteName (vs.midi) + " "
          + centsText (m + 1200.0 * std::log2 (vs.a4 / 440.0)) + " at A = 440).";
    }
    else
    {
        t = "Target: " + noteName (vs.midi) + " at A = " + juce::String (tgt.a4, 1) + " Hz, which is " + juce::String (midiHz (vs.midi, tgt.a4), 1) + " Hz.";
        const bool isFound = std::abs (tgt.a4 - vs.a4) < 0.05, is440 = std::abs (tgt.a4 - 440.0) < 0.05;
        const auto& rf = vcand.ref;
        const juce::String from = secsText (rf.span) + " of music" + (rf.note > 0.5 * rf.span ? ", most of it this note" : "");
        if (rf.measured && isFound && ! is440)
        {
            t += rf.weak ? " Careful: that A was measured from only " + from + ", too little to trust." : " That A was measured from " + from + ".";
            double lo = 0.0, hi = 0.0, nearest = 1.0e9;
            for (double c : cents) { nearest = juce::jmin (nearest, std::abs (c)); lo = juce::jmin (lo, c); hi = juce::jmax (hi, c); }
            if (cents.size() >= 2 && nearest > 6.0 && lo < 0.0 && hi > 0.0) t += " No voice is on it: it lies between them, so it may be a blend of the voices.";
        }
        else if (rf.measured && rf.weak && is440 && std::abs (vs.a4 - 440.0) >= 0.05)
            t += " (The A measured here, " + juce::String (vs.a4, 1) + " Hz, comes from only " + from + ": too little to trust.)";
    }
    voiceInfo.setText (t, juce::dontSendNotification);
    // a voice that is about to be moved and cannot be moved whole: say so, and offer to move the others to it instead
    juce::String w;
    if (! wide.isEmpty())
    {
        const bool one = wide.size() == 1;
        w = wide.joinIntoString (" and ") + " cannot be moved whole: " + juce::String (fractionWords (worst)) + " of " + (one ? "it" : "the worst of them")
          + " would stay at the old pitch and sound hollow beside the rest.";
        const int p = voiceSteer (vs, tgt, ticks);
        if (p >= 0)
        {
            juce::StringArray movers;
            for (size_t q = 0; q < means.size() && q < vs.info.size(); ++q)
                if ((int) q != p && vs.info[q].left >= 0.0 && ! vs.info[q].partly() && std::abs (means[q] - means[(size_t) p]) > 6.0) movers.add (voiceName (vs, q));
            voiceSteerTo = p;
            voiceSteerBtn.setButtonText ("Move " + (movers.size() == 1 ? movers[0] : juce::String ("the others")) + " to " + voiceName (vs, (size_t) p) + " instead");
        }
    }
    voiceWarn.setText (w, juce::dontSendNotification);
}

void ReHarmoniserEditor::findVoices()
{
    if (busy) return;
    if (! cand.has) { setStatus ("Pick a note first: draw a box round it, then press Find voices.", true); return; }
    const double t0 = cand.t0, t1 = cand.t1; const int midi = cand.midi; const double a4v = a4; const Vec vis = seeGainsDb();
    auto audio = orig; const int rate = sr; const double total = dur;
    auto out = std::make_shared<VoiceSet>();
    NoteEdit::VoiceRef ref; ref.measured = refMeasured; ref.span = refSpan; ref.note = refNote > 0.0 ? refNote : t1 - t0; ref.weak = refMeasured && referenceIsWeak (ref.span, ref.note);
    vcand = VCand(); rebuildVoiceRows();
    startJob ("Finding the voices", [=] (Worker& w) -> juce::String
    {
        const size_t n = (*audio)[0].size();
        const double a = juce::jmax (0.0, t0 - 0.6), b = juce::jmin (total, t1 + 0.6);
        const size_t i0 = (size_t) std::floor (a * rate), i1 = juce::jmin (n, (size_t) std::floor (b * rate));
        Block seg (audio->size()); for (size_t c = 0; c < audio->size(); ++c) seg[c].assign ((*audio)[c].begin() + (long) i0, (*audio)[c].begin() + (long) i1);
        *out = detectVoices (spansOf (seg), rate, (double) i0 / rate, t0, t1, midi, a4v, vis, w.hooks());
        return {};
    },
    [this, out, ref] (const juce::String& err)
    {
        if (err.isNotEmpty()) { setStatus (err, err != "Cancelled."); return; }
        vcand.has = true; vcand.vs = *out; vcand.preview = false; vcand.ref = ref;
        rebuildVoiceTargets (nullptr);
        rebuildVoiceRows();
        // what was found, by name; and a line for the log (which track, how wide, what a trial move left), so a sound that comes out wrong can be traced
        juce::StringArray said; juce::String logLine;
        const Vec cents = voiceCentsFromTarget (vcand.vs, voiceTargetNow());
        for (size_t j = 0; j < vcand.vs.C.size(); ++j)
        {
            said.add (voiceName (vcand.vs, j) + " (" + (voiceTargetNow().voice == (int) j ? juce::String ("the target") : centsText (cents[j])) + ")");
            if (j < vcand.vs.info.size())
            {
                const auto& inf = vcand.vs.info[j];
                logLine << (j > 0 ? "; " : "") << voiceName (vcand.vs, j) << " " << juce::String (vcand.vs.means()[j], 1) << " c, on " << channelName (inf.channel) << " (share " << juce::String (inf.share, 2)
                        << "), width " << juce::String (inf.width, 1) << " c, line swing " << juce::String (inf.wobble, 1) << " c, trial move left " << (inf.left >= 0.0 ? juce::String (100.0 * inf.left, 1) + " %" : juce::String ("not measured"))
                        << (inf.followOwn ? ", followed on its own tracks" : "");
            }
        }
        if (host.log) host.log ("Re-HarmoniSer: voices found on " + noteName (vcand.vs.midi) + " at " + fmtTime (vcand.vs.t0) + " (cents from that note at A = " + juce::String (vcand.vs.a4, 1) + " Hz"
                                + (vcand.ref.measured ? ", measured from " + secsText (vcand.ref.span) + (vcand.ref.weak ? " - too little to trust" : "") : juce::String (", as set")) + "): " + logLine);
        setStatus (juce::String ((int) out->C.size()) + (out->C.size() == 1 ? " voice found: " : " voices found: ") + said.joinIntoString (", ")
                   + ". Choose what to move to, tick the voices to move, Audition to hear it, then Apply correction.");
    });
}

/** Is voice j of a Section ReFinement move changed at all? It is when it goes somewhere, when its wobble is not left as played, or (3.89.0) when
    its drift is not kept whole - a ticked voice that is on the target is then still brought to it at every moment. */
static bool voiceMoves (const NoteEdit& e, size_t j)
{
    return (j < e.offs.size() && std::abs (e.offs[j]) >= 0.5) || (j < e.vwob.size() && std::abs (e.vwob[j] - 1.0) > 0.005) || (j < e.vdrift.size() && e.vdrift[j] < 0.995);
}

bool ReHarmoniserEditor::makeVoiceEdit (NoteEdit& e) const
{
    if (! vcand.has || voiceRows.size() != vcand.vs.C.size()) return false;
    e.isVoices = true; e.vs = vcand.vs; e.vis = seeGainsDb(); e.vto = voiceTargetNow(); e.vref = vcand.ref;
    e.vticks.assign (voiceRows.size(), false);
    e.vfar.assign (voiceRows.size(), 1.0); e.vwob.assign (voiceRows.size(), 1.0); e.vdrift.assign (voiceRows.size(), 1.0);
    for (size_t j = 0; j < voiceRows.size(); ++j)
    {
        e.vticks[j] = voiceRows[j]->tick.getToggleState() && e.vto.voice != (int) j;
        if (e.vticks[j]) { e.vfar[j] = voiceRows[j]->farBar.getValue() / 100.0; e.vwob[j] = voiceRows[j]->wob.getValue() / 100.0; e.vdrift[j] = voiceRows[j]->drift.getValue() / 100.0; }      // (only a ticked voice's own settings count)
    }
    e.offs = voiceOffsets (e.vs, e.vto, e.vticks, e.vfar);
    for (size_t j = 0; j < e.offs.size(); ++j) if (voiceMoves (e, j)) return true;       // (a ticked voice that is on the target, with its wobble and its drift as played, moves nowhere)
    return false;
}

juce::String ReHarmoniserEditor::voiceReport (const NoteEdit& e) const
{
    juce::StringArray whole, part; double worst = 0.0;
    for (size_t j = 0; j < e.offs.size() && j < e.vs.info.size(); ++j)
    {
        if (! voiceMoves (e, j) || e.vs.info[j].left < 0.0) continue;
        if (e.vs.info[j].partly()) { part.add (voiceName (e.vs, j)); worst = juce::jmax (worst, e.vs.info[j].left); } else whole.add (voiceName (e.vs, j));
    }
    juce::String s;
    if (! part.isEmpty())
    {
        const juce::String f (fractionWords (worst));
        s << f.substring (0, 1).toUpperCase() << f.substring (1) << " of " << part.joinIntoString (" and ") << " is still at its old pitch (it cannot be moved whole).";
    }
    if (! whole.isEmpty()) s << (s.isEmpty() ? "" : " ") << whole.joinIntoString (" and ") << " moved whole.";
    return s;
}

void ReHarmoniserEditor::previewVoices()
{
    if (busy) return;
    NoteEdit e;
    if (! makeVoiceEdit (e)) { setStatus (vcand.has ? "Nothing would move: tick a voice to move (a ticked voice that is on the target, with Wobble and Drift at 100 %, stays as it is)." : "Press Find voices first, then tick the voices to move.", true); return; }
    vcand.preview = true;
    const juce::String rep = voiceReport (e);
    renderAndSet (true, [this, rep] { setStatus ("Playing the voices moved. " + (rep.isEmpty() ? juce::String() : rep + " ") + "Apply correction keeps it; Original compares."); afterAudition(); });
}

void ReHarmoniserEditor::applyVoices()
{
    if (busy) return;
    NoteEdit e;
    if (! makeVoiceEdit (e)) { setStatus (vcand.has ? "Nothing to apply: tick a voice to move (a ticked voice that is on the target, with Wobble and Drift at 100 %, stays as it is)." : "Nothing to apply: press Find voices, tick the voices to move, then Apply correction.", true); return; }
    e.id = nextId++;
    int moved = 0; size_t only = 0; for (size_t j = 0; j < e.offs.size(); ++j) if (voiceMoves (e, j)) { ++moved; only = j; }
    e.t0 = e.vs.t0; e.t1 = e.vs.t1;
    e.label = moved == 1 ? voiceName (e.vs, only) + " " + centsText (e.offs[only]) + " at " + fmtTime (e.t0)
                         : "Voices at " + fmtTime (e.t0) + "   " + juce::String (moved) + " moved";
    const juce::String rep = voiceReport (e);
    if (host.log)
    {
        juce::String l = "Re-HarmoniSer: voices at " + fmtTime (e.t0) + " moved to " + (e.vto.voice >= 0 ? "where " + voiceName (e.vs, (size_t) e.vto.voice) + " is"
                                                                                                     : noteName (e.vs.midi) + " at A = " + juce::String (e.vto.a4, 1) + " Hz") + ":";
        for (size_t j = 0; j < e.offs.size(); ++j)
            if (voiceMoves (e, j))
                l << " " << voiceName (e.vs, j) << " " << juce::String (e.offs[j], 1) << " c (" << (int) std::lround (100.0 * e.vfar[j]) << " % of the way, wobble " << (int) std::lround (100.0 * e.vwob[j])
                  << " %, drift " << (int) std::lround (100.0 * e.vdrift[j]) << " %);";
        host.log (l + (rep.isEmpty() ? juce::String() : " " + rep));
    }
    edits.push_back (e); undone.clear();
    vcand = VCand(); rebuildVoiceRows();
    cand = Cand(); view->clearSelection(); nameBox.setText ("", false); hist.clear(); histPos = 0;
    rebuildEditsList(); updateInfo();
    renderAndSet (false, [this, rep] { setStatus ("Applied (it is in Corrected Notes). " + (rep.isEmpty() ? juce::String() : rep + " ") + "Space plays; Original compares."); });
}

void ReHarmoniserEditor::discardVoices()
{
    const bool wasHeard = vcand.preview && hostState == HostState::CorrectedWithPending;
    vcand = VCand(); rebuildVoiceRows(); updateButtons();
    if (wasHeard) renderAndSet (cand.has || bcand.has);
}

void ReHarmoniserEditor::loadVoicesAsPending (const NoteEdit& e)
{
    vcand = VCand(); vcand.has = true; vcand.vs = e.vs; vcand.preview = true; vcand.ref = e.vref;
    rebuildVoiceTargets (&e.vto);
    rebuildVoiceRows();
    for (size_t j = 0; j < voiceRows.size() && j < e.vticks.size(); ++j)
    {
        voiceRows[j]->tick.setToggleState (e.vticks[j], juce::dontSendNotification);
        if (j < e.vfar.size()) voiceRows[j]->farBar.setValue (100.0 * e.vfar[j], juce::dontSendNotification);
        if (j < e.vwob.size()) voiceRows[j]->wob.setValue (100.0 * e.vwob[j], juce::dontSendNotification);
        if (j < e.vdrift.size() && e.vticks[j]) voiceRows[j]->drift.setValue (100.0 * e.vdrift[j], juce::dontSendNotification);
    }
    updateVoiceTexts();
    rebuildEditsList(); openSection (2); setStatus ("Taken back out of Corrected Notes. Change the ticks, then Apply correction again.");
    renderAndSet (true);
}

void ReHarmoniserEditor::checkStep (const juce::String& what)
{
    // 4.2.21, "see": the channels the See mixer hides are not analysed until they are shown. Waits for the picture, says which channels it has,
    // shows the hidden ones (their M buttons, as a click would), waits again, and compares the picture with one made of every channel at once.
    if (what.startsWith ("see"))
    {
        const int step = what.substring (3).getIntValue();
        juce::Component::SafePointer<ReHarmoniserEditor> self (this);
        auto later = [self] (int next, int ms = 80) { juce::Timer::callAfterDelay (ms, [self, next] { if (self != nullptr) self->checkStep ("see" + juce::String (next)); }); };
        if (orig == nullptr || spec == nullptr || busy || analysing || seeDirty) { later (step); return; }       // (still loading, analysing, or about to add the picture up again)
        auto log = [] (const juce::String& t, bool ok) { juce::Logger::writeToLog ("check: see mixer - " + t + (ok ? ": as it should be" : ": WRONG")); };
        const size_t n = seeStrips.size();
        int have = 0, hidden = 0; for (size_t c = 0; c < n; ++c) { if (spec->has (c)) ++have; if (seeStrips[c]->m.getToggleState()) ++hidden; }
        if (step == 0)
        {
            bool right = n >= 2 && hidden >= 1;
            for (size_t c = 0; c < n; ++c) right = right && spec->has (c) == ! seeStrips[c]->m.getToggleState();
            log ("opened with " + juce::String (hidden) + " of " + juce::String ((int) n) + " channels hidden: " + juce::String (have) + " analysed", right && pictureGainsLin().size() == n);
            for (size_t c = 0; c < n; ++c) if (seeStrips[c]->m.getToggleState()) seeStrips[c]->m.triggerClick();
            later (1, 200);
            return;
        }
        if (step == 1)
        {
            Spectrogram whole; whole.build (spansOf (*orig), sr, spec->detail);
            log ("the hidden channels shown: " + juce::String (have) + " of " + juce::String ((int) n) + " analysed now, and the picture is the one made of every channel at once",
                 have == (int) n && hidden == 0 && whole.db == spec->db && whole.low == spec->low && whole.ref == spec->ref && seeGainsLin().empty());
            if (n >= 2) seeStrips[0]->s.triggerClick();                                           // (the first alone: kept too)
            later (2, 200);
            return;
        }
        if (step == 2)
        {
            log ("the first channel alone (S): the others are out of the picture, all of them still analysed", n >= 2 && seeStrips[0]->s.getToggleState() && have == (int) n && shownChannels()[0] == 1 && shownChannels()[1] == 0);
            seeAllBtn.triggerClick();
            later (3, 200);
            return;
        }
        log ("Show all channels: no M, no S", hidden == 0 && ! seeStrips[0]->s.getToggleState() && seeGainsLin().empty());
        return;
    }
    if (orig == nullptr || ! what.startsWith ("voices")) return;
    // two made-up voices on a G4: a wide one 23 cents under the written note at a measured (and thin) A4, a single line 6 cents above it
    VoiceSet vs; vs.t0 = 0.3; vs.t1 = juce::jmax (1.2, juce::jmin (dur, 2.4)); vs.midi = 67; vs.a4 = 445.6; vs.fT = midiHz (67, 445.6);
    for (double t = vs.t0 + 0.3; t < vs.t1 - 0.3 + 1e-9; t += 0.15) vs.ts.push_back (t);
    vs.C = { Vec (vs.ts.size(), -23.0), Vec (vs.ts.size(), 6.0) }; vs.strength = { 0.89, 1.0 };
    VoiceInfo a; a.channel = 0; a.share = 0.83; a.named = true; a.width = 22.0; a.wobble = 7.0; a.left = 0.18; a.own = { 0 };
    VoiceInfo b; b.channel = orig->size() > 1 ? 1 : 0; b.share = 0.94; b.named = true; b.width = 6.0; b.wobble = 5.0; b.left = 0.01; b.own = { b.channel }; b.followOwn = true;
    vs.info = { a, b };
    vcand = VCand(); vcand.has = true; vcand.vs = vs; vcand.ref.measured = true; vcand.ref.weak = true; vcand.ref.span = 5.2; vcand.ref.note = 2.7;
    VoiceTarget measured; measured.a4 = vs.a4;
    rebuildVoiceTargets (what == "voices-steer" ? &measured : nullptr);
    rebuildVoiceRows(); openSection (2); updateButtons();
}

void ReHarmoniserEditor::strokeBegin()
{
    if (busy) return;
    bcand = BCand(); bcand.has = false;
    bcand.b.rt = brushTRow.s.getValue(); bcand.b.rc = brushCRow.s.getValue(); bcand.b.amount = brushAmtRow.s.getValue() / 100.0; bcand.b.harm = brushHarm.getToggleState();
}

void ReHarmoniserEditor::strokePoint (double t, double hz)
{
    bcand.b.pts.push_back ({ t, hz });
    view->repaint();
}

void ReHarmoniserEditor::strokeEnd()
{
    if (bcand.b.pts.empty()) return;
    if (bcand.b.pts.size() == 1) bcand.b.pts.push_back ({ bcand.b.pts[0].first + 0.02, bcand.b.pts[0].second });
    bcand.has = true; auditionStale = true;
    setStatus ("Stroke painted. Change the radius or Amount if you like, then Audition (Space to listen) and Erase (apply).");
    updateButtons(); view->repaint();
}

void ReHarmoniserEditor::brushChanged()
{
    if (! bcand.has) return;
    bcand.b.rt = brushTRow.s.getValue(); bcand.b.rc = brushCRow.s.getValue(); bcand.b.amount = brushAmtRow.s.getValue() / 100.0; bcand.b.harm = brushHarm.getToggleState();
    if (hostState == HostState::CorrectedWithPending) auditionStale = true;
    view->repaint();
}

void ReHarmoniserEditor::applyBrush()
{
    if (! bcand.has || busy) return;
    NoteEdit e; e.id = nextId++; e.isBrush = true; e.brush = bcand.b;
    const auto rg = brushRegion (e.brush);
    e.t0 = rg.first; e.t1 = rg.second;
    e.label = "Erase at " + fmtTime (rg.first) + "   " + juce::String (rg.second - rg.first, 1) + " s";
    edits.push_back (e); undone.clear();
    bcand = BCand(); view->repaint();
    rebuildEditsList(); updateInfo();
    renderAndSet (false, [this] { setStatus ("Erased and added to Corrected Notes. Press Space to listen; Original compares."); });
}

void ReHarmoniserEditor::discardBrush()
{
    const bool wasHeard = hostState == HostState::CorrectedWithPending;
    bcand = BCand(); view->repaint(); updateButtons();
    if (wasHeard) renderAndSet (cand.has);
}

void ReHarmoniserEditor::loadBrushAsPending (const NoteEdit& e)
{
    bcand = BCand(); bcand.has = true; bcand.b = e.brush;
    brushTRow.s.setValue (e.brush.rt, juce::dontSendNotification); brushCRow.s.setValue (e.brush.rc, juce::dontSendNotification);
    brushAmtRow.s.setValue (e.brush.amount * 100.0, juce::dontSendNotification); brushHarm.setToggleState (e.brush.harm, juce::dontSendNotification);
    rebuildEditsList(); openSection (3); setStatus ("Taken back out of Corrected Notes. Change it, then Erase (apply) again.");
    renderAndSet (false);
}

void ReHarmoniserEditor::deselect()
{
    const bool wasHeard = hostState == HostState::CorrectedWithPending;
    cand = Cand(); view->clearSelection(); nameBox.setText ("", false); hist.clear(); histPos = 0; measuring = false;
    updateInfo(); updateButtons();
    if (wasHeard) renderAndSet (false);
}

void ReHarmoniserEditor::clearChanges()
{
    params = Params(); inHistory = true; syncSliders(); inHistory = false;
    if (cand.has) { hist.clear(); hist.push_back ({ params }); histPos = 0; replan(); } else updateButtons();
}

void ReHarmoniserEditor::undoStep()
{
    if (cand.has && histPos > 0)
    {
        --histPos; params = hist[histPos].p; inHistory = true; syncSliders(); inHistory = false; replan(); return;
    }
    if (! cand.has && ! edits.empty())
    {
        undone.push_back (edits.back()); edits.pop_back(); rebuildEditsList(); renderAndSet (false); updateButtons(); view->repaint();
    }
}

void ReHarmoniserEditor::redoStep()
{
    if (cand.has && histPos + 1 < hist.size())
    {
        ++histPos; params = hist[histPos].p; inHistory = true; syncSliders(); inHistory = false; replan(); return;
    }
    if (! cand.has && ! undone.empty())
    {
        edits.push_back (undone.back()); undone.pop_back(); rebuildEditsList(); renderAndSet (false); updateButtons(); view->repaint();
    }
}

void ReHarmoniserEditor::loadAsPending (const NoteEdit& e)
{
    cand = Cand(); cand.has = true; cand.t0 = e.t0; cand.t1 = e.t1; cand.fLo = e.fLo; cand.fHi = e.fHi; cand.ts = e.ts; cand.f0 = e.f0; cand.nb = e.nb; cand.nbActive = e.nbActive; cand.midi = e.midi;
    a4 = e.a4; refMeasured = false; a4Box.setText (juce::String (a4, 1), false); params = e.params; midiLocked = true; partial = 1; partialBox.setSelectedId (1, juce::dontSendNotification);
    inHistory = true; syncSliders(); inHistory = false; hist.clear(); hist.push_back ({ params }); histPos = 0;
    replan(); view->setSelection (cand.t0, cand.t1, midiOf (cand.fLo, a4), midiOf (cand.fHi, a4));
    rebuildEditsList(); openSection (1); setStatus ("Taken back out of Corrected Notes. Change it, then Apply correction again.");
    renderAndSet (false);
}

void ReHarmoniserEditor::rebuildEditsList()
{
    editsList->setSize (juce::jmax (100, editsView.getWidth() - 14), editsList->getHeight()); editsList->rebuild();
    sections[5]->header.setButtonText ("Corrected Notes" + juce::String (edits.empty() ? "" : " (" + juce::String ((int) edits.size()) + ")"));
}

void ReHarmoniserEditor::audition()
{
    if (! cand.has || busy) return;
    renderAndSet (true, [this] { setStatus ("Playing the correction. Press Original to hear it without the changes."); afterAudition(); });
}

void ReHarmoniserEditor::afterAudition()
{
    if (! autoPlayNext) return;
    autoPlayNext = false;
    if (playT < 0) togglePlay();
}

void ReHarmoniserEditor::auditionAny()
{
    if (busy || hostBusy) return;
    if (playT >= 0 && host.stop) host.stop();
    if (brushMode() && bcand.has) { autoPlayNext = true; brushAuditionBtn.onClick(); return; }
    if (openIdx == 2 && vcand.has) { autoPlayNext = true; previewVoices(); return; }
    if (cand.has) { autoPlayNext = true; audition(); return; }
    if (bcand.has) { autoPlayNext = true; brushAuditionBtn.onClick(); return; }
    if (vcand.has) { autoPlayNext = true; previewVoices(); return; }
    setStatus ("Nothing to audition yet: draw a box round a note, or paint a stroke in Erase ReBrush.", true);
}

void ReHarmoniserEditor::setProgress (double fraction, const juce::String& text)
{
    if (fraction < -1.0) { if (! busy) bar.setVisible (false); extProgress = false; if (text.isNotEmpty()) setStatus (text); return; }
    extProgress = true; bar.setVisible (true);
    if (! busy) { progressValue = juce::jlimit (0.0, 1.0, fraction); if (text.isNotEmpty()) status.setText (text + "...", juce::dontSendNotification); }
}

void ReHarmoniserEditor::toggleOriginal()
{
    if (busy) return;
    originalMode = originalBtn.getToggleState();
    if (originalMode)
    {
        if (host.setCorrected) host.setCorrected (nullptr, [this] (const juce::String& e) { if (e.isNotEmpty()) setStatus (e, true); else setStatus ("Original: none of the changes are heard."); });
    }
    else renderAndSet (hostState == HostState::CorrectedWithPending, [this] { setStatus ("The changes are heard again."); });
}

void ReHarmoniserEditor::togglePlay()
{
    if (orig == nullptr || busy || hostBusy) return;
    if (playT >= 0) { if (host.stop) host.stop(); return; }
    // a correction that was changed after the last Audition has to be made again before it can be heard
    if (hostState == HostState::CorrectedWithPending && auditionStale && (cand.has || bcand.has || vcand.has)) { renderAndSet (true, [this] { togglePlay(); }); return; }
    const bool useLoop = looping && loopIn >= 0 && loopOut > loopIn;
    double from = useLoop ? loopIn : cueT, to = useLoop ? loopOut : dur;
    if (isolating && cand.has && ! useLoop && hostState == HostState::CorrectedWithPending) { from = juce::jmax (0.0, cand.t0 - isoPreRow.s.getValue()); to = juce::jmin (dur, cand.t1 + isoPostRow.s.getValue()); }
    if (host.play) host.play (from, to, looping);
}

void ReHarmoniserEditor::writeBack()
{
    if (busy || hostBusy) return;
    if (cand.has || bcand.has || (vcand.has && vcand.preview)) { setStatus ("A correction is not applied yet: press Apply correction / Erase (apply), or Deselect / Discard stroke, first.", true); return; }
    if (! hasAppliedChanges())
    {
        if (host.leaveUnchangedOk && host.writeBack) { host.writeBack(); return; }                 // an untouched stream of an Out / In pair is simply left as it is
        setStatus ("Nothing has been changed yet. Press Cancel to close.", true); return;
    }
    if (hostState == HostState::Corrected && ! originalMode) { if (host.writeBack) host.writeBack(); return; }
    renderAndSet (false, [this] { if (host.writeBack) host.writeBack(); });
}

// ---------------------------------------------------------------------------------------------------- the layout
void ReHarmoniserEditor::setChannelNames (const juce::StringArray& n)
{
    chanNames = n;
    if (orig != nullptr) rebuildSeeStrips();
}

void ReHarmoniserEditor::setSeeState (std::vector<char> muted, std::vector<char> soloed)
{
    seeInitM = std::move (muted); seeInitS = std::move (soloed);
    if (orig != nullptr) { rebuildSeeStrips(); seeChanged(); }
}

void ReHarmoniserEditor::seeButtonsChanged()
{
    seeInitM.assign (seeStrips.size(), 0); seeInitS.assign (seeStrips.size(), 0);
    for (size_t c = 0; c < seeStrips.size(); ++c)
    {
        seeInitM[c] = seeStrips[c]->m.getToggleState() && ! (c < ltcCh.size() && ltcCh[c]) ? 1 : 0;      // (a timecode channel is hidden whenever it is found: nothing to keep)
        seeInitS[c] = seeStrips[c]->s.getToggleState() ? 1 : 0;
    }
    if (host.seeKept) host.seeKept (seeInitM, seeInitS);
}

std::vector<char> ReHarmoniserEditor::shownChannels() const
{
    const auto db = seeGainsDb();
    std::vector<char> shown (seeStrips.size(), (char) 1);
    if (db.size() == shown.size()) for (size_t c = 0; c < db.size(); ++c) shown[c] = db[c] > -99.0 ? 1 : 0;
    return shown;
}

Vec ReHarmoniserEditor::pictureGainsLin() const
{
    Vec lin = seeGainsLin();
    if (spec == nullptr) return lin;
    bool missing = false;
    for (size_t c = 0; c < spec->gain.size(); ++c) if (! spec->has (c)) missing = true;
    if (! missing) return lin;
    if (lin.size() != spec->gain.size()) lin.assign (spec->gain.size(), 1.0);
    for (size_t c = 0; c < lin.size(); ++c) if (! spec->has (c)) lin[c] = 0.0;
    return lin;
}

void ReHarmoniserEditor::rebuildSeeStrips()
{
    seeStrips.clear(); seeHolder.removeAllChildren();
    const size_t n = orig != nullptr ? orig->size() : 0;
    for (size_t c = 0; c < n; ++c)
    {
        auto st = std::make_unique<SeeStrip>();
        st->name.setText ((int) c < chanNames.size() ? chanNames[(int) c] : "Ch " + juce::String ((int) c + 1), juce::dontSendNotification);
        styleLabel (st->name, cText, 12.0f);
        styleButton (st->m); styleButton (st->s); st->m.setClickingTogglesState (true); st->s.setClickingTogglesState (true);
        st->m.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffb04a3a)); st->s.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffc9a227));
        st->m.setTooltip ("Hide this channel from the picture (and from measuring). It does not change what you hear, and a correction still goes to it. A channel hidden when the window opens is not analysed until it is shown - with many channels the picture is there much sooner. What is hidden is remembered with the project.");
        if (c < seeInitM.size() && seeInitM[c]) st->m.setToggleState (true, juce::dontSendNotification);      // (4.2.21: as it was left the last time - host.seeKept)
        if (c < seeInitS.size() && seeInitS[c]) st->s.setToggleState (true, juce::dontSendNotification);
        if (c < ltcCh.size() && ltcCh[c]) { st->m.setToggleState (true, juce::dontSendNotification); st->m.setTooltip ("This channel is timecode, not music, so it is hidden from the picture and from measuring. A correction never changes it."); }
        st->s.setTooltip ("Show only the soloed channels in the picture (and measure with them). It does not change what you hear.");
        styleSlider (st->g, -24, 12, 0.5, 0.0, " dB"); st->g.setDoubleClickReturnValue (true, 0.0);
        st->g.setTooltip ("How bright this channel is in the picture. It does not change what you hear.");
        st->m.onClick = [this] { seeButtonsChanged(); seeChanged(); }; st->s.onClick = [this] { seeButtonsChanged(); seeChanged(); }; st->g.onValueChange = [this] { seeChanged(); };
        seeHolder.addAndMakeVisible (st->name); seeHolder.addAndMakeVisible (st->m); seeHolder.addAndMakeVisible (st->s); seeHolder.addAndMakeVisible (st->g);
        seeStrips.push_back (std::move (st));
    }
    // 4.2.21: every channel back in the picture with one click (with 48 strips, un-hiding them one by one is no way back)
    styleButton (seeAllBtn);
    seeAllBtn.setTooltip ("Every channel in the picture again: all the M and S buttons off (a timecode channel stays hidden). Channels that were hidden are analysed now.");
    seeAllBtn.onClick = [this]
    {
        for (size_t c = 0; c < seeStrips.size(); ++c)
        {
            seeStrips[c]->s.setToggleState (false, juce::dontSendNotification);
            if (! (c < ltcCh.size() && ltcCh[c])) seeStrips[c]->m.setToggleState (false, juce::dontSendNotification);
        }
        seeButtonsChanged(); seeChanged();
    };
    seeHolder.addAndMakeVisible (seeAllBtn);
    layoutSeeStrips();
}

void ReHarmoniserEditor::layoutSeeStrips()
{
    const int w = juce::jmax (150, seeView.getWidth() - (seeView.isVerticalScrollBarShown() ? 14 : 0));
    seeHolder.setSize (w, (int) seeStrips.size() * 28 + 4 + 28);
    seeAllBtn.setBounds (0, 2, w, 24);                                  // (4.2.21)
    int y = 2 + 28;
    for (auto& st : seeStrips)
    {
        auto r = juce::Rectangle<int> (0, y, w, 26); y += 28;
        st->name.setBounds (r.removeFromLeft (62)); st->m.setBounds (r.removeFromLeft (26).reduced (0, 2)); r.removeFromLeft (2); st->s.setBounds (r.removeFromLeft (26).reduced (0, 2)); r.removeFromLeft (4);
        st->g.setBounds (r);
    }
}

Vec ReHarmoniserEditor::seeGainsDb() const
{
    bool anySolo = false, anyShown = false;
    for (auto& st : seeStrips) if (st->s.getToggleState()) anySolo = true;
    Vec g;
    for (auto& st : seeStrips)
    {
        const bool shown = ! st->m.getToggleState() && (! anySolo || st->s.getToggleState());
        if (shown) anyShown = true;
        g.push_back (shown ? st->g.getValue() : -100.0);
    }
    if (! anyShown) return {};                         // everything hidden: treat as flat rather than a blank picture
    bool flat = true; for (double v : g) if (v != 0.0) flat = false;
    if (flat) return {};
    return g;
}

Vec ReHarmoniserEditor::seeGainsLin() const
{
    const auto db = seeGainsDb(); Vec lin;
    if (db.empty()) return lin;
    lin.assign (db.size(), 1.0); for (size_t c = 0; c < db.size(); ++c) lin[c] = db[c] <= -99.0 ? 0.0 : std::pow (10.0, db[c] / 20.0);
    return lin;
}

void ReHarmoniserEditor::seeChanged() { seeDirty = true; seeDirtyAt = juce::Time::getMillisecondCounter(); }

void ReHarmoniserEditor::recombine()
{
    if (spec == nullptr || busy) return;
    seeDirty = false;
    // 4.2.21: a channel the See mixer shows now that was hidden when the picture was made has not been analysed: that first (on a job thread,
    // beside the picture in use - Spectrogram::analyse changes nothing of it), then it is brought in here and the picture added up again
    {
        const auto shown = shownChannels();
        std::vector<size_t> missing;
        for (size_t c = 0; c < shown.size() && c < spec->gain.size(); ++c) if (shown[c] != 0 && ! spec->has (c)) missing.push_back (c);
        if (! missing.empty() && orig != nullptr && orig->size() == spec->gain.size())
        {
            auto sp = spec; auto audio = orig;
            auto made = std::make_shared<std::vector<Spectrogram::Channel>> (missing.size());
            startJob ("Analysing " + juce::String ((int) missing.size()) + (missing.size() == 1 ? " channel that is shown now" : " channels that are shown now"),
                      [sp, audio, missing, made] (Worker& w) -> juce::String
            {
                const auto spans = spansOf (*audio);
                const std::shared_ptr<const Spectrogram> ro = sp;                // (read only here)
                std::atomic<bool> stop { false }; std::atomic<int> done { 0 };
                std::mutex lock; std::string why;
                const Hooks h = w.hooks();
                parallelFor (missing.size(), [&] (size_t i)
                {
                    if (stop) return;
                    try { (*made)[i] = ro->analyse (spans[missing[i]], h); h.report ("Analysing the channels shown now", (double) ++done / (double) missing.size()); }
                    catch (const Cancelled&) { stop = true; }
                    catch (const std::exception& e) { std::lock_guard<std::mutex> g (lock); why = e.what(); stop = true; }
                });
                if (stop) return why.empty() ? juce::String ("Cancelled.") : juce::String (why);
                return {};
            },
            [this, sp, missing, made] (const juce::String& err)
            {
                if (err.isNotEmpty()) { setStatus (err == "Cancelled." ? juce::String ("Cancelled: the channels just shown are not in the picture yet. Click one of their M or S buttons to try again.") : "Could not analyse the channels: " + err, err != "Cancelled."); return; }
                if (sp != spec) return;                                           // (the picture was made anew meanwhile: with what is shown now)
                for (size_t i = 0; i < missing.size(); ++i) sp->put (missing[i], std::move ((*made)[i]));
                recombine();                                                      // (none is missing now: the picture added up at the mixer's levels)
            });
            return;
        }
    }
    Vec lin = seeGainsLin(); if (lin.size() != spec->gain.size()) lin.assign (spec->gain.size(), 1.0);
    auto sp = spec; auto res = std::make_shared<std::pair<std::shared_ptr<Mix>, double>>();
    startJob ("Updating the picture", [sp, lin, res] (Worker&) -> juce::String
    {
        sp->setGains (lin);
        *res = { makeMix (*sp), sp->ref };
        return {};
    },
    [this, res] (const juce::String& err)
    {
        if (err.isNotEmpty()) { setStatus (err, true); return; }
        mix = res->first; refDb = res->second; view->dirty = true; view->repaint();
        setStatus ("The picture is updated. The See mixer only changes the picture, not what you hear.");
    });
}

void ReHarmoniserEditor::openSection (int idx)
{
    openIdx = idx;
    for (size_t i = 0; i < sections.size(); ++i) sections[i]->header.isOpen = ((int) i == idx);
    // the View block folds away while a section is open (there is not room for both) and comes back when it closes
    if (idx >= 0 && viewOpen) { viewOpen = false; viewAuto = true; }
    else if (idx < 0 && viewAuto) { viewOpen = true; viewAuto = false; }
    if (viewHeader != nullptr) viewHeader->isOpen = viewOpen;
    layoutSections(); repaint();
}

void ReHarmoniserEditor::updateButtons()
{
    const bool idle = ! busy && ! hostBusy;
    const bool haveAudio = orig != nullptr && mix != nullptr;
    playBtn.setEnabled (haveAudio && idle); stopBtn.setEnabled (haveAudio);
    originalBtn.setEnabled (idle && (hasAppliedChanges() || cand.has || bcand.has)); 
    voiceFindBtn.setEnabled (idle && cand.has); voiceApplyBtn.setEnabled (idle && vcand.has); voiceDiscardBtn.setEnabled (vcand.has);
    brushApplyBtn.setEnabled (idle && bcand.has); brushDiscardBtn.setEnabled (bcand.has);
    applyBtn.setEnabled (idle && cand.has); auditionBtn.setEnabled (idle && (cand.has || bcand.has || vcand.has));
    deselectBtn.setEnabled (cand.has); clearBtn.setEnabled (cand.has);
    undoBtn.setEnabled (idle && ((cand.has && histPos > 0) || (! cand.has && ! edits.empty())));
    redoBtn.setEnabled (idle && ((cand.has && histPos + 1 < hist.size()) || (! cand.has && ! undone.empty())));
    detectBtn.setEnabled (idle && haveAudio); remeasureBtn.setEnabled (idle && cand.has); togetherBtn.setEnabled (idle && cand.has); upBtn.setEnabled (cand.has); downBtn.setEnabled (cand.has);
    writeBtn.setEnabled (idle && haveAudio);
}

void ReHarmoniserEditor::layoutSections()
{
    // (the right-hand panel is laid out by resized(); this just repeats it when a section opens or closes)
    resized();
}

void ReHarmoniserEditor::resized()
{
    if (chartPanel != nullptr) chartPanel->setBounds (getLocalBounds().reduced (juce::jmax (10, (getWidth() - 760) / 2), juce::jmax (10, (getHeight() - 360) / 2)));
    auto r = getLocalBounds().reduced (8);
    auto bottom = r.removeFromBottom (64); r.removeFromBottom (6);
    auto side = r.removeFromRight (336); r.removeFromRight (8);
    view->setBounds (r);
    // transport
    auto t = bottom.removeFromTop (30);
    startBtn.setBounds (t.removeFromLeft (38)); t.removeFromLeft (3); playBtn.setBounds (t.removeFromLeft (50)); t.removeFromLeft (3); stopBtn.setBounds (t.removeFromLeft (44)); t.removeFromLeft (3); endBtn.setBounds (t.removeFromLeft (38)); t.removeFromLeft (3);
    loopBtn.setBounds (t.removeFromLeft (44)); t.removeFromLeft (10); auditionBtn.setBounds (t.removeFromLeft (84)); t.removeFromLeft (6); originalBtn.setBounds (t.removeFromLeft (84)); t.removeFromLeft (6); isoBtn.setBounds (t.removeFromLeft (76)); t.removeFromLeft (16);
    cancelBtn.setBounds (t.removeFromRight (90)); t.removeFromRight (8); writeBtn.setBounds (t.removeFromRight (170)); t.removeFromRight (16);
    bar.setBounds (t.reduced (0, 5));
    status.setBounds (bottom.reduced (0, 2));
    // right-hand panel (the look of the original: bold titles with thin lines, the View block at the bottom)
    auto s = side.reduced (8, 0);
    ruleYs.clear(); ruleX0 = side.getX(); ruleX1 = side.getRight();
    s.removeFromTop (4);
    noteSelTitle.setBounds (s.removeFromTop (30)); ruleYs.push_back (s.getY()); s.removeFromTop (8);
    { auto b = s.removeFromTop (30);
      nameBox.setBounds (b.removeFromLeft (80).reduced (0, 1)); b.removeFromLeft (8);
      downBtn.setBounds (b.removeFromLeft (38)); b.removeFromLeft (4); upBtn.setBounds (b.removeFromLeft (38)); b.removeFromLeft (8);
      nameCap.setBounds (b); }
    s.removeFromTop (6);
    { auto b = s.removeFromTop (30); fromCap.setBounds (b.removeFromLeft (38)); setBtn.setBounds (b.removeFromRight (50)); b.removeFromRight (6);
      const int half = (b.getWidth() - 28) / 2; fromBox.setBounds (b.removeFromLeft (half).reduced (0, 1)); toCap.setBounds (b.removeFromLeft (28).withTrimmedLeft (4)); toBox.setBounds (b.reduced (0, 1)); }
    s.removeFromTop (6);
    noteInfo.setBounds (s.removeFromTop (textHeight (noteInfo, s.getWidth(), 58)));
    { const bool tip = tipLabel.isVisible(); auto b = s.removeFromTop (tip ? 44 : 0);
      if (tip) { tipLabel.setBounds (b.removeFromTop (18)); tipUse.setBounds (b.removeFromLeft (110).reduced (0, 1)); b.removeFromLeft (6); tipIgnore.setBounds (b.removeFromLeft (80).reduced (0, 1)); } }
    s.removeFromTop (4);
    { auto b = s.removeFromTop (26); remeasureBtn.setBounds (b.removeFromLeft (130)); b.removeFromLeft (6); togetherBtn.setBounds (b.removeFromLeft (juce::jmin (150, b.getWidth()))); }      // (3.80.0)
    s.removeFromTop (6);
    ruleYs.push_back (s.getY()); s.removeFromTop (2);
    // the View block at the bottom
    {
        const int viewH = viewOpen ? 34 + 8 * 28 + 6 + 70 : 36;
        auto viewArea = s.removeFromBottom (viewH); ruleYs.push_back (viewArea.getY()); s.removeFromBottom (4);
        auto a = viewArea; a.removeFromTop (2);
        viewHeader->setBounds (a.removeFromTop (32));
        for (auto* k : { (juce::Component*) &loopCap, (juce::Component*) &loopClearBtn, (juce::Component*) &zoomCap, (juce::Component*) &zoomTIn, (juce::Component*) &zoomTOut, (juce::Component*) &pitchCap,
                         (juce::Component*) &zoomPIn, (juce::Component*) &zoomPOut, (juce::Component*) &linesRow.cap, (juce::Component*) &linesRow.s, (juce::Component*) &opacityRow.cap, (juce::Component*) &opacityRow.s,
                         (juce::Component*) &gainRow.cap, (juce::Component*) &gainRow.s, (juce::Component*) &contrastRow.cap, (juce::Component*) &contrastRow.s, (juce::Component*) &keyRow.cap, (juce::Component*) &keyRow.s,
                         (juce::Component*) &detailCap, (juce::Component*) &detailBox, (juce::Component*) &hueCap, hueWheel.get() }) k->setVisible (viewOpen);
        if (viewOpen)
        {
            auto l0 = a.removeFromTop (28); loopCap.setBounds (l0.removeFromLeft (112)); loopClearBtn.setBounds (l0.reduced (0, 1));
            auto z = a.removeFromTop (28); zoomCap.setBounds (z.removeFromLeft (76)); zoomTIn.setBounds (z.removeFromLeft (40).reduced (0, 1)); z.removeFromLeft (4); zoomTOut.setBounds (z.removeFromLeft (40).reduced (0, 1)); z.removeFromLeft (10);
            pitchCap.setBounds (z.removeFromLeft (40)); zoomPIn.setBounds (z.removeFromLeft (32).reduced (0, 1)); z.removeFromLeft (4); zoomPOut.setBounds (z.removeFromLeft (32).reduced (0, 1));
            auto rw = [&] (Row& rr) { auto q = a.removeFromTop (28); rr.cap.setBounds (q.removeFromLeft (112)); rr.s.setBounds (q); };
            rw (linesRow); rw (opacityRow); rw (gainRow); rw (contrastRow); rw (keyRow);
            auto d = a.removeFromTop (28); detailCap.setBounds (d.removeFromLeft (112)); detailBox.setBounds (d.reduced (0, 1));
            auto w = a.removeFromTop (70); hueCap.setBounds (w.removeFromLeft (112).withHeight (28)); hueWheel->setBounds (w.removeFromLeft (70).reduced (0, 1));
        }
    }
    // the sections: headers always, the open one's body between them
    for (auto* k : { (juce::Component*) &a4Cap, (juce::Component*) &a4Box, (juce::Component*) &detectBtn, (juce::Component*) &refMode, (juce::Component*) &refInfo, (juce::Component*) &chartBtn }) k->setVisible (openIdx == 0);
    const int order[] = { 0, 1, 2, 3, 5, 4 };                  // as in the original: Corrected Notes last of the five, the See mixer after it
    for (int oi = 0; oi < (int) sections.size(); ++oi)
    {
        const int i = order[oi];
        auto& sec = *sections[(size_t) i];
        sec.header.setBounds (s.removeFromTop (32));
        const bool open = openIdx == i;
        if (i == 1)
        {
            const bool adv = advancedBtn.getToggleState();
            for (auto* k : sec.kids) k->setVisible (open);
            for (auto* k : { (juce::Component*) &strengthRow.cap, (juce::Component*) &strengthRow.s, (juce::Component*) &keepRow.cap, (juce::Component*) &keepRow.s, (juce::Component*) &smoothRow.cap, (juce::Component*) &smoothRow.s,
                             (juce::Component*) &easeRow.cap, (juce::Component*) &easeRow.s, (juce::Component*) &holdRow.cap, (juce::Component*) &holdRow.s, (juce::Component*) &bwRow.cap, (juce::Component*) &bwRow.s,
                             (juce::Component*) &partialBox, (juce::Component*) &matchBox, (juce::Component*) &isoPreRow.cap, (juce::Component*) &isoPreRow.s, (juce::Component*) &isoPostRow.cap, (juce::Component*) &isoPostRow.s }) k->setVisible (open && adv);
            if (open)
            {
                const int h = 26 * 2 + 26 + (adv ? 26 * 8 + 26 + 24 : 0) + 30 + 30 + 6;
                auto b = s.removeFromTop (juce::jmin (h, s.getHeight()));
                auto rw = [&] (Row& rr) { auto q = b.removeFromTop (26); rr.cap.setBounds (q.removeFromLeft (112)); rr.s.setBounds (q); };
                rw (moveRow); rw (snapRow);
                {
                    auto q = b.removeFromTop (26);
                    advancedBtn.setBounds (q.removeFromLeft (110));
                    oneVoiceBox.setBounds (q);
                }
                if (adv) { rw (strengthRow); rw (keepRow); rw (smoothRow); rw (easeRow); rw (holdRow); rw (bwRow); rw (isoPreRow); rw (isoPostRow); partialBox.setBounds (b.removeFromTop (26).reduced (0, 1)); matchBox.setBounds (b.removeFromTop (24)); }
                b.removeFromTop (4);
                auto b1 = b.removeFromTop (28); applyBtn.setBounds (b1.removeFromLeft (118)); b1.removeFromLeft (4); deselectBtn.setBounds (b1);
                b.removeFromTop (2);
                auto b2 = b.removeFromTop (28); clearBtn.setBounds (b2.removeFromLeft (110)); b2.removeFromLeft (4); undoBtn.setBounds (b2.removeFromLeft (80)); b2.removeFromLeft (4); redoBtn.setBounds (b2);
            }
            s.removeFromTop (open ? 4 : 0);
        }
        else if (i == 0)
        {
            if (open)
            {
                auto b = s.removeFromTop (juce::jmin (sec.bodyH, s.getHeight()));
                auto q = b.removeFromTop (28); a4Cap.setBounds (q.removeFromLeft (92)); detectBtn.setBounds (q.removeFromRight (70)); q.removeFromRight (4); a4Box.setBounds (q.reduced (0, 1));
                b.removeFromTop (3); refMode.setBounds (b.removeFromTop (26)); b.removeFromTop (3); refInfo.setBounds (b.removeFromTop (24)); chartBtn.setBounds (b.removeFromTop (26).removeFromLeft (150));
                s.removeFromTop (4);
            }
        }
        else if (i == 3)
        {
            for (auto* k : sec.kids) k->setVisible (open);
            if (open)
            {
                const int hh = textHeight (brushHelp, s.getWidth(), 48);
                auto b = s.removeFromTop (juce::jmin (hh + 26 * 3 + 26 + 30 + 8, s.getHeight()));
                brushHelp.setBounds (b.removeFromTop (hh)); 
                auto rw = [&] (Row& rr) { auto q = b.removeFromTop (26); rr.cap.setBounds (q.removeFromLeft (92)); rr.s.setBounds (q); };
                rw (brushTRow); rw (brushCRow); rw (brushAmtRow);
                brushHarm.setBounds (b.removeFromTop (24)); b.removeFromTop (4);
                auto b1 = b.removeFromTop (28); brushApplyBtn.setBounds (b1.removeFromLeft (110)); b1.removeFromLeft (4); brushDiscardBtn.setBounds (b1);
                s.removeFromTop (4);
            }
        }
        else if (i == 2)
        {
            // 3.87.0: once voices are found the help gives way to them - what to move to, the target in full, a row per voice, and (when a ticked voice cannot
            // be moved whole) the warning with its button. The rows scroll when there are more of them than there is room for; the rest always shows.
            const bool found = vcand.has && ! voiceRows.empty();
            const bool warn = found && voiceWarn.getText().isNotEmpty(), steer = warn && voiceSteerTo >= 0;
            voiceHelp.setVisible (open && ! found); voiceFindBtn.setVisible (open); voiceApplyBtn.setVisible (open); voiceDiscardBtn.setVisible (open);
            voiceTarget.setVisible (open && found); voiceInfo.setVisible (open && found); voiceRowsView.setVisible (open && found);
            voiceWarn.setVisible (open && warn); voiceSteerBtn.setVisible (open && steer);
            if (open)
            {
                const int hh = found ? 0 : textHeight (voiceHelp, s.getWidth(), 50);
                const int ih = found ? textHeight (voiceInfo, s.getWidth(), 20) - 4 : 0, wh = warn ? textHeight (voiceWarn, s.getWidth(), 20) - 4 : 0;      // (the lines sit close: every pixel counts on a small screen)
                const int fixedH = hh + (found ? 28 + ih + wh + (steer ? 26 : 0) : 0) + 2 + 28 + 4;
                int rowsWant = 0; if (found) for (auto& r : voiceRows) rowsWant += r->height();
                const int rowsH = found ? juce::jlimit (juce::jmin (rowsWant, VoiceRowC::kOpenHeight), rowsWant, s.getHeight() - fixedH) : 0;
                auto b = s.removeFromTop (juce::jmin (fixedH + rowsH, s.getHeight()));
                if (! found) voiceHelp.setBounds (b.removeFromTop (hh));
                if (found)
                {
                    voiceTarget.setBounds (b.removeFromTop (28).reduced (0, 1));
                    voiceInfo.setBounds (b.removeFromTop (ih));
                    voiceRowsView.setBounds (b.removeFromTop (rowsH));
                    const int rw = voiceRowsView.getWidth() - (rowsWant > rowsH ? 12 : 0);
                    voiceRowsHolder.setSize (juce::jmax (100, rw), rowsWant);
                    int y = 0; for (auto& r : voiceRows) { r->setBounds (0, y, voiceRowsHolder.getWidth(), r->height()); y += r->height(); }
                    if (warn) voiceWarn.setBounds (b.removeFromTop (wh));
                    if (steer) voiceSteerBtn.setBounds (b.removeFromTop (26));
                }
                b.removeFromTop (2);
                // 3.88.0: the three buttons share one line (Find voices had one to itself), which is the room a ticked voice's own controls take
                auto b1 = b.removeFromTop (28); voiceFindBtn.setBounds (b1.removeFromLeft (96)); b1.removeFromLeft (4); voiceApplyBtn.setBounds (b1.removeFromLeft (128)); b1.removeFromLeft (4); voiceDiscardBtn.setBounds (b1.removeFromLeft (84));
                s.removeFromTop (4);
            }
        }
        else if (i == 4)
        {
            seeView.setVisible (open);
            if (open)
            {
                const int want = (int) seeStrips.size() * 28 + 6 + 28;       // (4.2.21: and the Show all channels button above the strips)
                const int h = juce::jlimit (40, juce::jmax (40, s.getHeight() - 70), want);
                seeView.setBounds (s.removeFromTop (h)); s.removeFromTop (4);
                layoutSeeStrips();
            }
        }
        else
        {
            editsView.setVisible (open);
            if (open)
            {
                const int rest = s.getHeight();
                editsView.setBounds (s.removeFromTop (juce::jmax (40, rest))); editsList->setSize (juce::jmax (100, editsView.getWidth() - 14), editsList->getHeight()); editsList->rebuild();
            }
        }
    }
}

void ReHarmoniserEditor::paint (juce::Graphics& g)
{
    g.fillAll (cPanel);
    g.setColour (cLine); g.drawRect (getLocalBounds(), 1);
    for (int y : ruleYs) g.drawHorizontalLine (y, (float) ruleX0 + 8.0f, (float) ruleX1 - 8.0f);
}

bool ReHarmoniserEditor::keyPressed (const juce::KeyPress& k)
{
    const auto c = k.getTextCharacter();
    if (k == juce::KeyPress::escapeKey && chartPanel != nullptr) { closeChart(); return true; }
    if (k == juce::KeyPress::spaceKey) { if (! (host.spaceIsTaken && host.spaceIsTaken())) togglePlay(); return true; }     // (the Space that stops a recording must not also start playback here)
    if (k.getModifiers().isCtrlDown() && (c == 'z' || c == 'Z' || k.getKeyCode() == 'Z')) { if (k.getModifiers().isShiftDown()) redoStep(); else undoStep(); return true; }
    if (c == '1') { loopIn = playT >= 0 ? playT : cueT; if (loopOut <= loopIn) loopOut = -1.0; view->repaint(); return true; }
    if (c == '2') { loopOut = playT >= 0 ? playT : cueT; view->repaint(); return true; }
    if (c == '5') { loopIn = loopOut = -1.0; view->repaint(); return true; }
    if (c == 'l' || c == 'L') { looping = ! looping; loopBtn.setToggleState (looping, juce::dontSendNotification); return true; }
    if (k == juce::KeyPress::rightKey) { view->zoomTime (0.7, 0.5 * (view->vt0 + view->vt1)); return true; }
    if (k == juce::KeyPress::leftKey) { view->zoomTime (1.4, 0.5 * (view->vt0 + view->vt1)); return true; }
    if (k == juce::KeyPress::downKey) { view->zoomPitch (0.7, 0.5 * (view->vm0 + view->vm1)); return true; }
    if (k == juce::KeyPress::upKey) { view->zoomPitch (1.4, 0.5 * (view->vm0 + view->vm1)); return true; }
    if (k == juce::KeyPress::returnKey && cand.has) { applyCorrection(); return true; }
    return false;
}

void ReHarmoniserEditor::timerCallback()
{
    if (seeDirty && ! busy && spec != nullptr && juce::Time::getMillisecondCounter() - seeDirtyAt > 350) recombine();
    if (busy && worker != nullptr) { progressValue = worker->progress(); const auto st = worker->stage(); if (st.isNotEmpty()) status.setText (st + "...", juce::dontSendNotification); }
    const double p = host.playPosition ? host.playPosition() : -1.0;
    if (p != playT)
    {
        playT = p;
        if (p >= 0) view->follow (p);
        view->repaint();
    }
}
} // namespace rehar
