#pragma once
#include "AppContext.h"
#include "../core/SessionTakes.h"
#include "../core/Bounce.h"
#include "../core/Playback.h"
#include "../core/Dither.h"
#include "../core/AudioOps.h"
#include "../core/TimeFormat.h"

namespace td
{
/** fermata 4.2.0 - the Exports window's "Full Session Export" page (asked for on 6 December 2026: "sometimes a person will ask me for a copy of
    ALL the takes we made from a session so they can audition them themselves ... a tab for it in the Exports window called 'Full Session Export'
    and the user would simply select which take window they were exporting, they choose which mixer to go through ... and the loudness of all the
    takes would be set so that they are all changed by the same amount until the loudest peak of ALL the tracks together, is the number set by
    the user (in dBFS)").

    Each take of the chosen take window that has music in it (core/MusicFind.h finds it; DUDs too) is rendered through the chosen mixer, from a
    few seconds before its music to a few seconds after, into "<project>/Complete Session Takes/<take window>/" (core/SessionTakes.h has the
    names and the folder). Two passes: the Bouncer renders every take to a 32-bit float file and says what the loudest sample of them all is;
    then every file is given the SAME gain - the one that puts that sample at the chosen level (a plain sample peak) - and written as 24 bits.
    The gain is after the mixer, so its compressors and limiters work exactly as they do when the takes are played. */
class SessionExportPanel : public juce::Component, private juce::Timer
{
public:
    explicit SessionExportPanel (AppContext& a) : app (a), progressBar (progressValue)
    {
        setOpaque (true);
        registerAudioFormats (formats);
        auto caption = [this] (juce::Label& l, const juce::String& t)
        {
            l.setText (t, juce::dontSendNotification); l.setFont (juce::FontOptions (12.5f, juce::Font::bold)); l.setColour (juce::Label::textColourId, theme::text);
            l.setJustificationType (juce::Justification::centredLeft); addAndMakeVisible (l);
        };
        intro.setText ("A copy of every take of a take window, for someone to audition. Each take that has music in it is written from a few seconds before its first musical "
                       "sound to a few seconds after its last, through the mixer you choose. Takes with no music in them are left out; DUDs with music are included. "
                       "Every take is turned up or down by the same amount, so the takes keep their balance.", juce::dontSendNotification);
        intro.setFont (juce::FontOptions (12.5f)); intro.setColour (juce::Label::textColourId, theme::dimText); intro.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (intro);
        caption (windowCap, "Take window"); caption (mixerCap, "Through mixer"); caption (outputCap, "Output"); caption (peakCap, "Loudest peak"); caption (peakUnit, "dBFS");
        caption (beforeCap, "Extra time before"); caption (afterCap, "and after"); caption (secUnit, "seconds");
        for (auto* b : { &windowBox, &mixerBox, &outputBox }) addAndMakeVisible (*b);
        windowBox.setTooltip ("The take window whose takes are exported");
        mixerBox.setTooltip ("The mixer every take is played through (it starts on the mixer of the edit this take window sends to)");
        outputBox.setTooltip ("The mixer's output that is written (an Ext bus)");
        windowBox.onChange = [this] { windowChosen(); lookAtChosen(); };
        mixerBox.onChange = [this] { fillOutputs(); refresh(); };
        outputBox.onChange = [this] { refresh(); };
        auto* st = app.props.getUserSettings();
        auto number = [this, st] (juce::TextEditor& e, const char* key, double fallback, const juce::String& tip)
        {
            e.setText (trimmed (st != nullptr ? st->getDoubleValue (key, fallback) : fallback), false); e.setJustification (juce::Justification::centred); e.setSelectAllWhenFocused (true);
            e.setTooltip (tip); e.onFocusLost = [this] { numbersChanged(); }; e.onReturnKey = [this] { numbersChanged(); grabKeyboardFocus(); };
            addAndMakeVisible (e);
        };
        number (peakEdit, "sessionPeakDb", -1.0, "The loudest sample of all the takes together ends up at this level (a plain sample peak). Every take gets the same gain.");
        number (beforeEdit, "sessionBefore", 5.0, "Seconds kept before the first musical sound of each take (for the breath in)");
        number (afterEdit, "sessionAfter", 5.0, "Seconds kept after the last musical sound of each take (for the reverb)");
        overlayToggle.setTooltip ("On: fermata looks for the music in this window's takes (between takes, never while recording) and the take window greys the rest of each take. "
                                  "Drag an edge of the music there, or right-click a take, when it has it wrong.");
        overlayToggle.onClick = [this] { if (auto* w = window()) app.setFindMusic (w->id, overlayToggle.getToggleState()); refresh(); };
        addAndMakeVisible (overlayToggle);
        summary.setFont (juce::FontOptions (13.0f, juce::Font::bold)); summary.setColour (juce::Label::textColourId, theme::text); summary.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (summary);
        list.setMultiLine (true, false); list.setReadOnly (true); list.setScrollbarsShown (true); list.setCaretVisible (false);
        list.setColour (juce::TextEditor::backgroundColourId, theme::field); list.setColour (juce::TextEditor::textColourId, theme::text); list.setColour (juce::TextEditor::outlineColourId, theme::border);
        list.setFont (juce::FontOptions (12.5f));
        addAndMakeVisible (list);
        folderLine.setFont (juce::FontOptions (12.0f)); folderLine.setColour (juce::Label::textColourId, theme::dimText); folderLine.setMinimumHorizontalScale (0.7f);
        addAndMakeVisible (folderLine);
        status.setFont (juce::FontOptions (12.5f)); status.setColour (juce::Label::textColourId, theme::text); status.setMinimumHorizontalScale (0.7f);
        addAndMakeVisible (status);
        exportButton.setColour (juce::TextButton::buttonColourId, theme::accent);
        exportButton.onClick = [this] { startExport(); };
        cancelButton.onClick = [this] { cancelExport(); };
        showButton.onClick = [this] { if (lastFolder.isDirectory()) lastFolder.revealToUser(); };
        showButton.setTooltip ("Opens the folder the files were written to");
        for (auto* b : { &exportButton, &cancelButton, &showButton }) { b->setWantsKeyboardFocus (false); addAndMakeVisible (*b); }
        addChildComponent (progressBar);
        fillWindows (app.sessionExportWindow);
        startTimerHz (4);
    }
    ~SessionExportPanel() override
    {
        *alive = false;
        const bool was = busy();
        bounce.reset();                                           // (stops it and waits)
        if (finisher != nullptr) { finisher->stopThread (10000); finisher.reset(); }      // (stopped part-way it deletes what it wrote: all or nothing)
        if (was)                                                  // the window was closed during an export: nothing half-made is left in the project
        {
            work.deleteRecursively();
            if (dest.isDirectory() && dest.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0) dest.deleteFile();
            juce::Logger::writeToLog ("Full Session Export: the Exports window was closed while it was at work - stopped, nothing was written");
        }
    }

