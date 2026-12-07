#pragma once
/** 4.2.8: the separate parts, side by side, of what one paint() has to draw.

    When two places of a window are to be redrawn in the same frame - the meters' column at the left and the playhead's thin strip somewhere to
    the right, 30 times a second while a take plays - the window is asked to paint once, with both places as its clip. g.getClipBounds() is then
    ONE box round both: nearly the whole window. The take and edit windows decide what to draw from that box, so every take, waveform and file
    name between the meters and the playhead was worked out again at every frame, although none of it reached the screen (the renderer threw it
    away at the clip). The further right the playhead, the more of the main thread it took - and a key pressed meanwhile (2, for a mark) waited.

    dirtyRuns() finds the parts really to be drawn by asking the clip itself about thin upright slices of that box, and the window paints each
    part by itself with the clip reduced to it - so inside, the clip's box is tight round what is wanted. fermata only. */
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace td
{
/** The runs of dirty columns of g's clip, left to right. Two dirty places closer together than 'minGap' pixels are one run (each run has its own
    fixed cost: the grid, the ruler). One run - the usual case - is the clip's own box. */
inline std::vector<juce::Rectangle<int>> dirtyRuns (juce::Graphics& g, int slice = 16, int minGap = 96)
{
    const auto box = g.getClipBounds();
    std::vector<juce::Rectangle<int>> runs;
    if (box.isEmpty()) return runs;
    if (box.getWidth() < minGap + 2 * slice) { runs.push_back (box); return runs; }
    int start = 0, end = 0; bool open = false;
    for (int x = box.getX(); x < box.getRight(); x += slice)
    {
        const int w = juce::jmin (slice, box.getRight() - x);
        if (! g.clipRegionIntersects ({ x, box.getY(), w, box.getHeight() })) continue;
        if (open && x - end >= minGap) { runs.push_back ({ start, box.getY(), end - start, box.getHeight() }); open = false; }
        if (! open) { open = true; start = x; }
        end = x + w;
    }
    if (open) runs.push_back ({ start, box.getY(), end - start, box.getHeight() });
    if (runs.empty()) runs.push_back (box);
    return runs;
}

/** Paints with 'paintIt (g)' once for each separate part of the clip (see above). Returns how many parts there were. */
template <typename PaintIt>
int paintDirtyRuns (juce::Graphics& g, PaintIt&& paintIt)
{
    const auto runs = dirtyRuns (g);
    if (runs.size() <= 1) { paintIt (g); return 1; }
    for (auto& r : runs)
    {
        juce::Graphics::ScopedSaveState ss (g);
        if (g.reduceClipRegion (r)) paintIt (g);
    }
    return (int) runs.size();
}
} // namespace td
