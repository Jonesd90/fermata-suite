#pragma once
#include "AppContext.h"
#include "../core/CoreReservation.h"
#include "../core/Workers.h"

namespace td
{
/** The reserved cores are a property of this PC, not of a project: they are kept in the program's own settings file. */
inline CoreReservationSettings loadCoreReservationSettings (juce::PropertiesFile& f)
{
    CoreReservationSettings s;
    s.enabled = f.getBoolValue ("cpuReserveOn", false);
    s.keepOthersOff = f.getBoolValue ("cpuReserveOthers", false);
    s.setReservedText (f.getValue ("cpuReserveCores", {}));
    // 4.2.18: when they are kept. Not chosen yet (every PC until now): only while a track is armed - asked for on 15 December 2026 ("when any track
    // is armed makes more sense"), so that the fix tools have the whole PC while editing. "All the time" is one choice away in the CPU cores box.
    s.when = juce::jlimit (0, 2, f.getIntValue ("cpuReserveWhen", CoreReservationSettings::kArmed));
    // 4.10.0, the roles: kept while something plays too (unless unticked), and how much of the other cores Fermata's own background work has
    s.whilePlaying = f.getBoolValue ("cpuReservePlaying", true);
    s.workPlaying = juce::jlimit (CoreReservationSettings::kWorkLeast, 100, f.getIntValue ("cpuWorkPlaying", 100));
    s.workRecording = juce::jlimit (CoreReservationSettings::kWorkLeast, 100, f.getIntValue ("cpuWorkRecording", 50));
    return s;
}

inline void saveCoreReservationSettings (juce::PropertiesFile& f, const CoreReservationSettings& s)
{
    f.setValue ("cpuReserveOn", s.enabled);
    f.setValue ("cpuReserveOthers", s.keepOthersOff);
    f.setValue ("cpuReserveCores", s.reservedText());
    f.setValue ("cpuReserveWhen", s.when);
    f.setValue ("cpuReservePlaying", s.whilePlaying);
    f.setValue ("cpuWorkPlaying", s.workPlaying);
    f.setValue ("cpuWorkRecording", s.workRecording);
    f.saveIfNeeded();
}

/** For tools/fit-check only (a PC where the cores cannot be kept shows no cores): this many made-up cores of two processors each, so that
    the CPU cores window and the monitor can be looked at as they are on a real PC. 0: the real ones. */
inline int cpuPreviewCores = 0;
/** The PC's cores - or, for the off-screen check, made-up ones (cpuPreviewCores). */
inline const std::vector<CpuCore>& cpuCoresForUi()
{
    if (cpuPreviewCores <= 0) return CoreReservation::get().cores();
    static std::vector<CpuCore> made;
    if ((int) made.size() != cpuPreviewCores)
    {
        made.clear();
        for (int i = 0; i < cpuPreviewCores; ++i) { CpuCore c; c.number = i; c.logical = { 2 * i, 2 * i + 1 }; made.push_back (c); }
    }
    return made;
}

/** "CPU cores" (Project menu; 4.10.0: a window of its own - it was a small box behind a key of Audio settings; 4.11.0: a window like the
    program's others, which does not hold them still - it was a dialog, and could not be watched while anything else was used). Asked for on 30 December 2026:
    "put the 'CPU cores' button into its own menu item in Project and have a few different options ... design the hierarchy for the role being
    used ... in its own CPU Cores window showing what's going on and some basic functionality to adjust settings".

    The top half shows what is going on, four times a second: the role the program is in (recording, playing, editing - CoreRole) and what that
    gives the audio and the rest; the audio engine's load and its late blocks; Fermata's own background work at this moment; and every core,
    with how busy each of its processors is. The bottom half is the settings: which cores are the audio's, and what each role keeps. */
class CpuCoresPanel : public juce::Component, private juce::Timer
{
public:
    explicit CpuCoresPanel (AppContext& a) : app (a)
    {
        const auto cur = loadCoreReservationSettings (*app.props.getUserSettings());
        auto text = [this] (juce::Label& l, float size, juce::Colour c, bool bold = false)
        {
            l.setFont (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain)); l.setColour (juce::Label::textColourId, c);
            l.setJustificationType (juce::Justification::topLeft); l.setMinimumHorizontalScale (1.0f);
            addAndMakeVisible (l);
        };
        // ---- what is going on
        text (nowHead, 12.0f, theme::dimText, true); nowHead.setText ("WHAT IS GOING ON", juce::dontSendNotification);
        text (nowRole, 17.0f, theme::text, true);
        text (nowCores, 13.5f, theme::text);
        text (nowAudio, 13.5f, theme::text);
        text (nowWork, 13.5f, theme::text);
        text (nowLate, 12.0f, theme::dimText);

