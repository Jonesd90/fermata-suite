#pragma once
/** The search for the other places a passage of a take is played, on its own: what both the take window's "other versions" (TakeVersions.h,
    4.2.7) and the "already used" overlay (UsedParts.h, 4.2.9) do to one take. Everything here only reads what it is given - fingerprints the
    take matching has made (core/TakeMatch.h) - so it can be run away from the message thread, and it knows nothing of fermata's windows (the
    sandbox tests build it: tests/usedparts_test.cpp). fermata only. */
#include "../core/TakeMatch.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace td::takeversions
{
/** The marked part ('part') and the part with the music either side ('passage', kContextSeconds in all where the take has room), cut from the
    fingerprint of the take it is in. 4.2.9: on its own, and with searchTake below, so that the search can also be run away from the message
    thread (UsedParts.h) - both only read what they are given. */
struct Passage { takematch::Fingerprint part, passage; int innerFrom = 0, innerTo = -1; };
inline Passage passageOf (const takematch::Fingerprint& fp, double in, double out)
{
    Passage r;
    const double fps = fp.fps;
    const int p0 = juce::jlimit (0, fp.frames(), (int) std::lround (in * fps)), p1 = juce::jlimit (p0, fp.frames(), (int) std::lround (out * fps));
    const int need = (int) std::lround (takematch::kContextSeconds * fps);
    int c0 = p0, c1 = p1;
    if (c1 - c0 < need)
    {
        const int extra = (need - (c1 - c0)) / 2;
        c0 = juce::jmax (0, c0 - extra); c1 = juce::jmin (fp.frames(), c1 + extra);
        if (c1 - c0 < need) { c0 = juce::jmax (0, c1 - need); c1 = juce::jmin (fp.frames(), c0 + need); }
    }
    r.part = fp.slice (p0, p1); r.passage = fp.slice (c0, c1); r.innerFrom = p0 - c0; r.innerTo = p1 - c0;
    return r;
}
/** Where in a take with these bars bars lo..hi should be, with room either side (as VersionsComponent::searchSpan). */
inline void searchSpan (const takematch::BarMap& m, int lo, int hi, double& from, double& to)
{
    const double margin = 2.0 * m.barLength() + 0.05 * (m.to - m.from) + 2.0;
    from = m.timeOf (juce::jmax (lo, m.barIn)) - margin;
    to = m.timeOf (juce::jmin (hi, m.barOut) + 1) + margin;
}
/** One take searched for the passage: 'sure' - found with the music either side, each placed exactly with the part on its own - and 'maybe' -
    what only the part on its own finds. Around bars barLo..barHi when the take has its bars (gBarIn > 0) and endToEnd is false; else all of
    it. 'isSource': this is the take the part was marked in - the marked part itself (srcIn..srcOut) is not one of its other places. */
struct Found { std::vector<takematch::Version> sure, maybe; };
inline Found searchTake (const Passage& p, const takematch::Fingerprint& full, bool endToEnd, int barLo, int barHi, int gBarIn, int gBarOut,
                         bool isSource, double srcIn, double srcOut)
{
    Found r;
    const takematch::Fingerprint* fp = &full;
    takematch::Fingerprint window; double offset = 0.0;
    if (! endToEnd && gBarIn > 0)
    {
        const auto map = takematch::barMapOf (full, gBarIn, gBarOut, full.lengthSeconds());
        double a = 0.0, b = 0.0; searchSpan (map, barLo, barHi, a, b);
        if (const double need = p.passage.lengthSeconds() + 4.0; b - a < need) { a -= (need - (b - a)) * 0.5; b = a + need; }
        const int f0 = juce::jlimit (0, full.frames(), (int) std::floor (a * full.fps)), f1 = juce::jlimit (f0, full.frames(), (int) std::ceil (b * full.fps));
        if (f0 > 0 || f1 < full.frames()) { window = full.slice (f0, f1); fp = &window; offset = (double) f0 / full.fps; }
    }
    auto shifted = [offset] (takematch::Version v) { v.start += offset; v.end += offset; return v; };
    auto notOwn = [&] (const takematch::Version& v) { return ! isSource || (v.start >= srcOut - 0.5 || v.end <= srcIn + 0.5); };      // (not the marked part itself)
    for (auto v : takematch::findVersions (p.passage, *fp, takematch::kVersionCost, p.innerFrom, p.innerTo))
    {
        v = takematch::placePart (p.part, full, shifted (v));
        if (notOwn (v)) r.sure.push_back (v);
    }
    for (auto v : takematch::findVersions (p.part, *fp, takematch::kPossibleCost))
    {
        v = shifted (v);
        bool inSure = false;
        for (auto& s2 : r.sure) if (v.start < s2.end + 0.5 && v.end > s2.start - 0.5) inSure = true;
        if (! inSure && notOwn (v)) r.maybe.push_back (v);
    }
    std::sort (r.sure.begin(), r.sure.end(), [] (const takematch::Version& a, const takematch::Version& b) { return a.start < b.start; });
    return r;
}

} // namespace td::takeversions

