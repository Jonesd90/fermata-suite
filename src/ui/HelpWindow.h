#pragma once
#include "Uikit.h"
#include "KeyMap.h"
#include "HotKeysLines.h"
#include "HotKeysWindow.h"
#include "HelpPages.h"
#include <functional>
#include <vector>

namespace td::help
{
/** 4.2.15 - HELP ON F12. Asked for on 9 December 2026: "if the user presses f12 on their keyboard it will bring up the user manual in the
    program and have it open at the page of the thing that they are using. I.e they get stuck or don't know how to do something, the program see
    what they are using and they press the button and it pops up the relevant page."

    WHAT IT IS NOW. A window of pages, one for each window and tool of fermata, opened at the page of the window the keyboard is in. A page is:
    what the window is for (a few sentences, written here), then every key and every action with the mouse it has - taken from HotKeysLines.h, the
    list the HotKeys window shows, so a page is never behind the program, and a key that has been changed is shown as it is now. A box at the top
    finds a word in every page ("How do I ..."). The manual itself (an A4 PDF, kept apart from the program since 3.14.0) is still opened from the
    button at the bottom and from the Help menu.

    WHAT IS STILL TO COME. The manual's own chapters as the pages' text: the manual was written for 2.87.0 and is being brought up to date; when it
    is, each page's 'about' below becomes that chapter (the pages, the way they are found and F12 stay as they are).

    WHICH PAGE (pageForSection, pageForWindow): the window the keyboard is in says which list of keys it uses (keymap::KeyMap::setSection - a take
    window, an edit window, the tool that is open in it ...); a window with no list of its own (a mixer, the pitch pipe) is known by the name
    Main.cpp keeps it under ("mixer:...", "pitchpipe"). */
/** The open help window shows a page (set by the window while it is open; Main.cpp calls it when F12 is pressed again from another window). */
inline std::function<void (const juce::String&)>& showInOpenWindow() { static std::function<void (const juce::String&)> f; return f; }

class HelpComponent : public juce::Component, private juce::ListBoxModel
{
public:
    /** openManual: opens the manual's PDF; openHotKeys: the HotKeys window. */
    HelpComponent (const juce::String& pageId, std::function<void()> openManual, std::function<void()> openHotKeys)
    {
        fit::markSelfFitting (*this);                                   // (its list and its text scroll by themselves)
        heading.setFont (juce::FontOptions (18.0f, juce::Font::bold)); heading.setColour (juce::Label::textColourId, theme::text);
        addAndMakeVisible (heading);
        find.setTextToShowWhenEmpty ("Find in every page: fade, pin, bar number, export ...", theme::dimText.withAlpha (0.7f));
        find.setTooltip ("Type a word or two: every key and action whose description has them is listed, page by page. Esc: back to the page.");
        find.onTextChange = [this] { refresh(); };
        find.onEscapeKey = [this] { find.clear(); refresh(); list.grabKeyboardFocus(); };
        addAndMakeVisible (find);
        list.setModel (this); list.setRowHeight (26);
        list.setColour (juce::ListBox::backgroundColourId, theme::field);
        addAndMakeVisible (list);
        text.setMultiLine (true, true); text.setReadOnly (true); text.setScrollbarsShown (true); text.setCaretVisible (false);
        text.setColour (juce::TextEditor::backgroundColourId, theme::field);
        text.setColour (juce::TextEditor::outlineColourId, theme::border);
        text.setColour (juce::TextEditor::focusedOutlineColourId, theme::border);
        text.setLineSpacing (1.12f);
        addAndMakeVisible (text);
        manualButton.setTooltip ("Opens the Fermata manual (a PDF) in your PDF reader");
        manualButton.onClick = [openManual] { if (openManual) openManual(); };
        hotKeysButton.setTooltip ("The HotKeys window: every key of every window in one list, and where a key is changed");
        hotKeysButton.onClick = [openHotKeys] { if (openHotKeys) openHotKeys(); };
        addAndMakeVisible (manualButton); addAndMakeVisible (hotKeysButton);
        hint.setText ("F12 opens this at the page of the window you are using. F12 here, or Esc, closes it.", juce::dontSendNotification);
        hint.setFont (juce::FontOptions (12.0f)); hint.setColour (juce::Label::textColourId, theme::dimText);
        hint.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (hint);
        juce::Component::SafePointer<HelpComponent> safe (this);
        showInOpenWindow() = [safe] (const juce::String& id) { if (safe != nullptr) safe->showPage (id); };
        setSize (980, 640);
        showPage (pageId);
    }
    ~HelpComponent() override { showInOpenWindow() = nullptr; }

