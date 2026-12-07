#pragma once
#include "AppContext.h"
#include "Uikit.h"
#include "../core/TakeMatch.h"
#include "../core/TimeFormat.h"

namespace td::takeversions
{
/** fermata 4.2.7 - the other versions of a marked part, in the TAKE window (asked for on 7 December 2026: "use the engine that already provides a
    'find alternative take' in the edit window and use it in the take window. For example I might be finding the takes I want in the take window
    and I hear a mistake in the current best take. I might like to make a 1/2 mark selection and right click it and choose either 'highlight other
    takes with this section' OR 'List other versions of this extract'" - and "an 'include takes with no bars set' option, in case the user just
    simply doesn't have the data for all of them").

    The search is the edit window's Find other versions (VersionsWindow.h, core/TakeMatch.h) with the marked part taken from a take, not from a
    piece of an edit: the part with the music either side of it (kContextSeconds in all) is looked for in every take of the window - around the
    marked bars when the takes have their bars entered, from end to end otherwise - and the part on its own then says exactly where it starts and
    ends in each place found; what only the part on its own finds (a false start is shorter than the context) is "possible". Nothing is read from
    the disc: every take's fingerprint is the take matching's (so take matching is switched on for the window when it is off, and the search fills
    in as takes are analysed - run() is called again while 'waiting').

    One Search for a take window (AppContext::takeSearches); the take window draws its hits as blue boxes and the list window lists them. */
struct Hit
{
    juce::Uuid takeId; juce::String takeName;
    double start = 0.0, end = 0.0, cost = 0.0, stretch = 1.0;     // seconds in the take
    int barIn = 0, barOut = 0;                                    // the take's bars, when entered
    bool possible = false, noBars = false, dud = false, pending = false;      // pending: the take is still to be analysed (no place yet)
    int pass = 0, passes = 0;
};

/** The setting: takes with no bars entered are searched too (from end to end) when the marked part's take has its bars. On to begin with. */
inline bool includeNoBars (AppContext& app) { auto* st = app.props.getUserSettings(); return st == nullptr || st->getBoolValue ("versionsIncludeNoBars", true); }
inline void setIncludeNoBars (AppContext& app, bool on) { if (auto* st = app.props.getUserSettings()) { st->setValue ("versionsIncludeNoBars", on); app.props.saveIfNeeded(); } }

class Search
{
public:
    Search (AppContext& a, const juce::Uuid& window, const juce::Uuid& take, double inSeconds, double outSeconds)
        : windowId (window), srcTakeId (take), srcIn (inSeconds), srcOut (outSeconds), app (a) {}

    const juce::Uuid windowId, srcTakeId;
    const double srcIn, srcOut;                 // the marked part, seconds in its take
    std::vector<Hit> hits;                      // in recording order; a take's own places by time
    juce::String status;
    bool waiting = true;                        // takes are still to be analysed: run() again in a while
    int gen = 0;                                // goes up whenever run() has been through

    /** The option was switched, or the bars were changed: everything is searched afresh. */
    void again() { searched.clear(); run(); }

