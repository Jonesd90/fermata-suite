#pragma once
#include "AppContext.h"
#include <map>
#include "Uikit.h"
#include "FixTools.h"
#include "../core/TakeMatch.h"
#include "../core/AudioFormats.h"
#include "../core/TimeFormat.h"
#include "../core/Retime.h"
#include "../core/AudioOps.h"
#include "WaveStore.h"
#include "TakeMatchService.h"
#include "VersionSearch.h"
#include "../core/Playback.h"
#include <set>
#include <deque>
#include <mutex>

namespace td
{
/** 3.46.0: which take window to search for a piece's other versions, and which take of it the piece comes from.
    A piece cut in fermata says both itself (its windowId and takeId). A piece that came in another way - an edit imported from an AAF made in Pyramix,
    say - says neither, and Find other versions used to stop at "the take window this piece came from is not in the project any more" even when the
    takes were all there in a take window. Now, for such a piece:
    1. its audio file is looked for among the takes - first in the take window whose "To edit" is this edit (the link the person set), then in every
       other one: the same file, or a file of the same name and size. Found: that take is the piece's take, so the search has the music either side
       of the marked part (the better search), and 'shift' turns the piece's own positions into the take's (the piece counts from its file's start);
    2. else the take window whose "To edit" is this edit is searched (the marked part on its own);
    3. else the only take window there is; with several, 'windowId' stays null and the person is asked (showVersions). */
struct VersionsSource
{
    juce::Uuid windowId = juce::Uuid::null(), takeId = juce::Uuid::null();
    juce::int64 shift = 0;                     // take sample = piece sample + shift
    bool linked = false;                       // found by one of the new ways (not the piece's own windowId / takeId)
};
inline VersionsSource versionsSourceFor (Project& p, const juce::Uuid& editId, const EditRegion& piece)
{
    VersionsSource out;
    if (auto* w = p.findTakeWindow (piece.windowId)) { out.windowId = w->id; if (w->findGroup (piece.takeId) != nullptr) out.takeId = piece.takeId; return out; }
    for (auto& w : p.takeWindows) if (w->findGroup (piece.takeId) != nullptr) { out.windowId = w->id; out.takeId = piece.takeId; return out; }
    out.linked = true;
    std::vector<TakeWindowDef*> order;                                       // the window that sends to this edit first
    for (auto& w : p.takeWindows) if (w->targetEdit == editId) order.push_back (w.get());
    const TakeWindowDef* target = order.empty() ? nullptr : order.front();
    for (auto& w : p.takeWindows) if (w->targetEdit != editId) order.push_back (w.get());
    auto isLtc = [&p] (const juce::Uuid& trackId) { for (auto& t : p.tracks) if (t.id == trackId) return t.isLtc; return false; };
    for (int pass = 0; pass < 2; ++pass)                                     // the same file; then a file of the same name and size (a copy in another folder)
        for (auto* w : order)
            for (auto& g : w->groups)
                for (auto& tf : g.files)
                {
                    if (tf.file == juce::File() || isLtc (tf.trackId)) continue;
                    for (auto& pf : piece.files)
                    {
                        if (pf.file == juce::File() || isLtc (pf.trackId)) continue;
                        const bool same = pass == 0 ? pf.file == tf.file
                                                    : (pf.file.getFileName().equalsIgnoreCase (tf.file.getFileName()) && pf.file.existsAsFile() && tf.file.existsAsFile() && pf.file.getSize() == tf.file.getSize());
                        if (same) { out.windowId = w->id; out.takeId = g.id; out.shift = -pf.fileStart; return out; }
                    }
                }
    if (target != nullptr) out.windowId = target->id;
    else if (p.takeWindows.size() == 1) out.windowId = p.takeWindows.front()->id;
    return out;
}

/** Find other versions (3.5.0). The producer marks the part of the edit that wants replacing (keys 1 and 2), right-clicks the piece and asks for
    the other versions: every place in every take of the same take window where that music was played - a take that has it twice (a repeat, a false
    start and the real thing, several passes) is listed twice. The list is in recording order. Audition puts a version into the edit in place of the
    marked part, with everything after it moved to fit (the ripple: markers, overdubs, the lot - Edit::replaceRangeRippled), plays from a little
    before to a little after (half a second each side, adjustable), and takes it out again when playback stops. Use this one leaves it in; Ctrl+Z
    takes it out. Where exactly the version starts and ends is found from the music (core/TakeMatch.h: the fingerprints, then the shape of the
    sound at each join), so the new joins land on the same beat as the old ones.
    3.7.0, tuned on real takes: the marked part is searched for WITH the music either side of it (8 s in all, from its own take), which tells apart
    music that sounds alike for a few seconds - the opening of one verse and the next, whose inner voices differ; the part on its own then says
    exactly where it starts and ends in each version found. A false start is shorter than that, so the part on its own is also looked for in what is
    left of each take: those are listed as POSSIBLE (a false start, or the same notes somewhere else - check by ear).
    3.16.0, the bars: when the marked part's take has its bars entered, only the takes that have at least one of the marked bars are searched (a take
    with no bars entered is left out), and each only around where those bars are in it (the take's bars spread over its music: takematch::BarMap,
    with room either side) - not from end to end, where music that sounds alike elsewhere used to come up.
    4.2.14 (asked for on 9 December 2026: "the top option should be the original (ie the one that's in the edit window now) so that the user cna
    quickly compare what they have now against what the other options are"): a line above the list, always in sight, for what is in the edit
    now - Audition plays the edit as it is over the same stretch as the versions (the marked part with the same time before and after), Keep
    this closes the window with the edit as it was.
    4.2.16 (asked for on 14 December 2026): MAKE IT FIT. With the box ticked, a version that is faster or slower than the marked part is retimed
    (retime::makeFitPlan: the ReTimEr's whole-piece stretch - every track through one stretcher, the pitch as it was) to last exactly as long as
    the marked part, so nothing after it in the edit moves; "Extra each side" seconds of its take (2 unless changed, up to 30) are made again with
    it, so both new edit points can still be trimmed. The fitted audio is new files in the project's Fixes folder, made on a job thread the first
    time a version is auditioned or used (kept while the window is open: a second Audition plays at once); what was made and not used is deleted
    when the window closes.
    4.2.30 (asked for on 20 December 2026: "if there is a way to make it so that fermata can look for 'alternative' versions of selections that
    include an edit point. An edit being present, or a reharmoniser or retouch bit shouldn't mean that an alternative cant be found as the timing
    should still basically be the same, as well as the harmonic content"): the marked part may lie over several pieces - edit points, and the
    pieces a fix (ReTouch, ReHarmoniSer, Pitch...) made. It used to be refused before anything was searched for: what to look for was cut out of
    the ONE take the piece came from. Such a part is now looked for as the edit plays it: its pieces (with the music either side, from the edit
    too) are read and mixed as a take's fingerprint is made - the same main microphones, no volume changes, no overdubs (segmentsForMatching,
    mixForMatching) - and analysed on a thread of its own; every take is searched with that, as before. The joins of a version are placed
    against the first piece (its start) and the last (its end). A take the marked part partly comes from is listed too ("partly in the edit
    now"); one it wholly comes from, straight on, is left out as before. A piece whose take is not in the window is looked for the same way.
    4.2.31 - THE PITCH (planned on 20 December 2026: "Could you please investigate how fesable it would be to make any pitch discrepencies work
    too? Like if the other takes are slightly sharper or flatter, fermata could pitch adjust it to make it fit, the user would get the choice to
    have it done automatically or manually. I think also there should be a tick box to have 'audition at changed pitch & tempo' so the user can
    audition the takes in place as it were. Though I assume this could take a lot of time to process so perhaps each possible version should have
    this as a seperate sort of build it so I can listen at correct pitch and timing?"; built on 21 December: "Build it"):
      - every version's pitch against the marked part is MEASURED (takematch::pitchPrintOf / pitchOffset: a line from the first join to the
        second, in cents) on a thread of its own, one version after another, and shown on its line beside the tempo;
      - MATCH PITCH (a tick box): a version goes in tuned to the marked part - by its measured line, or by the cents typed or nudged in its own
        box - in the same pass of the stretcher as Make it fit (retime::makeFitPlan's cents), or on its own, at the version's own tempo;
      - PREPARE (each line) and PREPARE ALL make that audio ahead of listening, one version after another on the job thread, while the ones
        that are ready are auditioned; a line says Ready, how far it is, or Queued. Audition and Use of one that is not made yet make it first
        (it jumps the queue). Nothing is measured or made while Rec is on or a track is armed. */
class VersionsComponent : public juce::Component, private juce::ListBoxModel, private juce::Timer
{
public:
    /** 'chosenWindow' (3.46.0): the take window the person picked when the piece names none and nothing links it to one (see versionsSourceFor). */
    VersionsComponent (AppContext& a, const juce::Uuid& eid, const juce::Uuid& chosenWindow = juce::Uuid::null()) : app (a), editId (eid), hold (a)
    {
        registerAudioFormats (formats);
        auto* e = app.project.findEdit (editId);
        jassert (e != nullptr && e->fixIn >= 0.0 && e->fixOut > e->fixIn);
        rate = e->sampleRate;
        from = (juce::int64) std::llround (e->fixIn * rate); to = (juce::int64) std::llround (e->fixOut * rate);
        base.regions = e->regions; base.overdubs = e->overdubs; base.lanes = e->lanes; base.fixIn = e->fixIn; base.fixOut = e->fixOut; base.insertIndex = e->insertIndex;
        base.markers = e->markers; base.barMarks = e->barMarks; base.feedback = e->feedback; base.guide = e->guide; base.playheadSeconds = e->playheadSeconds;
        base.areas = e->areas;
        // the pieces the marked part lies over (4.2.30: more than one - across edit points), and where each one's share of it is in its take
        for (auto& r : e->regions)
            if (r.endSample() > from && r.startSample < to)
            {
                Share sh; sh.piece = r; sh.at = juce::jmax (from, r.startSample); sh.end = juce::jmin (to, r.endSample());
                const auto src = versionsSourceFor (app.project, editId, r);     // (3.46.0: also a piece that names no take window - an imported edit)
                sh.windowId = src.windowId; sh.takeId = src.takeId;
                sh.takeFrom = r.srcIn + (sh.at - r.startSample) + src.shift; sh.takeTo = r.srcIn + (sh.end - r.startSample) + src.shift;
                shares.push_back (sh);
            }
        if (shares.empty()) { Share sh; sh.at = from; sh.end = to; shares.push_back (sh); }      // (showVersions never opens it so)
        acrossJoins = shares.size() > 1;
        piece = shares.front().piece; lastPiece = shares.back().piece;
        for (auto& sh : shares) if (! sh.windowId.isNull()) { windowId = sh.windowId; break; }
        srcTakeId = shares.front().takeId;
        if (windowId.isNull() && app.project.findTakeWindow (chosenWindow) != nullptr) windowId = chosenWindow;
        passageFrom = piece.srcIn + (from - piece.startSample); passageTo = lastPiece.srcIn + (to - lastPiece.startSample);
        takeFrom = shares.front().takeFrom; takeTo = shares.front().takeTo;     // (the same places in the take: its own files start at its sample 0)

        auto cap = [this] (juce::Label& l, const juce::String& t, float size, bool bold = false)
        {
            l.setText (t, juce::dontSendNotification); l.setFont (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain)); addAndMakeVisible (l);
        };
        cap (title, "Other versions of " + timefmt::minSecText ((double) from / rate, 1) + " - " + timefmt::minSecText ((double) to / rate, 1) + (takesText().isNotEmpty() ? "  (" + takesText() + ")" : juce::String()), 16.0f, true);
        cap (what, "Every place in the takes of this take window where the marked music was played, in recording order (\"possible\": only the marked part itself matches there - a false start, "
                   "or the same notes elsewhere; check by ear). Audition puts a version into the edit in place of the marked part - everything after it moves to fit - and plays it from a little before "
                   "to a little after; it comes out again when playback stops. Use this one leaves it in (Ctrl+Z takes it out). With Make it fit or Match pitch ticked a version's audio is "
                   "made first: Prepare makes it ahead of listening.", 12.5f);
        what.setJustificationType (juce::Justification::topLeft); what.setMinimumHorizontalScale (1.0f);
        cap (rollCaption, "Play this much before and after:", 13.0f);
        addAndMakeVisible (roll);
        roll.setRange (0.1, 5.0, 0.05); roll.setValue (0.5, juce::dontSendNotification); roll.setTextValueSuffix (" s");
        roll.setSliderStyle (juce::Slider::LinearBar); roll.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, grid::btnH);
        roll.setTooltip ("How much of the edit plays before the version and after it, so the joins can be heard in their place.");
        // 4.2.16: make it fit
        addAndMakeVisible (fitToggle);
        fitToggle.setTooltip ("Ticked: a version that is faster or slower than the marked part is stretched (by the ReTimEr: every track together, the pitch as it was) to last exactly as "
                              "long as the marked part, so nothing after it in the edit moves. Not ticked: the version goes in at its own tempo and everything after it moves to fit. "
                              "The stretch is even over the whole part: it does not follow the timing inside it bar by bar.");
        fitToggle.onClick = [this] { settingsChanged(); };
        cap (handleCaption, "Extra each side:", 13.0f);
        handleCaption.setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (handle);
        handle.setRange (0.0, 30.0, 0.5); handle.setValue (2.0, juce::dontSendNotification); handle.setTextValueSuffix (" s");
        handle.setSliderStyle (juce::Slider::LinearBar); handle.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, grid::btnH);
        handle.setDoubleClickReturnValue (true, 2.0);
        handle.setTooltip ("How much of the version's take is made with it before and after the marked part (as far as the take goes), so that the two new edit points can "
                           "still be trimmed or moved over music at the fitted tempo and pitch. 2 seconds unless you change it; up to 30. Double-click: 2 s.");
        handle.setEnabled (false); handleCaption.setEnabled (false);
        handle.onValueChange = [this] { list.updateContent(); };            // (4.2.31: what was made with another amount is no longer what a line would use)
        // 4.2.31: match pitch, and Prepare all
        addAndMakeVisible (pitchToggle);
        pitchToggle.setTooltip ("Ticked: a version that is sharper or flatter than the marked part is tuned to it as it goes in - every track together, in the same pass as Make it fit - "
                                "by the line measured for it (shown on its line: most carefully at the two joins), or by the cents you set by hand in its box. A difference under 5 cents "
                                "is left alone. It moves the whole version (the choir's tuning as a whole), not single notes or singers: that is the ReHarmoniSer's work. "
                                "Not ticked: the version goes in at its own pitch.");
        pitchToggle.onClick = [this] { settingsChanged(); };
        addAndMakeVisible (prepareAll);
        prepareAll.setTooltip ("Makes the audio of every version in the list now (fitted, tuned, or both - whatever is ticked), one after another in the background, so that each can be "
                               "auditioned at once. Each line says when it is ready. Nothing is made while Rec is on or a track is armed.");
        prepareAll.onClick = [this] { prepareAllRows(); };
        prepareAll.setEnabled (false);
        addAndMakeVisible (nowRow);
        addAndMakeVisible (list); list.setModel (this); list.setRowHeight (44); list.setColour (juce::ListBox::backgroundColourId, theme::field);      // (4.2.31: two lines of text)
        addAndMakeVisible (stop); stop.onClick = [this] { stopPressed(); };
        stop.setTooltip ("Stops what is playing. When nothing is playing: cancels the audio that is being made, and what is waiting to be made.");
        addAndMakeVisible (close); close.onClick = [this] { closeMe(); };
        addAndMakeVisible (status); status.setJustificationType (juce::Justification::centredLeft); status.setMinimumHorizontalScale (1.0f); status.setFont (juce::FontOptions (12.5f));
        fit::markMayShrink (status);                                         // (4.6.0: a status line, two lines deep: FitLayout.h)
        setSize (920, 640);                     // (4.2.14: 38 more, for the line of what is in the edit now; 4.2.16: 30 more, for Make it fit; 4.2.31: Match pitch, two-line rows)
        app.undoHold += 1;                      // 3.18.3: auditions are not undo steps (they were: Ctrl+Z after Close put the last audition back in). Use this one is one step, made when the hold is let go
        search();
        startTimer (200);
    }
    ~VersionsComponent() override
    {
        if (hold || playingNow) { app.stopPlayback(); takeOut(); }
        if (job != nullptr) job->release();                                  // (asks it to stop; it tidies itself away - and the files of a run that is cut short)
        if (editPrint != nullptr) editPrint->cancel.store (true);            // (4.2.30: its thread stops and lets go of it)
        if (lab != nullptr) lab->cancel.store (true);                        // (4.2.31: so does the one that measures the pitches)
        discardFits();
        app.undoHold -= 1;
    }

    /** For tools/fit-check (4.2.30): "across" - a part marked across an edit point was looked for as the edit plays it, and searched. */
    void checkStep (const juce::String& what)
    {
        if (what == "pitch-on")             // (4.2.31) both boxes ticked, and every version's audio asked for
        {
            fitToggle.setToggleState (true, juce::sendNotificationSync); pitchToggle.setToggleState (true, juce::sendNotificationSync);
            prepareAllRows();
            return;
        }
        if (what == "pitch")                // ... and how far that got: every line measured, every one ready or with nothing to make
        {
            int lines = 0, measured = 0, noSound = 0, unsure = 0, ready = 0, other = 0, toMake = 0;
            juce::String first;
            for (auto& r : rows)
            {
                if (r.pending) continue;
                ++lines;
                if (const auto* p = pitchOf (r)) { ++measured; if (! p->measured) ++noSound; else if (p->unsure) ++unsure; }
                const auto st = prepState (r);
                if (st.text == "Ready") { ++ready; if (r.refined && wantOf (r).any()) ++toMake; } else ++other;
                if (first.isEmpty()) first = lineOne (r) + " / " + lineTwo (r);
            }
            const bool ok = lines > 0 && measured == lines && other == 0 && failed.empty() && ! fitting && prepQueue.empty();
            if (const auto out = juce::SystemStats::getEnvironmentVariable ("FIT_CHECK_OUT", {}); out.isNotEmpty())      // (a picture of it, to look at)
            {
                const auto img = createComponentSnapshot (getLocalBounds(), true, 1.0f);
                juce::FileOutputStream os (juce::File (out).getChildFile ("versions-pitch-after.png"));
                if (os.openedOk()) { os.setPosition (0); os.truncate(); juce::PNGImageFormat().writeImageToStream (img, os); }
            }
            juce::Logger::writeToLog ("check: match pitch and prepare all - " + juce::String (lines) + " lines, " + juce::String (measured) + " measured (" + juce::String (noSound)
                                      + " with nothing to go by, " + juce::String (unsure) + " unsure), " + juce::String (ready) + " ready (" + juce::String (toMake) + " of them made), "
                                      + juce::String (other) + " not, " + juce::String ((int) failed.size()) + " failed; first line \"" + first + "\"; status \"" + status.getText() + "\""
                                      + (ok ? " - as it should be" : " - WRONG"));
            return;
        }
        if (what != "across") return;
        const bool ok = acrossJoins && fromEdit && ! passage.empty() && ! status.getText().startsWith ("Listening");
        juce::Logger::writeToLog ("check: find other versions across an edit point - " + juce::String ((int) shares.size()) + " pieces, " + juce::String ((int) rows.size())
                                  + " lines (" + juce::String ((int) std::count_if (rows.begin(), rows.end(), [] (const Row& r) { return r.inEdit; })) + " partly in the edit now); title \""
                                  + title.getText() + "\"; status \"" + status.getText() + "\"" + (ok ? " - as it should be" : " - WRONG"));
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        title.setBounds (r.removeFromTop (24));
        what.setBounds (r.removeFromTop (54));
        r.removeFromTop (4);
        auto row = r.removeFromTop (grid::btnH);
        rollCaption.setBounds (row.removeFromLeft (200)); roll.setBounds (row.removeFromLeft (220));
        r.removeFromTop (6);
        auto fitRow = r.removeFromTop (grid::btnH);
        fitToggle.setBounds (fitRow.removeFromLeft (386)); handleCaption.setBounds (fitRow.removeFromLeft (112)); fitRow.removeFromLeft (8); handle.setBounds (fitRow.removeFromLeft (200));
        r.removeFromTop (6);
        auto pitchRow = r.removeFromTop (grid::btnH);                        // 4.2.31
        pitchToggle.setBounds (pitchRow.removeFromLeft (386)); prepareAll.setBounds (pitchRow.removeFromRight (120));
        r.removeFromTop (8);
        nowRow.setBounds (r.removeFromTop (34)); r.removeFromTop (4);
        auto bottom = r.removeFromBottom (grid::btnH);
        close.setBounds (bottom.removeFromRight (90)); bottom.removeFromRight (grid::gap); stop.setBounds (bottom.removeFromRight (90)); bottom.removeFromRight (12);
        // 4.6.0: the status line has a row of its own, the window's whole width and two lines deep - what was found, what is still to
        // be analysed and which takes were left out are one sentence, and it was cut off beside the two keys (751 dots of words in 690).
        r.removeFromBottom (4);
        status.setBounds (r.removeFromBottom (34));
        r.removeFromBottom (6);
        list.setBounds (r);
    }
    void paint (juce::Graphics& g) override { g.fillAll (theme::window); }