        // ---- the cores
        text (coresHead, 12.0f, theme::dimText, true); coresHead.setText ("THE CORES  (ticked: the audio's; the bars: how busy each processor is now)", juce::dontSendNotification);
        for (auto& c : coreList())
        {
            auto* cell = cells.add (new Cell());
            cell->tick.setButtonText ("Core " + juce::String (c.number));
            cell->tick.setToggleState (std::find (cur.reserved.begin(), cur.reserved.end(), c.number) != cur.reserved.end(), juce::dontSendNotification);
            cell->tick.onClick = [this] { commit(); };
            cell->tick.setTooltip ("Core " + juce::String (c.number) + (c.logical.size() > 1 ? " (hyper-threads " : " (thread ") + threadsText (c) + ")"
                                   + (c.efficiency < maxEfficiency() ? ". A small, slower core of this CPU: better left to Windows." : juce::String()));
            cell->processors = (int) c.logical.size();
            addAndMakeVisible (cell);
        }
        enableBox.setButtonText ("Keep CPU cores for Fermata's audio");
        enableBox.setToggleState (cur.enabled, juce::dontSendNotification);
        enableBox.setTooltip ("The ticked cores are for the audio engine alone - the driver's audio thread and the mixer's helper threads - in the roles below. "
                              "Everything else in Fermata keeps off them while they are kept.");
        othersBox.setButtonText ("Ask other programs to stay off these cores, all the time (like Process Lasso)");
        othersBox.setToggleState (cur.keepOthersOff, juce::dontSendNotification);
        othersBox.setTooltip ("Every few seconds Fermata gives the programs that have no core choice of their own (only those, and only ones it is allowed to change) the other cores to run on - "
                              "whether or not Fermata itself is using the audio's cores at that moment. They are set free again when you untick this or close Fermata - and, if Fermata crashed "
                              "or was ended from the Task Manager, the next time Fermata starts. Best left off on a laptop: its few fast cores are needed by everything else.");
        measureButton.setButtonText ("Find the quietest cores (3 s)");
        measureButton.setTooltip ("Measures, for three seconds, how much of each core's time Windows spends on driver interrupts and DPCs, then ticks the quietest cores and switches this on. "
                                  "Do it with the audio interface connected and the PC otherwise idle.");
        measureButton.onClick = [this] { measure(); };
        for (auto* b : { static_cast<juce::Button*> (&enableBox), static_cast<juce::Button*> (&othersBox) }) { b->onClick = [this] { commit(); }; addAndMakeVisible (b); }
        addAndMakeVisible (measureButton);

        // ---- the roles
        text (rolesHead, 12.0f, theme::dimText, true); rolesHead.setText ("THE ROLES  (the one the program is in now is lit)", juce::dontSendNotification);
        for (int r = 0; r < 3; ++r) { text (roleName[r], 14.5f, theme::text, true); text (roleNote[r], 12.0f, theme::dimText); text (workLabel[r], 13.0f, theme::text); }
        roleName[0].setText ("1  RECORDING", juce::dontSendNotification);
        roleName[1].setText ("2  PLAYING", juce::dontSendNotification);
        roleName[2].setText ("3  EDITING", juce::dontSendNotification);
        roleNote[0].setText ("First the capture and the monitor mix, on their own cores; then the disk writer; then the windows. Pictures, mends and exports have what the box "
                             "on the right says of the other cores. Take matching waits while Rec is on.", juce::dontSendNotification);
        roleNote[1].setText ("First the mix, on its own cores, so that it does not drop out; then the playback's reader and the windows. Everything else is for the pictures, "
                             "mends and exports - Noise mode's pages, the picture of the whole edit, ReTouch.", juce::dontSendNotification);
        roleNote[2].setText ("Nothing plays and nothing is armed, so nothing has a deadline: every processor but one works on the pictures, mends and exports.", juce::dontSendNotification);

