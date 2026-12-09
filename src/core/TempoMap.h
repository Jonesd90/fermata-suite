#pragma once
#include <juce_core/juce_core.h>
#include <algorithm>
#include <cmath>
#include <vector>
#include "FileSync.h"
#include "PitchPipe.h"

namespace td
{
/** fermata 4.0.0 - the tempo map (asked for on 5 and 6 December 2026): "a way to build a click tempo map ... you set the starting tempo by adding
    the time signature, BPM and number of bars at that tempo. You then can add a line and you add the next set of bars at their tempo ... Each
    line has a box at the end labelled 'tempo change' and you can insert the ending tempo that you want to finish up at and the tempo will slide
    from the tempo you start at, and end up at the tempo you type in there. ... If the user needs a custom change ... they can draw it by hand on
    a graph with the option to have fermata smooth it out nicely."

    A map is a list of sections (the lines). A section is so many bars of one time signature, starting at a tempo. With an end tempo it changes
    speed across the section and ARRIVES at that tempo on the first beat after it (so the next line, written at that tempo, carries straight on).
    The change is even to the ear - every beat is the same percentage faster (or slower) than the one before - unless a curve was drawn: then the
    tempo follows the curve (evenly spaced points along the section, the first at the section's tempo, the last at its end tempo).

    The tempo is that of the beat the time signature names (a quarter note in 4/4, an eighth in 6/8), as in the Click window.

    A map has its own count-in (TempoCountIn), played before the bar the click starts at.

    A map lives in a file of its own (".fmtempo", in the project's "Tempo maps" folder), so it can be copied, sent and used by several take
    windows. Each take window keeps what it plays the map WITH (TempoClickDef). */
struct TempoSection
{
    int    bars = 8, beatsPerBar = 4, beatUnit = 4;
    double bpm = 120.0;
    double endBpm = 0.0;                  // 0: the tempo does not change in this section
    bool   custom = false;                // the change follows 'curve' (only with an end tempo)
    std::vector<double> curve;            // the tempo at evenly spaced places along the section, both ends included (2 points or more)

