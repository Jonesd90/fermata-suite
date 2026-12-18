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
    juce::Rectangle<int> under;                             // 4.2.22: the line under the name line - the meter, or the edit window's lane label (empty: neither)
    bool letters = true, rightLetters = true;               // false: too narrow (or too low) for writing - a lamp
};

/** 4.2.22 (asked for on 18 December 2026, with a picture of tall tracks - the name at the top of its box, the meter at the bottom, far apart:
    "like there is an imaginary line in the middle of the box (vertically) and the M and S box and the track title sit just above it and the
    meter sits just below it and as the track height scales bigger and smaller, the two lines always sit either side of that central strip
    (where possible)").

    Where a box's two lines stand: the name line (lineH high) and the line under it (underH high - the meter, or the lane's label). Either side of
    the middle of the box, kHalfGap pixels from it, for as long as the box has the room. A lower box has them where they always were: the under
    line at the bottom (bottomGap from the box's lower edge) with the name line close above it, and the name line never higher than its old place
    at the top - so at the heights the windows open with, nothing has moved. */
constexpr int kHalfGap = 2;
struct Lines { int nameY = 0, underY = 0; };
inline Lines lines (int rowTop, int rowH, int lineH, int underH, int bottomGap)
{
    const int top = rowTop + (rowH >= 24 ? 3 : 1);                       // the name line's old place: as high as it goes
    const int low = rowTop + rowH - underH - bottomGap;                  // the under line's old place: as low as it goes
    if (underH <= 0) return { top, low };
    const int underY = juce::jmin (low, rowTop + rowH / 2 + kHalfGap);
    return { juce::jmax (top, underY - 2 * kHalfGap - lineH), underY };
}

/** 0 at the narrowest names column (110 px), 1 from 160 px up. */
inline float widthScale (int nameW) { return juce::jlimit (0.0f, 1.0f, (float) (nameW - 110) / 50.0f); }

/** The parts of a row's box. sx: the box's left edge; rightFullW: the width of the right-hand button at full size (0: none); stripe: the colour
    stripe at the left. labelH (4.2.22; only without the meter): the height of another line under the name line - the edit window's lane label -
    which stands kLabelGap above the box's lower edge when the box is low. */
constexpr int kLabelGap = 4;
inline Row row (int sx, int rowTop, int nameW, int rowH, int rightFullW, bool withMeter, int stripe = 6, int labelH = 0)
{
    Row R;
    const float t = widthScale (nameW);
    const int msW = juce::roundToInt (6.0f + 12.0f * t);                                              // 6 (a lamp) .. 18
    const int rW = rightFullW > 0 ? juce::roundToInt (8.0f + (float) (rightFullW - 8) * t) : 0;       // 8 (a lamp) .. its full width
    const int meterH = withMeter ? juce::jlimit (2, 24, rowH - 25) : 0;
    const int lineH = juce::jlimit (6, 18, rowH - meterH - (withMeter ? 5 : 4));
    const auto L = withMeter ? lines (rowTop, rowH, lineH, meterH, 2) : lines (rowTop, rowH, lineH, labelH, kLabelGap);      // (4.2.22: either side of the middle)
    const int y = L.nameY;
    R.letters = msW >= 13 && lineH >= 10;
    R.rightLetters = rightFullW > 0 && rW >= rightFullW - 10 && lineH >= 10;
    const int x0 = sx + stripe + 4, x1 = sx + nameW - 4;
    R.mute = { x0, y, msW, lineH };
    R.solo = { x0 + msW + 2, y, msW, lineH };
    if (rW > 0) R.right = { x1 - rW, y, rW, lineH };
    const int nameL = R.solo.getRight() + 5, nameR = rW > 0 ? R.right.getX() - 4 : x1 - 2;
    R.name = { nameL, y, juce::jmax (0, nameR - nameL), lineH };
    if (withMeter) R.under = R.meter = { x0, L.underY, juce::jmax (4, x1 - x0), meterH };
    else if (labelH > 0) R.under = { x0, L.underY, juce::jmax (4, x1 - x0), labelH };
    return R;
}

