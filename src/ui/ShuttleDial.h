#pragma once
#include "Uikit.h"
#include "../core/Shuttle.h"

namespace td
{
/** fermata 4.2.24: the shuttle dial (asked for on 18 December 2026 - core/Shuttle.h has the words, and the arithmetic of the speeds).

    Held and turned with the mouse: clockwise plays forwards, anticlockwise backwards, faster the further it is turned. Let go, it springs
    back to 12 o'clock and the sound stops. The pointer starts at 12 o'clock wherever on the dial the mouse was pressed and follows the mouse
    ROUND the dial from there (the turn of the hand, not the place of the press - a press on the lower half does not start at four times the
    speed); it stops just short of 6 o'clock either way, however far the hand goes on.

    A part of its own: it knows nothing of what it plays. Whoever owns it is asked when it is taken hold of (onGrab: false = nothing can be
    played now, and the dial stays where it is), told each time the speed changes (onSpeed) and told when it is let go (onLetGo). In 4.2.24
    it is in the Trim window; it is made so that the take and edit windows can have one later. */
class ShuttleDial : public juce::Component, public juce::SettableTooltipClient, private juce::Timer
{
public:
    ShuttleDial()
    {
        setWantsKeyboardFocus (false);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }
    std::function<bool()> onGrab;
    std::function<void (float timesNormal)> onSpeed;
    std::function<void()> onLetGo;

    bool held() const noexcept { return holding; }
    float speed() const noexcept { return holding ? shuttle::speedForAngle (pointer) : 0.0f; }
    float pointerDegrees() const noexcept { return pointer; }

    /** For tools/fit-check: as a hand would - taken hold of (if it is not), the pointer turned to 'degrees', and let go if asked. */
    void checkTurn (float degrees, bool letGo)
    {
        if (! holding) grab();
        if (holding) { pointer = juce::jlimit (-shuttle::kFullDeg, shuttle::kFullDeg, degrees); tell(); }
        if (letGo) release();
    }

    void paint (juce::Graphics& g) override
    {
        const auto area = getLocalBounds().toFloat().reduced (2.0f);
        const float d = juce::jmin (area.getWidth(), area.getHeight()), r = d * 0.5f;
        const auto c = area.getCentre();
        const bool on = isEnabled();
        const float shown = holding ? pointer : drawn;
        const float v = shuttle::speedForAngle (shown);
        const auto toRad = [] (float deg) { return juce::degreesToRadians (deg); };

        g.setColour (theme::wellDark.withAlpha (on ? 1.0f : 0.5f));
        g.fillEllipse (c.x - r, c.y - r, d, d);
        // the scale: where it stands still (12 o'clock), normal speed (3 and 9), four times (the two ends)
        g.setColour (theme::dimText.withAlpha (on ? 0.9f : 0.4f));
        for (float deg : { 0.0f, shuttle::kNormalDeg, -shuttle::kNormalDeg, shuttle::kFullDeg, -shuttle::kFullDeg })
        {
            const float sn = std::sin (toRad (deg)), cs = std::cos (toRad (deg));
            const float in = deg == 0.0f ? r - 7.0f : r - 5.0f;
            g.drawLine (c.x + sn * in, c.y - cs * in, c.x + sn * (r - 1.0f), c.y - cs * (r - 1.0f), deg == 0.0f ? 2.0f : 1.2f);
        }
        // how far it is turned: an arc from 12 o'clock to the pointer
        if (std::abs (shown) >= shuttle::kDeadDeg)
        {
            juce::Path arc;
            arc.addCentredArc (c.x, c.y, r - 3.0f, r - 3.0f, 0.0f, 0.0f, toRad (shown), true);
            g.setColour ((shown < 0.0f ? theme::warn : theme::accent).withAlpha (on ? 1.0f : 0.4f));
            g.strokePath (arc, juce::PathStrokeType (3.0f));
        }
        g.setColour (theme::border.withAlpha (on ? 1.0f : 0.5f));
        g.drawEllipse (c.x - r + 0.5f, c.y - r + 0.5f, d - 1.0f, d - 1.0f, 1.0f);
        // the pointer
        {
            const float sn = std::sin (toRad (shown)), cs = std::cos (toRad (shown));
            g.setColour ((holding ? theme::playhead : theme::text).withAlpha (on ? 1.0f : 0.4f));
            g.drawLine (c.x + sn * (r * 0.50f), c.y - cs * (r * 0.50f), c.x + sn * (r - 3.0f), c.y - cs * (r - 3.0f), 2.5f);
            g.fillEllipse (c.x + sn * (r - 6.0f) - 3.0f, c.y - cs * (r - 6.0f) - 3.0f, 6.0f, 6.0f);
        }
        // the speed, in the middle
        g.setColour ((holding ? theme::text : theme::dimText).withAlpha (on ? 1.0f : 0.4f));
        g.setFont (juce::FontOptions (juce::jlimit (9.0f, 12.0f, r * 0.36f), juce::Font::bold));
        const auto middle = juce::Rectangle<float> (c.x - r * 0.62f, c.y - 8.0f, r * 1.24f, 16.0f).toNearestInt();
        if (holding && v != 0.0f) g.drawText ("x" + juce::String (std::abs (v), std::abs (v) < 1.0f ? 2 : 1), middle, juce::Justification::centred);
        else g.drawText (holding ? "0" : "", middle, juce::Justification::centred);
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! isEnabled() || e.mods.isPopupMenu()) return;
        grab();
        haveRaw = rawAt (e, lastRaw);
    }
    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! holding) return;
        float raw = 0.0f;
        if (! rawAt (e, raw)) return;                                   // (too near the middle to say which way the hand points)
        if (haveRaw) pointer = shuttle::turned (pointer, lastRaw, raw);
        lastRaw = raw; haveRaw = true;
        tell();
    }
    void mouseUp (const juce::MouseEvent&) override { release(); }

private:
    void grab()
    {
        if (holding) return;
        if (onGrab && ! onGrab()) return;
        holding = true; pointer = 0.0f; told = 0.0f; stopTimer();
        repaint();
    }
    void release()
    {
        if (! holding) return;
        drawn = pointer;
        holding = false; pointer = 0.0f;
        if (told != 0.0f) { told = 0.0f; if (onSpeed) onSpeed (0.0f); }
        if (onLetGo) onLetGo();
        startTimerHz (60);                                               // the pointer springs back (the sound has stopped already)
        repaint();
    }
    void tell()
    {
        const float v = shuttle::speedForAngle (pointer);
        if (v != told) { told = v; if (onSpeed) onSpeed (v); }
        repaint();
    }
    void timerCallback() override
    {
        drawn *= 0.6f;
        if (std::abs (drawn) < 1.0f) { drawn = 0.0f; stopTimer(); }
        repaint();
    }
    /** The mouse's angle about the middle of the dial: degrees clockwise from 12 o'clock, -180 .. 180. False within a few pixels of the middle. */
    bool rawAt (const juce::MouseEvent& e, float& degrees) const
    {
        const auto c = getLocalBounds().toFloat().getCentre();
        const float dx = e.position.x - c.x, dy = e.position.y - c.y;
        if (dx * dx + dy * dy < 16.0f) return false;
        degrees = juce::radiansToDegrees (std::atan2 (dx, -dy));
        return true;
    }

    bool holding = false, haveRaw = false;
    float pointer = 0.0f, drawn = 0.0f, lastRaw = 0.0f, told = 0.0f;
};
} // namespace td
