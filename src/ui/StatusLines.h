#pragma once
#include "Uikit.h"

namespace td
{
/** fermata 4.1.0 (built as 4.0.1) - the main window's driver lines (asked for on 6 December 2026: "the text doesn't populate properly - you can see that it
    doesn't fit properly. I think this text can be really useful to the user. Perhaps it either needs to be written smaller, or it needs to have a
    scroll bar or it should be a sort of info bar that you can click on and it pops up temporarily with more info").

    It was a juce::Label 38 pixels high: a first line wider than the room it had was wrapped, and four lines were then drawn in the room of two,
    cut off at the top and the bottom. Now it is always two lines. Each is drawn on one line: narrowed a little if it is too long (to 85% at
    the most), and ended with "..." if it still does not fit. A notice (one long sentence) is wrapped onto the two lines the same way.

    4.1.0: before a line is narrowed it is written a little smaller (to 88%), so a line 34% too long for its room still shows whole.

    Clicking it opens a panel with everything in full (the device, the rates, the buffer, the latency, the channels, the converter, the second
    drive, the load, and any warning or notice word for word), kept up to date while it is open, with a Copy button.

    It takes the calls the Label took (setText, getText, setFont, getFont, setColour with juce::Label::textColourId), so the main window's code
    that fills it is as it was. */
class StatusLines : public juce::Component, public juce::SettableTooltipClient
{
public:
    StatusLines()
    {
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setRepaintsOnMouseActivity (true);
        setWantsKeyboardFocus (false);
        setTooltip ("Click for the full details: the audio device, its rates, buffer and latency, the channels, the load, and any warning");
    }

    /** What the panel shows: built when it opens and four times a second while it is open. A line starting "# " is a heading. */
    std::function<juce::String()> details;

    void setText (const juce::String& t, juce::NotificationType = juce::dontSendNotification) { if (t != text) { text = t; repaint(); } }
    const juce::String& getText() const noexcept { return text; }
    void setFont (const juce::Font& f) { font = f; repaint(); }
    const juce::Font& getFont() const noexcept { return font; }

    void paint (juce::Graphics& g) override
    {
        auto area = getLocalBounds();
        if (isMouseOver (true))
        {
            g.setColour (juce::Colours::white.withAlpha (0.06f));
            g.fillRoundedRectangle (area.toFloat().expanded (3.0f, 0.0f).reduced (0.0f, 1.0f), 4.0f);
        }
        area.reduce (5, 0);                                              // (the Label's own margins: the line sits where it always did)
        g.setColour (findColour (juce::Label::textColourId));
        g.setFont (font);
        const auto lines = juce::StringArray::fromLines (text);
        const int lineH = juce::roundToInt (font.getHeight() * 1.18f);
        if (lines.size() <= 1)                                           // a notice: one sentence, wrapped onto (at most) the two lines
        {
            const float w = juce::GlyphArrangement::getStringWidth (font, text);
            if (w > 1.9f * (float) area.getWidth()) g.setFont (font.withHeight (font.getHeight() * kSmallest));      // (a long one: a little smaller first)
            g.drawFittedText (text, area.withSizeKeepingCentre (area.getWidth(), 2 * lineH), juce::Justification::centredLeft, 2, kNarrowest);
            return;
        }
        auto block = area.withSizeKeepingCentre (area.getWidth(), 2 * lineH);
        for (int i = 0; i < 2; ++i)                                      // (each on its own line, never wrapped: narrowed, then cut with "...")
            drawOneLine (g, lines[i], block.removeFromTop (lineH));
    }

    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! e.mouseWasClicked() || ! details) return;
        juce::Component::SafePointer<StatusLines> safe (this);
        juce::CallOutBox::launchAsynchronously (makePanel ([safe]() -> juce::String { return safe != nullptr && safe->details ? safe->details() : juce::String(); }),
                                                getScreenBounds(), nullptr);
    }

    /** The panel a click opens, showing what 'make' gives (also what draws it in a check, off the screen). */
    static std::unique_ptr<juce::Component> makePanel (std::function<juce::String()> make) { return std::make_unique<Panel> (std::move (make)); }