    /** The page is shown for this take window (the take window's Session button). */
    void showFor (const juce::Uuid& takeWindowId) { fillWindows (takeWindowId); lookAtChosen(); }
    /** The page has just been brought up (its tab was clicked): the takes of the window it is on are to be looked at. Not done when the Exports
        window is merely opened on another page - that would start the finder, and change the project, without anything having been asked. */
    void pageShown() { if (! busy()) fillWindows ({}); lookAtChosen(); }
    bool busy() const { return bounce != nullptr || finisher != nullptr; }

    void paint (juce::Graphics& g) override { g.fillAll (theme::window); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 12);
        intro.setBounds (r.removeFromTop (52));
        r.removeFromTop (6);
        auto row = [&r] (int h = 28) { auto x = r.removeFromTop (h); r.removeFromTop (6); return x; };
        {
            auto a = row();
            windowCap.setBounds (a.removeFromLeft (120)); windowBox.setBounds (a.removeFromLeft (juce::jmin (360, a.getWidth())).reduced (0, 2));
        }
        {
            auto a = row();
            mixerCap.setBounds (a.removeFromLeft (120)); mixerBox.setBounds (a.removeFromLeft (juce::jmin (360, a.getWidth())).reduced (0, 2)); a.removeFromLeft (16);
            outputCap.setBounds (a.removeFromLeft (56)); outputBox.setBounds (a.removeFromLeft (juce::jmin (240, a.getWidth())).reduced (0, 2));
        }
        {
            auto a = row();
            peakCap.setBounds (a.removeFromLeft (120)); peakEdit.setBounds (a.removeFromLeft (64).reduced (0, 2)); a.removeFromLeft (6); peakUnit.setBounds (a.removeFromLeft (46)); a.removeFromLeft (24);
            beforeCap.setBounds (a.removeFromLeft (124)); beforeEdit.setBounds (a.removeFromLeft (52).reduced (0, 2)); a.removeFromLeft (8);
            afterCap.setBounds (a.removeFromLeft (64)); afterEdit.setBounds (a.removeFromLeft (52).reduced (0, 2)); a.removeFromLeft (6); secUnit.setBounds (a.removeFromLeft (70));
        }
        overlayToggle.setBounds (row (24));
        summary.setBounds (row (38));
        auto foot = r.removeFromBottom (30);
        r.removeFromBottom (4);
        status.setBounds (r.removeFromBottom (20));
        folderLine.setBounds (r.removeFromBottom (20));
        r.removeFromBottom (4);
        list.setBounds (r);
        exportButton.setBounds (foot.removeFromLeft (200)); foot.removeFromLeft (8);
        cancelButton.setBounds (foot.removeFromLeft (90)); foot.removeFromLeft (8);
        showButton.setBounds (foot.removeFromRight (120)); foot.removeFromRight (10);
        progressBar.setBounds (foot.reduced (0, 5));
    }

private:
    static juce::String trimmed (double v) { auto s = juce::String (v, 2); if (s.containsChar ('.')) s = s.trimCharactersAtEnd ("0").trimCharactersAtEnd ("."); return s; }
    static juce::String lengthText (double seconds) { const int s = (int) std::llround (seconds); return juce::String (s / 60) + ":" + juce::String (s % 60).paddedLeft ('0', 2); }
    TakeWindowDef* window() const
    {
        const int i = windowBox.getSelectedId() - 1;
        return juce::isPositiveAndBelow (i, (int) windowIds.size()) ? app.project.findTakeWindow (windowIds[(size_t) i]) : nullptr;
    }
    MixerState* mixer() const
    {
        const int i = mixerBox.getSelectedId() - 1;
        if (! juce::isPositiveAndBelow (i, (int) mixerIds.size())) return nullptr;
        for (auto& m : app.project.mixers) if (m->id == mixerIds[(size_t) i]) return m.get();
        return nullptr;
    }
    juce::Uuid output() const { const int i = outputBox.getSelectedId() - 1; return juce::isPositiveAndBelow (i, (int) outputIds.size()) ? outputIds[(size_t) i] : juce::Uuid::null(); }
    double peakDb() const { return juce::jlimit (-60.0, 0.0, peakEdit.getText().replaceCharacter (',', '.').getDoubleValue()); }
    double before() const { return juce::jlimit (0.0, 60.0, beforeEdit.getText().replaceCharacter (',', '.').getDoubleValue()); }
    double after() const { return juce::jlimit (0.0, 60.0, afterEdit.getText().replaceCharacter (',', '.').getDoubleValue()); }
    void numbersChanged()
    {
        peakEdit.setText (trimmed (peakDb()), false); beforeEdit.setText (trimmed (before()), false); afterEdit.setText (trimmed (after()), false);
        if (auto* st = app.props.getUserSettings()) { st->setValue ("sessionPeakDb", peakDb()); st->setValue ("sessionBefore", before()); st->setValue ("sessionAfter", after()); }
        refresh();
    }