        whenLabel.setText ("The audio's cores are kept from the moment", juce::dontSendNotification);
        text (whenLabel, 13.0f, theme::text);
        whenBox.addItem ("a track is armed", CoreReservationSettings::kArmed);
        whenBox.addItem ("Rec mode is on", CoreReservationSettings::kRecMode);
        const int by = cur.when == CoreReservationSettings::kAlways ? juce::jlimit (1, 2, app.props.getUserSettings()->getIntValue ("cpuReserveRecBy", CoreReservationSettings::kArmed)) : cur.when;
        whenBox.setSelectedId (by, juce::dontSendNotification);
        whenBox.setTooltip ("What makes it the recording role. Pre (the seconds kept ahead of a take) does too, for as long as it is on, and a take that records always does - "
                            "whatever is disarmed while it runs. Tracks stay armed when a project is saved: Arm None, and Pre off, when you edit.");
        whenBox.onChange = [this] { commit(); };
        addAndMakeVisible (whenBox);
        playBox.setButtonText ("The audio's cores are kept while anything plays (and 3 s after)");
        playBox.setToggleState (cur.whilePlaying, juce::dontSendNotification);
        playBox.setTooltip ("An edit, a take, Noise mode, the Exports window: while it plays the mixer has its own cores and nothing else of Fermata's runs on them. "
                            "Unticked, a playback shares every core with the pictures and the fix tools - as it was before 4.10.0.");
        alwaysBox.setButtonText ("Keep the audio's cores here as well (all the time)");
        alwaysBox.setToggleState (cur.when == CoreReservationSettings::kAlways, juce::dontSendNotification);
        alwaysBox.setTooltip ("Ticked, the cores are never given back: the pictures, mends and exports have only the other cores even when nothing plays. "
                              "Unticked (the usual), they have the whole PC while you edit.");
        for (auto* b : { &playBox, &alwaysBox }) { b->onClick = [this] { commit(); }; addAndMakeVisible (b); }
        for (int r = 0; r < 2; ++r)
        {
            workLabel[r].setText ("Pictures, mends, exports:", juce::dontSendNotification);
            workBox[r].addItem ("all the other cores", 100);
            workBox[r].addItem ("three quarters of them", 75);
            workBox[r].addItem ("half of them", 50);
            workBox[r].addItem ("a quarter of them", 25);
            workBox[r].setTooltip ("How much of the processors that are not the audio's Fermata's own background work may use in this role. Less: slower pictures and mends, "
                                   "and less of the PC's memory and heat shared with the audio. If the log still shows late blocks while a picture is made, take this down a step.");
            workBox[r].onChange = [this] { commit(); };
            addAndMakeVisible (workBox[r]);
        }
        workBox[0].setSelectedId (nearestShare (cur.workRecording), juce::dontSendNotification);
        workBox[1].setSelectedId (nearestShare (cur.workPlaying), juce::dontSendNotification);
        workLabel[2].setText ("Pictures, mends, exports: every processor but one.", juce::dontSendNotification);

        closeButton.setButtonText ("Close");
        closeButton.onClick = [this]
        {
            if (auto* dw = findParentComponentOfClass<juce::DialogWindow>()) dw->exitModalState (0);           // (a dialog, where the program gave it no window of its own)
            else if (auto* w = findParentComponentOfClass<juce::DocumentWindow>()) w->closeButtonPressed();
        };
        addAndMakeVisible (closeButton);
        monitorButton.setButtonText ("The monitor");
        monitorButton.setTooltip ("A small window that floats over everything - also over Noise mode and the other fix tools: the role, every processor, the late blocks, "
                                  "and keys to hold a role by hand (Project > CPU cores monitor)");
        monitorButton.onClick = [this] { if (app.showCpuMonitor) app.showCpuMonitor(); };
        addAndMakeVisible (monitorButton);
        getProperties().set ("worksBesideDialogs", true);                       // (4.11.0: usable while a fix tool's dialog is open - FittedDialog)
        text (status, 12.5f, theme::dimText);
        refreshControls();
        refreshNow();
        setSize (1060, kNowH + 22 + rowsNeeded() * kCellH + 70 + 22 + 3 * kRoleH + 44 + grid::rowH + 24);
        startTimer (250);
    }

