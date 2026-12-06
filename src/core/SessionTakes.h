#pragma once
#include "Project.h"

namespace td
{
/** fermata 4.2.0 - the Complete Session Takes export's names and places (asked for on 6 December 2026: "a person will ask me for a copy of ALL
    the takes we made from a session so they can audition them themselves").

    The folder: <project folder> / Complete Session Takes / <take window's name>. When that folder already holds files - the takes were exported
    before - the new set goes into "<take window's name> - 2", then " - 3", and so on: nothing is ever replaced.

    A file: "Take 105 - Bars 15-45 - DUD - Movement 1 - Concert.WAV" - the take's number (three digits; four for every take once any take of
    the project has a four-digit number), its bars (when entered; "Bar 15" for a single bar), DUD (when it is one), the take window's name, the
    project's name. A part that is not there goes with its hyphen. A character Windows does not allow in a name ( \ / : * ? " < > | ) is written
    as an underscore - there are no underscores in the names otherwise, and more hyphens would be confusing. */
namespace sessiontakes
{
/** A name as it can be written on the disk: the characters Windows refuses become underscores; nothing at its ends that Windows would drop. */
inline juce::String clean (const juce::String& name)
{
    juce::String out;
    for (auto c : name) out << ((c < 32 || juce::String ("\\/:*?\"<>|").containsChar (c)) ? juce::juce_wchar ('_') : c);
    out = out.trim();
    while (out.endsWithChar ('.') || out.endsWithChar (' ')) out = out.dropLastCharacters (1);
    return out;
}

/** 4 when any take of the project has a number of four digits, else 3. */
inline int digitsFor (const Project& p)
{
    for (auto& w : p.takeWindows) for (auto& g : w->groups) if (g.number >= 1000) return 4;
    return 3;
}

inline juce::String barsPart (int barIn, int barOut)
{
    if (barIn <= 0) return {};
    return barOut > barIn ? "Bars " + juce::String (barIn) + "-" + juce::String (barOut) : "Bar " + juce::String (barIn);
}

/** The file's name, with its ".WAV". */
inline juce::String fileName (int number, int digits, int barIn, int barOut, bool dud, const juce::String& windowName, const juce::String& projectName)
{
    juce::StringArray parts;
    parts.add ("Take " + juce::String (juce::jmax (0, number)).paddedLeft ('0', digits));
    if (const auto b = barsPart (barIn, barOut); b.isNotEmpty()) parts.add (b);
    if (dud) parts.add ("DUD");
    if (const auto w = clean (windowName); w.isNotEmpty()) parts.add (w);
    if (const auto p = clean (projectName); p.isNotEmpty()) parts.add (p);
    return parts.joinIntoString (" - ") + ".WAV";
}

/** Where a take window's set goes: its own folder, or the first of "<name> - 2", "<name> - 3" ... that holds no files yet. */
inline juce::File folderFor (const juce::File& projectFolder, const juce::String& windowName)
{
    const auto base = projectFolder.getChildFile ("Complete Session Takes");
    auto name = clean (windowName); if (name.isEmpty()) name = "Take window";
    auto used = [] (const juce::File& f) { return f.isDirectory() && f.getNumberOfChildFiles (juce::File::findFiles) > 0; };
    auto folder = base.getChildFile (name);
    for (int n = 2; used (folder) && n < 10000; ++n) folder = base.getChildFile (name + " - " + juce::String (n));
    return folder;
}

/** One take of the export: what part of it is written (in its samples), and the file it becomes. */
struct Item
{
    juce::Uuid takeId;
    int number = 0;
    juce::int64 from = 0, to = 0;        // the music, with the extra time before and after (kept inside the take)
    juce::String file;                   // its name in the folder
};
struct Plan
{
    std::vector<Item> items;             // the takes that have music, in the order of their numbers
    int noMusic = 0, notLooked = 0;      // takes left out: nothing musical in them; not looked at yet (or could not be read)
    double rate = 0.0;                   // the takes' sample rate (0: none)
    bool mixedRates = false;             // takes at more than one rate: only those at 'rate' (the first take's) are in the plan
    double seconds = 0.0;                // how much audio the files hold together
};

/** What would be written for a take window: every take with music (DUDs too - "they just MIGHT have a note or two that is useful"), from
    'before' seconds ahead of its music to 'after' seconds past it. */
inline Plan plan (const Project& p, const TakeWindowDef& w, double before, double after)
{
    Plan out;
    const int digits = digitsFor (p);
    std::vector<const TakeGroup*> takes;
    for (auto& g : w.groups) if (g.lengthSamples > 0 && g.sampleRate > 0.0) takes.push_back (&g);
    std::stable_sort (takes.begin(), takes.end(), [] (const TakeGroup* a, const TakeGroup* b) { return a->number < b->number; });
    std::set<juce::String> names;
    for (auto* g : takes)
    {
        if (g->musicState == 0) { ++out.notLooked; continue; }
        if (! g->hasMusic()) { ++out.noMusic; continue; }
        if (out.rate <= 0.0) out.rate = g->sampleRate;
        if (std::abs (g->sampleRate - out.rate) > 0.5) { out.mixedRates = true; continue; }
        Item it; it.takeId = g->id; it.number = g->number;
        it.from = juce::jmax ((juce::int64) 0, g->musicIn - (juce::int64) std::llround (juce::jmax (0.0, before) * g->sampleRate));
        it.to = juce::jmin (g->lengthSamples, g->musicOut + (juce::int64) std::llround (juce::jmax (0.0, after) * g->sampleRate));
        if (it.to <= it.from) { ++out.noMusic; continue; }
        const auto base = fileName (g->number, digits, g->barIn, g->barOut, g->dud, w.name, p.name);
        it.file = base;
        for (int n = 2; ! names.insert (it.file.toLowerCase()).second; ++n)        // (two takes with one number: the second says so, nothing is replaced)
            it.file = base.dropLastCharacters (4) + " (" + juce::String (n) + ").WAV";
        out.seconds += (double) (it.to - it.from) / g->sampleRate;
        out.items.push_back (std::move (it));
    }
    return out;
}
} // namespace sessiontakes
} // namespace td