    void fillWindows (const juce::Uuid& want)
    {
        const auto keep = want.isNull() && window() != nullptr ? window()->id : want;
        windowIds.clear(); windowBox.clear (juce::dontSendNotification);
        int pick = 0;
        for (auto& w : app.project.takeWindows)
        {
            windowIds.push_back (w->id); windowBox.addItem (w->name + "   (" + juce::String ((int) w->groups.size()) + (w->groups.size() == 1 ? " take)" : " takes)"), (int) windowIds.size());
            if (w->id == keep) pick = (int) windowIds.size();
        }
        if (pick == 0 && ! windowIds.empty()) pick = 1;
        windowBox.setSelectedId (pick, juce::dontSendNotification);
        shownWindows = windowNames();
        windowChosen();
    }
    /** Choosing a window here, or coming to this page, is asking for its takes to be looked at. (Not done when the lists are only filled again:
        the tick box can switch the finder off, and it stays off.) */
    void lookAtChosen()
    {
        auto* w = window();
        if (w != nullptr) app.musicFind.setFirst (w->id);              // (4.2.4: this window's takes before any other's)
        if (w != nullptr && ! w->findMusic) app.setFindMusic (w->id, true);
        refresh();
    }
    /** 4.2.4 (asked on 7 December 2026: "it just says 'not looked at yet'. Why?"): what the finder is doing about this window's takes, said plainly. */
    juce::String finderLine (const TakeWindowDef& w, const MusicFindService::Progress& pr, int waiting) const
    {
        const auto many = juce::String (waiting) + (waiting == 1 ? " take" : " takes");
        const int why = app.musicFind.waitingFor();
        if (why == 1) return "Waiting to look at " + many + ": Rec is on - nothing is looked at until it is off.";
        const auto here = pr.working ? " (the one in hand is " + juce::String (juce::roundToInt (pr.nowProgress * 100.0f)) + "% done)" : juce::String();
        if (why == 2) return "Waiting to look at " + many + here + ": fermata is playing - it carries on 5 s after playback stops.";
        if (why == 3) return "Waiting to look at " + many + here + ": fermata is recording - it carries on 5 s after it stops.";
        if (pr.working) return "Looking for the music: " + many + " to go (this one " + juce::String (juce::roundToInt (pr.nowProgress * 100.0f)) + "%) ...";
        const int ahead = app.musicFind.othersAhead (w.id);
        if (ahead > 0) return "Looking for the music: " + many + " to go, after " + juce::String (ahead) + (ahead == 1 ? " take" : " takes") + " of other take windows ...";
        return "Looking for the music: " + many + " to go ...";
    }
    juce::String windowNames() const { juce::String s; for (auto& w : app.project.takeWindows) s << w->id.toString() << w->name << (int) w->groups.size() << "|"; for (auto& m : app.project.mixers) s << m->id.toString() << m->name; return s; }
    void windowChosen()
    {
        auto* w = window();
        // the mixers: the one of the edit this window sends to first
        mixerIds.clear(); mixerBox.clear (juce::dontSendNotification);
        int pick = 0;
        auto* target = w != nullptr ? app.project.mixerOfEdit (w->targetEdit) : nullptr;
        for (auto& m : app.project.mixers)
        {
            juce::String name = m->name;
            if (auto* e = app.project.findEdit (m->editId); e != nullptr && name.trim().isEmpty()) name = "Edit mixer - " + e->name;
            mixerIds.push_back (m->id); mixerBox.addItem (name.isEmpty() ? juce::String ("Mixer ") + juce::String ((int) mixerIds.size()) : name, (int) mixerIds.size());
            if (m.get() == target) pick = (int) mixerIds.size();
        }
        if (pick == 0 && ! mixerIds.empty()) pick = 1;
        mixerBox.setSelectedId (pick, juce::dontSendNotification);
        fillOutputs();
        refresh();
    }
    void fillOutputs()
    {
        const auto keep = output();
        outputIds.clear(); outputBox.clear (juce::dontSendNotification);
        int pick = 0, firstMain = 0;
        auto* m = mixer();
        for (auto& b : app.project.buses)
        {
            if (! b.external) continue;
            outputIds.push_back (b.id); outputBox.addItem (b.name, (int) outputIds.size());
            if (b.id == keep) pick = (int) outputIds.size();
            if (firstMain == 0 && m != nullptr) if (auto* bs = m->busFor (b.id); bs != nullptr && bs->isMain.get()) firstMain = (int) outputIds.size();
        }
        if (pick == 0) pick = firstMain != 0 ? firstMain : (outputIds.empty() ? 0 : 1);
        outputBox.setSelectedId (pick, juce::dontSendNotification);
    }