    void paint (juce::Graphics& g) override
    {
        // the role the program is in is lit; the others are plain rows
        const int lit = (int) shownRole;
        for (int r = 0; r < 3; ++r)
        {
            const int row = r == 0 ? (int) CoreRole::recording : r == 1 ? (int) CoreRole::playing : (int) CoreRole::working;
            g.setColour (row == lit ? theme::selected : theme::panel);
            g.fillRoundedRectangle (roleRect[r].toFloat(), 4.0f);
            g.setColour (row == lit ? theme::accent : theme::border);
            g.drawRoundedRectangle (roleRect[r].toFloat().reduced (0.5f), 4.0f, row == lit ? 1.5f : 1.0f);
        }
        g.setColour (theme::panel); g.fillRoundedRectangle (nowRect.toFloat(), 4.0f);
        g.setColour (theme::border); g.drawRoundedRectangle (nowRect.toFloat().reduced (0.5f), 4.0f, 1.0f);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        // ---- what is going on
        nowHead.setBounds (r.removeFromTop (18));
        nowRect = r.removeFromTop (kNowH - 18 - 8);
        {
            auto n = nowRect.reduced (10, 6);
            nowRole.setBounds (n.removeFromTop (24));
            nowCores.setBounds (n.removeFromTop (20));
            nowAudio.setBounds (n.removeFromTop (20));
            nowWork.setBounds (n.removeFromTop (20));
            nowLate.setBounds (n);
        }
        r.removeFromTop (8);
        // ---- the cores
        coresHead.setBounds (r.removeFromTop (18));
        r.removeFromTop (4);
        const int perRow = 8, w = r.getWidth() / perRow;
        for (int i = 0; i < cells.size(); ++i)
            cells[i]->setBounds (r.getX() + (i % perRow) * w, r.getY() + (i / perRow) * kCellH, w - 6, kCellH - 6);
        r.removeFromTop (rowsNeeded() * kCellH);
        {
            auto line = r.removeFromTop (30);
            enableBox.setBounds (line.removeFromLeft (300));
            measureButton.setBounds (line.removeFromRight (grid::btnW + 90).withSizeKeepingCentre (grid::btnW + 90, grid::btnH));
        }
        othersBox.setBounds (r.removeFromTop (28));
        r.removeFromTop (8);
        // ---- the roles
        rolesHead.setBounds (r.removeFromTop (18));
        r.removeFromTop (4);
        for (int k = 0; k < 3; ++k)
        {
            roleRect[k] = r.removeFromTop (kRoleH - 6);
            r.removeFromTop (6);
            auto in = roleRect[k].reduced (10, 5);
            auto top = in.removeFromTop (26);
            roleName[k].setBounds (top.removeFromLeft (150).withTrimmedTop (3));
            auto right = top.removeFromRight (366);
            if (k < 2) { workBox[k].setBounds (right.removeFromRight (190).withSizeKeepingCentre (190, grid::btnH)); workLabel[k].setBounds (right.withTrimmedTop (4)); }
            else workLabel[k].setBounds (right.withTrimmedTop (4));
            top.removeFromRight (10);
            if (k == 0) { whenLabel.setBounds (top.removeFromLeft (276).withTrimmedTop (4)); whenBox.setBounds (top.removeFromLeft (160).withSizeKeepingCentre (160, grid::btnH)); }
            else if (k == 1) playBox.setBounds (top);
            else alwaysBox.setBounds (top);
            roleNote[k].setBounds (in.withTrimmedLeft (150));
        }
        auto bottom = r.removeFromBottom (grid::rowH);
        closeButton.setBounds (bottom.removeFromRight (grid::btnW).withSizeKeepingCentre (grid::btnW, grid::btnH));
        bottom.removeFromRight (8);
        monitorButton.setBounds (bottom.removeFromRight (grid::btnW + 20).withSizeKeepingCentre (grid::btnW + 20, grid::btnH));
        status.setBounds (r);
    }

private:
    /** One core: its tick box, and under it a bar for each of its processors (how busy it is now) and a line of text (the interrupt load, once measured). */
    struct Cell : public juce::Component
    {
        Cell() { addAndMakeVisible (tick); }
        void resized() override { tick.setBounds (getLocalBounds().removeFromTop (24)); }
        void paint (juce::Graphics& g) override
        {
            auto r = getLocalBounds().withTrimmedTop (26).reduced (4, 0);
            auto bars = r.removeFromTop (16);
            const int n = juce::jmax (1, processors);
            const int bw = (bars.getWidth() - (n - 1) * 3) / n;
            for (int i = 0; i < n; ++i)
            {
                auto b = bars.removeFromLeft (bw); bars.removeFromLeft (3);
                g.setColour (theme::wellDark); g.fillRect (b);
                const double v = i < (int) busy.size() ? juce::jlimit (0.0, 100.0, busy[(size_t) i]) : 0.0;
                g.setColour (audio ? theme::accent : (v > 85.0 ? theme::warn : theme::button));
                g.fillRect (b.withWidth (juce::roundToInt ((double) b.getWidth() * v / 100.0)));
                g.setColour (audio ? theme::accent : theme::border); g.drawRect (b);
            }
            g.setColour (audio ? theme::text : theme::dimText); g.setFont (juce::FontOptions (11.0f));
            g.drawText (note.isNotEmpty() ? note : (audio ? juce::String ("the audio's") : juce::String()), r, juce::Justification::centredLeft, false);
        }
        juce::ToggleButton tick;
        int processors = 1; bool audio = false;
        std::vector<double> busy; juce::String note;
    };