    void run()
    {
        ++gen; hits.clear();
        auto* w = app.project.findTakeWindow (windowId);
        const TakeGroup* src = w != nullptr ? w->findGroup (srcTakeId) : nullptr;
        if (src == nullptr) { status = "The take the part was marked in is no longer there."; waiting = false; return; }
        if (! makePassage())
        {
            const bool held = app.recMode();
            status = held ? "Waiting: the marked part's take is still to be analysed, and take matching is held while Rec is on."
                          : "Analysing the take the marked part is in ...";
            waiting = true; return;
        }
        if (part.empty()) { status = "The marked part's take could not be analysed (its audio could not be read)."; waiting = false; return; }
        if (takematch::mostlySilent (part, 0, part.frames())) { status = "The marked part is mostly silence: there is no music in it to look for."; waiting = false; return; }
        const bool withNoBars = includeNoBars (app);
        int barLo = 0, barHi = 0;
        if (src->barIn > 0 && src->lengthSeconds() > 0.0)
            if (const auto map = takematch::barMapOf (*own, src->barIn, src->barOut, src->lengthSeconds()); map.valid())
            { barLo = map.barAt (srcIn); barHi = juce::jmax (barLo, map.barAt (juce::jmax (srcIn, srcOut - 0.01))); }
        int pending = 0, leftOut = 0, noBarsLeftOut = 0, noBarsSearched = 0;
        for (auto& g : w->groups)
        {
            bool endToEnd = barLo <= 0, flagNoBars = false;
            if (barLo > 0 && g.id != srcTakeId)
            {
                if (g.barIn <= 0) { if (! withNoBars) { ++noBarsLeftOut; continue; } endToEnd = true; flagNoBars = true; ++noBarsSearched; }
                else if (! takematch::BarMap { g.barIn, juce::jmax (g.barIn, g.barOut), 0.0, 1.0 }.hasAny (barLo, barHi)) { ++leftOut; continue; }
            }
            const auto name = w->displayName (g);
            auto full = app.takeMatch.fingerprintFor (g.id);
            if (full == nullptr)
            {
                const auto st = app.takeMatch.statusOf (g.id);
                if (st.state == TakeMatchService::State::NoAudio || st.state == TakeMatchService::State::Failed) continue;
                Hit h; h.takeId = g.id; h.takeName = name; h.dud = g.dud; h.pending = true; h.noBars = flagNoBars; h.barIn = g.barIn; h.barOut = g.barOut;
                hits.push_back (h); ++pending;
                continue;
            }
            if (auto done = searched.find (g.id); done != searched.end() && done->second.first == full)      // (searched already, with this fingerprint)
            {
                for (auto& h : done->second.second) hits.push_back (h);
                continue;
            }
            const takematch::Fingerprint* fp = full.get();
            takematch::Fingerprint window; double offset = 0.0;
            if (! endToEnd && g.barIn > 0)
            {
                const auto map = takematch::barMapOf (*full, g.barIn, g.barOut, full->lengthSeconds());
                double a = 0.0, b = 0.0; searchSpan (map, barLo, barHi, a, b);
                if (const double need = passage.lengthSeconds() + 4.0; b - a < need) { a -= (need - (b - a)) * 0.5; b = a + need; }
                const int f0 = juce::jlimit (0, full->frames(), (int) std::floor (a * full->fps)), f1 = juce::jlimit (f0, full->frames(), (int) std::ceil (b * full->fps));
                if (f0 > 0 || f1 < full->frames()) { window = full->slice (f0, f1); fp = &window; offset = (double) f0 / full->fps; }
            }
            auto shifted = [offset] (takematch::Version v) { v.start += offset; v.end += offset; return v; };
            auto notOwn = [&] (const takematch::Version& v) { return g.id != srcTakeId || (v.start >= srcOut - 0.5 || v.end <= srcIn + 0.5); };      // (not the marked part itself)
            std::vector<takematch::Version> sure, maybe;
            for (auto v : takematch::findVersions (passage, *fp, takematch::kVersionCost, innerFrom, innerTo))
            {
                v = takematch::placePart (part, *full, shifted (v));
                if (notOwn (v)) sure.push_back (v);
            }
            for (auto v : takematch::findVersions (part, *fp, takematch::kPossibleCost))
            {
                v = shifted (v);
                bool inSure = false;
                for (auto& s2 : sure) if (v.start < s2.end + 0.5 && v.end > s2.start - 0.5) inSure = true;
                if (! inSure && notOwn (v)) maybe.push_back (v);
            }
            std::sort (sure.begin(), sure.end(), [] (const takematch::Version& a, const takematch::Version& b) { return a.start < b.start; });
            std::vector<Hit> mine; int k = 0;
            auto hitOf = [&] (const takematch::Version& v)
            {
                Hit h; h.takeId = g.id; h.takeName = name; h.dud = g.dud; h.noBars = flagNoBars; h.barIn = g.barIn; h.barOut = g.barOut;
                h.start = juce::jlimit (0.0, g.lengthSeconds(), v.start); h.end = juce::jlimit (h.start, g.lengthSeconds(), v.end); h.cost = v.cost; h.stretch = v.stretch;
                return h;
            };
            for (auto& v : sure) { auto h = hitOf (v); h.pass = ++k; h.passes = (int) sure.size(); if (h.end > h.start) mine.push_back (h); }
            for (auto& v : maybe) { auto h = hitOf (v); h.possible = true; if (h.end > h.start) mine.push_back (h); }
            std::sort (mine.begin(), mine.end(), [] (const Hit& a, const Hit& b) { return a.start < b.start; });
            for (auto& h : mine) hits.push_back (h);
            searched[g.id] = { full, mine };
        }
        int found = 0, possible = 0; for (auto& h : hits) { if (h.pending) continue; if (h.possible) ++possible; else ++found; }
        juce::String s = found == 0 ? "No other version found" : found == 1 ? "1 other version found" : juce::String (found) + " other versions found";
        if (possible > 0) s << ", and " << possible << " possible (check by ear)";
        if (pending > 0) s << "; " << pending << (pending == 1 ? " take is" : " takes are") << " still to be analysed"
                           << (app.recMode() ? " (held while Rec is on)" : app.takeMatch.isPaused() ? " (take matching is paused)" : "");
        if (barLo > 0) s << "; searched around bar" << (barHi > barLo ? "s " + juce::String (barLo) + "-" + juce::String (barHi) : " " + juce::String (barLo));
        if (leftOut > 0) s << "; " << leftOut << (leftOut == 1 ? " take does" : " takes do") << " not have those bars";
        if (noBarsSearched > 0) s << "; " << noBarsSearched << (noBarsSearched == 1 ? " take has" : " takes have") << " no bars set (searched from end to end)";
        if (noBarsLeftOut > 0) s << "; " << noBarsLeftOut << (noBarsLeftOut == 1 ? " take has" : " takes have") << " no bars set (left out)";
        status = s + ".";
        waiting = pending > 0;
    }

private:
    /** The marked part and the part with the music either side, cut from its own take's fingerprint. False while that is still being made. */
    bool makePassage()
    {
        if (own != nullptr) return true;
        auto fp = app.takeMatch.fingerprintFor (srcTakeId);
        if (fp == nullptr)
        {
            const auto st = app.takeMatch.statusOf (srcTakeId).state;
            if (st != TakeMatchService::State::NoAudio && st != TakeMatchService::State::Failed) return false;
            own = std::make_shared<takematch::Fingerprint>();                    // (it cannot be analysed: 'part' stays empty, and run() says so)
            return true;
        }
        own = fp;
        const double fps = fp->fps;
        const int p0 = juce::jlimit (0, fp->frames(), (int) std::lround (srcIn * fps)), p1 = juce::jlimit (p0, fp->frames(), (int) std::lround (srcOut * fps));
        const int need = (int) std::lround (takematch::kContextSeconds * fps);
        int c0 = p0, c1 = p1;
        if (c1 - c0 < need)
        {
            const int extra = (need - (c1 - c0)) / 2;
            c0 = juce::jmax (0, c0 - extra); c1 = juce::jmin (fp->frames(), c1 + extra);
            if (c1 - c0 < need) { c0 = juce::jmax (0, c1 - need); c1 = juce::jmin (fp->frames(), c0 + need); }
        }
        part = fp->slice (p0, p1); passage = fp->slice (c0, c1); innerFrom = p0 - c0; innerTo = p1 - c0;
        return true;
    }
    /** Where in a take with these bars bars lo..hi should be, with room either side (as VersionsComponent::searchSpan). */
    static void searchSpan (const takematch::BarMap& m, int lo, int hi, double& from, double& to)
    {
        const double margin = 2.0 * m.barLength() + 0.05 * (m.to - m.from) + 2.0;
        from = m.timeOf (juce::jmax (lo, m.barIn)) - margin;
        to = m.timeOf (juce::jmin (hi, m.barOut) + 1) + margin;
    }

