#pragma once
/** fermata 4.2.11 - THE BARS LANE of the take and edit windows (the request is at the top of core/BarMarks.h): a thin strip above the time ruler
    with the bar marks on it, each with a faint line down the window.

    How a mark looks (asked for the same day, before the first build went out: "the bar number ... just the numbers (I think if there are hundreds
    of bars (e.g. 100 bars or 999 bars) the numbering will automatically make itself write 001 or 052, even if the user just types 1 or 52.
    Then for the repeated bit, it should be a sort of smaller font 1st, 2nd, 3rd 4th ... above the bar number ... like in Microsoft Word when you
    write 2nd and it automatically puts the 2nd in smaller letters and writes it higher"): the number alone, with as many digits as the highest
    bar number the window knows of (digitsFor; the window says what that is), and - smaller - which time through it is, its
    "st / nd / rd / th" smaller again and higher, as Word writes an ordinal.
    And, shown that: "the 1st, 2nd, 3rd etc bits could actually go directly above the bar number, rather than just high and to the right. I think
    the purple TAB they sit in should be MUCH tighter to the text with just a tiny amount of purple between the top, bottom left and right of the
    bar number displayed. They will also need to disappear and just show a few of them if the user zooms out and they begin crossing over the
    top of one another": the ordinal is a line of its own above the number (the lane is that much higher while any mark of the window has
    one: stripHeight), the tab is the text and two pixels round it, and a mark whose tab would run into the one before it is left out, line
    and all, until the window is zoomed in far enough for both (visible) - the same marks the mouse can then find.

    - Key 9 (the windows' keyPressed -> Controller::askNew): a small box opens at the playhead to type the bar number; Enter makes the mark
      there - where the playhead was when 9 was pressed, so it can be done while the music plays. Esc, or a click elsewhere: no mark.
    - Right-click a mark: change its number, add / change / take away its repeat mark ("which time through is this?"), delete it.
      Double-click: its number. Drag: move it. Right-click the bare strip: a mark there.
    The windows give it their marks through Host (a take window's belong to its takes; an edit's lie on its timeline), and the time <-> pixel
    maths. Every change ends in Host::changed: saved, and an undo step. fermata only. */
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include <limits>
#include "../core/BarMarks.h"

