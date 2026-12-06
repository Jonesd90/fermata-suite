#pragma once
#include "Uikit.h"

namespace td::headbuttons
{
/** 3.73.0 (asked for on 27 November 2026, with a picture of the edit window on the smaller screen, its buttons on three lines: "I want them to
    be on two please" - and, of the three ways offered, "Do all three"): the take and edit windows' buttons, beside the time readout, go on
    two lines whenever squeezing can do it. Tried in turn, the first that needs no more than two lines is used:
      0  as they are;
      1  narrower: the picture buttons 28 wide (34), the other buttons 6 narrower (12 for the widest); the gaps inside a group 4 (6, 8) and
         10 between groups (14) - and the name box narrower (the window's own resized() does that part);
      2  as 1, and a group may be split between the two lines (and the name box a little narrower again).
    A window wide enough for 0 looks exactly as before.

    4.2.0 (asked for on 6 December 2026, with a picture: with their names in them "the Align, sheet and tempo map buttons have spilled onto a
    third line. I REALLY want to avoid that"): two more ways, and the second line is wider than the first (the corner's pin and sun buttons are
    only beside the first; the take window's zoom keys moved out of the second line's end):
      3  as 2, the buttons narrower again (the named picture buttons 38, others 8 or 16 narrower), gaps 2 and 7;
      4  as 3, narrower still (36; others 10 or 18 narrower), gaps 2 and 5.
    And when not even 4 does it with the names in the buttons (a window about 1300 wide or less), the window lays its buttons out WITHOUT their
    names (34 x 26, as with Project > Names on buttons off) and tries the five ways again: two lines come before the names (the window's own
    resized() does that part, with Choice::lines). */
inline std::vector<grid::FlowItem> compact (std::vector<grid::FlowItem> items, int level = 1)
{
    for (auto& it : items)
    {
        if (level <= 2)
        {
            it.w = it.w == 34 ? 28 : it.w <= 52 ? it.w - 6 : it.w - 12;
            it.gapAfter = it.gapAfter >= 10 ? 10 : it.gapAfter >= 6 ? 4 : it.gapAfter;      // (10 or more still ends a group: grid::flow's keepGroups)
        }
        else
        {
            const int less = level == 3 ? 8 : 10;
            it.w = it.w == 34 ? (level == 3 ? 28 : 26) : it.w <= 56 ? it.w - less : it.w - less - 8;
            it.gapAfter = it.gapAfter >= 10 ? (level == 3 ? 7 : 5) : juce::jmin (it.gapAfter, 2);      // (groups may be split at these levels)
        }
    }
    return items;
}

struct Choice { int level = 0; std::vector<grid::FlowItem> items; bool keepGroups = true; int lines = 0; };

constexpr int kLevels = 5;

/** The first way (0 to 4 above) that puts 'items' on at most two lines - or, when none does, the one with the fewest lines (the first of
    those: a window whose buttons need three lines whatever is done keeps them as they are). 'widthAt' gives the buttons' room for a way
    (ways 1 and up have a narrower name box beside them, so more); 'laterLinesExtra': how much wider the second line is than the first. */
inline Choice choose (const std::vector<grid::FlowItem>& items, const std::function<int (int level)>& widthAt, int laterLinesExtra = 0)
{
    Choice best; int bestLines = 1 << 20;
    for (int level = 0; level < kLevels; ++level)
    {
        Choice c;
        c.level = level;
        c.items = level == 0 ? items : compact (items, level);
        c.keepGroups = level < 2;
        int lines = 0;
        grid::flow (juce::Rectangle<int> (0, 0, juce::jmax (1, widthAt (level)), 0), c.items, false, &lines, c.keepGroups, laterLinesExtra);
        c.lines = lines;
        if (lines <= 2) return c;
        if (lines < bestLines) { best = std::move (c); bestLines = lines; }
    }
    return best;
}
} // namespace td::headbuttons