    static constexpr int kCurvePoints = 65;
    int beats() const noexcept { return juce::jmax (1, bars) * juce::jmax (1, beatsPerBar); }
    bool changes() const noexcept { return endBpm > 0.0 && std::abs (endBpm - bpm) > 1.0e-9; }
    double endTempo() const noexcept { return endBpm > 0.0 ? endBpm : bpm; }
    bool drawn() const noexcept { return custom && endBpm > 0.0 && curve.size() >= 2; }
    /** The tempo at a place in the section (0 = its first beat, 1 = the first beat after it). */
    double tempoAt (double x) const noexcept
    {
        x = juce::jlimit (0.0, 1.0, x);
        if (drawn())
        {
            const double p = x * (double) (curve.size() - 1);
            const size_t i = juce::jmin ((size_t) p, curve.size() - 2);
            return juce::jlimit (kMinBpm, kMaxBpm, curve[i] + (p - (double) i) * (curve[i + 1] - curve[i]));
        }
        if (! changes()) return bpm;
        return bpm * std::pow (endBpm / bpm, x);            // the same ratio from every beat to the next: an even change to the ear
    }
    /** The even change, as a curve to start drawing from. */
    void makeCurve()
    {
        const bool was = custom; custom = false;
        std::vector<double> c ((size_t) kCurvePoints);
        for (int i = 0; i < kCurvePoints; ++i) c[(size_t) i] = tempoAt ((double) i / (double) (kCurvePoints - 1));
        curve = std::move (c); custom = was;
    }
    /** After the section's tempo or end tempo was typed anew: the drawn curve keeps its shape and is bent to start and end where they now are. */
    void pinCurve()
    {
        if (curve.size() < 2) return;
        const double d0 = bpm - curve.front(), d1 = endTempo() - curve.back();
        for (size_t i = 0; i < curve.size(); ++i)
        {
            const double x = (double) i / (double) (curve.size() - 1);
            curve[i] = juce::jlimit (kMinBpm, kMaxBpm, curve[i] + d0 * (1.0 - x) + d1 * x);
        }
        curve.front() = bpm; curve.back() = endTempo();
    }
    /** "Smooth": the drawn curve with its wobbles taken out (each point drawn towards the mean of its neighbours, several times over); the ends stay. */
    void smoothCurve (int passes = 24)
    {
        if (curve.size() < 3) return;
        for (int p = 0; p < passes; ++p)
        {
            std::vector<double> c = curve;
            for (size_t i = 1; i + 1 < curve.size(); ++i) c[i] = 0.25 * curve[i - 1] + 0.5 * curve[i] + 0.25 * curve[i + 1];
            curve = std::move (c);
        }
    }
    void tidy()
    {
        bars = juce::jlimit (1, 9999, bars); beatsPerBar = juce::jlimit (1, 32, beatsPerBar);
        if (beatUnit != 1 && beatUnit != 2 && beatUnit != 4 && beatUnit != 8 && beatUnit != 16 && beatUnit != 32) beatUnit = 4;
        bpm = juce::jlimit (kMinBpm, kMaxBpm, std::isfinite (bpm) ? bpm : 120.0);
        if (! std::isfinite (endBpm) || endBpm <= 0.0) endBpm = 0.0; else endBpm = juce::jlimit (kMinBpm, kMaxBpm, endBpm);
        if (endBpm <= 0.0) custom = false;
        if (curve.size() > 4096) curve.resize (4096);
        for (auto& v : curve) v = juce::jlimit (kMinBpm, kMaxBpm, std::isfinite (v) ? v : bpm);
        if (custom && curve.size() < 2) makeCurve();
        if (custom) { curve.front() = bpm; curve.back() = endTempo(); }
    }
    static constexpr double kMinBpm = 20.0, kMaxBpm = 400.0;
};

/** The map's count-in (6 December 2026): "how many bars and beats intro they need to hear before they come in to get the tempo. The user chooses
    either a number of beats or (default) bars. The user can choose a different tempo, time signature and number of bars. When the click is started
    it plays this Count-In first then immediately plays the built tempo map. Each map built has its own Count-In."

    So many bars - or beats - before the bar the click starts at. Left alone it is in that bar's tempo and time signature; with 'own' it has the
    tempo and time signature typed for it. Counted in beats, it ends where a bar would: 2 beats of 4/4 are the bar's 3rd and 4th. */
struct TempoCountIn
{
    int    amount = 1;                    // bars, or beats with 'inBeats' (0: no count-in)
    bool   inBeats = false;
    bool   own = false;                   // its own tempo and time signature (below); else those of the bar the click starts at
    int    beatsPerBar = 4, beatUnit = 4;
    double bpm = 120.0;

    static constexpr int kMaxBars = 16, kMaxBeats = 64;
    void tidy()
    {
        amount = juce::jlimit (0, inBeats ? kMaxBeats : kMaxBars, amount); beatsPerBar = juce::jlimit (1, 32, beatsPerBar);
        if (beatUnit != 1 && beatUnit != 2 && beatUnit != 4 && beatUnit != 8 && beatUnit != 16 && beatUnit != 32) beatUnit = 4;
        bpm = juce::jlimit (TempoSection::kMinBpm, TempoSection::kMaxBpm, std::isfinite (bpm) ? bpm : 120.0);
    }
};

/** One beat of a map as it is played. */
struct TempoBeat
{
    double seconds = 0.0;                 // from the first beat played (the count-in's first beat, when there is one)
    double length = 0.0;                  // until the next beat
    int    bar = 1;                       // the bar's number in the map (1 = its first); a count-in's bars are 0, -1 ... backwards from the start bar
    int    beat = 0;                      // in the bar, from 0
    int    perBar = 4, unit = 4;
    double bpm = 120.0;
    int    section = 0;
    bool   countIn = false;
};

struct TempoMapDef
{
    juce::String name { "Tempo map" };
    std::vector<TempoSection> sections { TempoSection() };
    TempoCountIn countIn;

    static constexpr const char* kFormat = "Fermata tempo map";
    static constexpr const char* kExtension = ".fmtempo";