    /** The summary, the list of what will be written, the folder, and whether Export can be pressed. */
    void refresh()
    {
        auto* w = window();
        const bool working = busy();
        for (juce::Component* c : std::initializer_list<juce::Component*> { &windowBox, &mixerBox, &outputBox, &peakEdit, &beforeEdit, &afterEdit, &overlayToggle }) c->setEnabled (! working);
        cancelButton.setEnabled (working); showButton.setEnabled (lastFolder.isDirectory());
        progressBar.setVisible (working);
        if (w == nullptr)
        {
            summary.setText ("This project has no take window yet.", juce::dontSendNotification); list.setText ({}, false); folderLine.setText ({}, juce::dontSendNotification);
            exportButton.setEnabled (false); overlayToggle.setToggleState (false, juce::dontSendNotification);
            return;
        }
        overlayToggle.setToggleState (w->findMusic, juce::dontSendNotification);
        const auto pr = app.musicFind.progress (*w);
        const auto pl = sessiontakes::plan (app.project, *w, before(), after());
        juce::String s;
        const int waiting = pr.left();
        if (pr.total == 0) s = "This take window has no takes yet.";
        else
        {
            s << juce::String (pr.total) << (pr.total == 1 ? " take: " : " takes: ") << juce::String ((int) pl.items.size()) << " with music (" << lengthText (pl.seconds) << " in all)";
            if (pl.noMusic > 0) s << ", " << juce::String (pl.noMusic) << " with none (left out)";
            if (pr.unreadable > 0) s << ", " << juce::String (pr.unreadable) << " that could not be read (left out)";
            if (pl.mixedRates) s << ". Some takes are at another sample rate than the first: they are left out";
            s << ".";
            if (waiting > 0)
                s << "\n" << (! w->findMusic ? juce::String ("The music finder is off for this window: tick the box above to look at the other ") + juce::String (waiting) + "."
                              : finderLine (*w, pr, waiting));
        }
        if (summary.getText() != s) summary.setText (s, juce::dontSendNotification);
        juce::String lines;
        const int digits = sessiontakes::digitsFor (app.project);
        std::vector<const TakeGroup*> takes; for (auto& g : w->groups) if (g.lengthSamples > 0) takes.push_back (&g);
        std::stable_sort (takes.begin(), takes.end(), [] (const TakeGroup* a, const TakeGroup* b) { return a->number < b->number; });
        size_t next = 0;
        for (auto* g : takes)
        {
            const auto num = "Take " + juce::String (g->number).paddedLeft ('0', digits);
            if (next < pl.items.size() && pl.items[next].takeId == g->id)
            {
                const auto& it = pl.items[next++];
                lines << it.file << "      " << lengthText ((double) (it.to - it.from) / g->sampleRate) << "  (music " << timefmt::minSecText ((double) g->musicIn / g->sampleRate) << " to "
                      << timefmt::minSecText ((double) g->musicOut / g->sampleRate) << " of " << lengthText (g->lengthSeconds()) << (g->musicByHand ? ", set by hand)" : ")") << "\n";
            }
            else lines << "      " << num << (g->musicState == 0 ? "  -  not looked at yet" : g->hasMusic() ? "  -  left out (another sample rate)" : g->musicByHand ? "  -  no music (set by hand): left out" : "  -  no music found: left out") << "\n";
        }
        if (lines != shownLines) { shownLines = lines; const auto top = list.getCaretPosition(); list.setText (lines, false); list.setCaretPosition (juce::jmin (top, lines.length())); }
        const bool saved = app.project.projectFile != juce::File();
        // (the folder: looked for on the disc every two seconds at most, not four times a second)
        const auto now = juce::Time::getMillisecondCounter();
        if (saved && (folderName != w->name || now - folderAt > 2000 || folderShown == juce::File())) { folderShown = sessiontakes::folderFor (app.project.projectFolder(), w->name); folderName = w->name; folderAt = now; }
        const auto folder = saved ? folderShown : juce::File();
        folderLine.setText (saved ? "Goes to: " + folder.getFullPathName() : juce::String ("Save the project first: the files go into the project's folder."), juce::dontSendNotification);
        const bool ready = saved && ! working && ! pl.items.empty() && (waiting == 0) && mixer() != nullptr && ! output().isNull() && ! app.engine.isRecording();
        exportButton.setEnabled (ready);
        // no Ext bus: said where it is seen, not only in the greyed button's tooltip
        static const char* const noBus = "This project has no Ext bus to take the sound from: add one in the Project Designer (and send the mixer to it).";
        if (! working && saved && output().isNull()) { status.setColour (juce::Label::textColourId, theme::warn); status.setText (noBus, juce::dontSendNotification); }
        else if (status.getText() == noBus) status.setText ({}, juce::dontSendNotification);
        exportButton.setButtonText (pl.items.empty() ? juce::String ("Export") : "Export " + juce::String ((int) pl.items.size()) + (pl.items.size() == 1 ? " take" : " takes"));
        exportButton.setTooltip (ready ? juce::String ("Writes the files") : ! saved ? juce::String ("Save the project first") : waiting > 0 ? juce::String ("Every take is looked at first: it will not be long")
                                 : output().isNull() ? juce::String ("The project has no Ext bus to take the sound from: add one in the Project Designer") : juce::String());
    }

