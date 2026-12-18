#pragma once
#include "Common.h"
#include <cmath>

/** fermata 4.2.24: the shuttle dial's arithmetic (the dial itself is ui/ShuttleDial.h; the playing is PlaybackSession's shuttle, Playback.h).

    Asked for on 18 December 2026: "Could we also build a rotary dial that allows the user to fast forward and rewind the audio. The further you
    pull it clockwise from it's default 12 o clock position the faster it fastforwards and the further anti-clockwise you turn it the faster
    rewind it does. The smallest amount moved makes it go 1/8th speed, 9 o'clock and 3 o'clock are normal speed and twisted round to just
    before/after 6 o'clock is quadruple speed and it's all tiny steps inbetween."

    The pointer's place is in degrees, clockwise from 12 o'clock: -180 .. 180. Nothing here knows of a window, so the core tests check it. */
namespace td
{
namespace shuttle
{
constexpr float kSlowest   = 0.125f;      // the smallest movement: an eighth of normal speed
constexpr float kFastest   = 4.0f;        // just short of 6 o'clock: four times
constexpr float kDeadDeg   = 3.0f;        // this close to 12 o'clock it stands still (a hand never lets go exactly at the top)
constexpr float kNormalDeg = 90.0f;       // 3 o'clock, 9 o'clock: normal speed
constexpr float kFullDeg   = 170.0f;      // "just before / after 6 o'clock": as far as the pointer goes

/** The speed, times normal (negative: backwards), with the pointer at 'degrees'. From an eighth at the first movement to normal at a quarter
    turn - three doublings, evenly - and from there to four times at kFullDeg: two more. No steps: every degree is a little faster. */
inline float speedForAngle (float degrees) noexcept
{
    const float a = std::abs (degrees);
    if (! (a >= kDeadDeg)) return 0.0f;                                  // (also for a NaN)
    float v;
    if (a <= kNormalDeg) v = kSlowest * std::pow (1.0f / kSlowest, (a - kDeadDeg) / (kNormalDeg - kDeadDeg));
    else                 v = std::pow (kFastest, juce::jmin (1.0f, (a - kNormalDeg) / (kFullDeg - kNormalDeg)));
    return degrees < 0.0f ? -v : v;
}

/** Where the pointer is after the mouse went round from 'wasRaw' to 'nowRaw' (the mouse's own angle about the dial's middle, -180 .. 180): it
    follows the turn the short way and stops at +/- kFullDeg - so a hand that carries on past 6 o'clock never turns fast forward into fast
    rewind, it just stays at full speed until it comes back. */
inline float turned (float pointer, float wasRaw, float nowRaw) noexcept
{
    float d = nowRaw - wasRaw;
    while (d > 180.0f) d -= 360.0f;
    while (d < -180.0f) d += 360.0f;
    return juce::jlimit (-kFullDeg, kFullDeg, pointer + d);
}

/** "x0.25", "x1.00", "x4.00" - and which way; "stopped" at 0. */
inline juce::String speedText (float speed)
{
    if (speed == 0.0f) return "stopped";
    return juce::String (speed < 0.0f ? "<<  x" : ">>  x") + juce::String (std::abs (speed), 2);
}
} // namespace shuttle
} // namespace td