    int totalBars() const noexcept { int n = 0; for (auto& s : sections) n += juce::jmax (1, s.bars); return n; }
    /** The first bar (from 1) of a section. */
    int firstBarOf (int section) const noexcept { int n = 1; for (int i = 0; i < section && i < (int) sections.size(); ++i) n += juce::jmax (1, sections[(size_t) i].bars); return n; }
    /** The section a bar is in (-1: no such bar). */
    int sectionOfBar (int bar) const noexcept
    {
        int first = 1;
        for (int i = 0; i < (int) sections.size(); ++i) { const int b = juce::jmax (1, sections[(size_t) i].bars); if (bar >= first && bar < first + b) return i; first += b; }
        return -1;
    }
    void tidy() { if (sections.empty()) sections.push_back (TempoSection()); if (sections.size() > 2000) sections.resize (2000); for (auto& s : sections) s.tidy(); countIn.tidy(); if (name.trim().isEmpty()) name = "Tempo map"; }

    /** The count-in before 'fromBar' as it will be played: how many beats, of what bar, at what tempo. */
    void countInFor (int fromBar, int& nBeats, int& perBar, int& unit, double& tempo) const noexcept
    {
        nBeats = 0; perBar = 4; unit = 4; tempo = 120.0;
        const int s0 = sectionOfBar (juce::jlimit (1, juce::jmax (1, totalBars()), fromBar));
        if (s0 < 0) return;
        const auto& s = sections[(size_t) s0];
        if (countIn.own) { perBar = juce::jmax (1, countIn.beatsPerBar); unit = countIn.beatUnit; tempo = countIn.bpm; }
        else
        {
            perBar = juce::jmax (1, s.beatsPerBar); unit = s.beatUnit;
            tempo = s.tempoAt ((double) ((juce::jlimit (1, juce::jmax (1, totalBars()), fromBar) - firstBarOf (s0)) * perBar) / (double) (juce::jmax (1, s.bars) * perBar));
        }
        nBeats = juce::jmax (0, countIn.inBeats ? juce::jmin (countIn.amount, TempoCountIn::kMaxBeats) : juce::jmin (countIn.amount, TempoCountIn::kMaxBars) * perBar);
    }

    /** The beats of bars 'fromBar' to 'toBar' (both played; toBar 0 or past the end: to the last bar) - after the map's count-in, with
        'withCountIn'. 'total' gets the length in seconds, to the end of the last beat. Never more than kMaxBeats. */
    std::vector<TempoBeat> beats (int fromBar, int toBar, bool withCountIn, double* total = nullptr) const
    {
        std::vector<TempoBeat> out;
        const int last = totalBars();
        fromBar = juce::jlimit (1, juce::jmax (1, last), fromBar);
        toBar = toBar <= 0 || toBar > last ? last : juce::jmax (fromBar, toBar);
        double t = 0.0;
        if (withCountIn)
        {
            int n, per, unit; double tempo; countInFor (fromBar, n, per, unit, tempo);
            for (int j = 0; j < n; ++j)
            {
                const int r = n - 1 - j;                                                   // beats still to come after this one: the count ends where a bar ends
                TempoBeat e; e.seconds = t; e.length = 60.0 / tempo; e.bar = -(r / per); e.beat = per - 1 - (r % per); e.perBar = per; e.unit = unit; e.bpm = tempo;
                e.section = juce::jmax (0, sectionOfBar (fromBar)); e.countIn = true;
                out.push_back (e); t += e.length;
            }
        }
        int first = 1;
        for (int i = 0; i < (int) sections.size() && (int) out.size() < kMaxBeats; ++i)
        {
            const auto& s = sections[(size_t) i];
            const int per = juce::jmax (1, s.beatsPerBar), nBars = juce::jmax (1, s.bars), nBeats = nBars * per;
            for (int b = 0; b < nBars && (int) out.size() < kMaxBeats; ++b)
            {
                const int bar = first + b;
                if (bar < fromBar || bar > toBar) continue;
                for (int k = 0; k < per; ++k)
                {
                    TempoBeat e; e.bpm = s.tempoAt ((double) (b * per + k) / (double) nBeats);
                    e.seconds = t; e.length = 60.0 / e.bpm; e.bar = bar; e.beat = k; e.perBar = per; e.unit = s.beatUnit; e.section = i;
                    out.push_back (e); t += e.length;
                }
            }
            first += nBars;
        }
        if (total != nullptr) *total = t;
        return out;
    }
    /** How long bars 'fromBar' to 'toBar' last, in seconds. */
    double seconds (int fromBar = 1, int toBar = 0) const { double t = 0.0; beats (fromBar, toBar, false, &t); return t; }
    static constexpr int kMaxBeats = 400000;