    // ---------------------------------------------------------------------------------------------------------------- the export
    void startExport()
    {
        auto* w = window(); auto* m = mixer();
        if (w == nullptr || m == nullptr || busy()) return;
        numbersChanged();
        plan = sessiontakes::plan (app.project, *w, before(), after());
        if (plan.items.empty()) return;
        dest = sessiontakes::folderFor (app.project.projectFolder(), w->name);
        work = dest.getChildFile ("_rendering");
        if (! work.createDirectory()) { showError ("Full Session Export", "The folder could not be made:\n\n" + dest.getFullPathName()); return; }
        BounceSettings bs;
        bs.sampleRate = plan.rate; bs.mixerId = m->id; bs.sources = { output() };
        bs.addOutputName = false; bs.floatFiles = true; bs.normalise = false; bs.folder = work;
        bs.alignOwner = app.project.alignOwnerFor (false, w->id);
        int n = 0;
        for (auto& it : plan.items)
        {
            auto* g = w->findGroup (it.takeId);
            if (g == nullptr) continue;
            BounceItem bi; bi.name = "t" + juce::String (++n).paddedLeft ('0', 5); bi.start = it.from; bi.end = it.to; bi.segments = segmentsForTake (app.project, *g);
            if (bi.segments.empty()) { work.deleteRecursively(); showError ("Full Session Export", "Take " + juce::String (g->number) + " has no audio to play."); return; }
            bs.items.push_back (std::move (bi));
        }
        targetDb = peakDb();
        progressValue = 0.0; cancelled = false;
        status.setColour (juce::Label::textColourId, theme::text);
        status.setText ("Playing the takes through " + mixerBox.getText() + " ...", juce::dontSendNotification);
        juce::Logger::writeToLog ("Full Session Export: " + juce::String ((int) bs.items.size()) + " takes of \"" + w->name + "\" through " + mixerBox.getText() + " to " + dest.getFullPathName());
        juce::Component::SafePointer<SessionExportPanel> safe (this);
        bounce = std::make_unique<BounceJob> (app.project, bs, [safe] (BounceResult res) { if (safe != nullptr) safe->rendered (std::move (res)); });
        refresh();
    }
    void cancelExport()
    {
        cancelled = true;
        if (bounce != nullptr) bounce->cancel();
        if (finisher != nullptr) finisher->signalThreadShouldExit();
        status.setText ("Stopping ...", juce::dontSendNotification);
    }
    void failed (const juce::String& why)
    {
        work.deleteRecursively();
        if (dest.isDirectory() && dest.getNumberOfChildFiles (juce::File::findFilesAndDirectories) == 0) dest.deleteFile();
        status.setColour (juce::Label::textColourId, theme::warn);
        status.setText (why, juce::dontSendNotification);
        juce::Logger::writeToLog ("Full Session Export: " + why);
        refresh();
    }
    /** The first pass is done: every take is a float file in the working folder, and the loudest sample of them all is known. */
    void rendered (BounceResult res)
    {
        // (the job is let go of after this call returns: it is the one calling)
        juce::MessageManager::callAsync ([ok = alive, this] { if (*ok) { bounce.reset(); refresh(); } });
        if (res.cancelled || cancelled) { failed ("Stopped: nothing was written."); return; }
        if (res.error.isNotEmpty()) { failed ("The takes could not be played: " + res.error); return; }
        if (res.files.size() != (int) plan.items.size()) { failed ("The takes could not all be played (" + juce::String (res.files.size()) + " of " + juce::String ((int) plan.items.size()) + ")."); return; }
        const double gainDb = res.peakDb > -99.0f ? targetDb - (double) res.peakDb : 0.0;
        std::vector<std::pair<juce::File, juce::File>> jobs;
        for (int i = 0; i < res.files.size(); ++i) jobs.push_back ({ juce::File (res.files[i]), dest.getChildFile (plan.items[(size_t) i].file) });
        status.setText ("Setting the level (" + juce::String (gainDb >= 0.0 ? "+" : "") + juce::String (gainDb, 1) + " dB on every take) and writing the files ...", juce::dontSendNotification);
        renderNotes = res.notes;
        finisher = std::make_unique<Finisher> (*this, std::move (jobs), gainDb);
        finisher->startThread();
    }

