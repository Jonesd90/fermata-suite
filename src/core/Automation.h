#pragma once
#include "Common.h"
#include <cstring>

namespace td
{
/** Parameter names of an automation lane: "gain" (before the strip), "fader", "pan", "send:<destination id>" (a bus send / track send of the strip),
    "plugin:<insert slot>:<parameter number>" (an automatable parameter of the VST3 in that insert slot, value 0..1).
    4.3.0 (the immersive mix; asked for on 29 December 2026: "3D panners, all automatable like their stereo/mono counterparts"): "posx" (left -1 ..
    right +1), "posy" (back -1 .. front +1), "posz" (ear level 0 .. overhead 1) and "possize" (a point 0 .. everywhere 1): where the 3D panner of the
    channel's OUTPUT puts it in a surround bus (SendState::panX, panY, panZ, panSpread of StripState / BusState::outSend). */
namespace autoparam
{
inline const juce::String fader = "fader", pan = "pan", gain = "gain";      // "gain": the level going INTO the mixer strip (before the inserts and the fader)
inline const juce::String posX = "posx", posY = "posy", posZ = "posz", posSize = "possize";
inline bool isPosition (const juce::String& p)               { return p == posX || p == posY || p == posZ || p == posSize; }
/** A position lane's lowest value (its highest is always 1): left / back are -1; height and size start at 0. */
inline float positionMin (const juce::String& p)             { return (p == posX || p == posY) ? -1.0f : 0.0f; }
/** Where the panner stands before anything moves it: the middle, at the front, at ear level, a point. */
inline float positionDefault (const juce::String& p)         { return p == posY ? 1.0f : 0.0f; }
inline juce::String send (const juce::Uuid& dest)            { return "send:" + dest.toString(); }
inline juce::String plugin (int slot, int index)             { return "plugin:" + juce::String (slot) + ":" + juce::String (index); }
inline bool isSend (const juce::String& p)                   { return p.startsWith ("send:"); }
inline bool isPlugin (const juce::String& p)                 { return p.startsWith ("plugin:"); }
inline juce::Uuid sendDest (const juce::String& p)           { return juce::Uuid (p.fromFirstOccurrenceOf ("send:", false, false)); }
/** Fills slot / index; false if 'p' is not a well-formed plug-in parameter name. */
inline bool parsePlugin (const juce::String& p, int& slot, int& index)
{
    if (! isPlugin (p)) return false;
    juce::StringArray a; a.addTokens (p, ":", "");
    if (a.size() != 3) return false;
    slot = a[1].getIntValue(); index = a[2].getIntValue();
    return slot >= 0 && index >= 0;
}
}

/** One automation point. It remembers WHICH AUDIO it sits on (a piece of the edit and a sample inside that piece's source file), not a time:
    the time on the edit's timeline is worked out from where that audio currently is, so the point stays on the same musical moment
    when the edit ripples, slides, is re-ordered or trimmed. 'time' is the worked-out position (and the last known one, used to guess
    where a point should go if its audio is removed). A point with no region sits at a fixed time. */
struct AutoPoint
{
    juce::Uuid   id;
    juce::Uuid   region = juce::Uuid::null();               // null = fixed at 'time'
    juce::Uuid   take = juce::Uuid::null();                 // the take that audio came from: if the piece was split or trimmed, the point follows the audio into the new piece
    juce::int64  srcPos = 0;           // sample inside the piece's files
    juce::int64  time = 0;             // timeline sample
    float        value = 0.0f;         // fader: dB. pan: -1 .. +1
    bool         floating = false;     // its audio was removed: the position is a guess, for the user to check
};

/** One automated parameter of one channel strip. */
struct AutoLane
{
    juce::Uuid   id;
    juce::Uuid   trackId = juce::Uuid::null();
    juce::String param { autoparam::fader };
    juce::Uuid   mixerId = juce::Uuid::null();              // null = the Edit's own mixer (the processing mixer if it has none)
    bool         locked = false;       // the padlock: a locked lane cannot be edited
    bool         snap = true;          // 3.60.0: the magnet beside the padlock - a click puts a point on the line (the value already there), a drag catches the
                                       // values of the lane's other points. Saved only when off ("snap": false), so a lane from before 3.60.0 has it on.
    std::vector<AutoPoint> pts;        // sorted by 'time'

