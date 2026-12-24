#pragma once
#include <juce_core/juce_core.h>
#include <vector>
#include <cstring>

namespace td::paintprof
{
/** How long the named parts of a window's drawing take.
    4.2.4 (asked about on 7 December 2026: "recurring freezes where the audio keeps playing but there is a lag between pressing 2 and the 2 marker
    setting" - the log had 96 redraws of a take window of 150 to 580 ms in one session, and nothing to say which part of the drawing they were): it
    is ALWAYS on now, and a single redraw (or update after a change) of 100 ms or more writes one line to the log with its parts - "Slow drawing:
    take window, 2380 x 940 in 312 ms: takes 300 ms (26), waveforms 251 ms (182) ..." - at most one line a second for each window (the ones left
    out are counted in the next line). A Scope costs two readings of the clock and a look through a handful of names: no memory is asked for.
    With the environment variable FERMATA_PAINT_PROFILE=1 it also writes, as before, a line for every paint of 8 ms or more and the averages
    every 30 paints of each window (a development aid).
    Message thread only. The names are string literals. */
inline bool enabled() { return true; }
inline bool verbose()
{
    static const bool on = juce::SystemStats::getEnvironmentVariable ("FERMATA_PAINT_PROFILE", "0") == "1";
    return on;
}
constexpr double kSlowMs = 100.0;

struct Part { const char* name; double ms = 0.0, thisMs = 0.0; int calls = 0, thisCalls = 0; };
struct Totals
{
    const char* window = nullptr;
    std::vector<Part> parts;
    int paints = 0; double paintMs = 0.0;
    juce::int64 everPaints = 0; double everMs = 0.0;      // (4.2.39: since the program started, never set back - for a check that measures across more than 30 paints)
    juce::uint32 lastSlowLine = 0; int slowLeftOut = 0;
    Part& part (const char* name)
    {
        for (auto& p : parts) if (p.name == name || std::strcmp (p.name, name) == 0) return p;
        parts.push_back ({ name }); return parts.back();
    }
};
inline Totals& totals (const char* window)
{
    static std::vector<std::unique_ptr<Totals>> all;
    for (auto& t : all) if (t->window == window || std::strcmp (t->window, window) == 0) return *t;
    all.push_back (std::make_unique<Totals>()); all.back()->window = window; all.back()->parts.reserve (16);
    return *all.back();
}

struct Scope
{
    Scope (const char* window, const char* part) : w (window), p (part), t0 (juce::Time::getMillisecondCounterHiRes()) {}
    ~Scope() { finish(); }
    /** Ends this part and starts the next one. */
    void next (const char* part) { finish(); p = part; t0 = juce::Time::getMillisecondCounterHiRes(); }
    void finish()
    {
        if (p == nullptr) return;
        auto& part = totals (w).part (p); const auto now = juce::Time::getMillisecondCounterHiRes();
        part.ms += now - t0; ++part.calls; part.thisMs += now - t0; ++part.thisCalls; t0 = now;
        p = nullptr;
    }
    const char* w; const char* p; double t0;
};

inline void write (const juce::String& line) { juce::Logger::writeToLog (line); if (verbose()) { std::printf ("%s\n", line.toRawUTF8()); std::fflush (stdout); } }

/** Call at the end of a window's paint (or of its update after a change). 'note' is asked for only when a line is written: what the window was
    showing (how many rows, the zoom ...), to read the line by. */
template <typename NoteFn>
inline void paintDone (const char* window, double wholeMs, int clipW, int clipH, NoteFn&& note)
{
    auto& t = totals (window);
    t.paintMs += wholeMs; ++t.paints;
    t.everMs += wholeMs; ++t.everPaints;
    const bool isChange = std::strstr (window, "change") != nullptr;
    auto partsOfThisOne = [&t]
    {
        juce::String s;
        std::vector<const Part*> by; for (auto& p : t.parts) if (p.thisCalls > 0) by.push_back (&p);
        std::sort (by.begin(), by.end(), [] (const Part* a, const Part* b) { return a->thisMs > b->thisMs; });
        for (auto* p : by) s << (s.isEmpty() ? "" : ", ") << p->name << " " << juce::String (p->thisMs, 1) << " ms (" << juce::String (p->thisCalls) << ")";
        return s;
    };
    if (verbose() && (wholeMs >= 8.0 || isChange))
        write (juce::String (window) + " one paint of " + juce::String (clipW) + "x" + juce::String (clipH) + ": " + juce::String (wholeMs, 1) + " ms; " + partsOfThisOne());
    else if (! verbose() && wholeMs >= kSlowMs)
    {
        const auto now = juce::Time::getMillisecondCounter();
        if (t.lastSlowLine != 0 && now - t.lastSlowLine < 1000) ++t.slowLeftOut;
        else
        {
            juce::String line = juce::String (isChange ? "Slow update: " : "Slow drawing: ") + window;
            if (clipW > 0 && clipH > 0) line << ", " << clipW << " x " << clipH;
            line << " in " << juce::String (juce::roundToInt (wholeMs)) << " ms: " << partsOfThisOne();
            const juce::String n = note();
            if (n.isNotEmpty()) line << "; " << n;
            if (t.slowLeftOut > 0) line << " (and " << t.slowLeftOut << " more slow ones since the last line)";
            write (line);
            t.lastSlowLine = now; t.slowLeftOut = 0;
        }
    }
    for (auto& p : t.parts) { p.thisMs = 0.0; p.thisCalls = 0; }
    if (! verbose()) { if (t.paints >= 30) { t.paints = 0; t.paintMs = 0.0; for (auto& p : t.parts) { p.ms = 0.0; p.calls = 0; } } return; }
    if (t.paints < 30) return;
    juce::String line = juce::String (window) + " paint: " + juce::String (t.paintMs / t.paints, 1) + " ms average over " + juce::String (t.paints) + ";";
    for (auto& p : t.parts) line << " " << p.name << " " << juce::String (p.ms / t.paints, 1) << " ms (" << juce::String (p.calls / t.paints) << " calls)";
    write (line);
    t.paints = 0; t.paintMs = 0.0; for (auto& p : t.parts) { p.ms = 0.0; p.calls = 0; }
}
inline void paintDone (const char* window, double wholeMs, int clipW = 0, int clipH = 0) { paintDone (window, wholeMs, clipW, clipH, [] { return juce::String(); }); }
} // namespace td::paintprof
