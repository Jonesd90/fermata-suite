#pragma once
#include "AppContext.h"
#include "../core/CoreReservation.h"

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
    return s;
}

inline void saveCoreReservationSettings (juce::PropertiesFile& f, const CoreReservationSettings& s)
{
    f.setValue ("cpuReserveOn", s.enabled);
    f.setValue ("cpuReserveOthers", s.keepOthersOff);
    f.setValue ("cpuReserveCores", s.reservedText());
    f.setValue ("cpuReserveWhen", s.when);
    f.saveIfNeeded();
}

/** "CPU cores": choose which cores are kept for the audio engine (see CoreReservation.h for what that does and does not do). */
class CpuCoresPanel : public juce::Component
{
public:
    explicit CpuCoresPanel (AppContext& a) : app (a)
    {
        auto& cr = CoreReservation::get();
        intro.setText ("Keeps one or two CPU cores just for Fermata's audio, so other programs can't interrupt a take.\n"
                       "Press 'Find the quietest cores' with your audio interface connected. On laptops and newer Intel CPUs, Fermata keeps at most half "
                       "the fast cores, so the rest of the PC stays quick.", juce::dontSendNotification);
        intro.setFont (juce::FontOptions (13.5f)); intro.setColour (juce::Label::textColourId, theme::text); intro.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (intro);

        const auto cur = loadCoreReservationSettings (*app.props.getUserSettings());
        enableBox.setButtonText ("Keep CPU cores for Fermata's audio");
        enableBox.setToggleState (cur.enabled, juce::dontSendNotification);
        othersBox.setButtonText ("Also ask other programs to stay off these cores (like Process Lasso)");
        othersBox.setToggleState (cur.keepOthersOff, juce::dontSendNotification);
        othersBox.setTooltip ("Every few seconds Fermata gives the programs that have no core choice of their own (only those, and only ones it is allowed to change) the other cores to run on. "
                              "They are set free again when you untick this or close Fermata - and, if Fermata crashed or was ended from the Task Manager, the next time Fermata starts. "
                              "Best left off on a laptop: its few fast cores are needed by everything else.");
        for (auto* b : { static_cast<juce::Button*> (&enableBox), static_cast<juce::Button*> (&othersBox) }) { b->onClick = [this] { commit(); }; addAndMakeVisible (b); }
        // 4.2.18: when the cores are kept (CoreReservationSettings::when)
        whenLabel.setText ("Keep them", juce::dontSendNotification);
        whenLabel.setFont (juce::FontOptions (13.5f)); whenLabel.setColour (juce::Label::textColourId, theme::text);
        whenBox.addItem ("only while a track is armed (or Pre is on, or a take records)", 1 + CoreReservationSettings::kArmed);
        whenBox.addItem ("only while Rec mode is on (or Pre is on, or a take records)", 1 + CoreReservationSettings::kRecMode);
        whenBox.addItem ("all the time", 1 + CoreReservationSettings::kAlways);
        whenBox.setSelectedId (1 + cur.when, juce::dontSendNotification);
        whenBox.setTooltip ("While the cores are kept, nothing else in Fermata may use them - so ReTouch, the ReHarmoniSer, bounces and exports have only the other cores. "
                            "Kept only while a track is armed (or only in Rec mode), the cores are the audio engine's whenever something can be recorded, and the rest of the time "
                            "the whole PC works on a fix. The switch is made as you arm the first track (or switch Rec on) - before a take, never during one - and a take that is "
                            "recording keeps its cores whatever is disarmed. Pre (the seconds kept ahead of a take) holds them as well, for as long as it is on. "
                            "Tracks stay armed when a project is saved, and Pre is remembered: Arm None, and Pre off, when you edit.");
        whenBox.onChange = [this] { commit(); };
        addAndMakeVisible (whenLabel); addAndMakeVisible (whenBox);

        for (auto& c : cr.cores())
        {
            auto* t = coreButtons.add (new juce::ToggleButton ("Core " + juce::String (c.number)));
            t->setToggleState (std::find (cur.reserved.begin(), cur.reserved.end(), c.number) != cur.reserved.end(), juce::dontSendNotification);
            t->onClick = [this] { commit(); };
            t->setTooltip ("Core " + juce::String (c.number) + (c.logical.size() > 1 ? " (hyper-threads " : " (thread ") + threadsText (c) + ")"
                           + (cr.cores().size() > 0 && c.efficiency < maxEfficiency() ? ". A small, slower core of this CPU: better left to Windows." : juce::String()));
            addAndMakeVisible (t);
            auto* l = loadLabels.add (new juce::Label());
            l->setFont (juce::FontOptions (11.0f)); l->setColour (juce::Label::textColourId, theme::dimText);
            addAndMakeVisible (l);
        }
        measureButton.setButtonText ("Find the quietest cores (3 s)");
        measureButton.setTooltip ("Measures, for three seconds, how much of each core's time Windows spends on driver interrupts and DPCs, then ticks the quietest cores. Do it with the audio interface connected and the PC otherwise idle.");
        measureButton.onClick = [this] { measure(); };
        closeButton.setButtonText ("Close");
        closeButton.onClick = [this] { if (auto* dw = findParentComponentOfClass<juce::DialogWindow>()) dw->exitModalState (0); };
        addAndMakeVisible (measureButton); addAndMakeVisible (closeButton);
        status.setFont (juce::FontOptions (12.5f)); status.setJustificationType (juce::Justification::topLeft);
        addAndMakeVisible (status);
        refreshStatus();
        setSize (620, kIntroHeight + 40 + rowsNeeded() * 46 + 150 + 56 + 34);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (12);
        intro.setBounds (r.removeFromTop (kIntroHeight));
        enableBox.setBounds (r.removeFromTop (28));
        r.removeFromTop (4);
        const int perRow = 8, w = r.getWidth() / perRow;
        for (int i = 0; i < coreButtons.size(); ++i)
        {
            const int row = i / perRow, col = i % perRow;
            juce::Rectangle<int> cell (r.getX() + col * w, r.getY() + row * 46, w, 46);
            coreButtons[i]->setBounds (cell.removeFromTop (26));
            loadLabels[i]->setBounds (cell.reduced (24, 0).withTrimmedLeft (-2));
        }
        r.removeFromTop (rowsNeeded() * 46 + 4);
        othersBox.setBounds (r.removeFromTop (28));
        r.removeFromTop (6);
        { auto w2 = r.removeFromTop (26); whenLabel.setBounds (w2.removeFromLeft (84)); whenBox.setBounds (w2.removeFromLeft (440)); }
        r.removeFromTop (8);
        auto bottom = r.removeFromBottom (grid::rowH);
        closeButton.setBounds (bottom.removeFromRight (grid::btnW));
        measureButton.setBounds (bottom.removeFromLeft (grid::btnW + 80));
        status.setBounds (r);
    }

private:
    int maxEfficiency() const { int m = 0; for (auto& c : CoreReservation::get().cores()) m = std::max (m, c.efficiency); return m; }
    static constexpr int kIntroHeight = 64;           // (3.13.1: the short text)
    int rowsNeeded() const { return std::max (1, ((int) coreButtons.size() + 7) / 8); }
    static juce::String threadsText (const CpuCore& c) { juce::StringArray a; for (int l : c.logical) a.add (juce::String (l)); return a.joinIntoString (", "); }