private:
    /** One version: a take and the place in it. 'pass' / 'passes' say which of the take's versions it is when it has more than one. */
    struct Row
    {
        juce::Uuid takeId; juce::String takeName; bool dud = false;
        takematch::Version v;
        int pass = 1, passes = 1;
        bool pending = false;                      // the take's fingerprint is not ready yet: this row stands for the whole take
        bool possible = false;                     // only the marked part on its own matches here (a false start, or the same notes elsewhere)
        bool inEdit = false;                       // 4.2.30: the place the marked part partly comes from (a take it was cut from, here)
        bool refined = false; juce::int64 srcIn = 0, srcOut = 0;        // the exact samples once the joins have been refined
    };
    /** A row of the list: two lines of text (the version and how well it matches; its tempo and pitch), the cents it is moved by, and the Prepare,
        Audition and Use buttons. */
    class RowComponent : public juce::Component
    {
    public:
        explicit RowComponent (VersionsComponent& o) : owner (o)
        {
            for (auto* c : std::initializer_list<juce::Component*> { &audition, &use, &prepare, &cents, &lower, &higher }) addAndMakeVisible (c);
            audition.onClick = [this] { owner.audition (row); };
            use.onClick = [this] { owner.use (row); };
            prepare.onClick = [this] { owner.prepare (row); };
            prepare.setTooltip ("Makes this version's audio now (fitted, tuned, or both - whatever is ticked above), so that Audition plays it at once. It says how far it is, then Ready.");
            cents.setEditable (true, false, false); cents.setJustificationType (juce::Justification::centred); cents.setFont (juce::FontOptions (12.5f));
            cents.setColour (juce::Label::backgroundColourId, theme::field); cents.setColour (juce::Label::outlineColourId, theme::border);
            cents.setTooltip ("How far this version's pitch is moved, in cents (Match pitch ticked): -18 lowers it by 18 cents. \"auto\" follows what was measured (on its line). "
                              "Click and type a figure to set it by hand, or nudge it a cent at a time with - and +; type auto, or clear it, to follow the measurement again.");
            cents.onTextChange = [this] { owner.centsTyped (row, cents.getText()); };
            lower.onClick = [this] { owner.nudgeCents (row, -1); }; higher.onClick = [this] { owner.nudgeCents (row, 1); };
            lower.setTooltip ("One cent lower."); higher.setTooltip ("One cent higher.");
        }
        void set (int r, const Row& data, bool playingThis)
        {
            row = r; one = owner.lineOne (data); two = owner.lineTwo (data); dim = data.pending || data.dud || data.possible; playing = playingThis;
            audition.setEnabled (! data.pending); use.setEnabled (! data.pending);
            audition.setButtonText (playingThis ? "Playing" : "Audition");
            const auto st = owner.prepState (data);
            prepare.setButtonText (st.text); prepare.setEnabled (st.canPress);
            const bool tune = owner.pitchOn() && ! data.pending;
            cents.setEnabled (tune); lower.setEnabled (tune); higher.setEnabled (tune);
            if (! cents.isBeingEdited()) cents.setText (data.pending ? juce::String() : owner.centsBoxText (data), juce::dontSendNotification);
            repaint();
        }
        void resized() override
        {
            auto r = getLocalBounds().reduced (6, (getHeight() - grid::btnH) / 2);
            use.setBounds (r.removeFromRight (96)); r.removeFromRight (grid::gap); audition.setBounds (r.removeFromRight (84)); r.removeFromRight (grid::gap);
            prepare.setBounds (r.removeFromRight (84)); r.removeFromRight (10);
            higher.setBounds (r.removeFromRight (22)); cents.setBounds (r.removeFromRight (60)); lower.setBounds (r.removeFromRight (22));
        }
        void paint (juce::Graphics& g) override
        {
            if (playing) { g.setColour (theme::accent.withAlpha (0.18f)); g.fillRect (getLocalBounds()); }
            auto t = getLocalBounds().reduced (8, 4).withRight (lower.getX() - 10);
            g.setColour (dim ? theme::dimText : theme::text); g.setFont (juce::FontOptions (13.0f));
            g.drawText (one, t.removeFromTop (t.getHeight() / 2), juce::Justification::centredLeft, true);
            g.setColour (theme::dimText); g.setFont (juce::FontOptions (12.0f));
            g.drawText (two, t, juce::Justification::centredLeft, true);
            g.setColour (theme::border.withAlpha (0.5f)); g.fillRect (0, getHeight() - 1, getWidth(), 1);
        }
    private:
        VersionsComponent& owner; int row = -1; juce::String one, two; bool dim = false, playing = false;
        juce::TextButton audition { "Audition" }, use { "Use this one" }, prepare { "Prepare" }, lower { "-" }, higher { "+" };
        juce::Label cents;
    };

    /** 4.2.14: the line above the list - what is in the edit now, to compare the versions with. */
    class NowRow : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit NowRow (VersionsComponent& o) : owner (o)
        {
            addAndMakeVisible (audition); addAndMakeVisible (keep);
            audition.onClick = [this] { owner.auditionNow(); };
            keep.onClick = [this] { owner.keepNow(); };
            audition.setTooltip ("Plays the edit as it is now: the marked part, with the same time before and after as the versions below.");
            keep.setTooltip ("Closes this window and leaves the edit as it was.");
            setTooltip ("What is in the edit now - to compare the versions below with.");
        }
        void setPlaying (bool on) { if (on == playing) return; playing = on; audition.setButtonText (on ? "Playing" : "Audition"); repaint(); }
        void resized() override
        {
            auto r = getLocalBounds().reduced (6, 3);
            keep.setBounds (r.removeFromRight (96)); r.removeFromRight (grid::gap); audition.setBounds (r.removeFromRight (84));
        }
        void paint (juce::Graphics& g) override
        {
            g.setColour (theme::field); g.fillRect (getLocalBounds());
            g.setColour (theme::accent.withAlpha (playing ? 0.30f : 0.12f)); g.fillRect (getLocalBounds());
            g.setColour (theme::accent); g.fillRect (0, 0, 4, getHeight());
            auto t = getLocalBounds().reduced (12, 0).withTrimmedRight (200);
            g.setColour (theme::text); g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
            const juce::String head = "In the edit now";
            g.drawText (head, t, juce::Justification::centredLeft, true);
            t.removeFromLeft (juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), head) + 14);
            g.setFont (juce::FontOptions (13.0f)); g.drawText (owner.nowText(), t, juce::Justification::centredLeft, true);
        }
    private:
        VersionsComponent& owner; bool playing = false;
        juce::TextButton audition { "Audition" }, keep { "Keep this" };
    };
    /** What that line says after "In the edit now": the take the marked part comes from and where it is in it, as the versions' lines do. */
    juce::String nowText() const
    {
        juce::String t = acrossJoins ? takesText()
                       : piece.takeName.isNotEmpty() ? piece.takeName + "   at " + timefmt::minSecText ((double) takeFrom / rate, 1) : juce::String ("the marked part");
        return t + "   (" + juce::String ((double) (to - from) / rate, 2) + " s)";
    }
    void auditionNow()
    {
        app.stopPlayback(); takeOut();                                     // (a version being listened to comes out: the edit is as it was)
        const double pre = roll.getValue();
        const auto err = app.playEdit (editId, juce::jmax (0.0, (double) from / rate - pre), (double) to / rate + pre);
        if (err.isNotEmpty()) { status.setText (err, juce::dontSendNotification); return; }
        playingNow = true; nowRow.setPlaying (true);
        status.setText ("Playing what is in the edit now (" + juce::String ((double) (to - from) / rate, 2) + " s).", juce::dontSendNotification);
    }
    void keepNow() { closeMe(); app.setNotice ("Find other versions: the edit is as it was."); }

    int getNumRows() override { return (int) rows.size(); }
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override {}
    juce::Component* refreshComponentForRow (int rowNumber, bool, juce::Component* existing) override
    {
        if (rowNumber < 0 || rowNumber >= (int) rows.size()) { delete existing; return nullptr; }
        auto* c = dynamic_cast<RowComponent*> (existing);
        if (c == nullptr) { delete existing; c = new RowComponent (*this); }
        c->set (rowNumber, rows[(size_t) rowNumber], hold && playingRow == rowNumber);
        return c;
    }

    /** A line's first row of text: the take, where in it, how sure. */
    juce::String lineOne (const Row& r) const
    {
        if (r.pending) return r.takeName + "   (analysing this take...)";
        juce::String t = r.takeName + "   at " + timefmt::minSecText (r.v.start, 1);
        if (r.possible) t += "   possible - check by ear";                // (a false start, or the same notes elsewhere: the window's text says so)
        if (r.inEdit) t += "   (partly in the edit now)";
        else if (r.passes > 1) t += "   (" + juce::String (r.pass) + (r.pass == 1 ? "st" : r.pass == 2 ? "nd" : r.pass == 3 ? "rd" : "th") + " of " + juce::String (r.passes) + ")";
        t += "   match " + juce::String (juce::roundToInt (100.0 * juce::jlimit (0.0, 1.0, 1.0 - r.v.cost))) + " %";
        if (r.dud) t += "   (marked dud)";
        return t;
    }
    /** ... and its second (4.2.31): its tempo and its pitch against the marked part, and what will be done about each. */
    juce::String lineTwo (const Row& r) const
    {
        if (r.pending) return {};
        // (once its joins have been placed exactly: from its real length - the matcher's figure is to the nearest frame)
        const bool exact = r.refined && r.srcOut > r.srcIn;
        const double stretch = exact ? (double) (r.srcOut - r.srcIn) / (double) juce::jmax ((juce::int64) 1, to - from) : r.v.stretch;
        const int tempo = juce::roundToInt (100.0 * (1.0 / juce::jmax (0.01, stretch) - 1.0));
        const bool differs = exact ? r.srcOut - r.srcIn != to - from : tempo != 0;
        juce::String t = tempo != 0 ? "tempo " + signedText (tempo) + " %" : differs ? juce::String ("tempo within 1 %") : juce::String ("tempo the same");
        if (differs && fitOn()) t += "  (will be made to fit)";
        return t + "      " + pitchText (r);
    }
    static juce::String signedText (int v) { return juce::String (v > 0 ? "+" : "") + juce::String (v); }
    /** "pitch +18 c, drifting to +27": the version against the marked part, at the first join and (when it differs) at the second. */
    juce::String pitchText (const Row& r) const
    {
        const auto* p = pitchOf (r);
        juce::String t;
        if (p == nullptr) t = held() ? "pitch: measured when Rec is off and no track is armed" : "pitch: measuring...";
        else if (! p->measured) t = "pitch: could not be measured";
        else
        {
            const int a = juce::roundToInt (p->startCents), b = juce::roundToInt (p->endCents);
            t = "pitch " + signedText (a) + " c" + (a != b ? ", drifting to " + signedText (b) : juce::String());
            if (p->unsure) t += "  (unsure - check by ear)";
        }
        if (! pitchOn()) return t;
        if (const auto h = handCents.find (rowKey (r)); h != handCents.end()) return t + "  (moved " + signedText (juce::roundToInt (h->second)) + " c by hand)";
        if (p != nullptr && p->measured) t += p->most() >= takematch::kPitchLeaveAlone ? "  (will be matched)" : "  (under 5 c: left as it is)";
        return t;
    }

    std::vector<takematch::Source> sourcesOf (const std::vector<RegionFile>& files) const
    {
        std::vector<takematch::Source> out;
        for (auto& f : files) if (f.file != juce::File() && ! isLtc (f.trackId)) out.push_back ({ f.file, f.fileStart });
        return out;
    }
    std::vector<takematch::Source> sourcesOf (const TakeGroup& g) const
    {
        std::vector<takematch::Source> out;
        for (auto& f : g.files) if (f.file != juce::File() && ! isLtc (f.trackId)) out.push_back ({ f.file, 0 });
        return out;
    }
    bool isLtc (const juce::Uuid& trackId) const { for (auto& t : app.project.tracks) if (t.id == trackId) return t.isLtc; return false; }

    /** The marked part's fingerprint and the part with the music either side: from its own take's fingerprint (the take window's, made in the
        background), kContextSeconds in all. False while that is still being made. When its take is no longer in the window, the part on its own,
        read from the piece's files. */
    bool makePassage()
    {
        if (! passage.empty()) return true;
        auto* w = app.project.findTakeWindow (windowId);
        const TakeGroup* src = w != nullptr && ! acrossJoins ? w->findGroup (srcTakeId) : nullptr;      // (4.2.30: over several pieces - as the edit plays it, below)
        if (src != nullptr)
        {
            auto fp = app.takeMatch.fingerprintFor (srcTakeId);
            if (fp == nullptr)
            {
                const auto st = app.takeMatch.statusOf (srcTakeId).state;
                if (st != TakeMatchService::State::NoAudio && st != TakeMatchService::State::Failed) return false;      // (being made: the timer asks again)
            }
            else
            {
                const double fps = fp->fps;
                const int p0 = juce::jlimit (0, fp->frames(), (int) std::lround ((double) takeFrom / rate * fps)), p1 = juce::jlimit (p0, fp->frames(), (int) std::lround ((double) takeTo / rate * fps));
                // 4.13.0: the part with ten seconds of the music either side, with four, and with what it always had (takematch::ladderOf)
                setLadder (takematch::ladderOf (*fp, p0, p1));
                withContext = true;
                if (! part.empty()) return true;
                withContext = false;                                             // (3.46.0: nothing of it there - the take's file was matched wrongly: the part on its own, below)
            }
        }
        return makeEditPassage();
    }
    /** 4.13.0: the ladder the search goes by; 'passage' is its widest rung (the stretch of each take that is searched is sized by it). */
    void setLadder (takematch::Ladder l)
    {
        ladder = std::move (l);
        part = ladder.part;
        if (ladder.empty()) { passage = {}; innerFrom = 0; innerTo = -1; return; }
        passage = ladder.rungs.front().passage; innerFrom = ladder.rungs.front().innerFrom; innerTo = ladder.rungs.front().innerTo;
    }
    /** 4.2.30: the marked part (with the music either side, kContextSeconds in all) as the EDIT plays it - for a part over several pieces, or one whose
        take is not in the window (it used to be the part on its own, read from the piece's files, with nothing either side). Read and analysed on a
        thread of its own: false until it is ready (the timer asks again). */
    bool makeEditPassage()
    {
        if (editPrint == nullptr)
        {
            auto* e = app.project.findEdit (editId);
            if (e == nullptr || e->regions.empty()) { part = {}; passage = {}; return true; }       // (search() says it could not be read)
            const juce::int64 lo = e->regions.front().startSample, hi = e->regions.back().endSample();
            const juce::int64 need = (juce::int64) std::llround (takematch::kContextSeconds * rate);
            juce::int64 c0 = from, c1 = to;
            if (c1 - c0 < need)
            {
                const juce::int64 extra = (need - (c1 - c0)) / 2;
                c0 = juce::jmax (lo, c0 - extra); c1 = juce::jmin (hi, c1 + extra);
                if (c1 - c0 < need) { c0 = juce::jmax (lo, c1 - need); c1 = juce::jmin (hi, c0 + need); }
            }
            // 4.13.0: a part shorter than twenty seconds is listened to with ten seconds of the edit either side (the ladder's widest rung)
            if ((double) (to - from) / rate < takematch::kLongPartSeconds)
            {
                const juce::int64 side = (juce::int64) std::llround (takematch::kSideSeconds * rate);
                c0 = juce::jmin (c0, juce::jmax (lo, from - side)); c1 = juce::jmax (c1, juce::jmin (hi, to + side));
            }
            ctxFrom = juce::jmin (c0, from); ctxTo = juce::jmax (c1, to);
            std::vector<int> channels;
            auto segs = segmentsForMatching (app.project, *e, matchTracks(), channels);
            editPrint = std::make_shared<EditPrint>();
            auto work = [st = editPrint, segs, channels, a = ctxFrom, b = ctxTo, r = rate]
            {
                // (4.2.32: whatever goes wrong in here - out of memory on a very long marked part, above all - it still ends by saying it is
                // done, with nothing found: the search then says the part could not be read. It used to be waited for for ever.)
                try
                {
                    auto mono = mixForMatching (segs, channels, a, b, r, &st->cancel);
                    if (! st->cancel.load()) st->fp = takematch::analyseSamples (mono.data(), (juce::int64) mono.size(), r, &st->cancel);
                }
                catch (...) { st->fp = {}; }
                st->done.store (true, std::memory_order_release);
            };
            if (! juce::Thread::launch (work)) work();
        }
        if (! editPrint->done.load (std::memory_order_acquire)) return false;
        const auto& fp = editPrint->fp;
        fromEdit = true;
        const int p0 = juce::jlimit (0, fp.frames(), (int) std::lround ((double) (from - ctxFrom) / rate * fp.fps)),
                  p1 = juce::jlimit (p0, fp.frames(), (int) std::lround ((double) (to - ctxFrom) / rate * fp.fps));
        setLadder (takematch::ladderOf (fp, p0, p1));
        withContext = p0 > 0 || p1 < fp.frames();
        return true;
    }
    /** The tracks the edit is mixed from for that: those a take's fingerprint is made from (TakeMatchService::mainIndexes - its main
        microphones), as the first piece has them; four at most, as analyseFiles reads. */
    std::vector<juce::Uuid> matchTracks() const
    {
        std::vector<juce::Uuid> out;
        for (auto i : TakeMatchService::mainIndexes (app.project, piece.files)) out.push_back (piece.files[i].trackId);
        if (out.size() > 4) out.resize (4);
        return out;
    }
    /** The takes the marked part comes from, by name ("012 + 015, across 1 edit point"). */
    juce::String takesText() const
    {
        if (! acrossJoins) return piece.takeName;
        juce::StringArray names;
        for (auto& sh : shares) if (sh.piece.takeName.isNotEmpty()) names.addIfNotAlreadyThere (sh.piece.takeName);
        const int joins = (int) shares.size() - 1;
        return names.joinIntoString (" + ") + (names.isEmpty() ? "" : ", ") + "across " + juce::String (joins) + (joins == 1 ? " edit point" : " edit points");
    }
    /** Where the marked part would start in take 'take' if it is one the part comes from (its first share there, carried back to the part's start). */
    bool ownStart (const juce::Uuid& take, double& seconds) const
    {
        if (take.isNull()) return false;
        for (auto& sh : shares) if (sh.takeId == take) { seconds = (double) (sh.takeFrom - (sh.at - from)) / rate; return true; }
        return false;
    }
    /** True when the whole marked part comes from one take, straight on (pieces cut where a fix was made, say): that take's own place IS it. */
    bool oneTakeStraight() const
    {
        for (size_t k = 0; k < shares.size(); ++k)
        {
            if (shares[k].takeId.isNull() || shares[k].takeId != shares.front().takeId) return false;
            if (k > 0 && std::abs ((double) (shares[k].takeFrom - shares[k - 1].takeTo)) > 0.05 * rate) return false;
        }
        return true;
    }
    /** The bars the marked part is in, from its take's bars - spread evenly over the take's MUSIC, from where it begins to where it ends (3.16.0;
        before, over the whole recording): 0 when the take has none entered. */
    void passageBars (int& lo, int& hi) const
    {
        lo = hi = 0;
        auto* w = app.project.findTakeWindow (windowId);
        for (auto& sh : shares)                                              // (4.2.30: every take the marked part comes from: their bars together)
        {
            const TakeGroup* src = w != nullptr ? w->findGroup (sh.takeId) : nullptr;
            if (src == nullptr || src->barIn <= 0 || src->lengthSeconds() <= 0.0) continue;
            auto fp = app.takeMatch.fingerprintFor (src->id);
            const auto map = takematch::barMapOf (fp != nullptr ? *fp : takematch::Fingerprint(), src->barIn, src->barOut, src->lengthSeconds());
            if (! map.valid()) continue;
            // (4.13.0: the bars of the part WITH the music either side that it is looked for with - the takes to search, and where in each)
            const int a = map.barAt ((double) sh.takeFrom / rate - ladder.before()), b = juce::jmax (a, map.barAt ((double) juce::jmax (sh.takeFrom, sh.takeTo - 1) / rate + ladder.after()));
            lo = lo == 0 ? a : juce::jmin (lo, a); hi = juce::jmax (hi, b);
        }
    }
    /** Where in a take with these bars bars lo..hi should be (seconds), with room either side for the bars not being evenly spread: two bars, plus a
        twentieth of the take's music, plus two seconds. */
    static void searchSpan (const takematch::BarMap& m, int lo, int hi, double& from, double& to) { takeversions::searchSpan (m, lo, hi, from, to); }     // (4.2.40: the same lines stood here; VersionSearch.h has them)

    /** Every take of the window: its versions, its possible ones, or a pending row. Called again by the timer while takes are still being analysed. */
    void search()
    {
        auto* w = app.project.findTakeWindow (windowId);
        if (w == nullptr) { status.setText ("There is no take window to search for this piece.", juce::dontSendNotification); return; }
        if (! makePassage())
        {
            status.setText (editPrint != nullptr ? "Listening to the marked part as the edit plays it..." : "Analysing the take the marked part comes from...", juce::dontSendNotification);
            stillWaiting = true;
            return;
        }
        if (part.empty()) { status.setText ("The marked part's audio could not be read.", juce::dontSendNotification); stillWaiting = false; return; }
        if (takematch::mostlySilent (part, 0, part.frames()))
        {
            status.setText ("The marked part is mostly silence: there is no music in it to look for. Mark the music to replace.", juce::dontSendNotification);
            stillWaiting = false; return;
        }
        int barLo = 0, barHi = 0; passageBars (barLo, barHi);
        rows.clear();
        int waiting = 0, leftOut = 0, noBars = 0;
        const bool straight = oneTakeStraight();                              // (4.2.30: see ownStart)
        for (auto& g : w->groups)
        {
            // 3.16.0: when the marked part's bars are known, only the takes that have at least one of them are searched - a take with no bars entered
            // is left out too - and each only around where those bars are in it
            double ownAt = 0.0;
            const bool ownTake = ownStart (g.id, ownAt);
            if (barLo > 0 && ! ownTake)
            {
                if (g.barIn <= 0) { ++noBars; continue; }
                // (4.13.0: with two bars' leeway - which bars the part is in is worked out from bars spread evenly over its take, and a take
                //  that has the bars next to them is worth the look)
                if (! takematch::BarMap { g.barIn, juce::jmax (g.barIn, g.barOut), 0.0, 1.0 }.hasAny (barLo - kBarsLeeway, barHi + kBarsLeeway)) { ++leftOut; continue; }
            }
            const auto name = w->displayName (g);
            auto full = app.takeMatch.fingerprintFor (g.id);
            if (full == nullptr)
            {
                const auto st = app.takeMatch.statusOf (g.id);
                if (st.state == TakeMatchService::State::NoAudio || st.state == TakeMatchService::State::Failed) continue;
                Row r; r.takeId = g.id; r.takeName = name; r.dud = g.dud; r.pending = true; rows.push_back (r); ++waiting;
                continue;
            }
            // 3.18.3: a take searched already (the same fingerprint) is not searched again - while takes were still being analysed, every one of
            // the finished ones was searched afresh every two seconds, which held the program up for as long as the search took
            if (auto done = searched.find (g.id); done != searched.end() && done->second.first == full)
            {
                for (auto& r : done->second.second) rows.push_back (r);
                continue;
            }
            // the stretch of this take to search: around the marked bars (3.16.0), else all of it
            const takematch::Fingerprint* fp = full.get();
            takematch::Fingerprint window;
            double offset = 0.0;
            if (barLo > 0 && g.barIn > 0)
            {
                const auto map = takematch::barMapOf (*full, g.barIn, g.barOut, full->lengthSeconds());
                double a = 0.0, b = 0.0; searchSpan (map, barLo, barHi, a, b);
                if (const double need = passage.lengthSeconds() + 4.0; b - a < need) { a -= (need - (b - a)) * 0.5; b = a + need; }    // (room for the music either side)
                const int f0 = juce::jlimit (0, full->frames(), (int) std::floor (a * full->fps)), f1 = juce::jlimit (f0, full->frames(), (int) std::ceil (b * full->fps));
                if (f0 > 0 || f1 < full->frames()) { window = full->slice (f0, f1); fp = &window; offset = (double) f0 / full->fps; }
            }
            auto shifted = [offset] (takematch::Version v) { v.start += offset; v.end += offset; return v; };
            // the place the marked part comes from is not another version of it - unless the part was cut from more than this one stretch: then it is
            // listed, marked as partly in the edit now (4.2.30)
            auto notOwn = [&] (const takematch::Version& v) { return ! ownTake || ! straight || std::abs (v.start - ownAt) >= 1.0; };
            auto inEdit = [&] (const takematch::Version& v) { return ownTake && ! straight && std::abs (v.start - ownAt) < 1.0; };
            std::vector<takematch::Version> sure, maybe;
            // 4.13.0: with ten seconds of the music either side, then less (a take need not have that much), the widest first - each place
            // once, and placed by the part on its own (the context says where; the part says exactly where)
            for (auto& v : takematch::findWithLadder (ladder, *fp, *full, offset, withContext))
                if (notOwn (v)) sure.push_back (v);
            if (withContext)                                                      // what the context cannot find: a false start is shorter than it
                for (auto v : takematch::findVersions (part, *fp, takematch::kPossibleCost))
                {
                    v = shifted (v);
                    bool inSure = false;
                    for (auto& s2 : sure) if (v.start < s2.end + 0.5 && v.end > s2.start - 0.5) inSure = true;
                    if (! inSure && notOwn (v)) maybe.push_back (v);
                }
            auto byStart = [] (const takematch::Version& a, const takematch::Version& b) { return a.start < b.start; };
            std::sort (sure.begin(), sure.end(), byStart);
            int k = 0;
            std::vector<Row> mine;
            for (auto& v : sure) { Row r; r.takeId = g.id; r.takeName = name; r.dud = g.dud; r.v = v; r.pass = ++k; r.passes = (int) sure.size(); r.inEdit = inEdit (v); mine.push_back (r); }
            for (auto& v : maybe) { Row r; r.takeId = g.id; r.takeName = name; r.dud = g.dud; r.v = v; r.possible = true; r.inEdit = inEdit (v); mine.push_back (r); }
            std::sort (mine.begin(), mine.end(), [] (const Row& a, const Row& b) { return a.v.start < b.v.start; });
            for (auto& r : mine) rows.push_back (r);
            searched[g.id] = { full, mine };
        }
        for (auto& r : rows)                                                 // (4.2.31: a line placed before keeps its place, so what was made for it is still its)
            if (! r.pending && ! r.refined)
                if (const auto known = refinedAt.find (rowKey (r)); known != refinedAt.end()) { r.srcIn = known->second.first; r.srcOut = known->second.second; r.refined = true; }
        queueMeasurements();
        if (allAsked && (fitOn() || pitchOn())) queueAll();                  // (Prepare all was pressed: the lines that have just come in as well)
        list.updateContent();
        int found = 0, possible = 0; for (auto& r : rows) { if (r.pending) continue; if (r.possible) ++possible; else ++found; }
        juce::String s = found == 0 ? "No other version found" : found == 1 ? "1 version found" : juce::String (found) + " versions found";
        if (possible > 0) s += ", and " + juce::String (possible) + " possible (check by ear)";
        if (waiting > 0) s += "; " + juce::String (waiting) + (waiting == 1 ? " take is" : " takes are") + " still to be analysed"
                              + (app.recMode() ? " (held while Rec is on)" : app.takeMatch.isPaused() ? " (take matching is paused)" : "");      // (3.18.0)
        if (barLo > 0) s += "; searched only around bar" + (barHi > barLo ? "s " + juce::String (barLo) + "-" + juce::String (barHi) : " " + juce::String (barLo));
        if (const double side = juce::jmax (ladder.before(), ladder.after()); withContext && side >= 0.5)       // (4.13.0)
            s += "; looked for with up to " + juce::String (juce::roundToInt (side)) + " s of the music either side";
        if (leftOut > 0) s += "; " + juce::String (leftOut) + (leftOut == 1 ? " take does" : " takes do") + " not have those bars";
        if (noBars > 0) s += "; " + juce::String (noBars) + (noBars == 1 ? " take has" : " takes have") + " no bars entered (left out)";
        if (barLo == 0) s += " (enter the bars of this piece's take - B in the take window - to search only the takes with those bars)";
        if (fromEdit && ! acrossJoins) s += " (the marked part's own take was not found in \"" + w->name + "\": looked for as the edit plays it)";     // (across edit points: the title says so)
        if (! withContext) s += " (searched without the music either side - check by ear)";
        s += ".";
        status.setText (s, juce::dontSendNotification);
        status.setTooltip (s);                                               // (4.2.30: the whole of it, when the line is too long for the window)
        stillWaiting = waiting > 0;
    }

    /** The exact samples of a version in its take: the fingerprint says where to the frame (50 ms); the joins are then refined against the marked part's own
        audio, so the new piece starts and ends on the same beats. The same track (microphone) is compared when the other take has it. */
    bool refine (Row& r)
    {
        if (r.refined) return true;
        if (const auto known = refinedAt.find (rowKey (r)); known != refinedAt.end())      // (4.2.31: placed before - the list was filled again since)
        { r.srcIn = known->second.first; r.srcOut = known->second.second; r.refined = true; return true; }
        auto* w = app.project.findTakeWindow (windowId);
        auto* g = w != nullptr ? w->findGroup (r.takeId) : nullptr;
        if (g == nullptr) return false;
        // the start is placed against the first piece's own audio, the end against the last one's (4.2.30: the same piece, unless the marked part
        // runs across edit points)
        auto sourcesFor = [&] (const EditRegion& pc, takematch::Source& a, takematch::Source& b)
        {
            const auto mine = sourcesOf (pc.files), theirs = sourcesOf (*g);
            if (mine.empty() || theirs.empty()) return false;
            a = mine[0]; b = theirs[0];
            for (auto& f : pc.files)
                if (f.file == a.file)
                    for (auto& f2 : g->files) if (f2.trackId == f.trackId && f2.file != juce::File()) { b = { f2.file, 0 }; break; }
            return true;
        };
        takematch::Source aIn, bIn, aOut, bOut;
        if (! sourcesFor (piece, aIn, bIn) || ! sourcesFor (lastPiece, aOut, bOut)) return false;
        const juce::int64 guessIn = (juce::int64) std::llround (r.v.start * rate), guessOut = (juce::int64) std::llround (r.v.end * rate);
        // the fingerprint places a join to its frame; the shape of the sound narrows it to the sample (searching 0.15 s either way: a frame and a half)
        r.srcIn = takematch::refineJoin (formats, aIn, passageFrom, bIn, guessIn, 0.2, 0.15);
        r.srcOut = takematch::refineJoin (formats, aOut, passageTo, bOut, guessOut, 0.2, 0.15);
        r.srcIn = juce::jlimit ((juce::int64) 0, g->lengthSamples, r.srcIn); r.srcOut = juce::jlimit (r.srcIn, g->lengthSamples, r.srcOut);
        r.refined = r.srcOut > r.srcIn + (juce::int64) (0.05 * rate);
        if (r.refined) refinedAt[rowKey (r)] = { r.srcIn, r.srcOut };
        return r.refined;
    }
    /** The piece of the edit that a version becomes. */
    EditRegion regionOf (const Row& r) const
    {
        EditRegion x;
        auto* w = app.project.findTakeWindow (windowId);
        auto* g = w != nullptr ? w->findGroup (r.takeId) : nullptr;
        if (g == nullptr) return x;
        x.windowId = windowId; x.takeId = g->id; x.takeName = w->displayName (*g); x.sampleRate = g->sampleRate; x.barIn = g->barIn; x.barOut = g->barOut;
        x.srcIn = r.srcIn; x.srcOut = r.srcOut; x.sourceLength = g->lengthSamples;
        for (auto& f : g->files) x.files.push_back ({ f.trackId, f.trackName, f.file, f.numChannels });
        return x;
    }

    void putIn (int rowIndex)
    {
        auto* e = app.project.findEdit (editId);
        if (e == nullptr || rowIndex < 0 || rowIndex >= (int) rows.size()) return;
        auto& r = rows[(size_t) rowIndex];
        if (! refine (r)) { status.setText ("The version's audio could not be read.", juce::dontSendNotification); return; }
        restore (*e);
        heldMade = false; heldTempo = false;
        if (const auto* f = fitFor (r))                                      // 4.2.16: made to fit; 4.2.31: or tuned, or both
        { retime::applyFit (*e, f->version, from, to, *f->plan, f->tempo); heldMade = true; heldTempo = f->tempo; heldKey = fitKey (r); }
        else e->replaceRangeRippled (regionOf (r), from, to);
        hold = true; playingRow = rowIndex;
        app.project.changed();
    }
    // ---- 4.2.16: MAKE IT FIT.  4.2.31: MATCH PITCH - and both made ahead of listening (Prepare)
    /** A version's audio as it was made: fitted in tempo, tuned by the line c0 - c1, or both. */
    struct Fit { EditRegion version; std::shared_ptr<retime::Plan> plan; bool tempo = false; double c0 = 0.0, c1 = 0.0; };
    /** What a version needs made before it goes in, as the boxes stand now. */
    struct Want
    {
        bool tempo = false; double c0 = 0.0, c1 = 0.0;
        bool tune() const noexcept { return c0 != 0.0 || c1 != 0.0; }
        bool any() const noexcept { return tempo || tune(); }
    };
    enum class Then { nothing, audition, use };
    bool fitOn() const { return fitToggle.getToggleState(); }
    bool pitchOn() const { return pitchToggle.getToggleState(); }
    /** Nothing is measured or made while the computer is kept for a recording: Rec is on, or a track is armed. */
    bool held() const { return app.recMode() || app.armState() != 0; }
    /** A line by what it is - a take and a place in it - whichever way the list is filled. */
    juce::String rowKey (const Row& r) const
    {
        return r.takeId.toString() + "|" + juce::String ((juce::int64) std::llround (r.v.start * 100.0)) + "|" + juce::String ((juce::int64) std::llround (r.v.end * 100.0));
    }
    int rowByKey (const juce::String& key) const
    {
        for (int i = 0; i < (int) rows.size(); ++i) if (! rows[(size_t) i].pending && rowKey (rows[(size_t) i]) == key) return i;
        return -1;
    }
    /** The version's pitch against the marked part, once it has been measured (null: not yet). */
    const takematch::PitchOffset* pitchOf (const Row& r) const
    {
        const auto it = pitches.find (rowKey (r));
        return it != pitches.end() ? &it->second : nullptr;
    }
    /** True while Match pitch is ticked and this line's pitch is neither measured yet nor set by hand: what to make is not known. */
    bool pitchUnknown (const Row& r) const { return pitchOn() && handCents.count (rowKey (r)) == 0 && pitchOf (r) == nullptr; }
    static double tenth (double c) { return std::round (juce::jlimit (-retime::kPitchMost, retime::kPitchMost, c) * 10.0) / 10.0; }
    Want wantOf (const Row& r) const
    {
        Want w;
        w.tempo = fitOn() && r.refined && r.srcOut - r.srcIn != to - from;
        if (pitchOn())
        {
            if (const auto h = handCents.find (rowKey (r)); h != handCents.end()) w.c0 = w.c1 = tenth (h->second);
            else if (const auto* p = pitchOf (r); p != nullptr && p->measured && p->most() >= takematch::kPitchLeaveAlone) { w.c0 = tenth (-p->startCents); w.c1 = tenth (-p->endCents); }
        }
        return w;
    }
    juce::String fitKey (const Row& r) const
    {
        const auto w = wantOf (r);
        return r.takeId.toString() + "|" + juce::String (r.srcIn) + "|" + juce::String (r.srcOut) + "|" + juce::String (handle.getValue(), 1)
             + (w.tempo ? "|fit|" : "|own|") + juce::String (w.c0, 1) + "|" + juce::String (w.c1, 1);
    }
    /** The made audio of this version, if any is wanted as the boxes stand and it has been made. */
    const Fit* fitFor (const Row& r) const
    {
        if (! r.refined || ! wantOf (r).any()) return nullptr;
        const auto it = fits.find (fitKey (r));
        return it != fits.end() ? &it->second : nullptr;
    }
    /** What a line's Prepare button says, and whether it can be pressed. */
    struct PrepState { juce::String text; bool canPress = false; };
    PrepState prepState (const Row& r) const
    {
        if (r.pending || ! (fitOn() || pitchOn())) return { "Prepare", false };
        const auto key = rowKey (r);
        if (fitting && fitRowKey == key) return { juce::String (fitPercent) + " %", false };
        if (std::find (prepQueue.begin(), prepQueue.end(), key) != prepQueue.end()) return { pitchUnknown (r) ? "Measuring" : "Queued", false };
        if (pitchUnknown (r)) return { "Prepare", true };
        if (! r.refined) return fitOn() || wantOf (r).tune() ? PrepState { "Prepare", true } : PrepState { "Ready", false };
        if (! wantOf (r).any() || fits.count (fitKey (r)) > 0) return { "Ready", false };
        if (failed.count (fitKey (r)) > 0) return { "Failed", true };
        return { "Prepare", true };
    }
    static std::vector<juce::File> filesOf (const retime::Plan& plan)
    {
        std::vector<juce::File> v;
        for (auto& st : plan.streams) for (auto& t : st.tracks) v.push_back (t.dest);
        return v;
    }
    /** Deletes files that were only tried, with their saved waveforms. On Windows a file that is still open cannot be deleted (the edit window may
        still be reading it for its waveform a moment after it was listened to): what could not go is tried again every half second for half a minute. */
    static void deleteTried (std::vector<juce::File> files, int triesLeft = 60)
    {
        std::vector<juce::File> left;
        for (auto& f : files) if (f.exists() && ! f.deleteFile()) left.push_back (f);
        if (left.empty()) return;
        if (triesLeft <= 0) { for (auto& f : left) juce::Logger::writeToLog ("Find other versions: could not delete " + f.getFullPathName() + " (still in use)"); return; }
        juce::Timer::callAfterDelay (500, [left, triesLeft] { deleteTried (left, triesLeft - 1); });
    }
    void dropFiles (const retime::Plan& plan)
    {
        auto files = filesOf (plan);
        const auto waves = app.project.projectFolder().getChildFile ("Waveforms");      // (their saved waveforms are named after the file's size and date: while it is still there)
        for (auto& f : files) if (f.existsAsFile()) for (auto* ext : { ".fwave2", ".fwcol" }) wavestore::fileFor (waves, f, ext).deleteFile();
        deleteTried (std::move (files));
    }
    /** The audio that was made and not used goes (the one that was used - 'usedKey' - is the edit's now). */
    void discardFits()
    {
        for (auto& kv : fits) if (kv.first != usedKey && kv.second.plan != nullptr) dropFiles (*kv.second.plan);
        fits.clear();
    }
    static juce::String tempoWords (double S)          // S = new length / old: above 1 is slower
    {
        const double pc = 100.0 * std::abs (1.0 / juce::jmax (0.01, S) - 1.0);
        return (S > 1.0 ? "slowed by " : "made faster by ") + juce::String (pc, 1) + " %";
    }
    /** How a made version was changed, in words: "made to fit (slowed by 4.2 %) and tuned (-18 to -27 c)". */
    static juce::String madeWords (const Fit& f)
    {
        juce::String t;
        if (f.tempo && f.plan != nullptr) t = "made to fit (" + tempoWords (f.plan->map.S) + ")";
        if (f.c0 != 0.0 || f.c1 != 0.0)
        {
            const int a = juce::roundToInt (f.c0), b = juce::roundToInt (f.c1);
            t += juce::String (t.isNotEmpty() ? " and " : "") + "tuned (" + signedText (a) + (a != b ? " to " + signedText (b) : juce::String()) + " c)";
        }
        return t;
    }
    /** Makes a version's audio on the job thread: fitted, tuned or both, as the boxes stand. False (with the reason in the status line) when it
        was not started: Rec is on (the person is asked, as before any heavy work), a track is armed, or its audio cannot be read. When it is there,
        fitDone carries on: the wish (Audition or Use of this line), then the next line that waits to be prepared. */
    bool startFit (int rowIndex)
    {
        auto* e = app.project.findEdit (editId);
        if (e == nullptr || ! juce::isPositiveAndBelow (rowIndex, (int) rows.size()) || fitting) return false;
        auto& r = rows[(size_t) rowIndex];
        if (! refine (r)) { status.setText ("The version's audio could not be read.", juce::dontSendNotification); return false; }
        const auto rKey = rowKey (r);
        if (app.recMode())
        {
            juce::Component::SafePointer<VersionsComponent> again (this);
            if (app.recModeHolds ("Making a version's audio", [again, rKey] { if (again != nullptr) { const int i = again->rowByKey (rKey); if (i >= 0) again->startFit (i); } })) return false;
        }
        if (app.armState() != 0)
        {
            status.setText ("A track is armed: no audio is made here until it is disarmed (the computer is kept for the recording).", juce::dontSendNotification);
            return false;
        }
        const auto w = wantOf (r);
        if (! w.any()) return false;
        auto snapshot = std::make_shared<EditDef> (*e);
        restore (*snapshot);
        const auto version = regionOf (r);
        const auto key = fitKey (r);
        const auto folder = app.project.audioFolder().getChildFile ("Fixes");
        const double room = handle.getValue();
        std::set<juce::Uuid> ltc;
        for (auto& t : app.project.tracks) if (t.isLtc) ltc.insert (t.id);
        auto result = std::make_shared<retime::Plan>();
        if (job == nullptr) job = new AudioJob();
        fitting = true; fitRowKey = rKey; fitKeyNow = key; fitPercent = 0; failed.erase (key);
        status.setText ("Making " + r.takeName + "'s version" + (w.tempo && w.tune() ? " fit, and tuning it" : w.tempo ? " fit" : ": tuning it") + " - the audio of every track...   (its line says how far; Stop, with nothing playing, cancels)",
                        juce::dontSendNotification);
        juce::Component::SafePointer<VersionsComponent> self (this);
        const auto f0 = from, t0 = to;
        Fit made; made.version = version; made.plan = result; made.tempo = w.tempo; made.c0 = w.c0; made.c1 = w.c1;
        job->start ([snapshot, version, f0, t0, room, folder, ltc, result, w] (AudioJob& j) -> juce::String
        {
            juce::AudioFormatManager fm; td::registerAudioFormats (fm);
            std::map<juce::String, juce::int64> lengths;
            auto fileLen = [&] (const juce::File& f) -> juce::int64
            {
                const auto k = f.getFullPathName();
                if (auto it = lengths.find (k); it != lengths.end()) return it->second;
                auto rd = audioops::openReader (fm, f);
                const juce::int64 n = rd != nullptr ? rd->lengthInSamples : -1;
                lengths[k] = n;
                return n;
            };
            auto isLtc = [&ltc] (const juce::Uuid& t) { return ltc.count (t) > 0; };
            *result = retime::makeFitPlan (*snapshot, version, f0, t0, room, folder, fileLen, isLtc, w.c0, w.c1, w.tempo);
            if (! result->ok()) return result->error;
            folder.createDirectory();
            const int threads = juce::jlimit (1, 4, (int) std::thread::hardware_concurrency() - 1);
            return retime::renderStreams (*result, [&j] { return j.cancelled(); }, [&j] (float f) { j.setProgress (f); }, threads);
        },
        [self, made, key, rKey] (const juce::String& err)
        {
            if (self == nullptr) { deleteTried (filesOf (*made.plan)); return; }     // (the window was closed meanwhile: nobody wants these files)
            self->fitDone (key, rKey, made, err);
        });
        list.updateContent();
        return true;
    }
    void fitDone (const juce::String& key, const juce::String& rKey, const Fit& made, const juce::String& err)
    {
        fitting = false; fitRowKey = {}; fitKeyNow = {};
        if (err.isNotEmpty())
        {
            dropFiles (*made.plan);                                             // (a stop that came after the last file was finished still leaves nothing behind)
            if (wish.key == rKey) wish = {};
            if (err != "Cancelled.") failed[key] = err;
            status.setText (err == "Cancelled." ? "Stopped: nothing was made." : err, juce::dontSendNotification);
            list.updateContent();
            return;
        }
        if (auto old = fits.find (key); old != fits.end() && old->second.plan != nullptr) dropFiles (*old->second.plan);
        fits[key] = made;
        list.updateContent();
        if (wish.key == rKey) { tryWish(); return; }
        const int row = rowByKey (rKey);
        status.setText ((row >= 0 ? rows[(size_t) row].takeName + "'s version" : juce::String ("A version")) + " is ready"
                        + (prepQueue.empty() ? juce::String (".") : "; " + juce::String ((int) prepQueue.size()) + " more to look at."), juce::dontSendNotification);
    }
    /** Audition or Use of a line that cannot go in yet - its pitch is still being measured, or its audio has to be made: what is missing is
        started (ahead of anything that is only being prepared) and 'what' happens when it is there. False: it can go in now. */
    bool notReady (int rowIndex, Then what)
    {
        auto& r = rows[(size_t) rowIndex];
        const auto key = rowKey (r);
        const juce::String verb = what == Then::use ? "goes in" : "plays";
        if (pitchUnknown (r))
        {
            if (held()) { status.setText ("This version's pitch is not measured yet: nothing is measured while Rec is on or a track is armed. (Untick Match pitch to hear it as it is.)", juce::dontSendNotification); return true; }
            bumpMeasure (key); wish = { key, what };
            status.setText ("Measuring the pitch of " + r.takeName + "'s version first: it " + verb + " as soon as that is done.", juce::dontSendNotification);
            return true;
        }
        if (! refine (r)) { status.setText ("The version's audio could not be read.", juce::dontSendNotification); return true; }
        if (! wantOf (r).any() || fits.count (fitKey (r)) > 0) return false;
        if (fitting && fitRowKey == key && fitKeyNow == fitKey (r))
        {
            wish = { key, what };
            status.setText (r.takeName + "'s version is being made: it " + verb + " as soon as it is ready.", juce::dontSendNotification);
            return true;
        }
        if (fitting)                                                            // another is being made: this one next
        {
            prepQueue.erase (std::remove (prepQueue.begin(), prepQueue.end(), key), prepQueue.end());
            prepQueue.push_front (key); wish = { key, what };
            status.setText (r.takeName + "'s version is made next (another is being made now): it " + verb + " as soon as it is ready.", juce::dontSendNotification);
            list.updateContent();
            return true;
        }
        wish = { key, what };
        if (! startFit (rowIndex)) wish = {};
        return true;
    }
    /** What was wished for (Audition or Use of a line that was not ready), as soon as it can be done. */
    void tryWish()
    {
        if (wish.what == Then::nothing) return;
        const int i = rowByKey (wish.key);
        if (i < 0) { wish = {}; return; }
        auto& r = rows[(size_t) i];
        if (pitchUnknown (r)) return;                                           // (still being measured)
        if (! refine (r)) { wish = {}; return; }
        if (wantOf (r).any() && fits.count (fitKey (r)) == 0)                   // measured: now its audio
        {
            if (fitting) { if (! (fitRowKey == wish.key && fitKeyNow == fitKey (r))) { prepQueue.erase (std::remove (prepQueue.begin(), prepQueue.end(), wish.key), prepQueue.end()); prepQueue.push_front (wish.key); } return; }
            const auto keep = wish;
            if (startFit (i)) wish = keep; else wish = {};
            return;
        }
        const auto what = wish.what; wish = {};
        if (what == Then::use) use (i); else audition (i);
    }
    // ---- the lines that wait to be prepared
    void prepare (int rowIndex)
    {
        if (! juce::isPositiveAndBelow (rowIndex, (int) rows.size()) || rows[(size_t) rowIndex].pending) return;
        const auto key = rowKey (rows[(size_t) rowIndex]);
        if (std::find (prepQueue.begin(), prepQueue.end(), key) == prepQueue.end()) prepQueue.push_back (key);
        saidHeld = false;
        pumpPrepare();
        list.updateContent();
    }
    /** Every line that could be prepared now is put down for it. Returns how many were. */
    int queueAll()
    {
        int n = 0;
        for (auto& r : rows)
        {
            if (r.pending || ! prepState (r).canPress) continue;
            prepQueue.push_back (rowKey (r)); ++n;
        }
        return n;
    }
    void prepareAllRows()
    {
        const int n = queueAll();
        allAsked = true;                                                    // (lines that come into the list later - takes still being analysed - are made too)
        saidHeld = false;
        if (n == 0 && ! fitting && prepQueue.empty()) status.setText ("Every version in the list is ready as the boxes stand.", juce::dontSendNotification);
        else if (n > 0) status.setText ("Making the audio of " + juce::String (n) + (n == 1 ? " version" : " versions") + ", one after another: each line says when it is ready.", juce::dontSendNotification);
        pumpPrepare();
        list.updateContent();
    }
    /** The next line that waits, when nothing is being made (the timer, and whenever the queue changes). */
    void pumpPrepare()
    {
        if (fitting || prepQueue.empty()) return;
        if (held())
        {
            if (! saidHeld) status.setText ("Waiting: no audio is made while Rec is on or a track is armed. It carries on by itself afterwards.", juce::dontSendNotification);
            saidHeld = true;
            return;
        }
        saidHeld = false;
        while (! prepQueue.empty() && ! fitting)
        {
            const auto key = prepQueue.front();
            const int i = rowByKey (key);
            if (i < 0) { prepQueue.pop_front(); continue; }                     // (no longer in the list)
            auto& r = rows[(size_t) i];
            if (pitchUnknown (r)) { bumpMeasure (key); return; }                // (measured first: the timer comes back)
            prepQueue.pop_front();
            if (! refine (r)) continue;
            if (! wantOf (r).any() || fits.count (fitKey (r)) > 0) { if (wish.key == key) tryWish(); continue; }      // nothing to make, or made already
            if (! startFit (i)) { if (wish.key == key) wish = {}; }
        }
        if (prepQueue.empty() && ! fitting && wish.what == Then::nothing)       // (the last of them needed nothing made)
            status.setText ("Every version that was asked for is ready.", juce::dontSendNotification);
        list.updateContent();
    }
    // ---- the cents set by hand
    juce::String centsBoxText (const Row& r) const
    {
        const auto h = handCents.find (rowKey (r));
        return h != handCents.end() ? signedText (juce::roundToInt (h->second)) + " c" : juce::String ("auto");
    }
    void centsTyped (int rowIndex, const juce::String& text)
    {
        if (! juce::isPositiveAndBelow (rowIndex, (int) rows.size()) || rows[(size_t) rowIndex].pending) return;
        const auto key = rowKey (rows[(size_t) rowIndex]);
        const auto figures = text.retainCharacters ("+-0123456789.,").replaceCharacter (',', '.');
        if (figures.retainCharacters ("0123456789").isEmpty()) handCents.erase (key);                       // "auto", or nothing: the measurement again
        else handCents[key] = std::round (juce::jlimit (-retime::kPitchMost, retime::kPitchMost, figures.getDoubleValue()));
        list.updateContent();
    }
    void nudgeCents (int rowIndex, int by)
    {
        if (! juce::isPositiveAndBelow (rowIndex, (int) rows.size()) || rows[(size_t) rowIndex].pending) return;
        const auto& r = rows[(size_t) rowIndex];
        const auto key = rowKey (r);
        double now = 0.0;
        if (const auto h = handCents.find (key); h != handCents.end()) now = h->second;
        else if (const auto* p = pitchOf (r); p != nullptr && p->measured && p->most() >= takematch::kPitchLeaveAlone) now = std::round (-p->mean());     // (from what "auto" would do)
        handCents[key] = juce::jlimit (-retime::kPitchMost, retime::kPitchMost, now + (double) by);
        list.updateContent();
    }
    /** A box was ticked or unticked: what plays stops, what was being made for the boxes as they were is given up. */
    void settingsChanged()
    {
        app.stopPlayback(); takeOut(); playingNow = false; nowRow.setPlaying (false);
        wish = {}; prepQueue.clear(); allAsked = false;
        if (fitting && job != nullptr) job->requestCancel();
        const bool room = fitOn() || pitchOn();
        handle.setEnabled (room); handleCaption.setEnabled (room); prepareAll.setEnabled (room);
        list.updateContent(); list.repaint();
    }
    // ---- 4.2.31: the pitch of every version, measured on a thread of its own
    /** What the measuring thread and the window share. The thread holds it too, so it may outlive the window (which sets 'cancel' as it goes). */
    struct PitchLab
    {
        struct Job { juce::String key; std::vector<takematch::Source> files; juce::int64 from = 0, to = 0; };
        std::mutex lock;                                                     // todo, done, doing, running
        std::deque<Job> todo;
        std::map<juce::String, takematch::PitchOffset> done;
        juce::String doing;
        bool running = false;
        std::atomic<bool> cancel { false };
        // the marked part as the edit plays it (set before the first job; read by the thread only)
        std::vector<PlaySegment> segs; std::vector<int> channels; juce::int64 from = 0, to = 0; double rate = 48000.0;
        takematch::PitchPrint mine; bool haveMine = false;                   // (the thread's own: one runs at a time)
    };
    static void runLab (std::shared_ptr<PitchLab> lab)
    {
        juce::AudioFormatManager fm; td::registerAudioFormats (fm);
        for (;;)
        {
            PitchLab::Job job;
            {
                const std::lock_guard<std::mutex> g (lab->lock);
                lab->doing = {};
                if (lab->cancel.load() || lab->todo.empty()) { lab->running = false; return; }
                job = lab->todo.front(); lab->todo.pop_front(); lab->doing = job.key;
            }
            // (4.2.32: nothing may leave this thread - out of memory on a very long part, above all. The line is then left unmeasured, as one with
            // nothing to measure is, and the next is tried. Before, the thread ended with 'running' still set and no line was measured again.)
            try
            {
                if (! lab->haveMine)
                {
                    const auto mono = mixForMatching (lab->segs, lab->channels, lab->from, lab->to, lab->rate, &lab->cancel);
                    if (lab->cancel.load()) continue;
                    auto print = takematch::pitchPrintOf (mono.data(), (juce::int64) mono.size(), lab->rate, &lab->cancel);
                    if (lab->cancel.load()) continue;
                    lab->mine = std::move (print); lab->haveMine = true;
                }
                takematch::PitchOffset off;
                double rate = 0.0;
                const auto mono = takematch::mixRange (fm, job.files, job.from, job.to, &rate, 4, &lab->cancel);
                if (! lab->cancel.load() && rate > 0.0 && ! mono.empty())
                {
                    const auto theirs = takematch::pitchPrintOf (mono.data(), (juce::int64) mono.size(), rate, &lab->cancel);
                    if (! lab->cancel.load()) off = takematch::pitchOffset (lab->mine, theirs, &lab->cancel);
                }
                if (lab->cancel.load()) continue;                            // (given up half way: it is asked for again later)
                const std::lock_guard<std::mutex> g (lab->lock);
                lab->done[job.key] = off;
            }
            catch (...)
            {
                const std::lock_guard<std::mutex> g (lab->lock);
                lab->done[job.key] = {};
            }
        }
    }
    /** Every line of the list whose pitch is not known yet is put down to be measured (after search, and when measuring was held up). */
    void queueMeasurements()
    {
        auto* e = app.project.findEdit (editId);
        auto* w = app.project.findTakeWindow (windowId);
        if (e == nullptr || w == nullptr) return;
        if (lab == nullptr)
        {
            lab = std::make_shared<PitchLab>();
            EditDef x = *e; restore (x);                                         // (the edit as it was when the window opened: a version may be in it to be listened to)
            lab->segs = segmentsForMatching (app.project, x, matchTracks(), lab->channels);
            lab->from = from; lab->to = to; lab->rate = rate;
        }
        const std::lock_guard<std::mutex> g (lab->lock);
        for (auto& r : rows)
        {
            if (r.pending) continue;
            const auto key = rowKey (r);
            if (pitches.count (key) > 0 || lab->done.count (key) > 0 || lab->doing == key) continue;
            if (std::any_of (lab->todo.begin(), lab->todo.end(), [&key] (const PitchLab::Job& j) { return j.key == key; })) continue;
            PitchLab::Job j; j.key = key;
            if (auto* grp = w->findGroup (r.takeId))
            {
                for (auto i : TakeMatchService::mainIndexes (app.project, grp->files)) j.files.push_back ({ grp->files[i].file, 0 });
                j.from = juce::jlimit ((juce::int64) 0, grp->lengthSamples, (juce::int64) std::llround (r.v.start * rate));
                j.to = juce::jlimit (j.from, grp->lengthSamples, (juce::int64) std::llround (r.v.end * rate));
            }
            if (j.files.empty() || j.to <= j.from) { lab->done[key] = {}; continue; }      // (nothing to measure: its line says so)
            lab->todo.push_back (std::move (j));
        }
    }
    /** This line's pitch is wanted now: it is measured next. */
    void bumpMeasure (const juce::String& key)
    {
        if (lab == nullptr) return;
        const std::lock_guard<std::mutex> g (lab->lock);
        const auto it = std::find_if (lab->todo.begin(), lab->todo.end(), [&key] (const PitchLab::Job& j) { return j.key == key; });
        if (it == lab->todo.end() || it == lab->todo.begin()) return;
        auto job = std::move (*it); lab->todo.erase (it); lab->todo.push_front (std::move (job));
    }
    /** The timer: what has been measured comes into the list; the thread is started when there is work and nothing holds it back, and asked to
        stop when a recording needs the computer. */
    void pumpLab()
    {
        if (lab == nullptr) return;
        bool fresh = false, idle = false;
        {
            const std::lock_guard<std::mutex> g (lab->lock);
            for (auto& kv : lab->done) if (pitches.emplace (kv.first, kv.second).second) fresh = true;
            if (held()) lab->cancel.store (true);
            else if (! lab->running)
            {
                lab->cancel.store (false);
                if (lab->todo.empty()) idle = true;
                else
                {
                    lab->running = true;
                    auto l = lab;
                    if (! juce::Thread::launch ([l] { runLab (l); })) lab->running = false;
                }
            }
        }
        if (idle && ++labTicks % 5 == 0) queueMeasurements();                    // (once a second: a line whose measuring was given up is asked for again)
        if (held() != shownHeld) { shownHeld = held(); fresh = true; }           // (the lines say why nothing is being measured)
        if (! fresh) return;
        list.updateContent(); list.repaint();
        tryWish();
    }

    void takeOut()
    {
        if (! hold) return;
        if (auto* e = app.project.findEdit (editId)) { restore (*e); app.project.changed(); }
        hold = false; playingRow = -1;
        list.updateContent();
    }
    void restore (EditDef& e) const
    {
        e.regions = base.regions; e.overdubs = base.overdubs; e.lanes = base.lanes; e.fixIn = base.fixIn; e.fixOut = base.fixOut; e.insertIndex = base.insertIndex; e.insertSample = -1;
        e.markers = base.markers; e.barMarks = base.barMarks; e.feedback = base.feedback; e.guide = base.guide; e.playheadSeconds = base.playheadSeconds;
        e.areas = base.areas;                                                 // (4.2.16: the volume areas too - a version of another length moved them, and they stayed moved)
    }
    void audition (int rowIndex)
    {
        if (! juce::isPositiveAndBelow (rowIndex, (int) rows.size()) || rows[(size_t) rowIndex].pending) return;
        app.stopPlayback(); takeOut();
        playingNow = false; nowRow.setPlaying (false);
        wish = {};
        if (notReady (rowIndex, Then::audition)) return;                      // 4.2.16 / 4.2.31: measured and made first; it comes back here
        putIn (rowIndex);
        if (! hold) return;
        const auto& r = rows[(size_t) rowIndex];
        const double pre = roll.getValue(), marked = (double) (to - from) / rate, len = heldTempo ? marked : (double) (r.srcOut - r.srcIn) / rate;
        const auto err = app.playEdit (editId, juce::jmax (0.0, (double) from / rate - pre), (double) from / rate + len + pre);
        if (err.isNotEmpty()) { status.setText (err, juce::dontSendNotification); takeOut(); return; }
        list.updateContent();
        const auto* f = heldMade ? fitFor (r) : nullptr;
        const juce::String lengths = heldTempo ? juce::String (len, 2) + " s, as the marked part; nothing after it moves"
                                               : juce::String (len, 2) + " s; the marked part was " + juce::String (marked, 2) + " s";
        status.setText ("Playing " + r.takeName + "'s version " + (f != nullptr ? madeWords (*f) : juce::String ("in place")) + " (" + lengths + ").", juce::dontSendNotification);
    }
    /** Stop: what plays stops. With nothing playing: the audio being made is cancelled, and what waits to be made is forgotten. */
    void stopPressed()
    {
        const bool playing = hold || playingNow || app.isPlaying();
        wish = {};
        if (playing) { stopAudition(); if (fitting || ! prepQueue.empty()) status.setText ("Stopped playing. (Audio is still being made: Stop again cancels that.)", juce::dontSendNotification); return; }
        prepQueue.clear(); allAsked = false;
        if (fitting && job != nullptr) job->requestCancel(); else if (! stillWaiting) status.setText ("Nothing is playing or being made.", juce::dontSendNotification);
        list.updateContent();
    }
    void stopAudition() { app.stopPlayback(); takeOut(); playingNow = false; nowRow.setPlaying (false); }
    void use (int rowIndex)
    {
        if (! juce::isPositiveAndBelow (rowIndex, (int) rows.size()) || rows[(size_t) rowIndex].pending) return;
        app.stopPlayback();
        wish = {};
        {
            auto& want = rows[(size_t) rowIndex];
            if (pitchUnknown (want) || (refine (want) && wantOf (want).any() && fits.count (fitKey (want)) == 0)) { takeOut(); notReady (rowIndex, Then::use); return; }      // made first; it comes back here
            const bool made = refine (want) && wantOf (want).any();
            if (! (hold && playingRow == rowIndex && heldMade == made && (! made || heldKey == fitKey (want)))) { takeOut(); putIn (rowIndex); }
        }
        if (! hold) return;
        const auto& r = rows[(size_t) rowIndex];
        const auto* f = heldMade ? fitFor (r) : nullptr;
        const juce::String how = f != nullptr ? madeWords (*f) : juce::String();
        if (heldMade) usedKey = heldKey;                                    // (its files are the edit's now: they stay)
        const double delta = heldTempo ? 0.0 : (double) (r.srcOut - r.srcIn - (to - from)) / rate;
        hold = false; playingRow = -1;                                      // (it is the edit now: the automatic save may write it)
        app.armFixUndo ("Find other versions", [a = &app, id = editId, old = base]
        {
            if (auto* e = a->project.findEdit (id))
            {
                e->regions = old.regions; e->overdubs = old.overdubs; e->lanes = old.lanes; e->fixIn = old.fixIn; e->fixOut = old.fixOut; e->insertIndex = old.insertIndex; e->insertSample = -1;
                e->markers = old.markers; e->barMarks = old.barMarks; e->feedback = old.feedback; e->guide = old.guide; e->playheadSeconds = old.playheadSeconds;
                e->areas = old.areas;
                a->project.changed();
            }
        }, true, editId);
        app.project.changed();
        juce::String notice = r.takeName + "'s version is in" + (how.isNotEmpty() ? ", " + how : juce::String());
        if (heldTempo) notice += ": nothing after it moved";
        else if (std::abs (delta) >= 0.005) notice += "; everything after it moved " + juce::String (std::abs (delta), 2) + " s " + (delta > 0 ? "later" : "earlier");
        app.setNotice (notice + ". Ctrl+Z takes it out.");
        closeMe();
    }
    void closeMe()
    {
        if (hold || playingNow) { app.stopPlayback(); takeOut(); }
        playingNow = false;
        if (auto* dw = findParentComponentOfClass<juce::DialogWindow>()) dw->exitModalState (0);
    }
    void timerCallback() override
    {
        if (hold && ! app.isPlaying()) takeOut();                            // (it finished playing by itself)
        if (fitting && job != nullptr)                                       // 4.2.16: how far the audio being made has got (4.2.31: on its line's button)
            if (const int pc = juce::roundToInt (100.0f * job->progress()); pc != fitPercent) { fitPercent = pc; list.updateContent(); }
        pumpLab(); pumpPrepare();                                            // 4.2.31
        if (playingNow && ! app.isPlaying()) { playingNow = false; nowRow.setPlaying (false); }
        if (stillWaiting && ! hold && ++ticks % 10 == 0) search();           // every two seconds, while takes are still being analysed
        else if (stillWaiting && ! hold && passage.empty() && editPrint != nullptr && editPrint->done.load()) search();      // (4.2.30: at once, when the edit has been listened to)
    }

    struct Base
    {
        std::vector<EditRegion> regions, overdubs; std::vector<AutoLane> lanes; double fixIn = -1.0, fixOut = -1.0; int insertIndex = -1;
        std::vector<Marker> markers; std::vector<BarMark> barMarks; std::vector<FeedbackNote> feedback; EditGuide guide; double playheadSeconds = 0.0;
        std::vector<VolumeArea> areas;
    };

    AppContext& app;
    juce::Uuid editId, windowId;
    juce::AudioFormatManager formats;
    double rate = 48000.0;
    juce::int64 from = 0, to = 0, passageFrom = 0, passageTo = 0;
    juce::Uuid srcTakeId = juce::Uuid::null();                               // the take of the window the marked part comes from (3.46.0: versionsSourceFor; null = not there)
    juce::int64 takeFrom = 0, takeTo = 0;                                    // the marked part in that take's own samples (= passageFrom / To for a piece cut in fermata)
    EditRegion piece, lastPiece;                                             // the piece the marked part starts in, and the one it ends in (4.2.30: the same, unless it runs across edit points)
    /** 4.2.30: one piece's share of the marked part: [at, end) of the edit, [takeFrom, takeTo) of its take. */
    struct Share { EditRegion piece; juce::int64 at = 0, end = 0, takeFrom = 0, takeTo = 0; juce::Uuid windowId = juce::Uuid::null(), takeId = juce::Uuid::null(); };
    std::vector<Share> shares;
    bool acrossJoins = false, fromEdit = false;                              // the marked part is over several pieces; it was looked for as the edit plays it
    struct EditPrint { std::atomic<bool> done { false }, cancel { false }; takematch::Fingerprint fp; };
    std::shared_ptr<EditPrint> editPrint;                                    // (made on a thread of its own: see makeEditPassage)
    juce::int64 ctxFrom = 0, ctxTo = 0;
    takematch::Fingerprint passage, part;                                    // the marked part with the music either side, and on its own
    takematch::Ladder ladder;                                                // 4.13.0: the part with ten seconds either side, with four, with what it always had
    static constexpr int kBarsLeeway = takeversions::kBarsLeeway;
    int innerFrom = 0, innerTo = -1;                                         // where the marked part is in 'passage' (frames)
    bool withContext = false;
    std::vector<Row> rows;
    std::map<juce::Uuid, std::pair<std::shared_ptr<const takematch::Fingerprint>, std::vector<Row>>> searched;     // (3.18.3) each take's result, for the fingerprint it was made from
    Base base;
    fixtools::PreviewApplied hold;                                           // while a version is in the edit only to be listened to, the automatic save waits
    int playingRow = -1, ticks = 0;
    bool playingNow = false;                                                 // 4.2.14: the edit as it is plays, from the line above the list
    NowRow nowRow { *this };
    bool stillWaiting = false;
    juce::Label title, what, rollCaption, status;
    juce::Slider roll;
    // 4.2.16: make it fit
    juce::ToggleButton fitToggle { "Make it fit: stretch a version to the marked part's length" };
    juce::Label handleCaption; juce::Slider handle;
    std::map<juce::String, Fit> fits;                                        // the audio made so far, by fitKey
    std::map<juce::String, juce::String> failed;                             // what could not be made, and why (by fitKey)
    juce::String usedKey, heldKey;                                           // the one that was used (its files stay); the one in the edit now
    bool heldMade = false, heldTempo = false;                                // the version in the edit now is made audio; it was fitted in tempo (nothing after it moves)
    bool fitting = false; juce::String fitRowKey, fitKeyNow; int fitPercent = 0;      // the version being made: its line, what is made of it, how far
    // 4.2.31: match pitch, and Prepare
    juce::ToggleButton pitchToggle { "Match pitch: tune a version to the marked part" };
    juce::TextButton prepareAll { "Prepare all" };
    std::shared_ptr<PitchLab> lab;                                           // (made at the first search: see queueMeasurements)
    std::map<juce::String, takematch::PitchOffset> pitches;                  // every version's pitch against the marked part, by rowKey, as it comes in
    std::map<juce::String, double> handCents;                                // the cents set by hand, by rowKey
    std::map<juce::String, std::pair<juce::int64, juce::int64>> refinedAt;   // where a line's joins were placed (the list is filled again while takes are analysed)
    std::deque<juce::String> prepQueue;                                      // the lines waiting to be made (rowKeys), the next one first
    struct Wish { juce::String key; Then what = Then::nothing; };
    Wish wish;                                                               // Audition or Use of a line that was not ready: done when it is
    bool saidHeld = false, shownHeld = false, allAsked = false; int labTicks = 0;
    AudioJob* job = nullptr;                                                 // (handed back with release(): it may outlive the window)
    juce::ListBox list;
    juce::TextButton stop { "Stop" }, close { "Close" };
};