namespace td::barui
{
constexpr int kNumberH = 12;             // a tab with the bar number alone
constexpr int kRepeatH = 9;              // what the line above it adds: "2nd"
/** The lane's height: for the numbers alone, or - while any mark of the window has a repeat mark - with the line above them. */
inline int stripHeight (bool anyRepeat) { return 1 + kNumberH + (anyRepeat ? kRepeatH : 0) + 1; }

inline juce::Font flagFont()   { return juce::Font (juce::FontOptions (11.5f, juce::Font::bold)); }      // the bar number
inline juce::Font repeatFont() { return juce::Font (juce::FontOptions (9.5f, juce::Font::bold)); }       // the "2" of 2nd, above it
inline juce::Font suffixFont() { return juce::Font (juce::FontOptions (7.5f, juce::Font::bold)); }       // its "nd": smaller again, higher
inline juce::Colour flagColour() { return juce::Colour (0xffb9a6f2); }          // (a soft violet: the markers are amber, the listeners' comments blue)

/** How many digits bar numbers are written with when the highest one known is 'highestBar': 1 - 9 as they are, 01 - 99, 001 - 999 ... */
inline int digitsFor (int highestBar) { return highestBar >= 10000 ? 5 : highestBar >= 1000 ? 4 : highestBar >= 100 ? 3 : highestBar >= 10 ? 2 : 1; }
inline juce::String numberText (int bar, int digits) { return juce::String (bar).paddedLeft ('0', juce::jlimit (1, 5, digits)); }
/** "st", "nd", "rd" or "th" for n. */
inline juce::String suffixOf (int n) { return ordinal (n).substring (juce::String (n).length()); }

/** A tab's pieces of text and how wide each is drawn. The tab is as wide as the wider of its two lines, with kPad pixels either side. */
constexpr int kPad = 2;
struct Parts
{
    juce::String number, count, suffix;
    int wNumber = 0, wCount = 0, wSuffix = 0;
    bool hasRepeat() const { return wCount > 0; }
    int width() const { return kPad + juce::jmax (wNumber, wCount + wSuffix) + kPad; }
    int height() const { return kNumberH + (hasRepeat() ? kRepeatH : 0); }
};
inline Parts partsOf (int bar, int repeat, int digits)
{
    Parts p;
    p.number = numberText (bar, digits); p.wNumber = juce::GlyphArrangement::getStringWidthInt (flagFont(), p.number);
    if (repeat > 0)
    {
        p.count = juce::String (repeat); p.suffix = suffixOf (repeat);
        p.wCount = juce::GlyphArrangement::getStringWidthInt (repeatFont(), p.count); p.wSuffix = juce::GlyphArrangement::getStringWidthInt (suffixFont(), p.suffix);
    }
    return p;
}
inline int flagWidth (int bar, int repeat, int digits) { return partsOf (bar, repeat, digits).width(); }
/** For menus and tooltips: "040", or "040 (2nd time)". */
inline juce::String plainText (int bar, int repeat, int digits) { return numberText (bar, digits) + (repeat > 0 ? " (" + ordinal (repeat) + " time)" : juce::String()); }

/** A bar mark as the window shows it: where it is on the window's own timeline. */
struct Shown { juce::Uuid id; double seconds = 0.0; int bar = 0, repeat = 0; };

/** The marks whose tabs are shown at this zoom, from left to right: one whose tab would run into the tab before it (or stand closer than
    'gap' pixels to it) is left out - zoomed far out, a few are shown and not a heap of them on top of each other. The mark being dragged is
    always one of them. What paintFlags draws and what the mouse finds. */
inline std::vector<Shown> visible (std::vector<Shown> list, const std::function<int (double)>& xOf, int digits, const juce::Uuid& dragging, int gap = 3)
{
    std::stable_sort (list.begin(), list.end(), [] (const Shown& a, const Shown& b) { return a.seconds < b.seconds; });
    std::vector<Shown> out;
    int freeFrom = std::numeric_limits<int>::min();
    for (auto& m : list)
    {
        const int x = xOf (m.seconds);
        if (x < freeFrom && m.id != dragging) continue;
        out.push_back (m);
        freeFrom = juce::jmax (freeFrom, x + flagWidth (m.bar, m.repeat, digits) + gap);
    }
    return out;
}

/** What the strip needs of its window. */
struct Host
{
    std::function<std::vector<Shown>()> shown;                                   // every bar mark of the window
    std::function<bool (double seconds, int bar)> add;                           // a new mark at that place of the timeline; false: none can be there
    std::function<bool (const juce::Uuid&, double seconds)> moveTo;              // (while it is dragged)
    std::function<void (const juce::Uuid&, int bar, int repeat)> set;            // its number and repeat mark
    std::function<void (const juce::Uuid&)> remove;
    std::function<void()> changed;                                               // something was changed: saved, an undo step, drawn again
    std::function<juce::String (double seconds)> whyNot;                         // why no mark can be at that place ("" = one can)
    std::function<void (const juce::String&)> say;                               // a line for the person (the window's notice)
    std::function<int()> digits;                                                 // how many digits the window's bar numbers are written with (digitsFor)
};

/** The little box that asks for a number: a bar ("Bar number"), or which time through ("2 = 2nd time"). Enter keeps it; Esc or a click elsewhere
    does not. 'allowEmpty': Enter on an empty box gives 0 (the repeat mark taken away). */
class NumberBox : public juce::Component
{
public:
    NumberBox (const juce::String& title, const juce::String& current, int maxDigits, bool allowEmpty, std::function<void (int)> onNumber)
        : emptyOk (allowEmpty), done (std::move (onNumber))
    {
        addAndMakeVisible (label); addAndMakeVisible (editor);
        label.setText (title, juce::dontSendNotification); label.setFont (juce::FontOptions (12.0f));
        editor.setInputRestrictions (maxDigits, "0123456789");
        editor.setText (current, false); editor.setSelectAllWhenFocused (true);
        editor.onReturnKey = [this] { commit(); };
        editor.onEscapeKey = [this] { close(); };
        setSize (juce::jmax (170, juce::GlyphArrangement::getStringWidthInt (juce::Font (juce::FontOptions (12.0f)), title) + 20), 62);
    }
    void resized() override { label.setBounds (8, 4, getWidth() - 16, 18); editor.setBounds (8, 26, getWidth() - 16, 28); }
    void parentHierarchyChanged() override { if (isShowing()) editor.grabKeyboardFocus(); }
    void visibilityChanged() override { if (isShowing()) editor.grabKeyboardFocus(); }

private:
    void commit()
    {
        const auto t = editor.getText().trim();
        if (t.isNotEmpty() || emptyOk) { auto fn = done; const int n = t.getIntValue(); close(); if (fn) fn (n); return; }
        close();
    }
    void close() { if (auto* box = findParentComponentOfClass<juce::CallOutBox>()) box->dismiss(); }
    juce::Label label; juce::TextEditor editor; bool emptyOk; std::function<void (int)> done;
};

/** Draws the lane's tabs, with a faint line down from each: those of 'list' that have room at this zoom (visible). 'top' is the lane's y and
    'stripH' its height (stripHeight); the tabs stand on its bottom edge. Nothing is drawn left of 'leftLimit' (the names column) or outside
    g's clip. 'digits': how many the bar numbers are written with. */
inline void paintFlags (juce::Graphics& g, const std::vector<Shown>& list, const std::function<int (double)>& xOf, int leftLimit, int top, int stripH, int totalHeight,
                        const juce::Uuid& dragging, int digits)
{
    const auto clip = g.getClipBounds();
    const int bottom = top + stripH - 1;                                        // the tabs' bottom edge
    for (auto& m : visible (list, xOf, digits, dragging))
    {
        const int x = xOf (m.seconds);
        if (x < leftLimit || x > clip.getRight() + 2) continue;
        const auto parts = partsOf (m.bar, m.repeat, digits);
        const int w = parts.width();
        if (x + w < clip.getX() - 2) continue;
        const bool held = m.id == dragging;
        g.setColour (flagColour().withAlpha (held ? 0.7f : 0.32f));
        g.fillRect (x, bottom, 1, juce::jmax (0, totalHeight - bottom));
        const auto f = juce::Rectangle<int> (x, bottom - parts.height(), w, parts.height());
        g.setColour (held ? flagColour().brighter (0.3f) : flagColour());
        g.fillRoundedRectangle (f.toFloat(), 2.0f);
        g.fillRect (x, f.getY(), 1, f.getHeight());                              // (the place itself: the tab's left edge, square)
        g.setColour (juce::Colour (0xff1a1a1a));
        g.setFont (flagFont());
        g.drawText (parts.number, f.getX() + kPad, f.getBottom() - kNumberH, parts.wNumber + 2, kNumberH, juce::Justification::centredLeft, false);
        if (parts.hasRepeat())                                                   // which time through, on a line of its own above the number; its "nd" smaller and higher
        {
            const int cx = f.getX() + kPad, cy = f.getY();
            g.setFont (repeatFont()); g.drawText (parts.count, cx, cy, parts.wCount + 1, kRepeatH + 1, juce::Justification::centredLeft, false);
            g.setFont (suffixFont()); g.drawText (parts.suffix, cx + parts.wCount, cy - 1, parts.wSuffix + 2, 8, juce::Justification::centredLeft, false);
        }
    }
}

/** The mouse and the boxes. Lives inside the timeline component, which calls it first in mouseDown / mouseDrag / mouseUp and stops if it returns
    true. */
class Controller
{
public:
    Controller (juce::Component& ownerComponent, Host h, std::function<double (int)> xToSeconds, std::function<int (double)> secondsToX)
        : owner (ownerComponent), host (std::move (h)), toSeconds (std::move (xToSeconds)), toX (std::move (secondsToX)) {}

