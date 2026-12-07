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
    counted as far as it has got. Full: green. Standing aside (recording, Rec mode, playback, the person at work): the bar is drawn dimmer and the
    tooltip says what it waits for. It never takes the keyboard. */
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
                    << (waiting == 1 ? "; waiting: recording, or Rec is on." : waiting == 2 ? "; waiting: fermata is playing." : waiting == 3 ? "; waiting while you work." : ".");
            setTooltip (tip);
            repaint();
        }
    }
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu() || ! getLocalBounds().contains (e.getPosition())) return;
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
} // namespace td