    static constexpr int kNowH = 150, kCellH = 70, kRoleH = 72;
    int rowsNeeded() const { return std::max (1, (cells.size() + 7) / 8); }
    static juce::String threadsText (const CpuCore& c) { juce::StringArray a; for (int l : c.logical) a.add (juce::String (l)); return a.joinIntoString (", "); }
    static int nearestShare (int v) { return v >= 88 ? 100 : v >= 63 ? 75 : v >= 38 ? 50 : 25; }

    const std::vector<CpuCore>& coreList() const { return cpuCoresForUi(); }
    int maxEfficiency() const { int m = 0; for (auto& c : coreList()) m = std::max (m, c.efficiency); return m; }
    bool usable() const { return cpuPreviewCores > 0 || CoreReservation::get().supported(); }

    CoreReservationSettings fromControls() const
    {
        CoreReservationSettings s;
        s.enabled = enableBox.getToggleState();
        s.keepOthersOff = othersBox.getToggleState();
        s.when = alwaysBox.getToggleState() ? (int) CoreReservationSettings::kAlways : juce::jlimit (1, 2, whenBox.getSelectedId());
        s.whilePlaying = playBox.getToggleState();
        s.workRecording = juce::jlimit (CoreReservationSettings::kWorkLeast, 100, workBox[0].getSelectedId());
        s.workPlaying = juce::jlimit (CoreReservationSettings::kWorkLeast, 100, workBox[1].getSelectedId());
        for (int i = 0; i < cells.size(); ++i) if (cells[i]->tick.getToggleState()) s.reserved.push_back (coreList()[(size_t) i].number);
        return s;
    }

    void commit()
    {
        const auto s = fromControls();
        if (auto* st = app.props.getUserSettings()) st->setValue ("cpuReserveRecBy", juce::jlimit (1, 2, whenBox.getSelectedId()));      // (remembered while "all the time" hides it)
        saveCoreReservationSettings (*app.props.getUserSettings(), s);
        app.coresWhilePlaying = s.whilePlaying;
        CoreReservation::get().configure (s);
        app.updateCoreHold();                                                  // (4.2.18: whether they are needed at this moment, for the choice just made)
        juce::Logger::writeToLog ("CPU cores (changed in the CPU cores window): " + CoreReservation::get().statusText().replace ("\n", " ")
                                  + " Background work: " + juce::String (s.workPlaying) + "% of the other cores while it plays, " + juce::String (s.workRecording) + "% while recording.");
        refreshControls();
        refreshNow();
    }

    void refreshControls()
    {
        const bool ok = usable(), on = ok && enableBox.getToggleState(), always = alwaysBox.getToggleState();
        enableBox.setEnabled (ok); measureButton.setEnabled (ok && ! measuring);
        othersBox.setEnabled (on);
        for (auto* c : cells) c->tick.setEnabled (ok);
        whenBox.setEnabled (on && ! always); playBox.setEnabled (on && ! always); alwaysBox.setEnabled (on);
        workBox[0].setEnabled (on); workBox[1].setEnabled (on && (always || playBox.getToggleState()));
        const auto audioCores = cpuPreviewCores > 0 ? fromControls().reserved : CoreReservation::get().plannedAudioCores();
        for (int i = 0; i < cells.size(); ++i)
        {
            const bool a = on && std::find (audioCores.begin(), audioCores.end(), coreList()[(size_t) i].number) != audioCores.end();
            if (cells[i]->audio != a) { cells[i]->audio = a; cells[i]->repaint(); }
        }
    }