    // ---- the file
    juce::var toVar() const
    {
        auto* o = new juce::DynamicObject(); juce::var v (o);
        o->setProperty ("format", kFormat); o->setProperty ("version", 1); o->setProperty ("name", name);
        juce::Array<juce::var> ss;
        for (auto& s : sections)
        {
            auto* so = new juce::DynamicObject();
            so->setProperty ("bars", s.bars); so->setProperty ("beats", s.beatsPerBar); so->setProperty ("unit", s.beatUnit); so->setProperty ("bpm", s.bpm);
            if (s.endBpm > 0.0) so->setProperty ("endBpm", s.endBpm);
            if (s.custom) { so->setProperty ("custom", true); juce::Array<juce::var> c; for (double x : s.curve) c.add (x); so->setProperty ("curve", c); }
            ss.add (juce::var (so));
        }
        o->setProperty ("sections", ss);
        auto* co = new juce::DynamicObject();
        co->setProperty ("amount", countIn.amount); co->setProperty ("inBeats", countIn.inBeats); co->setProperty ("own", countIn.own);
        co->setProperty ("beats", countIn.beatsPerBar); co->setProperty ("unit", countIn.beatUnit); co->setProperty ("bpm", countIn.bpm);
        o->setProperty ("countIn", juce::var (co));
        return v;
    }
    static bool fromVar (const juce::var& v, TempoMapDef& m)
    {
        if (! v.isObject() || v["format"].toString() != kFormat || ! v["sections"].isArray()) return false;
        m = TempoMapDef(); m.sections.clear();
        m.name = v["name"].toString();
        for (auto& sv : *v["sections"].getArray())
        {
            if (! sv.isObject()) continue;
            TempoSection s;
            s.bars = (int) sv["bars"]; s.beatsPerBar = (int) sv["beats"]; s.beatUnit = (int) sv["unit"]; s.bpm = (double) sv["bpm"];
            s.endBpm = sv.hasProperty ("endBpm") ? (double) sv["endBpm"] : 0.0;
            s.custom = sv.hasProperty ("custom") && (bool) sv["custom"];
            if (auto* c = sv["curve"].getArray()) for (auto& x : *c) { if (s.curve.size() >= 4096) break; s.curve.push_back ((double) x); }
            m.sections.push_back (std::move (s));
        }
        if (const auto c = v["countIn"]; c.isObject())
        {
            m.countIn.amount = (int) c["amount"]; m.countIn.inBeats = (bool) c["inBeats"]; m.countIn.own = (bool) c["own"];
            if (c.hasProperty ("beats")) m.countIn.beatsPerBar = (int) c["beats"];
            if (c.hasProperty ("unit")) m.countIn.beatUnit = (int) c["unit"];
            if (c.hasProperty ("bpm")) m.countIn.bpm = (double) c["bpm"];
        }
        m.tidy();
        return true;
    }
    bool save (const juce::File& f, juce::String* error = nullptr) const
    {
        f.getParentDirectory().createDirectory();
        return filesync::replaceTextSafely (f, juce::JSON::toString (toVar(), false), false, error);
    }
    static bool load (const juce::File& f, TempoMapDef& m)
    {
        if (! f.existsAsFile() || f.getSize() > 16 * 1024 * 1024) return false;
        return fromVar (juce::JSON::parse (f.loadFileAsString()), m);
    }