namespace td::usedparts
{
/** A part of a take that plays music already in the edit: seconds in the take. 'possible': found without the music either side - less sure. */
struct Part
{
    double start = 0.0, end = 0.0; bool possible = false;
    bool operator== (const Part& o) const noexcept { return start == o.start && end == o.end && possible == o.possible; }
    bool operator!= (const Part& o) const noexcept { return ! (*this == o); }
};
/** A stretch of a take that is in the edit (one piece, or several that follow on from each other in the take): seconds in the take. */
struct Piece { juce::Uuid take; double in = 0.0, out = 0.0; };

/** Pieces of the same take that touch or overlap in the take (a part sent to the edit and cut in two there, or sent in two goes) are one
    stretch: it is searched for once, and as one longer passage it is found more surely. In the order of the takes' ids, then of time. */
inline std::vector<Piece> mergePieces (std::vector<Piece> pieces, double gap = 0.05)
{
    pieces.erase (std::remove_if (pieces.begin(), pieces.end(), [] (const Piece& p) { return p.take.isNull() || p.out <= p.in; }), pieces.end());
    std::sort (pieces.begin(), pieces.end(), [] (const Piece& a, const Piece& b) { return a.take != b.take ? a.take < b.take : a.in < b.in; });
    std::vector<Piece> out;
    for (auto& p : pieces)
        if (! out.empty() && out.back().take == p.take && p.in <= out.back().out + gap) out.back().out = std::max (out.back().out, p.out);
        else out.push_back (p);
    return out;
}

/** A take's parts made ready to draw: in order of time; the sure ones joined where they overlap or nearly touch ('gap' seconds); the possible
    ones joined likewise, cut back to where no sure part is, and dropped when what is left is under 'least' seconds. */
inline void tidy (std::vector<Part>& parts, double gap = 0.2, double least = 0.3)
{
    auto join = [gap] (std::vector<Part> v)
    {
        std::sort (v.begin(), v.end(), [] (const Part& a, const Part& b) { return a.start < b.start; });
        std::vector<Part> out;
        for (auto& p : v)
        {
            if (p.end <= p.start) continue;
            if (! out.empty() && p.start <= out.back().end + gap) out.back().end = std::max (out.back().end, p.end);
            else out.push_back (p);
        }
        return out;
    };
    std::vector<Part> sure, maybe;
    for (auto& p : parts) (p.possible ? maybe : sure).push_back (p);
    sure = join (std::move (sure)); maybe = join (std::move (maybe));
    std::vector<Part> left;
    for (auto m : maybe)
    {
        for (auto& s : sure)
        {
            if (s.end <= m.start || s.start >= m.end) continue;
            if (s.start - m.start >= least) left.push_back ({ m.start, s.start, true });      // (what of it lies before this sure part)
            m.start = std::max (m.start, s.end);
            if (m.start >= m.end) break;
        }
        if (m.end - m.start >= least) left.push_back (m);
    }
    parts = std::move (sure);
    parts.insert (parts.end(), left.begin(), left.end());
    std::sort (parts.begin(), parts.end(), [] (const Part& a, const Part& b) { return a.start < b.start; });
}
} // namespace td::usedparts
