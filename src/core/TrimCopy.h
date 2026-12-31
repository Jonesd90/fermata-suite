#pragma once
#include "Project.h"
#include <algorithm>
#include <memory>
#include <vector>

/** fermata 4.2.24: the Trim window works on a copy of the edit.

    Asked for on 18 December 2026: "When I am in the trim window, if I make an adjustment to the fade in that window, it does NOT write it back
    to the edit window immediately. Instead it sort of stores what you want in the trim window. ONLY when the user selects 'Write back to clip'
    does it actually send that change to the edit window. That has two good points, it means the user can click out of the box at any time to
    revert back to the original fade before opening the trim window AND it fixes the issue of the undos undoing all the little adjustments that
    can be attempted before the actual fade change is fixed and written back." And: "Pressing undo while in the trim window would undo any
    adjustments made in the trim window ONLY - it's like a safeguarded place where the user only interacts with the trim window while it is
    open ... they can do undos IN the trim window, but they can't touch the edit window while the trim window is open."

    Until now every adjustment went straight into the edit in the project (4.2.19 only kept each from being an undo step of its own): the edit
    window showed it, the project was saved with it, and closing the Trim window without Accept kept it.

    Now the Trim window takes a copy of the edit when it opens (and again after each Write Back) and everything in it - the drags, the typed
    lengths, the levels, what the audition plays, the waveforms - is that copy. This file is the part of it with no window in it:
      - settle: a copy brought up to date after a change, as Project::changed does for the edits in the project;
      - Steps:  the Trim window's own Ctrl+Z / Ctrl+Y - the copy as it was after each adjustment. Nothing of it is in the project's history.
    Project::writeBackEdit puts the copy into the live edit (one undo step, made by the caller). */
namespace td
{
namespace trimcopy
{
/** 4.12.0: which part of a fade at the START or the END of an edit a mouse press takes hold of.

    Asked for on 31 December 2026: "any mouse click and drag started from the left side of the fade should move the start of the fade left or
    right, and any click and drag started on the right of the fade should move the end left or right. A click and drag in the middle should
    move the whole thing left or right without changing the length" - and: "sometimes fades out can be REALLY quick and you have to really
    zoom in far to have enough space to differentiate between the left side of the fade and the right side of the fade (it could only be a
    few pixels), so in that instance, can we make the area of click and drag a little wider than just the fade area?" (4.6.0 had made the
    fade's lower half its beginning and its upper half its end.)

    x, and the fade's two edges a and b, are in pixels. A fade wide enough is three thirds: begins | whole | ends, and a few pixels outside
    each edge still count as that edge ('slack'). A narrow one keeps a middle of 'minBody' pixels round its centre, and on each side of it
    'minPart' pixels - reaching OUTSIDE the fade as far as that takes - so a fade a pixel wide is still three places to take hold of. */
enum class FadePart { none, begins, whole, ends };
inline FadePart fadePartAt (double x, double a, double b, double minPart = 14.0, double minBody = 10.0, double slack = 7.0) noexcept
{
    if (b < a) std::swap (a, b);
    const double c = 0.5 * (a + b), half = 0.5 * std::max ((b - a) / 3.0, minBody);
    if (x < std::min (a - slack, c - half - minPart) || x > std::max (b + slack, c + half + minPart)) return FadePart::none;
    return x < c - half ? FadePart::begins : x > c + half ? FadePart::ends : FadePart::whole;
}

/** 4.12.0: how far the take may slide under the fade-out at the END of an edit, in seconds. Sliding the take to the RIGHT (positive) puts the
    fade earlier in the music, as far as the piece's fade-in (or the join before it) leaves room; to the LEFT (negative), later, as far as the
    take has sound after the fade. 'r' is the last piece as it was when the drag began. */
inline void endSlideRange (const EditRegion& r, double& mostLeft, double& mostRight) noexcept
{
    const double rate = std::max (1.0, r.sampleRate), len = (double) r.length() / rate;
    mostRight = std::max (0.0, (len + r.outStart) - std::max (0.0, r.inEnd));
    mostLeft = r.sourceLength > 0 ? std::max (0.0, (double) (r.sourceLength - r.srcOut) / rate - r.outEnd) : 3600.0;
}

/** After one of the trim's changes to its copy: the pieces' edges at the edit points, the automation's points where their pieces are, the
    levels that glide back worked out again - what Project::changed does when a change is made in the project's own edit. */
inline void settle (EditDef& e)
{
    e.commitAllJoins();
    if (! e.lanes.empty()) e.resolveAutomation();
    e.refreshNormalised();
}

/** The Trim window's own steps. The first is the edit as it was taken: Ctrl+Z never goes further back than that. */
class Steps
{
public:
    static constexpr int kMost = 200;                    // (after that the oldest adjustments are forgotten - never the edit as taken)

    /** The copy has just been taken: no steps yet. */
    void reset (const EditDef& asTaken) { list.clear(); list.push_back (snap (asTaken)); at = 0; }
    /** The copy was changed: a step, unless it is exactly as it was at the last one (true: a step was made). What Ctrl+Y could bring back goes. */
    bool add (const EditDef& now)
    {
        if (list.empty()) { reset (now); return false; }
        const auto h = Project::undoHash (now);
        if (h == list[(size_t) at].hash) return false;
        list.resize ((size_t) at + 1);
        list.push_back ({ std::make_shared<const EditDef> (now), h });
        ++at;
        if ((int) list.size() > kMost + 1) { list.erase (list.begin() + 1); --at; }
        return true;
    }
    bool canUndo() const noexcept { return at > 0; }
    bool canRedo() const noexcept { return at + 1 < (int) list.size(); }
    /** The copy as it was one step back / forward (null: there is none). */
    const EditDef* undo() { return canUndo() ? list[(size_t) --at].edit.get() : nullptr; }
    const EditDef* redo() { return canRedo() ? list[(size_t) ++at].edit.get() : nullptr; }
    int undoCount() const noexcept { return at; }
    int redoCount() const noexcept { return list.empty() ? 0 : (int) list.size() - 1 - at; }
    /** Whether the copy, at the step it is on, differs from the edit as taken: there is something to write back. */
    bool pending() const noexcept { return ! list.empty() && list[(size_t) at].hash != list.front().hash; }
    /** The edit as it was taken (null before the first reset). */
    const EditDef* asTaken() const noexcept { return list.empty() ? nullptr : list.front().edit.get(); }
    juce::uint64 takenHash() const noexcept { return list.empty() ? 0 : list.front().hash; }

private:
    struct Snap { std::shared_ptr<const EditDef> edit; juce::uint64 hash = 0; };
    static Snap snap (const EditDef& e) { return { std::make_shared<const EditDef> (e), Project::undoHash (e) }; }
    std::vector<Snap> list;
    int at = 0;
};
} // namespace trimcopy
} // namespace td