    CoreReservationSettings fromControls() const
    {
        CoreReservationSettings s;
        s.enabled = enableBox.getToggleState();
        s.keepOthersOff = othersBox.getToggleState();
        s.when = juce::jlimit (0, 2, whenBox.getSelectedId() - 1);
        for (int i = 0; i < coreButtons.size(); ++i) if (coreButtons[i]->getToggleState()) s.reserved.push_back (CoreReservation::get().cores()[(size_t) i].number);
        return s;
    }

    void commit()
    {
        const auto s = fromControls();
        saveCoreReservationSettings (*app.props.getUserSettings(), s);
        CoreReservation::get().configure (s);
        app.updateCoreHold();                                                  // (4.2.18: whether they are needed at this moment, for the choice just made)
        refreshStatus();
    }

    void refreshStatus()
    {
        auto& cr = CoreReservation::get();
        status.setText (cr.statusText(), juce::dontSendNotification);
        status.setColour (juce::Label::textColourId, cr.active() || cr.standingBy() ? theme::text : theme::dimText);
        const bool ok = cr.supported();
        enableBox.setEnabled (ok); othersBox.setEnabled (ok); measureButton.setEnabled (ok); whenBox.setEnabled (ok);
        for (auto* c : coreButtons) c->setEnabled (ok);
    }

    void measure()
    {
        measureButton.setEnabled (false);
        status.setText ("Measuring for three seconds ...", juce::dontSendNotification);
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
        measureButton.setEnabled (CoreReservation::get().supported());
        auto& cores = CoreReservation::get().cores();
        if (load.empty()) { status.setText ("Windows would not report the interrupt load of the cores here. Tick the cores by hand (the higher-numbered ones are usually the quieter).", juce::dontSendNotification); return; }
        for (int i = 0; i < coreButtons.size() && i < loadLabels.size(); ++i)
        {
            double worst = 0.0;
            for (int l : cores[(size_t) i].logical) if (l >= 0 && (size_t) l < load.size()) worst = std::max (worst, load[(size_t) l]);
            loadLabels[i]->setText (juce::String (worst, 2) + " %", juce::dontSendNotification);
        }
        const auto pick = pickQuietCores (cores, load, suggestedReserveCount ((int) cores.size()));
        for (int i = 0; i < coreButtons.size(); ++i)
            coreButtons[i]->setToggleState (std::find (pick.begin(), pick.end(), cores[(size_t) i].number) != pick.end(), juce::dontSendNotification);
        enableBox.setToggleState (true, juce::dontSendNotification);
        commit();
    }

    AppContext& app;
    juce::Label intro, status;
    juce::ToggleButton enableBox, othersBox;
    juce::Label whenLabel; juce::ComboBox whenBox;
    juce::OwnedArray<juce::ToggleButton> coreButtons;
    juce::OwnedArray<juce::Label> loadLabels;
    juce::TextButton measureButton, closeButton;
};

inline void showCpuCoresPanel (AppContext& app)
{
    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = "CPU cores for the audio";
    o.content.setOwned (new CpuCoresPanel (app));
    o.dialogBackgroundColour = theme::window;
    o.escapeKeyTriggersCloseButton = true; o.useNativeTitleBar = true; o.resizable = false;
    td::fit::launchAsync (o);
}
} // namespace td