    int nameW = 0;                       // the names column's right edge now (given before each use)
    int top = 0;                         // the lane's y in the timeline
    int stripH = stripHeight (false);    // its height now (stripHeight; the window does not call the mouse while it is folded away)
    int yOffset = 0;                     // when the band is drawn at the top of a scrolled window: how far down it really is (for the boxes)

    bool inStrip (const juce::MouseEvent& e) const { return e.y >= top && e.y < top + stripH && e.x > nameW; }
    bool dragging() const { return dragId != juce::Uuid::null(); }
    const juce::Uuid& draggedId() const { return dragId; }

    bool mouseDown (const juce::MouseEvent& e)
    {
        if (! inStrip (e)) return false;
        const auto list = visible (host.shown ? host.shown() : std::vector<Shown>(), toX, digits(), dragId);      // (the marks that are drawn)
        const auto* hit = markAt (list, e.x);
        if (e.mods.isPopupMenu()) { showMenu (e, hit != nullptr ? *hit : Shown(), hit != nullptr); return true; }
        if (hit != nullptr)
        {
            if (e.getNumberOfClicks() >= 2) { askNumber (*hit); return true; }
            dragId = hit->id; grabDx = e.x - toX (hit->seconds); moved = false;
        }
        return true;                                                             // (a click on the bare strip does nothing)
    }
    bool mouseDrag (const juce::MouseEvent& e)
    {
        if (! dragging()) return false;
        if (host.moveTo && host.moveTo (dragId, juce::jmax (0.0, toSeconds (e.x - grabDx)))) { moved = true; owner.repaint(); }
        return true;
    }
    bool mouseUp (const juce::MouseEvent&)
    {
        if (! dragging()) return false;
        dragId = juce::Uuid::null();
        if (moved && host.changed) host.changed();
        moved = false; owner.repaint();
        return true;
    }