/** 4.2.22 (asked for on 18 December 2026: "I think I also need more of a defining line between each audio track in the left side bit. Maybe a
    solid line there to distinguish between each audio track"): the line under a track's box, right across the names column - one solid, light
    colour whatever the track's own, two pixels thick (one when the boxes are very low). Drawn last, over whatever else the box shows. */
inline void paintDivider (juce::Graphics& g, int sx, int rowBottom, int nameW, int rowH)
{
    const int th = rowH >= 26 ? 2 : 1;
    g.setColour (juce::Colour (0xffc9d3df));
    g.fillRect (sx, rowBottom - th, nameW, th);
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
/** One bar of a track's meter, in the take window and the edit window. 'level' and 'hold' are gains.
    4.2.13: drawn here for both windows (it was the take window's own): green up to -9 dB, amber to -2 dB, red above, a white line at the highest
    level of the last second and a half.
    4.2.20 (asked for on 15 December 2026, with a picture of a mixing desk's meters: "can the audio track meters in the take and edit windows look a
    bit more like these ones? (no numbers needed and these are obviously vertical and we need them to be horizontal in fermata"): the look of those,
    lying on its side - a near-black well; the bar a deep green while the level is low and a bright green from -30 dB up (then amber and red where
    they always were: LevelMeter::kOrangeDb, kRedDb); the hold mark a short bright piece of the bar's own colour, standing clear of the bar while
    the level has fallen; and at the far end, a pixel apart, a small clip light of its own - dark red, amber while the last second and a half
    reached the red part, bright red when it reached full scale. A stereo track is two of them, one above the other (meterBar). */
inline void paintMeterBar (juce::Graphics& g, juce::Rectangle<float> mr, float level, float hold)
{
    const juce::Colour well (0xff0a110c), deep (0xff1e8f3c), bright (0xff37e25c), amber (0xfff4a21f), red (0xffec3b31);
    constexpr float kBrightDb = -30.0f;
    const float lightW = mr.getWidth() >= 36.0f ? juce::jlimit (3.0f, 6.0f, mr.getHeight()) : 0.0f;      // (a very short meter has no room for the light)
    const auto bar = mr.withTrimmedRight (lightW > 0.0f ? lightW + 1.0f : 0.0f);
    g.setColour (well); g.fillRect (bar);
    const float db = juce::Decibels::gainToDecibels (level, -80.0f), hdb = juce::Decibels::gainToDecibels (hold, -80.0f);
    const float fb = LevelMeter::frac (kBrightDb), fo = LevelMeter::frac (LevelMeter::kOrangeDb), fr = LevelMeter::frac (LevelMeter::kRedDb), f = LevelMeter::frac (db);
    auto seg = [&] (float a, float b, juce::Colour col) { b = juce::jmin (b, f); if (b > a) { g.setColour (col); g.fillRect (bar.getX() + bar.getWidth() * a, bar.getY(), bar.getWidth() * (b - a), bar.getHeight()); } };
    seg (0.0f, fb, deep); seg (fb, fo, bright); seg (fo, fr, amber); seg (fr, 1.0f, red);
    if (const float hf = LevelMeter::frac (hdb); hf > 0.0f)
    {
        const float w = juce::jmin (3.0f, bar.getWidth());
        g.setColour (hdb > LevelMeter::kRedDb ? juce::Colour (0xffff5b4f) : hdb > LevelMeter::kOrangeDb ? juce::Colour (0xffffbb45) : hdb > kBrightDb ? juce::Colour (0xff7dff8e) : bright);
        g.fillRect (juce::jmax (bar.getX(), bar.getX() + bar.getWidth() * hf - w), bar.getY(), w, bar.getHeight());
    }
    if (lightW > 0.0f)
    {
        g.setColour (hdb >= -0.1f ? juce::Colour (0xffff3b30) : hdb > LevelMeter::kRedDb ? amber : juce::Colour (0xff3d1212));
        g.fillRect (mr.withLeft (mr.getRight() - lightW));
    }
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
