#pragma once
#include "AppContext.h"
#include "Uikit.h"

namespace td
{
/** fermata 4.2.4 - the take window's "Smart Organiser" box (asked for on 7 December 2026: "a little button called 'Smart Organiser' which is like a
    tick button that left click toggles on/off. It can be an oblong box that is the same width as the 'Take Length' box and sits just above it in
    the bit of space there. The left hand side will be the small tick box, then the rest of it will be a meter showing how far along processed the
    audio in that take window is ... This will obviously go back a bit each time a recording is made and it will fill up as it processes the audio
    between recording takes").

    The tick is the take window's music finder (TakeWindowDef::findMusic - the same switch as the take's right-click > Music menu, the Session
    button and the Full Session Export page). The bar is MusicFindService::Progress::fraction(): the window's takes looked at, the one in hand
    counted as far as it has got. Full: green. Standing aside (recording, Rec mode, playback): the bar is drawn dimmer and the tooltip says what
    it waits for. Right-click (4.2.6): the Smart Organiser window - SmartOrganiserPanel below. It never takes the keyboard. */
class SmartOrganiserBox : public juce::Component, public juce::SettableTooltipClient
{
public:
    SmartOrganiserBox (AppContext& a, const juce::Uuid& takeWindowId) : app (a), windowId (takeWindowId)
    {
        setWantsKeyboardFocus (false); setMouseClickGrabsKeyboardFocus (false);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        update();
    }
    /** Called from the take window's timer: draws again only when something it shows has changed. */
    void update()
    {
        bool nowOn = false; float nowFraction = 0.0f; int nowWaiting = 0, total = 0, done = 0;
        if (auto* w = app.project.findTakeWindow (windowId))
        {
            nowOn = w->findMusic;
            const auto pr = app.musicFind.progress (*w);
            nowFraction = pr.fraction(); total = pr.total; done = pr.looked + pr.unreadable;
            nowWaiting = nowOn && pr.left() > 0 ? app.musicFind.waitingFor() : 0;
        }
        const int shownPx = juce::roundToInt (nowFraction * (float) juce::jmax (1, getWidth()));
        if (nowOn != on || shownPx != fractionPx || nowWaiting != waiting || total != takes || done != takesDone)
        {
            on = nowOn; fraction = nowFraction; fractionPx = shownPx; waiting = nowWaiting; takes = total; takesDone = done;
            juce::String tip = "Smart Organiser: finds where the music starts and ends in each take here, when nothing is recording or playing.";
            if (on && takes > 0)
                tip << " " << juce::String (takesDone) << " of " << juce::String (takes) << (takes == 1 ? " take done" : " takes done")
                    << (waiting == 1 ? "; held: Rec is on." : waiting == 2 ? "; waiting: fermata is playing." : waiting == 3 ? "; waiting: recording." : ".");
            tip << " Right-click: every take window's progress.";
            setTooltip (tip);
            repaint();
        }
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (! getLocalBounds().contains (e.getPosition())) return;
        if (e.mods.isPopupMenu()) { if (app.showSmartOrganiser) app.showSmartOrganiser(); return; }      // (4.2.6: the Smart Organiser window)
        if (auto* w = app.project.findTakeWindow (windowId)) app.setFindMusic (windowId, ! w->findMusic);
        update();
    }
    void resized() override { fractionPx = -1; update(); }
    void paint (juce::Graphics& g) override
    {
        const auto b = getLocalBounds().toFloat().reduced (0.5f);
        g.setColour (theme::field); g.fillRoundedRectangle (b, 3.0f);
        // the tick box
        const float side = juce::jmin (b.getHeight() - 3.0f, 10.0f);
        const auto box = juce::Rectangle<float> (b.getX() + 2.5f, b.getCentreY() - side * 0.5f, side, side);
        g.setColour (on ? theme::accent : theme::button); g.fillRoundedRectangle (box, 2.0f);
        g.setColour (on ? theme::accent.brighter (0.4f) : theme::border); g.drawRoundedRectangle (box, 2.0f, 1.0f);
        if (on)
        {
            juce::Path tick;
            tick.startNewSubPath (box.getX() + side * 0.22f, box.getY() + side * 0.52f);
            tick.lineTo (box.getX() + side * 0.43f, box.getY() + side * 0.74f);
            tick.lineTo (box.getX() + side * 0.80f, box.getY() + side * 0.26f);
            g.setColour (juce::Colours::white); g.strokePath (tick, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        // the bar: how far this window's takes have been looked at
        const auto bar = juce::Rectangle<float> (box.getRight() + 3.5f, b.getY() + 1.0f, b.getRight() - box.getRight() - 5.0f, b.getHeight() - 2.0f);
        g.setColour (theme::window.darker (0.25f)); g.fillRoundedRectangle (bar, 2.0f);
        const bool full = on && takes > 0 && takesDone >= takes;
        if (on && fraction > 0.0f)
        {
            const auto fillColour = full ? juce::Colour (0xff2f9e58) : theme::accent;
            g.setColour (waiting != 0 ? fillColour.withMultipliedSaturation (0.45f).withMultipliedBrightness (0.75f) : fillColour);
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (bar.withWidth (juce::jmax (2.0f, bar.getWidth() * fraction)).getSmallestIntegerContainer());
            g.fillRoundedRectangle (bar, 2.0f);
        }
        g.setColour (theme::border); g.drawRoundedRectangle (bar, 2.0f, 1.0f);
        g.setColour (on ? juce::Colours::white.withAlpha (0.95f) : theme::dimText);
        // 4.2.5 ("In an ideal world the text size will be smaller so that it fits inside the green bar. It looks like it hangs outside of it a little"):
        // the words are 2 pixels lower than the bar is high, so their tails stay inside it (they were as high as the bar and a little over)
        g.setFont (juce::FontOptions (juce::jlimit (6.5f, 8.5f, bar.getHeight() - 2.0f), juce::Font::bold));
        g.drawFittedText ("Smart Organiser", bar.toNearestInt().reduced (2, 0), juce::Justification::centred, 1, 0.6f);
        g.setColour (theme::border); g.drawRoundedRectangle (b, 3.0f, 1.0f);
    }

private:
    AppContext& app;
    juce::Uuid windowId;
    bool on = false; float fraction = 0.0f; int fractionPx = -1, waiting = 0, takes = 0, takesDone = 0;
};

/** fermata 4.2.6 - the Smart Organiser window (asked for on 7 December 2026: "right clicking the box brings up a 'Smart Organiser' window that
    basically lists all the take windows in the project and shows if they are processed, processing or waiting to process with bars showing the
    progress of any processing ... just so the user can see what's going on without having to open the export window").

    One line for each take window: its tick (click the line to switch the finder on or off for it), its name, a bar of how much of it is done
    with "12 / 26" in it, and a word - Processed, Processing (with the take in hand's percentage), Waiting, Off, or No takes. Above them, what the
    finder is doing as a whole: at work, standing aside for playback or recording (and that it carries on 5 s after), held by Rec mode, or
    finished. It looks at the project four times a second and draws again only when something it shows has changed. */
class SmartOrganiserPanel : public juce::Component, private juce::Timer
{
public:
    explicit SmartOrganiserPanel (AppContext& a) : app (a), rows (*this)
    {
        addAndMakeVisible (status); addAndMakeVisible (view); addAndMakeVisible (hint);
        status.setFont (juce::FontOptions (13.5f, juce::Font::bold));
        status.setColour (juce::Label::textColourId, theme::text);
        status.setMinimumHorizontalScale (0.7f);
        hint.setFont (juce::FontOptions (12.0f));
        hint.setColour (juce::Label::textColourId, theme::dimText);
        hint.setJustificationType (juce::Justification::topLeft);
        hint.setText ("Click a take window to switch its Smart Organiser on or off. It finds where the music starts and ends in each take - never while "
                      "fermata plays or records (it carries on 5 s after), and not at all while Rec is on.", juce::dontSendNotification);
        view.setViewedComponent (&rows, false);
        view.setScrollBarsShown (true, false);
        setWantsKeyboardFocus (false); rows.setWantsKeyboardFocus (false); view.setWantsKeyboardFocus (false);
        startTimerHz (4);
        refresh (true);
        setSize (560, juce::jlimit (190, 520, 96 + (int) lines.size() * kRowH + 8));
    }
    void paint (juce::Graphics& g) override { g.fillAll (theme::window); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 8);
        status.setBounds (r.removeFromTop (22).withTrimmedRight (grid::cornerReserve));      // (clear of the pin and sun / moon buttons in the window's corner)
        hint.setBounds (r.removeFromBottom (34));
        r.removeFromTop (4); r.removeFromBottom (4);
        view.setBounds (r);
        rows.setSize (juce::jmax (100, view.getMaximumVisibleWidth()), juce::jmax (r.getHeight(), (int) lines.size() * kRowH));
    }

private:
    static constexpr int kRowH = 28;
    struct Line { juce::Uuid id; juce::String name, count, word; bool on = false, working = false, done = false; float fraction = 0.0f; };

    struct Rows : public juce::Component
    {
        explicit Rows (SmartOrganiserPanel& p) : owner (p) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (theme::field);
            const int nameW = juce::jlimit (120, 240, getWidth() * 36 / 100), wordW = juce::jlimit (110, 190, getWidth() * 30 / 100);
            for (size_t i = 0; i < owner.lines.size(); ++i)
            {
                const auto& l = owner.lines[i];
                auto r = juce::Rectangle<int> (0, (int) i * kRowH, getWidth(), kRowH);
                if (i & 1) { g.setColour (juce::Colours::white.withAlpha (0.035f)); g.fillRect (r); }
                r = r.reduced (6, 0);
                // the tick
                const auto box = r.removeFromLeft (18).withSizeKeepingCentre (13, 13).toFloat();
                g.setColour (l.on ? theme::accent : theme::button); g.fillRoundedRectangle (box, 2.5f);
                g.setColour (l.on ? theme::accent.brighter (0.4f) : theme::border); g.drawRoundedRectangle (box, 2.5f, 1.0f);
                if (l.on)
                {
                    juce::Path tick;
                    tick.startNewSubPath (box.getX() + 2.8f, box.getY() + 6.8f); tick.lineTo (box.getX() + 5.6f, box.getY() + 9.6f); tick.lineTo (box.getX() + 10.4f, box.getY() + 3.4f);
                    g.setColour (juce::Colours::white); g.strokePath (tick, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                }
                r.removeFromLeft (6);
                g.setColour (l.on ? juce::Colours::white.withAlpha (0.95f) : juce::Colour (0xff9aa3ad));
                g.setFont (juce::FontOptions (13.5f, juce::Font::bold));
                g.drawFittedText (l.name, r.removeFromLeft (nameW), juce::Justification::centredLeft, 1, 0.7f);
                r.removeFromLeft (8);
                auto word = r.removeFromRight (wordW);
                r.removeFromRight (8);
                // the bar
                const auto bar = r.withSizeKeepingCentre (r.getWidth(), 14).toFloat();
                g.setColour (theme::window.darker (0.25f)); g.fillRoundedRectangle (bar, 3.0f);
                if (l.fraction > 0.0f)
                {
                    const auto fill = l.done ? juce::Colour (0xff2f9e58) : theme::accent;
                    g.setColour (l.on ? (l.working || l.done ? fill : fill.withMultipliedSaturation (0.6f).withMultipliedBrightness (0.8f)) : juce::Colour (0xff59636e));
                    juce::Graphics::ScopedSaveState ss (g);
                    g.reduceClipRegion (bar.withWidth (juce::jmax (3.0f, bar.getWidth() * l.fraction)).getSmallestIntegerContainer());
                    g.fillRoundedRectangle (bar, 3.0f);
                }
                g.setColour (theme::border); g.drawRoundedRectangle (bar, 3.0f, 1.0f);
                g.setColour (juce::Colours::white.withAlpha (l.on ? 0.95f : 0.6f));
                g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
                g.drawFittedText (l.count, bar.toNearestInt(), juce::Justification::centred, 1, 0.7f);
                // the word
                g.setColour (! l.on ? juce::Colour (0xff9aa3ad) : l.done ? juce::Colour (0xff59c984) : l.working ? theme::accent.brighter (0.5f) : juce::Colours::white.withAlpha (0.85f));
                g.setFont (juce::FontOptions (12.5f, l.working ? juce::Font::bold : juce::Font::plain));
                g.drawFittedText (l.word, word, juce::Justification::centredLeft, 1, 0.7f);
            }
            if (owner.lines.empty())
            {
                g.setColour (juce::Colour (0xff9aa3ad)); g.setFont (juce::FontOptions (13.0f));
                g.drawText ("This project has no take windows yet.", getLocalBounds(), juce::Justification::centred, false);
            }
        }
        void mouseUp (const juce::MouseEvent& e) override
        {
            if (e.mods.isPopupMenu() || e.mouseWasDraggedSinceMouseDown()) return;
            const int i = e.y / kRowH;
            if (! juce::isPositiveAndBelow (i, (int) owner.lines.size())) return;
            const auto id = owner.lines[(size_t) i].id;
            if (auto* w = owner.app.project.findTakeWindow (id)) owner.app.setFindMusic (id, ! w->findMusic);
            owner.refresh (false);
        }
        SmartOrganiserPanel& owner;
    };

    void timerCallback() override { refresh (false); }
    void refresh (bool first)
    {
        std::vector<Line> now; juce::String sig;
        const int why = app.musicFind.waitingFor();
        int onWindows = 0, leftAll = 0;                              // the take windows switched on, and their takes still to be looked at
        for (auto& w : app.project.takeWindows)
        {
            Line l; l.id = w->id; l.name = w->name.trim().isEmpty() ? juce::String ("(no name)") : w->name.trim(); l.on = w->findMusic;
            const auto pr = app.musicFind.progress (*w);
            const int done = pr.looked + pr.unreadable;
            if (l.on) ++onWindows;
            l.fraction = pr.fraction(); l.working = pr.working; l.done = pr.total > 0 && pr.left() == 0;
            l.count = pr.total > 0 ? juce::String (done) + " / " + juce::String (pr.total) : juce::String();
            if (pr.total == 0) l.word = "No takes";
            else if (l.done) l.word = "Processed";
            else if (! l.on) l.word = done > 0 ? "Off (part done)" : "Off";
            else
            {
                leftAll += pr.left();
                if (why == 1) l.word = "Held: Rec is on";
                else if (pr.working) l.word = (why != 0 ? "Paused at " : "Processing  ") + juce::String (juce::roundToInt (pr.nowProgress * 100.0f)) + "% of a take";
                else l.word = "Waiting";
            }
            sig << l.id.toString() << l.name << (l.on ? "1" : "0") << l.count << l.word << juce::roundToInt (l.fraction * 400.0f) << "|";
            now.push_back (std::move (l));
        }
        juce::String s; auto colour = theme::text;
        if (why == 1) { s = "Rec is on: nothing is processed until it is off."; colour = theme::warn; }
        else if (leftAll == 0) s = onWindows == 0 ? "Nothing to do: click a take window to have its takes looked at."
                                                  : "Finished: every take of the take windows switched on is processed.";
        else if (why == 2) s = "Standing aside: fermata is playing. It carries on 5 s after playback stops  (" + juce::String (leftAll) + (leftAll == 1 ? " take" : " takes") + " to go).";
        else if (why == 3) s = "Standing aside: fermata is recording. It carries on 5 s after it stops  (" + juce::String (leftAll) + (leftAll == 1 ? " take" : " takes") + " to go).";
        else s = "At work: " + juce::String (leftAll) + (leftAll == 1 ? " take" : " takes") + " to go.";
        if (now.empty()) s = "No take windows.";
        sig << s;
        if (! first && sig == shown) return;
        shown = sig;
        const bool count = now.size() != lines.size();
        lines = std::move (now);
        status.setColour (juce::Label::textColourId, colour);
        status.setText (s, juce::dontSendNotification);
        if (count && ! first) resized();
        rows.repaint();
    }

    AppContext& app;
    std::vector<Line> lines;
    juce::String shown;
    juce::Label status, hint;
    juce::Viewport view;
    Rows rows;
};
} // namespace td