private:
    static constexpr float kNarrowest = 0.85f, kSmallest = 0.88f;

    /** One line in its room: as it is if it fits; else written a little smaller (to 88% at the most - 4.1.0: the Manuscript UI's serif type is
        wider, and "it might just be a text sizing issue"), then narrowed (to 85% at the most); else, smaller and narrowed, cut after the last
        whole word that leaves room for " ..." (a single word too long for the room is cut where it must be). */
    void drawOneLine (juce::Graphics& g, const juce::String& line, juce::Rectangle<int> r) const
    {
        const float room = (float) r.getWidth();
        const float full = juce::GlyphArrangement::getStringWidth (font, line);
        if (full <= room) { g.setFont (font); g.drawText (line, r, juce::Justification::centredLeft, false); return; }
        const float smaller = juce::jmax (kSmallest, room / juce::jmax (1.0f, full));
        const auto lower = font.withHeight (font.getHeight() * smaller);
        const float smallW = juce::GlyphArrangement::getStringWidth (lower, line);
        if (smallW <= room) { g.setFont (lower); g.drawText (line, r, juce::Justification::centredLeft, false); g.setFont (font); return; }
        const auto narrow = lower.withHorizontalScale (juce::jmax (kNarrowest, room / juce::jmax (1.0f, smallW)));
        g.setFont (narrow);
        if (juce::GlyphArrangement::getStringWidth (narrow, line) <= room) { g.drawText (line, r, juce::Justification::centredLeft, false); return; }
        const juce::String dots = juce::String::fromUTF8 (" \xe2\x80\xa6");          // (" ...", as one character)
        juce::String best;
        for (int at = line.indexOfChar (' '); at > 0; at = line.indexOfChar (at + 1, ' '))
        {
            const auto head = line.substring (0, at).trimEnd();
            if (head.isEmpty()) continue;
            if (juce::GlyphArrangement::getStringWidth (narrow, head + dots) > room) break;
            best = head;
        }
        if (best.isNotEmpty()) g.drawText (best + dots, r, juce::Justification::centredLeft, false);
        else g.drawFittedText (line, r, juce::Justification::centredLeft, 1, 1.0f);       // (not even one word fits: cut where it must be)
        g.setFont (font);
    }

    /** The panel: the details in full, with headings, kept up to date; Copy puts them on the clipboard (to paste into a message). */
    class Panel : public juce::Component, private juce::Timer
    {
    public:
        explicit Panel (std::function<juce::String()> make) : build (std::move (make))
        {
            copyButton.setTooltip ("Copy these details, to paste them into a message or a note");
            copyButton.onClick = [this]
            {
                juce::StringArray plain;
                for (auto& l : juce::StringArray::fromLines (current)) plain.add (l.startsWith ("# ") ? l.substring (2).toUpperCase() : l);
                juce::SystemClipboard::copyTextToClipboard (plain.joinIntoString ("\n"));
                copyButton.setButtonText ("Copied"); copiedAt = juce::Time::getMillisecondCounter();
            };
            copyButton.setWantsKeyboardFocus (false);
            addAndMakeVisible (copyButton);
            refresh();
            startTimerHz (4);
        }
        void paint (juce::Graphics& g) override { layout.draw (g, juce::Rectangle<float> ((float) kPad, (float) kPad, (float) kTextW, layout.getHeight())); }
        void resized() override { copyButton.setBounds (getWidth() - kPad - 70, getHeight() - kPad - 24, 70, 24); }

    private:
        static constexpr int kPad = 14, kTextW = 470;
        void refresh()
        {
            const auto t = build ? build() : juce::String();
            if (t == current && getHeight() > 0) return;
            current = t;
            juce::AttributedString as;
            as.setJustification (juce::Justification::topLeft);
            as.setWordWrap (juce::AttributedString::byWord);
            const auto lines = juce::StringArray::fromLines (current);
            for (int i = 0; i < lines.size(); ++i)
            {
                const bool head = lines[i].startsWith ("# ");
                as.append ((head ? lines[i].substring (2) : lines[i]) + (i < lines.size() - 1 ? "\n" : ""),
                           juce::FontOptions (head ? 12.5f : 13.5f, head ? juce::Font::bold : juce::Font::plain),
                           head ? juce::Colour (0xff9cc4ff) : juce::Colours::white);
            }
            layout.createLayout (as, (float) kTextW);
            const int h = kPad + (int) std::ceil (layout.getHeight()) + 10 + 24 + kPad;
            if (getHeight() != h) setSize (kTextW + 2 * kPad, h); else repaint();      // (the call-out box follows a change of size)
        }
        void timerCallback() override
        {
            if (copiedAt != 0 && juce::Time::getMillisecondCounter() - copiedAt > 1500) { copiedAt = 0; copyButton.setButtonText ("Copy"); }
            refresh();
        }

        std::function<juce::String()> build;
        juce::String current;
        juce::TextLayout layout;
        juce::TextButton copyButton { "Copy" };
        juce::uint32 copiedAt = 0;
    };

    juce::String text;
    juce::Font font { juce::FontOptions (12.5f) };
};
} // namespace td
