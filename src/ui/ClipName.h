#pragma once
/** 3.62.0 (asked for on 23 November 2026): "put, in very small writing, the actual file names of each audio region onto the region, perhaps
    starting from the top left corner. Just so I can identify which physical file each audio clip refers to".

    The name of the file a clip plays, in small writing on a dark strip at the clip's top-left corner (as the DUD / Bar words sit along a take's
    bottom). When the clip starts left of the window, the name stays at the window's left edge, so it can still be read; it is cut short (with
    "...") on a narrow clip and left out where the clip is too small to hold it. Used by the edit window (pieces and overdubs) and the take
    window (each take's files). fermata only. */
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include "Uikit.h"

namespace td::clipname
{
inline juce::Font font() { return juce::Font (juce::FontOptions (9.5f)); }      // (made each time: a static Font would outlive JUCE's typefaces at exit)

/** 4.2.8: the names as they were laid out the first time, kept by the window that draws them (a member of it: gone with the window, before JUCE's
    typefaces are). Laying a name out - measuring it, then shaping it again to draw it - was 0.4 ms a name: 40 - 70 ms of every full redraw of a
    take window with 100 - 200 files on the screen, the largest part of it after the waveforms. With the cache a name that fits is measured and
    shaped once, and afterwards only drawn. */
struct Cache
{
    struct Laid { juce::String name; juce::GlyphArrangement glyphs; int width = 0; };
    const Laid& of (const juce::File& file)
    {
        if (gen != theme::generation() || manuscript != theme::manuscript()) { laid.clear(); gen = theme::generation(); manuscript = theme::manuscript(); }   // (another UI style: another typeface)
        auto it = laid.find (file.getFullPathName());
        if (it == laid.end())
        {
            if (laid.size() > 6000) laid.clear();                         // (a bound: far more files than a window shows)
            Laid l; l.name = file.getFileName();
            const auto f = font();
            l.width = juce::GlyphArrangement::getStringWidthInt (f, l.name);
            l.glyphs.addCurtailedLineOfText (f, l.name, 0.0f, 0.0f, 1.0e6f, false);
            l.glyphs.justifyGlyphs (0, l.glyphs.getNumGlyphs(), 0.0f, 0.0f, 1.0e6f, 12.0f, juce::Justification::centredLeft);      // (as drawText lays it in the strip, 12 high)
            it = laid.emplace (file.getFullPathName(), std::move (l)).first;
        }
        return it->second;
    }
    void clear() { laid.clear(); }
private:
    std::map<juce::String, Laid> laid;
    int gen = -1; bool manuscript = false;
};

/** 'clip' is the clip on one track's row; 'visibleLeft' the left edge of the part of the timeline on screen (in the same coordinates).
    'cache' (4.2.8): the window's, when it has one - see Cache. */
inline void draw (juce::Graphics& g, const juce::Rectangle<int>& clip, const juce::File& file, int visibleLeft, Cache* cache = nullptr)
{
    if (file == juce::File() || clip.getHeight() < 22) return;
    const int x = juce::jmax (clip.getX() + 2, visibleLeft + 2);
    const int room = clip.getRight() - 2 - x;
    if (room < 26 || ! g.getClipBounds().intersects (juce::Rectangle<int> (x, clip.getY() + 2, room, 12))) return;     // (a narrow repaint - the playhead's - measures no names it does not touch)
    if (cache != nullptr)
    {
        const auto& l = cache->of (file);
        const int w = juce::jmin (room, l.width + 7);
        const juce::Rectangle<int> box (x, clip.getY() + 2, w, 12);
        g.setColour (juce::Colour (0xb0000000)); g.fillRect (box);
        g.setColour (juce::Colour (0xffe9eef3));
        if (l.width + 7 <= room) { l.glyphs.draw (g, juce::AffineTransform::translation ((float) box.getX() + 3.0f, (float) box.getY())); return; }
        g.setFont (font());                                               // (cut short with "...": laid out for the room there is)
        g.drawText (l.name, box.withTrimmedLeft (3).withTrimmedRight (2), juce::Justification::centredLeft, true);
        return;
    }
    const auto name = file.getFileName();
    const auto f = font();
    const int w = juce::jmin (room, juce::GlyphArrangement::getStringWidthInt (f, name) + 7);
    const juce::Rectangle<int> box (x, clip.getY() + 2, w, 12);
    g.setColour (juce::Colour (0xb0000000)); g.fillRect (box);
    g.setColour (juce::Colour (0xffe9eef3)); g.setFont (f);
    g.drawText (name, box.withTrimmedLeft (3).withTrimmedRight (2), juce::Justification::centredLeft, true);
}
} // namespace td::clipname