/** Opens the window (from the edit window's right-click menu on a piece, with marks 1 and 2 set). */
inline void showVersions (AppContext& app, const juce::Uuid& editId, juce::Component* parent)
{
    auto* e = app.project.findEdit (editId);
    if (e == nullptr) return;
    if (! (e->fixIn >= 0.0 && e->fixOut > e->fixIn)) { fixtools::say ("Find other versions", "Mark the part to replace first: key 1 at its start and key 2 at its end."); return; }
    const juce::int64 from = (juce::int64) std::llround (e->fixIn * e->sampleRate), to = (juce::int64) std::llround (e->fixOut * e->sampleRate);
    // 4.2.30: the marked part may run across edit points (several pieces, each carrying on where the one before stops) - not over a gap with no music
    std::vector<const EditRegion*> over;
    for (auto& r : e->regions) if (r.endSample() > from && r.startSample < to) over.push_back (&r);
    juce::int64 reached = from;
    const juce::int64 slack = (juce::int64) (0.01 * e->sampleRate);
    for (auto* r : over) { if (r->startSample > reached + slack) break; reached = juce::jmax (reached, r->endSample()); }
    if (over.empty() || reached + slack < to)
    {
        fixtools::say ("Find other versions", "The marked part runs over a gap in the edit, where there is no music to look for. Mark music on one side of the gap.");
        return;
    }
    const EditRegion* piece = over.front();
    if (to - from < (juce::int64) (0.5 * e->sampleRate)) { fixtools::say ("Find other versions", "The marked part is too short to search for (half a second at least)."); return; }
    if (to - from > (juce::int64) (120.0 * e->sampleRate)) { fixtools::say ("Find other versions", "The marked part is too long to search for (two minutes at most)."); return; }
    // 3.18.0: take matching is switched on per take window - the take window that is searched needs it. 3.46.0: that window is also found for a
    // piece that names none (an edit imported from an AAF): by its files, or by the take window that sends to this edit (versionsSourceFor);
    // when nothing says which, the person picks it.
    juce::Component::SafePointer<juce::Component> parentSafe (parent);
    auto open = [appPtr = &app, editId, parentSafe] (const juce::Uuid& chosen)
    {
        auto& a = *appPtr;
        auto* ed = a.project.findEdit (editId);
        if (ed == nullptr) return;
        if (a.isPlaying()) a.stopPlayback();
        fixtools::launchDialog (std::make_unique<VersionsComponent> (a, editId, chosen), "Find other versions", parentSafe.getComponent());
    };
    auto src = versionsSourceFor (app.project, editId, *piece);
    for (size_t k = 1; k < over.size() && src.windowId.isNull(); ++k) src = versionsSourceFor (app.project, editId, *over[k]);      // (4.2.30: any of its pieces)
    if (! src.windowId.isNull())
    {
        if (app.takeMatchingUnavailable (src.windowId, "Find other versions")) return;
        open (juce::Uuid::null());
        return;
    }
    if (app.project.takeWindows.empty()) { fixtools::say ("Find other versions", "There is no take window in this project to search. Import or record the other takes of this piece into a take window first."); return; }
    juce::PopupMenu m;
    m.addSectionHeader ("This piece does not say which take window it came from. Search the takes of:");
    for (int i = 0; i < (int) app.project.takeWindows.size(); ++i)
        m.addItem (i + 1, app.project.takeWindows[(size_t) i]->name + "   (" + juce::String ((int) app.project.takeWindows[(size_t) i]->groups.size()) + " takes)");
    std::vector<juce::Uuid> ids; for (auto& w : app.project.takeWindows) ids.push_back (w->id);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (parent), [appPtr = &app, ids, open] (int r)
    {
        if (r <= 0 || r > (int) ids.size()) return;
        if (appPtr->project.findTakeWindow (ids[(size_t) (r - 1)]) == nullptr) return;
        if (appPtr->takeMatchingUnavailable (ids[(size_t) (r - 1)], "Find other versions")) return;
        open (ids[(size_t) (r - 1)]);
    });
}
} // namespace td
