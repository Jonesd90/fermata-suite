#pragma once
/** fermata 4.2.11 - BAR MARKS (asked for on 8 December 2026: "ANOTHER lane ... a bars lane. It will simply let the user mark into the horizontal
    area of the take or edit window what the bar number is at that point. For very repetitive music it's great to have anchor points to show
    where we are at any point. The user simply presses, say, 9, and it drops a marker in (like the standard markers but in its own lane) and the
    user just writes in what bar it is ... there should also be an option for repeats so it could be '40 - 2nd time' or '65 - 4th time' (the user
    will be able to right click an inserted bar number and click 'Add repeat mark' ...). Some music may repeat things up to 10 times ... They are
    not necessarily linked to anything and a user, obviously, will be able to mark (in the take window) the same bar in many different places
    as it will show up lots of times in different takes of the same content").

    A bar mark is a place and what the person says is there: a bar number, and - for music that comes round again - which time through it is.
    It is linked to nothing: not to the bars a take is said to cover (TakeGroup::barIn / barOut), not to the bar finder or take matching.

    - In a TAKE WINDOW the marks belong to their take (TakeGroup::barMarks; seconds from the start of that take): they go where the take goes,
      and with it when it goes.
    - In an EDIT they lie on the edit's timeline (EditDef::barMarks; seconds on it) and stay over their music when the music moves along
      (EditDef::rippleAfter), as its markers do.
    - A part of a take sent to the edit takes the take's marks inside it along (bringBarMarks; asked for the same day).
    Unlike the markers they are part of undo, in both windows (Project.cpp: the undo hashes). Saved with the take / the edit as "barMarks".
    Shared code (fermata:Live reads and keeps them; it has no bars lane). */
#include "Common.h"
#include <algorithm>
#include <vector>

namespace td
{
struct BarMark
{
    juce::Uuid id;
    double     seconds = 0.0;          // from the start of its take (a take window) / on the edit's timeline (an edit)
    int        bar = 0;                // the bar number the person typed
    int        repeat = 0;             // which time through this is (2 = "2nd time"); 0 = no repeat mark
    bool operator== (const BarMark& o) const noexcept { return id == o.id && seconds == o.seconds && bar == o.bar && repeat == o.repeat; }
};

constexpr int kBarMarkMaxBar = 99999, kBarMarkMaxRepeat = 99;

/** 1st, 2nd, 3rd, 4th ... 11th, 12th, 13th ... 21st. */
inline juce::String ordinal (int n)
{
    const int tens = (n / 10) % 10, ones = n % 10;
    const char* end = tens == 1 ? "th" : ones == 1 ? "st" : ones == 2 ? "nd" : ones == 3 ? "rd" : "th";
    return juce::String (n) + end;
}
/** What a bar mark shows: "40", or "40 - 2nd time". */
inline juce::String barMarkText (int bar, int repeat) { return juce::String (bar) + (repeat > 0 ? " - " + ordinal (repeat) + " time" : juce::String()); }
inline juce::String barMarkText (const BarMark& m) { return barMarkText (m.bar, m.repeat); }

inline BarMark* findBarMark (std::vector<BarMark>& list, const juce::Uuid& id) { for (auto& m : list) if (m.id == id) return &m; return nullptr; }
inline const BarMark* findBarMark (const std::vector<BarMark>& list, const juce::Uuid& id) { for (auto& m : list) if (m.id == id) return &m; return nullptr; }
inline bool removeBarMark (std::vector<BarMark>& list, const juce::Uuid& id)
{
    const auto n = list.size();
    list.erase (std::remove_if (list.begin(), list.end(), [&id] (const BarMark& m) { return m.id == id; }), list.end());
    return list.size() != n;
}
inline void sortBarMarks (std::vector<BarMark>& list) { std::stable_sort (list.begin(), list.end(), [] (const BarMark& a, const BarMark& b) { return a.seconds < b.seconds; }); }
/** Adds a mark (kept in order of time); returns its id. */
inline juce::Uuid addBarMark (std::vector<BarMark>& list, double seconds, int bar, int repeat = 0)
{
    BarMark m; m.seconds = std::max (0.0, seconds); m.bar = juce::jlimit (0, kBarMarkMaxBar, bar); m.repeat = juce::jlimit (0, kBarMarkMaxRepeat, repeat);
    const auto id = m.id;
    list.push_back (m); sortBarMarks (list);
    return id;
}

/** A part of a take has been put on an edit's timeline: the take's marks inside that part come along. 'takeMarks' are the take's (seconds in
    the take); the part is srcIn .. srcOut of the take (seconds) and its start lies at 'placedAt' on the timeline (seconds). A mark of the edit
    with the same bar and repeat that lies in the part's stretch of the timeline is replaced (it was over the music this part has taken the
    place of, or is the same mark brought before); other marks there stay. Returns how many came along. */
inline int bringBarMarks (std::vector<BarMark>& editMarks, const std::vector<BarMark>& takeMarks, double srcIn, double srcOut, double placedAt)
{
    int brought = 0;
    const double end = placedAt + (srcOut - srcIn);
    for (auto& t : takeMarks)
    {
        if (t.seconds < srcIn - 1.0e-9 || t.seconds > srcOut + 1.0e-9) continue;
        editMarks.erase (std::remove_if (editMarks.begin(), editMarks.end(), [&] (const BarMark& m)
                                         { return m.bar == t.bar && m.repeat == t.repeat && m.seconds >= placedAt - 1.0e-6 && m.seconds <= end + 1.0e-6; }), editMarks.end());
        BarMark m; m.seconds = std::max (0.0, placedAt + (t.seconds - srcIn)); m.bar = t.bar; m.repeat = t.repeat;      // (a mark of its own: a new id)
        editMarks.push_back (m); ++brought;
    }
    if (brought > 0) sortBarMarks (editMarks);
    return brought;
}

/** For the project's files: a list of { id, t, bar, repeat (only when set) }. */
inline juce::var barMarksToVar (const std::vector<BarMark>& list)
{
    juce::Array<juce::var> a;
    for (auto& m : list)
    {
        auto* o = new juce::DynamicObject();
        o->setProperty ("id", m.id.toString()); o->setProperty ("t", m.seconds); o->setProperty ("bar", m.bar);
        if (m.repeat > 0) o->setProperty ("repeat", m.repeat);
        a.add (juce::var (o));
    }
    return juce::var (a);
}
inline void barMarksFromVar (const juce::var& v, std::vector<BarMark>& list)
{
    list.clear();
    if (auto* a = v.getArray())
        for (auto& mv : *a)
        {
            if (! mv.isObject()) continue;
            BarMark m;
            if (const auto id = mv["id"].toString(); id.isNotEmpty()) m.id = juce::Uuid (id);
            m.seconds = std::max (0.0, (double) mv["t"]); m.bar = juce::jlimit (0, kBarMarkMaxBar, (int) mv["bar"]);
            m.repeat = mv.hasProperty ("repeat") ? juce::jlimit (0, kBarMarkMaxRepeat, (int) mv["repeat"]) : 0;
            list.push_back (m);
        }
    sortBarMarks (list);
}
} // namespace td