    AppContext& app;
    std::shared_ptr<const takematch::Fingerprint> own;
    takematch::Fingerprint part, passage; int innerFrom = 0, innerTo = -1;
    std::map<juce::Uuid, std::pair<std::shared_ptr<const takematch::Fingerprint>, std::vector<Hit>>> searched;
};

/** Starts the search for the part between marks 1 and 2 of a take window (and switches its take matching on when it is off). Null when there are
    no marks. The take window's timer runs it again while takes are still being analysed. */
inline std::shared_ptr<Search> begin (AppContext& app, const juce::Uuid& windowId)
{
    auto* w = app.project.findTakeWindow (windowId);
    if (w == nullptr || w->editTake.isNull() || w->editIn < 0.0 || w->editOut <= w->editIn || w->findGroup (w->editTake) == nullptr) return {};
    if (! w->takeMatching) app.setTakeMatching (windowId, true);
    auto s = std::make_shared<Search> (app, windowId, w->editTake, w->editIn, w->editOut);
    app.takeSearches[windowId] = s; ++app.takeSearchGen;
    s->run();
    return s;
}
inline void clear (AppContext& app, const juce::Uuid& windowId) { if (app.takeSearches.erase (windowId) > 0) ++app.takeSearchGen; }
inline std::shared_ptr<Search> of (AppContext& app, const juce::Uuid& windowId) { auto it = app.takeSearches.find (windowId); return it != app.takeSearches.end() ? it->second : nullptr; }

/** The list window: "List other versions of this extract". One line for each place found - click it to hear it (from half a second before to half a
    second after, through the take window's mixer), Play all to hear them one after another, Go to this one (or a double click) to be taken there in
    the take window, with marks 1 and 2 put on it. It never changes an edit. */
class Panel : public juce::Component, private juce::ListBoxModel, private juce::Timer
{
public:
    Panel (AppContext& a, const juce::Uuid& window) : app (a), windowId (window)
    {
        for (juce::Component* c : std::initializer_list<juce::Component*> { &status, &noBars, &list, &goButton, &playAll, &stopButton }) addAndMakeVisible (c);
        status.setFont (juce::FontOptions (13.0f)); status.setColour (juce::Label::textColourId, theme::text);
        status.setJustificationType (juce::Justification::topLeft); status.setMinimumHorizontalScale (0.8f);
        noBars.setButtonText ("Include takes with no bars set  (they are searched from end to end)");
        noBars.setToggleState (includeNoBars (app), juce::dontSendNotification);
        noBars.onClick = [this] { setIncludeNoBars (app, noBars.getToggleState()); if (auto s = of (app, windowId)) { s->again(); ++app.takeSearchGen; } refresh(); };
        list.setModel (this); list.setRowHeight (24);
        list.setColour (juce::ListBox::backgroundColourId, theme::field); list.setColour (juce::ListBox::outlineColourId, theme::border); list.setOutlineThickness (1);
        goButton.setTooltip ("Go to this one: the take window shows it, with marks 1 and 2 on it.");
        playAll.setTooltip ("Play all: every version in turn, from the one chosen.");
        stopButton.setTooltip ("Stop: stops the audition.");
        goButton.onClick = [this] { goTo (list.getSelectedRow()); };
        playAll.onClick = [this] { all = true; play (juce::jmax (0, firstPlayable (list.getSelectedRow()))); };
        stopButton.onClick = [this] { stop(); };
        startTimerHz (20);
        refresh();
        setSize (700, 460);
    }
    ~Panel() override { if (playing >= 0) app.stopPlayback(); list.setModel (nullptr); }
    void paint (juce::Graphics& g) override { g.fillAll (theme::window); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 8);
        status.setBounds (r.removeFromTop (54).withTrimmedRight (grid::cornerReserve));
        noBars.setBounds (r.removeFromTop (24));
        r.removeFromTop (4);
        auto keys = r.removeFromBottom (30); r.removeFromBottom (6);
        goButton.setBounds (keys.removeFromLeft (150)); keys.removeFromLeft (8);
        playAll.setBounds (keys.removeFromLeft (100)); keys.removeFromLeft (8);
        stopButton.setBounds (keys.removeFromLeft (80));
        list.setBounds (r);
    }

private:
    int getNumRows() override { return (int) rows.size(); }
    void paintListBoxItem (int i, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (! juce::isPositiveAndBelow (i, (int) rows.size())) return;
        const auto& r = rows[(size_t) i];
        if (selected) { g.setColour (theme::accent.withAlpha (0.45f)); g.fillRect (0, 0, w, h); }
        if (i == playing) { g.setColour (juce::Colour (0xff59c984)); g.fillRect (0, 0, 4, h); }
        g.setColour (r.pending ? juce::Colour (0xff9aa3ad) : juce::Colours::white.withAlpha (r.possible ? 0.75f : 0.95f));
        g.setFont (juce::FontOptions (13.0f, r.possible || r.pending ? juce::Font::plain : juce::Font::bold));
        g.drawFittedText (textOf (r), 10, 0, w - 16, h, juce::Justification::centredLeft, 1, 0.75f);
    }
    void listBoxItemClicked (int i, const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) { all = false; play (i); } }
    void listBoxItemDoubleClicked (int i, const juce::MouseEvent&) override { goTo (i); }
    void selectedRowsChanged (int) override { updateKeys(); }

    juce::String textOf (const Hit& r) const
    {
        if (r.pending) return r.takeName + "   (analysing this take ...)";
        juce::String t = r.takeName + "   at " + timefmt::minSecText (r.start, 1) + " - " + timefmt::minSecText (r.end, 1);
        if (r.barIn > 0) t << "   bars " << r.barIn << "-" << juce::jmax (r.barIn, r.barOut);
        if (r.possible) t << "   possible - check by ear";
        else if (r.passes > 1) t << "   (" << r.pass << (r.pass == 1 ? "st" : r.pass == 2 ? "nd" : r.pass == 3 ? "rd" : "th") << " of " << r.passes << ")";
        if (r.noBars) t << "   no bars - check by ear";
        t << "   match " << juce::roundToInt (100.0 * juce::jlimit (0.0, 1.0, 1.0 - r.cost)) << " %";
        const int tempo = juce::roundToInt (100.0 * (1.0 / juce::jmax (0.01, r.stretch) - 1.0));
        if (tempo != 0) t << "   tempo " << (tempo > 0 ? "+" : "") << tempo << " %";
        if (r.dud) t << "   (marked dud)";
        return t;
    }
    int firstPlayable (int from) const { for (int i = juce::jmax (0, from); i < (int) rows.size(); ++i) if (! rows[(size_t) i].pending) return i; return -1; }
    void updateKeys()
    {
        const int sel = list.getSelectedRow();
        goButton.setEnabled (juce::isPositiveAndBelow (sel, (int) rows.size()) && ! rows[(size_t) sel].pending);
        playAll.setEnabled (firstPlayable (0) >= 0);
        stopButton.setEnabled (playing >= 0 || next >= 0);
    }
    void refresh()
    {
        auto s = of (app, windowId);
        shownGen = app.takeSearchGen; shownRun = s != nullptr ? s->gen : -1;
        const int keepPlaying = playing; juce::Uuid selTake; double selStart = -1.0;
        if (const int sel = list.getSelectedRow(); juce::isPositiveAndBelow (sel, (int) rows.size())) { selTake = rows[(size_t) sel].takeId; selStart = rows[(size_t) sel].start; }
        rows = s != nullptr ? s->hits : std::vector<Hit>();
        juce::String text = s != nullptr ? s->status : juce::String ("Mark a part of a take (keys 1 and 2), right-click it and choose \"List other versions of this extract\".");
        if (s != nullptr && ! rows.empty()) text << "  Click a line to hear it; double-click to go to it.";
        status.setText (text, juce::dontSendNotification);
        list.updateContent(); list.repaint();
        for (int i = 0; i < (int) rows.size(); ++i) if (rows[(size_t) i].takeId == selTake && std::abs (rows[(size_t) i].start - selStart) < 0.01) list.selectRow (i, true, true);
        if (keepPlaying >= (int) rows.size()) playing = -1;
        updateKeys();
    }
    void play (int i)
    {
        next = -1;
        auto* w = app.project.findTakeWindow (windowId);
        if (w == nullptr || ! juce::isPositiveAndBelow (i, (int) rows.size()) || rows[(size_t) i].pending) { all = false; return; }
        const auto& r = rows[(size_t) i];
        auto* g = w->findGroup (r.takeId);
        if (g == nullptr || app.engine.isRecording()) { all = false; return; }
        list.selectRow (i, true, true);
        const double from = g->startSeconds + juce::jmax (0.0, r.start - kRoll);
        stopAt = g->startSeconds + juce::jmin (g->lengthSeconds(), r.end + kRoll);
        const auto err = app.playTakeWindow (windowId, from);
        if (err.isNotEmpty()) { app.setNotice (err); playing = -1; all = false; updateKeys(); return; }
        playing = i; startedAt = juce::Time::getMillisecondCounter();
        list.repaint(); updateKeys();
    }
    void stop() { all = false; next = -1; if (playing >= 0) { playing = -1; app.stopPlayback(); } list.repaint(); updateKeys(); }
    void goTo (int i)
    {
        if (! juce::isPositiveAndBelow (i, (int) rows.size()) || rows[(size_t) i].pending) return;
        stop();
        const auto& r = rows[(size_t) i];
        app.takeGoTo = { windowId, r.takeId, r.start, r.end }; ++app.takeGoToGen;
        if (app.showTakeWindow) app.showTakeWindow (windowId);
    }
    void timerCallback() override
    {
        auto s = of (app, windowId);
        if (shownGen != app.takeSearchGen || (s != nullptr && s->gen != shownRun)) refresh();
        const auto now = juce::Time::getMillisecondCounter();
        const bool mine = app.isPlaying() && app.playInfo.kind == AppContext::PlayInfo::Kind::Take && app.playInfo.windowId == windowId;
        if (playing >= 0)
        {
            if (! mine) { if (now - startedAt > 400) { playing = -1; all = false; list.repaint(); updateKeys(); } }      // (stopped by hand, or something else plays)
            else if (app.playheadSeconds() >= stopAt)
            {
                const int was = playing; playing = -1;
                app.stopPlayback();
                next = all ? firstPlayable (was + 1) : -1; nextAt = now + 350;
                if (next < 0) all = false;
                list.repaint(); updateKeys();
            }
        }
        else if (next >= 0 && now >= nextAt && ! app.isPlaying()) play (next);
    }

    static constexpr double kRoll = 0.5;        // heard before and after each version
    AppContext& app;
    juce::Uuid windowId;
    std::vector<Hit> rows;
    juce::Label status;
    juce::ToggleButton noBars;
    juce::ListBox list;
    juce::TextButton goButton { "Go to this one" }, playAll { "Play all" }, stopButton { "Stop" };
    int playing = -1, next = -1, shownGen = -1, shownRun = -1; bool all = false;
    double stopAt = 0.0; juce::uint32 startedAt = 0, nextAt = 0;
};
} // namespace td::takeversions