    /** Key 9, or "Add a bar mark here": asks for the bar number at that place of the timeline, and makes the mark when one is entered. */
    void askNew (double seconds)
    {
        if (const auto why = host.whyNot ? host.whyNot (seconds) : juce::String(); why.isNotEmpty()) { if (host.say) host.say (why); return; }
        juce::Component::SafePointer<juce::Component> safe (&owner);
        auto box = std::make_unique<NumberBox> ("Bar number  (just the number: 52)", juce::String(), 5, false, [this, safe, seconds] (int bar)
        {
            if (safe == nullptr) return;
            if (host.add && host.add (seconds, bar)) { if (host.changed) host.changed(); }
            else if (host.say) host.say ("No bar mark could be put there.");
        });
        launch (std::move (box), seconds, 12);
    }

private:
    const Shown* markAt (const std::vector<Shown>& l, int x) const
    {
        const Shown* hit = nullptr;
        for (auto& m : l)
        {
            const int mx = toX (m.seconds);
            if ((x >= mx && x < mx + flagWidth (m.bar, m.repeat, digits())) || std::abs (x - mx) <= 3) hit = &m;       // (the last one drawn is on top)
        }
        return hit;
    }
    void launch (std::unique_ptr<juce::Component> box, double seconds, int width)
    {
        const auto area = owner.localAreaToGlobal (juce::Rectangle<int> (toX (seconds), top + yOffset, width, stripH));
        juce::CallOutBox::launchAsynchronously (std::move (box), area, nullptr);
    }
    void askNumber (const Shown& m)
    {
        juce::Component::SafePointer<juce::Component> safe (&owner);
        const auto id = m.id; const int repeat = m.repeat;
        launch (std::make_unique<NumberBox> ("Bar number", juce::String (m.bar), 5, false, [this, safe, id, repeat] (int bar)
        {
            if (safe == nullptr) return;
            if (host.set) host.set (id, bar, repeat);
            if (host.changed) host.changed();
        }), m.seconds, flagWidth (m.bar, m.repeat, digits()));
    }
    void askRepeat (const Shown& m)
    {
        juce::Component::SafePointer<juce::Component> safe (&owner);
        const auto id = m.id; const int bar = m.bar;
        launch (std::make_unique<NumberBox> ("Which time through is this?  (2 = 2nd time)", m.repeat > 0 ? juce::String (m.repeat) : juce::String(), 2, true, [this, safe, id, bar] (int repeat)
        {
            if (safe == nullptr) return;
            if (host.set) host.set (id, bar, repeat);
            if (host.changed) host.changed();
        }), m.seconds, flagWidth (m.bar, m.repeat, digits()));
    }
    void showMenu (const juce::MouseEvent& e, const Shown on, bool onMark)
    {
        juce::PopupMenu m;
        const double at = toSeconds (e.x);
        if (onMark)
        {
            m.addSectionHeader ("Bar " + plainText (on.bar, on.repeat, digits()));
            m.addItem (1, "Change the bar number...");
            m.addItem (2, on.repeat > 0 ? "Change the repeat mark...  (" + ordinal (on.repeat) + " time)" : juce::String ("Add repeat mark..."));
            if (on.repeat > 0) m.addItem (3, "Take the repeat mark away");
            m.addSeparator();
            m.addItem (4, "Delete this bar mark");
        }
        else m.addItem (5, "Add a bar mark here...  [9 at the playhead]");
        juce::Component::SafePointer<juce::Component> safe (&owner);
        m.showMenuAsync (juce::PopupMenu::Options(), [this, safe, on, at] (int r)
        {
            if (safe == nullptr || r == 0) return;
            if (r == 1) askNumber (on);
            else if (r == 2) askRepeat (on);
            else if (r == 3) { if (host.set) host.set (on.id, on.bar, 0); if (host.changed) host.changed(); }
            else if (r == 4) { if (host.remove) host.remove (on.id); if (host.changed) host.changed(); }
            else if (r == 5) askNew (at);
        });
    }

    int digits() const { return host.digits ? host.digits() : 1; }
    juce::Component& owner;
    Host host;
    std::function<double (int)> toSeconds;
    std::function<int (double)> toX;
    juce::Uuid dragId = juce::Uuid::null();
    int grabDx = 0; bool moved = false;
};
} // namespace td::barui