    void showPage (const juce::String& id)
    {
        const int i = indexOfPage (id);
        current = i >= 0 ? i : 0;
        find.clear();
        list.selectRow (current, false, true);
        refresh();
    }
    juce::String currentPage() const { return pages()[(size_t) current].id; }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        auto bottom = r.removeFromBottom (grid::btnH);
        manualButton.setBounds (bottom.removeFromLeft (190)); bottom.removeFromLeft (grid::gap);
        hotKeysButton.setBounds (bottom.removeFromLeft (110)); bottom.removeFromLeft (grid::gap);
        hint.setBounds (bottom);
        r.removeFromBottom (8);
        auto left = r.removeFromLeft (230);
        find.setBounds (left.removeFromTop (26)); left.removeFromTop (6);
        list.setBounds (left);
        r.removeFromLeft (10);
        heading.setBounds (r.removeFromTop (26)); r.removeFromTop (6);
        text.setBounds (r);
    }
    void paint (juce::Graphics& g) override { g.fillAll (theme::window); }
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k == juce::KeyPress::escapeKey) { if (auto* w = dynamic_cast<juce::DocumentWindow*> (getTopLevelComponent())) w->closeButtonPressed(); return true; }
        return false;
    }

    /** The whole page as text (also what the tests and the fit check read). */
    static juce::String pageText (const Page& p)
    {
        juce::String t;
        t << p.title << "\n\n" << juce::String (p.about).replace ("\n", "\n\n") << "\n";
        for (auto* s : p.sections)
        {
            const auto lines = linesOf (p, s);
            if (lines.empty()) continue;
            t << "\n" << s << "\n";
            for (auto* l : lines)
            {
                const auto keys = hotkeys::keysNow (*l);
                if (keys.isEmpty()) t << l->what << "\n"; else t << "  " << keys << ":  " << l->what << "\n";
            }
        }
        return t;
    }

private:
    int getNumRows() override { return (int) pages().size(); }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (! juce::isPositiveAndBelow (row, (int) pages().size())) return;
        if (selected && find.isEmpty()) { g.setColour (theme::selected); g.fillRect (0, 0, w, h); g.setColour (theme::accent); g.fillRect (0, 0, 3, h); }
        g.setColour (selected && find.isEmpty() ? theme::text : theme::dimText);
        g.setFont (juce::FontOptions (13.5f, selected && find.isEmpty() ? juce::Font::bold : juce::Font::plain));
        g.drawText (pages()[(size_t) row].title, 10, 0, w - 14, h, juce::Justification::centredLeft, true);
    }
    void selectedRowsChanged (int row) override
    {
        if (filling || ! juce::isPositiveAndBelow (row, (int) pages().size()) || (row == current && find.isEmpty())) return;
        current = row; find.clear(); refresh();
    }
    void listBoxItemClicked (int row, const juce::MouseEvent&) override
    {
        if (juce::isPositiveAndBelow (row, (int) pages().size()) && ! find.isEmpty()) { current = row; find.clear(); refresh(); }
    }

    // the text, in four voices
    void say (const juce::String& s, float size, int style, juce::Colour c)
    {
        text.setFont (juce::FontOptions (size, style)); text.setColour (juce::TextEditor::textColourId, c);
        text.moveCaretToEnd(); text.insertTextAtCaret (s);
    }
    void body (const juce::String& s)    { say (s, 14.0f, juce::Font::plain, theme::text); }
    void section (const juce::String& s) { say (s, 15.0f, juce::Font::bold, theme::accent.brighter (0.5f)); }
    void key (const juce::String& s)     { say (s, 14.0f, juce::Font::bold, theme::text); }
    void dim (const juce::String& s)     { say (s, 14.0f, juce::Font::plain, theme::dimText); }
    void line (const hotkeys::Line& l)
    {
        const auto keys = hotkeys::keysNow (l);
        if (keys.isEmpty()) { dim (juce::String (l.what) + "\n\n"); return; }
        key (keys + "\n"); dim (juce::String (l.what) + "\n\n");
    }

    void refresh()
    {
        filling = true;
        text.setReadOnly (false); text.clear();
        const auto words = juce::StringArray::fromTokens (find.getText().trim(), " ", "");
        if (words.isEmpty())
        {
            const auto& p = pages()[(size_t) current];
            heading.setText (p.title, juce::dontSendNotification);
            body (juce::String (p.about).replace ("\n", "\n\n") + "\n\n");
            for (auto* s : p.sections)
            {
                const auto lines = linesOf (p, s);
                if (lines.empty()) continue;
                section (juce::String (s) + "\n\n");
                for (auto* l : lines) line (*l);
            }
        }
        else
        {
            // every key and action whose words are all there, page by page (a line that is in two pages is listed in the first)
            heading.setText ("Found for \"" + find.getText().trim() + "\"", juce::dontSendNotification);
            std::vector<const hotkeys::Line*> seen;
            int found = 0;
            for (auto& p : pages())
            {
                bool titled = false;
                for (auto* s : p.sections)
                    for (auto* l : linesOf (p, s))
                    {
                        if (std::find (seen.begin(), seen.end(), l) != seen.end()) continue;
                        const auto hay = (hotkeys::keysNow (*l) + " " + l->what + " " + l->section).toLowerCase();
                        bool all = true;
                        for (auto& w : words) if (! hay.contains (w.toLowerCase())) { all = false; break; }
                        if (! all) continue;
                        seen.push_back (l);
                        if (! titled) { section (juce::String (p.title) + "\n\n"); titled = true; }
                        line (*l); ++found;
                    }
            }
            if (found == 0) body ("Nothing in the pages has those words. Try one word, or part of one.");
        }
        text.setReadOnly (true);
        text.setCaretPosition (0);
        text.scrollEditorToPositionCaret (0, 0);
        filling = false;
        list.repaint();
    }

    juce::Label heading, hint;
    juce::TextEditor find, text;
    juce::ListBox list;
    juce::TextButton manualButton { "Open the manual (PDF)" }, hotKeysButton { "HotKeys..." };
    int current = 0;
    bool filling = false;
};
} // namespace td::help