    static juce::String roleText (CoreRole r) { return r == CoreRole::recording ? "RECORDING" : r == CoreRole::playing ? "PLAYING" : "EDITING"; }
    static juce::String whyText (CoresWhy w)
    {
        return w == CoresWhy::recording ? "a take records" : w == CoresWhy::armed ? "a track is armed" : w == CoresWhy::recMode ? "Rec mode is on"
             : w == CoresWhy::pre ? "Pre is on" : w == CoresWhy::playing ? "something plays" : w == CoresWhy::always ? "they are kept all the time"
             : w == CoresWhy::held ? "a role is held in the monitor" : juce::String();
    }

    /** The top half, four times a second (the processors' bars every second time). */
    void refreshNow()
    {
        auto& cr = CoreReservation::get();
        const auto role = cr.role();
        if (role != shownRole) { shownRole = role; repaint(); }
        const bool engineOn = app.engine.isRunning();
        juce::String head = "Now: " + roleText (role);
        if (app.heldRole != kHoldNone && (int) role == app.heldRole) head << "  -  HELD in the monitor (Auto there lets the program choose again)";
        else if (role == CoreRole::recording)    head << (app.engine.isRecording() ? "  -  a take records" : cr.why() != CoresWhy::none && cr.why() != CoresWhy::always ? "  -  " + whyText (cr.why()) : juce::String ("  -  something is armed, or Pre is on"));
        else if (role == CoreRole::playing) head << (app.engine.isPlaying() ? "  -  something plays" : "  -  it has just stopped");
        else                                head << "  -  nothing plays, nothing is armed";
        nowRole.setText (head, juce::dontSendNotification);

        const int hw = juce::jmax (1, (int) std::thread::hardware_concurrency());
        const int kept = cr.reservedLogicalProcessors(), planned = cr.plannedLogicalProcessors();
        juce::String c;
        if (! usable())                    c = cr.statusText().upToFirstOccurrenceOf ("\n", false, false);
        else if (! enableBox.getToggleState()) c = "CPU cores are OFF: Windows shares every core between everything - the audio, the pictures, the other programs. \"Find the quietest cores\" switches them on.";
        else if (kept > 0)                 c = juce::String (kept) + " of this PC's " + juce::String (hw) + " processors are the audio's alone now (" + whyText (cr.why()) + "). The rest of Fermata is on the other " + juce::String (hw - kept) + ".";
        else if (planned > 0)              c = "No core is kept just now: all " + juce::String (hw) + " processors are everybody's. " + juce::String (planned) + " become the audio's alone as soon as something plays or records.";
        else                               c = cr.statusText().upToFirstOccurrenceOf ("\n", false, false);
        nowCores.setText (c, juce::dontSendNotification);

        juce::String a = "Audio:  ";
        if (! engineOn) a << "the audio device is not running.";
        else a << "load " << juce::String (app.lastLoad.average, 1) << " % (peak " << juce::String (app.lastLoad.peak, 1) << " %), " << app.engine.mixerThreads() << " mixer helpers.   Late blocks: "
               << app.lateLastMinute() << " in the last minute, " << app.lateSession << " since Fermata started.";
        nowAudio.setText (a, juce::dontSendNotification);
        nowAudio.setColour (juce::Label::textColourId, app.lateLastMinute() > 0 ? theme::warn : theme::text);

        const int may = workers::threadsFor (1 << 20), busyT = workers::busyThreads();
        juce::String w = "Pictures, mends, exports:  may use " + juce::String (may) + (may == 1 ? " thread" : " threads") + " now";
        if (const int share = cr.workSharePercent(); share < 100) w << " (" << share << " % of the other cores)";
        w << ".   Running now: ";
        if (busyT > 0) { const char* what = workers::busyWhat(); w << (what != nullptr ? what : "a fix tool's work") << ", on " << busyT << (busyT == 1 ? " thread." : " threads."); }
        else w << "nothing.";
        nowWork.setText (w, juce::dontSendNotification);
        nowLate.setText (app.lastLateLine.isNotEmpty() ? "The latest late block:  " + app.lastLateLine.fromFirstOccurrenceOf ("Late block at ", false, false)
                                                       : juce::String ("No late block since Fermata started. (A late block took longer than it lasts: a click or a dropout is likely. Each one gets a line in the log.)"),
                         juce::dontSendNotification);
        if (++tickCount % 2 == 0) refreshBars();
    }

