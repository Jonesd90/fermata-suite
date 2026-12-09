#pragma once
#include "Uikit.h"

namespace td
{
/** fermata 4.1.0 - a track's name box in the take and edit windows (asked for on 6 December 2026, with a picture: "The meters should be the full
    length of this area ... we could have the M, S, TRACK TITLE and ARM lamp all in one line (the buttons can shrink if the user makes the width of
    the area very narrow) which would allow the meter to be higher too. When off, the M button should be a dark red, the S button a dark yellow,
    and the arm button and track title just white text and a black lamp for ARM. Then when switched on, the ARM button goes red, the M button goes
    bright red and the S button goes bright yellow. If the user has a very narrow view here, the letters of the M, S and ARM buttons can be dropped
    and just a narrow lamp used instead ... there should be a sort of master M & S, pressing these will cancel all enabled mute or solo statuses").

    One line along the top - M, S, the name, and at the right-hand end ARM (take window) or nothing (edit window) - and under it the meter, as wide
    as the box and as high as the row leaves room for. The buttons get narrower as the names column does (it is 110 to 700 pixels wide), and below
    about 145 pixels they lose their letters and are lamps. Both windows lay out, draw and hit-test through here, so they cannot drift apart. */
namespace trackhead
{
struct Row
{
    juce::Rectangle<int> mute, solo, name, right, meter;    // right: the button at the right-hand end (empty when there is none)
    bool letters = true, rightLetters = true;               // false: too narrow (or too low) for writing - a lamp
};

/** 0 at the narrowest names column (110 px), 1 from 160 px up. */
inline float widthScale (int nameW) { return juce::jlimit (0.0f, 1.0f, (float) (nameW - 110) / 50.0f); }

/** The parts of a row's box. sx: the box's left edge; rightFullW: the width of the right-hand button at full size (0: none); stripe: the colour
    stripe at the left. */
inline Row row (int sx, int rowTop, int nameW, int rowH, int rightFullW, bool withMeter, int stripe = 6)
{
    Row R;
    const float t = widthScale (nameW);
    const int msW = juce::roundToInt (6.0f + 12.0f * t);                                              // 6 (a lamp) .. 18
    const int rW = rightFullW > 0 ? juce::roundToInt (8.0f + (float) (rightFullW - 8) * t) : 0;       // 8 (a lamp) .. its full width
    const int meterH = withMeter ? juce::jlimit (2, 24, rowH - 25) : 0;
    const int lineH = juce::jlimit (6, 18, rowH - meterH - (withMeter ? 5 : 4));
    const int y = rowTop + (rowH >= 24 ? 3 : 1);
    R.letters = msW >= 13 && lineH >= 10;
    R.rightLetters = rightFullW > 0 && rW >= rightFullW - 10 && lineH >= 10;
    const int x0 = sx + stripe + 4, x1 = sx + nameW - 4;
    R.mute = { x0, y, msW, lineH };
    R.solo = { x0 + msW + 2, y, msW, lineH };
    if (rW > 0) R.right = { x1 - rW, y, rW, lineH };
    const int nameL = R.solo.getRight() + 5, nameR = rW > 0 ? R.right.getX() - 4 : x1 - 2;
    R.name = { nameL, y, juce::jmax (0, nameR - nameL), lineH };
    if (withMeter) R.meter = { x0, rowTop + rowH - meterH - 2, juce::jmax (4, x1 - x0), meterH };
    return R;
}

/** The master M and S above the first row: at the same places across as the rows' own. */
inline void masters (int sx, int y, int nameW, juce::Rectangle<int>& mute, juce::Rectangle<int>& solo, bool& letters, int stripe = 6)
{
    const auto R = row (sx, y - 3, nameW, 26, 0, false, stripe);
    mute = R.mute.withY (y).withHeight (16); solo = R.solo.withY (y).withHeight (16); letters = R.letters;
}

inline juce::Colour muteOff() { return juce::Colour (0xff5c1c16); }      // dark red
inline juce::Colour muteOn()  { return juce::Colour (0xffff3b30); }      // bright red
inline juce::Colour soloOff() { return juce::Colour (0xff5e4a00); }      // dark yellow
inline juce::Colour soloOn()  { return juce::Colour (0xffffd60a); }      // bright yellow
inline juce::Colour armOff()  { return juce::Colour (0xff0b0b0c); }      // a black lamp
inline juce::Colour armOn()   { return juce::Colour (0xffe01e1e); }      // red

inline void paintKey (juce::Graphics& g, juce::Rectangle<int> r, const char* text, bool letters, juce::Colour fill, juce::Colour ink, juce::Colour edge)
{
    if (r.isEmpty()) return;
    const float rad = letters ? 3.0f : 2.0f;
    g.setColour (fill); g.fillRoundedRectangle (r.toFloat(), rad);
    g.setColour (edge); g.drawRoundedRectangle (r.toFloat().reduced (0.5f), rad, 1.0f);
    if (! letters) return;
    g.setColour (ink);
    g.setFont (juce::FontOptions (juce::jlimit (7.0f, 12.0f, juce::jmin ((float) r.getHeight() - 4.0f, (float) r.getWidth() * (std::strlen (text) > 1 ? 0.42f : 0.8f))), juce::Font::bold));
    g.drawText (text, r, juce::Justification::centred, false);
}
inline void paintMute (juce::Graphics& g, juce::Rectangle<int> r, bool on, bool letters)
{
    paintKey (g, r, "M", letters, on ? muteOn() : muteOff(), on ? juce::Colours::white : juce::Colour (0xffe6b9b4), on ? muteOn().brighter (0.5f) : muteOff().brighter (0.25f));
}
inline void paintSolo (juce::Graphics& g, juce::Rectangle<int> r, bool on, bool letters)
{
    paintKey (g, r, "S", letters, on ? soloOn() : soloOff(), on ? juce::Colours::black : juce::Colour (0xffe8dca0), on ? soloOn().brighter (0.5f) : soloOff().brighter (0.25f));
}
inline void paintArm (juce::Graphics& g, juce::Rectangle<int> r, bool on, bool letters)
{
    paintKey (g, r, "ARM", letters, on ? armOn() : armOff(), juce::Colours::white, on ? juce::Colour (0xffff8a80) : juce::Colour (0xff4a4f57));
}
/** The name: white, bold, on the one line (cut with "..." when it is longer than its room). */
inline void paintName (juce::Graphics& g, juce::Rectangle<int> r, const juce::String& name)
{
    if (r.getWidth() < 6) return;
    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (juce::jlimit (8.0f, 14.0f, (float) r.getHeight() - 3.0f), juce::Font::bold));
    g.drawText (name, r, juce::Justification::centredLeft, true);
}
/** The room of bar 'c' of 'n' in the meter's box (one bar for each channel, a pixel between them). */
inline juce::Rectangle<float> meterBar (juce::Rectangle<int> meter, int c, int n)
{
    n = juce::jmax (1, n);
    const float gap = meter.getHeight() >= 2 * n ? 1.0f : 0.0f;
    const float h = ((float) meter.getHeight() - gap * (float) (n - 1)) / (float) n;
    return { (float) meter.getX(), (float) meter.getY() + (float) c * (h + gap), (float) meter.getWidth(), h };
}
/** 4.2.13: one bar of a track's meter - what the take window has drawn since 4.1.0, now drawn here for the edit window too (asked for on
    8 December 2026: "The horizontal meters in the edit window should be the same as the ones in the take window which is perfect"): green up
    to -9 dB, amber to -2 dB, red above; a white line at the highest level of the last second and a half. 'level' and 'hold' are gains. */
inline void paintMeterBar (juce::Graphics& g, juce::Rectangle<float> mr, float level, float hold)
{
    g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRect (mr);
    const float db = juce::Decibels::gainToDecibels (level, -80.0f);
    const float fo = LevelMeter::frac (LevelMeter::kOrangeDb), fr = LevelMeter::frac (LevelMeter::kRedDb), f = LevelMeter::frac (db);
    auto seg = [&] (float a, float b, juce::Colour col) { b = juce::jmin (b, f); if (b > a) { g.setColour (col); g.fillRect (mr.getX() + mr.getWidth() * a, mr.getY(), mr.getWidth() * (b - a), mr.getHeight()); } };
    seg (0.0f, fo, juce::Colour (0xff3fbf6a)); seg (fo, fr, juce::Colour (0xffe0a800)); seg (fr, 1.0f, juce::Colour (0xffe53935));
    const float hf = LevelMeter::frac (juce::Decibels::gainToDecibels (hold, -80.0f));
    if (hf > 0.0f) { g.setColour (juce::Colours::white.withAlpha (0.8f)); g.fillRect (mr.getX() + mr.getWidth() * hf - 1.0f, mr.getY(), 1.5f, mr.getHeight()); }
}
/** The level and hold mark of one bar, moved on by one look (about 30 a second) at 'peak', the highest level since the last look: the bar
    falls back smoothly, the mark stays a second and a half. True: either moved. */
inline bool stepMeter (float& level, float& hold, juce::uint32& holdAt, float peak, juce::uint32 now)
{
    const float l0 = level, h0 = hold;
    level = juce::jmax (peak, level * 0.86f);
    if (level < 1.0e-4f) level = 0.0f;                       // (the fall ends, so a silent track stops asking to be drawn)
    if (peak >= hold || now - holdAt > 1500) { hold = peak >= hold ? peak : level; holdAt = now; }
    return std::abs (level - l0) > 1.0e-4f || std::abs (hold - h0) > 1.0e-4f;
}
} // namespace trackhead
} // namespace td