    /** The second pass, on a thread of its own: every float file is given the one gain and written as a 24-bit .WAV under its name. */
    struct Finisher : juce::Thread
    {
        Finisher (SessionExportPanel& p, std::vector<std::pair<juce::File, juce::File>> j, double db) : juce::Thread ("Session export"), panel (p), ok (p.alive), jobs (std::move (j)), gainDb (db) {}
        void run() override
        {
            juce::String error;
            const float gain = juce::Decibels::decibelsToGain ((float) gainDb);
            float peak = 0.0f; int written = 0;
            juce::AudioFormatManager fm; registerAudioFormats (fm);
            for (size_t i = 0; i < jobs.size() && error.isEmpty(); ++i)
            {
                if (threadShouldExit()) break;
                std::unique_ptr<juce::AudioFormatReader> in (fm.createReaderFor (jobs[i].first));
                if (in == nullptr) { error = "A rendered take could not be read back."; break; }
                const auto& out = jobs[i].second;
                out.deleteFile();
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::OutputStream> stream (out.createOutputStream().release());
                if (stream == nullptr) { error = "Cannot write " + out.getFullPathName(); break; }
                const int ch = (int) in->numChannels;                      // (the layout as the Bouncer wrote it: 5.1 keeps its mask, other surround formats are plain channels)
                const auto layout = in->getChannelLayout();
                auto w = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (in->sampleRate).withNumChannels (ch).withBitsPerSample (24)
                                                          .withChannelLayout (ch == 2 ? juce::AudioChannelSet::stereo() : layout.size() == ch ? layout : juce::AudioChannelSet::discreteChannels (ch)));
                if (w == nullptr) { error = "Cannot write " + out.getFullPathName(); break; }
                DitherOut dout (*w, true, 0x6A09E667u + (juce::uint32) i * 7919u);
                juce::AudioBuffer<float> buf ((int) in->numChannels, 16384);
                const auto frames = in->lengthInSamples;
                for (juce::int64 pos = 0; pos < frames && error.isEmpty(); pos += 16384)
                {
                    if (threadShouldExit()) break;
                    const int n = (int) juce::jmin ((juce::int64) 16384, frames - pos);
                    in->read (&buf, 0, n, pos, true, true);
                    buf.applyGain (0, n, gain);
                    peak = juce::jmax (peak, buf.getMagnitude (0, n));
                    if (! dout.write (buf, 0, n)) error = "Could not write " + out.getFileName() + ": the drive did not take it (is it full?)";
                    progress = (float) (((double) i + (double) (pos + n) / (double) juce::jmax ((juce::int64) 1, frames)) / (double) jobs.size());
                }
                w.reset(); in.reset();
                if (threadShouldExit()) { out.deleteFile(); break; }
                if (error.isEmpty()) error = audioops::checkWrittenLength (&fm, out, frames);
                if (error.isEmpty()) { jobs[i].first.deleteFile(); ++written; } else out.deleteFile();
            }
            const bool stopped = threadShouldExit();
            if (stopped || error.isNotEmpty()) for (auto& j : jobs) j.second.deleteFile();       // (all or nothing: a set with takes missing is worse than none)
            juce::MessageManager::callAsync ([okFlag = ok, p = &panel, error, stopped, written, peak]
            {
                if (*okFlag) p->finished (error, stopped, written, peak);
            });
        }
        SessionExportPanel& panel; std::shared_ptr<std::atomic<bool>> ok;
        std::vector<std::pair<juce::File, juce::File>> jobs; double gainDb; std::atomic<float> progress { 0.0f };
    };
    void finished (const juce::String& error, bool stopped, int written, float peak)
    {
        if (finisher != nullptr) { finisher->stopThread (2000); finisher.reset(); }
        if (stopped) { failed ("Stopped: nothing was written."); return; }
        if (error.isNotEmpty()) { failed (error); return; }
        work.deleteRecursively();
        lastFolder = dest;
        progressValue = 1.0;
        status.setColour (juce::Label::textColourId, theme::text);
        status.setText (juce::String (written) + (written == 1 ? " file written. " : " files written. ") + "The loudest peak of them all is " + juce::String (juce::Decibels::gainToDecibels (peak, -120.0f), 1) + " dBFS."
                        + (renderNotes.isEmpty() ? juce::String() : "  (" + renderNotes.joinIntoString ("; ") + ")"), juce::dontSendNotification);
        juce::Logger::writeToLog ("Full Session Export: " + juce::String (written) + " files written to " + dest.getFullPathName() + ", loudest peak " + juce::String (juce::Decibels::gainToDecibels (peak, -120.0f), 2) + " dBFS");
        app.setNotice ("Full Session Export: " + juce::String (written) + (written == 1 ? " file" : " files") + " in " + dest.getFullPathName());
        refresh();
    }

    void timerCallback() override
    {
        if (! isShowing() && ! busy()) return;                    // (another page of the Exports window is up: nothing to keep fresh)
        if (windowNames() != shownWindows && ! busy()) { fillWindows ({}); return; }       // (a take window made, renamed or deleted; a take recorded)
        if (bounce != nullptr) progressValue = 0.85 * (double) bounce->getProgress();
        else if (finisher != nullptr) progressValue = 0.85 + 0.15 * (double) finisher->progress.load();
        if (! peakEdit.hasKeyboardFocus (true) && ! beforeEdit.hasKeyboardFocus (true) && ! afterEdit.hasKeyboardFocus (true)) refresh();
    }

    AppContext& app;
    juce::AudioFormatManager formats;
    juce::Label intro, windowCap, mixerCap, outputCap, peakCap, peakUnit, beforeCap, afterCap, secUnit, summary, folderLine, status;
    juce::ComboBox windowBox, mixerBox, outputBox;
    juce::TextEditor peakEdit, beforeEdit, afterEdit, list;
    juce::ToggleButton overlayToggle { "Find the music in this take window's takes, and grey the rest of each take there" };
    juce::TextButton exportButton { "Export" }, cancelButton { "Cancel" }, showButton { "Show the folder" };
    double progressValue = 0.0;
    juce::ProgressBar progressBar;
    std::vector<juce::Uuid> windowIds, mixerIds, outputIds;
    juce::String shownWindows, shownLines;
    sessiontakes::Plan plan;
    juce::File dest, work, lastFolder, folderShown;
    juce::String folderName; juce::uint32 folderAt = 0;
    double targetDb = -1.0; bool cancelled = false;
    juce::StringArray renderNotes;
    std::unique_ptr<BounceJob> bounce;
    std::unique_ptr<Finisher> finisher;
    std::shared_ptr<std::atomic<bool>> alive = std::make_shared<std::atomic<bool>> (true);
};
} // namespace td