    void refreshBars()
    {
        std::vector<double> busy = CoreReservation::get().processorBusy();
        if (cpuPreviewCores > 0)                                                   // (the off-screen check: a made-up picture of a PC at work)
        {
            busy.assign ((size_t) cpuPreviewCores * 2, 0.0);
            for (size_t i = 0; i < busy.size(); ++i) busy[i] = (double) ((i * 37 + 11) % 97);
        }
        for (int i = 0; i < cells.size(); ++i)
        {
            auto& c = coreList()[(size_t) i];
            std::vector<double> mine;
            for (int l : c.logical) mine.push_back (l >= 0 && (size_t) l < busy.size() ? busy[(size_t) l] : 0.0);
            cells[i]->busy = std::move (mine);
            cells[i]->repaint();
        }
    }

    void timerCallback() override
    {
        refreshNow();
        const auto st = CoreReservation::get().statusText();
        juce::String t = measuring ? juce::String ("Measuring for three seconds ...") : measureNote;
        if (const auto warn = st.fromFirstOccurrenceOf ("\n", false, false); warn.isNotEmpty()) t << (t.isNotEmpty() ? "\n" : "") << warn;
        else if (enableBox.getToggleState() && st.startsWith ("Not in force")) t << (t.isNotEmpty() ? "\n" : "") << st;
        if (t != status.getText()) status.setText (t, juce::dontSendNotification);
    }

    void measure()
    {
        measuring = true; refreshControls();
        juce::Component::SafePointer<CpuCoresPanel> safe (this);
        juce::Thread::launch ([safe]
        {
            auto load = CoreReservation::get().measureInterruptLoad (3000);
            juce::MessageManager::callAsync ([safe, load]
            {
                if (safe != nullptr) safe->measured (load);
            });
        });
    }

    void measured (const std::vector<double>& load)
    {
        measuring = false;
        auto& cores = coreList();
        if (load.empty())
        {
            measureNote = "Windows would not report the interrupt load of the cores here. Tick the cores by hand (the higher-numbered ones are usually the quieter).";
            refreshControls(); return;
        }
        for (int i = 0; i < cells.size(); ++i)
        {
            double worst = 0.0;
            for (int l : cores[(size_t) i].logical) if (l >= 0 && (size_t) l < load.size()) worst = std::max (worst, load[(size_t) l]);
            cells[i]->note = "interrupts " + juce::String (worst, 2) + " %";
        }
        const auto pick = pickQuietCores (cores, load, suggestedReserveCount ((int) cores.size()));
        for (int i = 0; i < cells.size(); ++i)
            cells[i]->tick.setToggleState (std::find (pick.begin(), pick.end(), cores[(size_t) i].number) != pick.end(), juce::dontSendNotification);
        enableBox.setToggleState (true, juce::dontSendNotification);
        measureNote = "The quietest cores are ticked and kept for the audio.";
        commit();
    }

    AppContext& app;
    juce::Label nowHead, nowRole, nowCores, nowAudio, nowWork, nowLate, coresHead, rolesHead, status;
    juce::Label roleName[3], roleNote[3], workLabel[3], whenLabel;
    juce::ToggleButton enableBox, othersBox, playBox, alwaysBox;
    juce::ComboBox whenBox, workBox[2];
    juce::OwnedArray<Cell> cells;
    juce::TextButton measureButton, closeButton, monitorButton;
    juce::Rectangle<int> nowRect, roleRect[3];
    CoreRole shownRole = CoreRole::working;
    juce::String measureNote;
    bool measuring = false;
    int tickCount = 0;
};

inline void showCpuCoresPanel (AppContext& app)
{
    if (app.showCpuCores) { app.showCpuCores(); return; }                       // (4.11.0: a window of the program's own, where the program is there to give it one)
    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = "CPU cores";
    o.content.setOwned (new CpuCoresPanel (app));
    o.dialogBackgroundColour = theme::window;
    o.escapeKeyTriggersCloseButton = true; o.useNativeTitleBar = true; o.resizable = false;
    td::fit::launchAsync (o);
}
} // namespace td