    /** The beats as the player wants them (MapClickEvent, PitchPipe.h): a beat at its sample, and the quavers between the beats (played only while
        the quaver ticks are on). 'total' gets the length in samples. */
    static std::vector<MapClickEvent> events (const std::vector<TempoBeat>& beats, double sampleRate, juce::int64* total = nullptr)
    {
        std::vector<MapClickEvent> ev; ev.reserve (beats.size() * 2);
        double end = 0.0;
        for (auto& b : beats)
        {
            MapClickEvent e; e.at = (juce::int64) std::llround (b.seconds * sampleRate); e.kind = 0; e.beat = (juce::uint8) juce::jlimit (0, 255, b.beat);
            e.perBar = (juce::uint8) juce::jlimit (1, 255, b.perBar); e.bar = b.bar; e.bpm = (float) b.bpm;
            e.tickToo = b.unit <= 8 || b.beat % 2 == 0;                                    // (the quaver that falls on the beat: the Click window's rule)
            ev.push_back (e);
            const int q = ClickTrack::quaversPerBeat (b.unit);
            for (int k = 1; k < q; ++k)
            {
                MapClickEvent t = e; t.kind = 1; t.at = (juce::int64) std::llround ((b.seconds + b.length * (double) k / (double) q) * sampleRate);
                ev.push_back (t);
            }
            end = b.seconds + b.length;
        }
        if (total != nullptr) *total = (juce::int64) std::llround (end * sampleRate);
        return ev;
    }
};

/** What a take window plays its tempo map with (saved with the take window): which map (a file in the project's "Tempo maps" folder), from which
    bar to which, and the sound, level and outputs - the same choices as the Click window has. */
struct TempoClickDef
{
    juce::String mapFile;                 // the file's name in the "Tempo maps" folder ("" = none chosen yet)
    int    startBar = 1, endBar = 0;      // endBar 0: the map's last bar
    bool   accent = true;
    int    sound = 2;                     // ClickTrack::Sound (2 = Soft)
    float  levelDb = -14.0f;
    bool   quaverTicks = false;
    float  tickDb = -20.0f;
    std::vector<int> outputs;
    bool   toTalkback = false;

    juce::var toVar() const
    {
        auto* o = new juce::DynamicObject(); juce::var v (o);
        o->setProperty ("map", mapFile); o->setProperty ("startBar", startBar); o->setProperty ("endBar", endBar);
        o->setProperty ("accent", accent); o->setProperty ("sound", sound); o->setProperty ("level", levelDb); o->setProperty ("quavers", quaverTicks); o->setProperty ("tick", tickDb);
        juce::Array<juce::var> outs; for (int c : outputs) outs.add (c); o->setProperty ("outputs", outs);
        o->setProperty ("toTalkback", toTalkback);
        return v;
    }
    static TempoClickDef fromVar (const juce::var& v)
    {
        TempoClickDef d;
        if (! v.isObject()) return d;
        d.mapFile = juce::File::createLegalFileName (v["map"].toString());
        d.startBar = juce::jlimit (1, 1000000, (int) v["startBar"]); d.endBar = juce::jlimit (0, 1000000, (int) v["endBar"]);
        d.accent = v.hasProperty ("accent") ? (bool) v["accent"] : true;
        d.sound = juce::jlimit (0, (int) ClickTrack::NumSounds - 1, v.hasProperty ("sound") ? (int) v["sound"] : 2);
        d.levelDb = juce::jlimit (-60.0f, 0.0f, v.hasProperty ("level") ? (float) (double) v["level"] : -14.0f);
        d.quaverTicks = (bool) v["quavers"]; d.tickDb = juce::jlimit (-60.0f, 20.0f, v.hasProperty ("tick") ? (float) (double) v["tick"] : -20.0f);
        if (auto* a = v["outputs"].getArray()) for (auto& c : *a) { if (d.outputs.size() >= 512) break; d.outputs.push_back ((int) c); }
        d.toTalkback = (bool) v["toTalkback"];
        return d;
    }
    bool isDefault() const { return mapFile.isEmpty() && startBar == 1 && endBar == 0 && accent && sound == 2 && levelDb == -14.0f && ! quaverTicks && tickDb == -20.0f && outputs.empty() && ! toTalkback; }
};
} // namespace td