    static constexpr float kFaderOff = -100.0f, kFaderMax = 12.0f;
    bool isPlugin() const noexcept { return autoparam::isPlugin (param); }
    bool isPosition() const noexcept { return autoparam::isPosition (param); }
    float defaultValue() const noexcept { return isPlugin() ? 0.5f : isPosition() ? autoparam::positionDefault (param) : 0.0f; }
    float clampValue (float v) const noexcept
    {
        if (param == autoparam::pan) return juce::jlimit (-1.0f, 1.0f, v);
        if (isPosition()) return juce::jlimit (autoparam::positionMin (param), 1.0f, v);    // 4.3.0: the 3D panner's position
        if (isPlugin()) return juce::jlimit (0.0f, 1.0f, v);              // a plug-in parameter is 0..1
        return juce::jlimit (kFaderOff, kFaderMax, v);                    // fader and sends: dB
    }

    /** A value of a parameter that has 'steps' positions (a switch or a selector; < 2 = a smooth control, the value is kept): the nearest of 0, 1 / (steps - 1) ... 1. */
    static float snapToSteps (float v, int steps) noexcept
    {
        if (steps < 2) return v;                                            // (any lane that is not a switch: untouched, whatever its range - dB, pan, 0..1)
        const float n = (float) (steps - 1);
        return juce::jlimit (0.0f, 1.0f, std::floor (juce::jlimit (0.0f, 1.0f, v) * n + 0.5f) / n);
    }

    /** The value at timeline sample t: flat before the first point and after the last, a straight line between points.
        steps >= 2 (a plug-in switch or selector, such as a bypass): only its own positions exist, so there is no line between two points - the value of the earlier
        point holds until the next point is reached, and every value is one of the positions. */
    float valueAt (juce::int64 t, float whenEmpty, int steps = 0) const noexcept
    {
        if (pts.empty()) return whenEmpty;
        const bool stepped = steps >= 2;
        auto out = [&] (float v) { return stepped ? snapToSteps (v, steps) : v; };
        if (t <= pts.front().time) return out (pts.front().value);
        if (t >= pts.back().time)  return out (pts.back().value);
        size_t i = 1; while (i < pts.size() && pts[i].time <= t) ++i;
        const auto& a = pts[i - 1]; const auto& b = pts[i];
        if (stepped) return out (a.value);
        if (b.time <= a.time) return b.value;
        return a.value + (b.value - a.value) * (float) (t - a.time) / (float) (b.time - a.time);
    }

    void sortPoints()
    {
        std::stable_sort (pts.begin(), pts.end(), [] (const AutoPoint& x, const AutoPoint& y) { return x.time < y.time; });
    }
};

/** 3.26.0: a number that changes whenever what these lanes play changes - a point added, deleted, moved to other audio or to another level, a lane added,
    removed or aimed at something else - but NOT when only the pieces under the points move (a point keeps its place in its audio; while an edit plays,
    its sound is the one it started with, so its automation must stay with that). While an edit plays, a change is heard at once (AppContext::followAutomation). */
inline juce::uint64 lanesSignature (const std::vector<AutoLane>& lanes) noexcept
{
    // 4.2.39: the same things go into the number as before, a word (8 bytes) at a time. It was a byte at a time (FNV-1a) - and this runs 20 times
    // a second for every edit that has automation, whether anything plays or not: with a take window, an edit window and a mixer open and
    // nothing happening it was a quarter of everything the program did on an edit with many points. Each step still maps different words to
    // different results (an exclusive-or, then a multiplication by an odd number, then a shift folded in), so no single change can leave the
    // number as it was. The number is never saved: it only says "the same as a moment ago, or not".
    juce::uint64 h = 14695981039346656037ull;
    auto mixWord = [&h] (juce::uint64 v) noexcept { h ^= v; h *= 0x9E3779B97F4A7C15ull; h ^= h >> 29; };
    auto mixId = [&mixWord] (const juce::Uuid& u) noexcept { juce::uint64 w[2]; std::memcpy (w, u.getRawData(), 16); mixWord (w[0]); mixWord (w[1]); };
    mixWord ((juce::uint64) lanes.size());
    for (auto& l : lanes)
    {
        mixId (l.id); mixId (l.trackId); mixId (l.mixerId);
        const auto* c = l.param.toRawUTF8(); const auto len = std::strlen (c);
        mixWord ((juce::uint64) len);
        for (size_t i = 0; i < len; ++i) mixWord ((juce::uint64) (unsigned char) c[i]);
        mixWord ((juce::uint64) l.pts.size());
        for (auto& p : l.pts)
        {
            juce::uint32 value = 0; std::memcpy (&value, &p.value, sizeof (value));
            mixId (p.region); mixWord ((juce::uint64) p.srcPos); mixWord ((juce::uint64) value);
            if (p.region.isNull()) mixWord ((juce::uint64) p.time);                // (a point fixed in time: its time is where it is)
        }
    }
    return h;
}
} // namespace td
