#pragma once
#include "CpuCoresPanel.h"

namespace td
{
/** The CPU cores monitor (Project > CPU cores monitor; 4.11.0). Asked for on 31 December 2026: "I can't actually see what's going on with the
    CPU cores while the program's working - perhaps there [is] a way to pop out a transparent (as small as is still useful) window that shows
    the state of the CPU cores and which of the three roles is being used and a way to switch them" - and: "Would it not be good to be able
    to press 1? That's the REALLY key one, to force it into record CPU profile".

    A small window with no frame that floats over everything, a little see-through:
      - Auto, 1 REC, 2 PLAY, 3 EDIT: the role the program is in is lit. Auto lets the program choose (as it does from the start); 1, 2 or 3
        HOLDS that role until Auto is pressed again (AppContext::setHeldRole; never kept to the next run). Recording is never taken away:
        a take that records or an armed track is the recording role whatever is held.
      - a bar for every processor: how busy it is now; the audio's in the accent colour, with a line under them.
      - the audio engine's load and the highest of the last ten seconds; the late blocks, the driver's late calls and the blocks that came
        near in the last minute; what Fermata's own background work is doing.
    It works beside the fix tools' dialogs (Noise mode, ReTouch ...), which hold every other window of the program still: the dialogs let
    its mouse through ("worksBesideDialogs": FittedDialog), and a click on it does not take the keyboard from them (Space still plays).
    Dragged anywhere by its ground; a right-click: how see-through, the CPU cores window, close. Its place is remembered. */
class CpuCoresMonitor : public juce::TopLevelWindow, private juce::Timer
{
public:
    CpuCoresMonitor (AppContext& a, std::function<void()> whenClosed) : juce::TopLevelWindow ("CPU cores monitor", false), app (a), closed (std::move (whenClosed))
    {
        setOpaque (true);
        setDropShadowEnabled (false);
        getProperties().set ("worksBesideDialogs", true);
        setWantsKeyboardFocus (false); setMouseClickGrabsKeyboardFocus (false);
        const char* names[4] = { "Auto", "1 REC", "2 PLAY", "3 EDIT" };
        const char* tips[4] = { "The program chooses the role itself, from what it is doing: recording, playing, editing",
                                "Hold the RECORDING role: the audio's cores kept, pictures and mends on their recording share - whether or not anything is armed",
                                "Hold the PLAYING role: the audio's cores kept even while nothing plays",
                                "Hold the EDITING role: every core to the pictures, mends and exports even while something plays. (A take that records or an armed track is still the recording role.)" };
        for (int i = 0; i < 4; ++i)
        {
            roleBtn[i].setButtonText (names[i]); roleBtn[i].setTooltip (tips[i]);
            roleBtn[i].setWantsKeyboardFocus (false); roleBtn[i].setMouseClickGrabsKeyboardFocus (false);
            roleBtn[i].onClick = [this, i] { app.setHeldRole (i == 0 ? kHoldNone : i == 1 ? (int) CoreRole::recording : i == 2 ? (int) CoreRole::playing : (int) CoreRole::working); refresh(); };
            addAndMakeVisible (roleBtn[i]);
        }
        openBtn.setButtonText ("..."); openBtn.setTooltip ("The CPU cores window: which cores are the audio's, and what each role keeps");
        closeBtn.setButtonText ("x"); closeBtn.setTooltip ("Close the monitor (Project > CPU cores monitor brings it back)");
        for (auto* b : { &openBtn, &closeBtn }) { b->setWantsKeyboardFocus (false); b->setMouseClickGrabsKeyboardFocus (false); addAndMakeVisible (b); }
        openBtn.onClick = [this] { if (app.showCpuCores) app.showCpuCores(); };
        closeBtn.onClick = [this] { close(); };
        auto& p = *app.props.getUserSettings();
        opacity = juce::jlimit (40, 100, p.getIntValue ("cpuMonitorAlpha", 85));
        setSize (kW, kH);
        const auto area = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea;
        juce::Point<int> at (p.getIntValue ("cpuMonitorX", area.getRight() - kW - 24), p.getIntValue ("cpuMonitorY", area.getY() + 70));
        bool onScreen = false;                                                   // (a remembered place on a screen that is not there any more is not used)
        for (auto& d : juce::Desktop::getInstance().getDisplays().displays) onScreen = onScreen || d.userArea.intersects (juce::Rectangle<int> (at.x, at.y, kW, kH).reduced (30, 20));
        if (! onScreen) at = { area.getRight() - kW - 24, area.getY() + 70 };
        setTopLeftPosition (at);
        addToDesktop();
        setVisible (true);
        inFront();
        p.setValue ("cpuMonitorOpen", true);
        refresh();
        startTimer (250);
    }
    ~CpuCoresMonitor() override { stopTimer(); }

    int getDesktopWindowStyleFlags() const override { return juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowIgnoresKeyPresses; }
    /** Shown again where it is (it was hidden, or lies under something). */
    void bringBack() { setVisible (true); inFront(); }

    void paint (juce::Graphics& g) override
    {
        const auto all = getLocalBounds();
        g.fillAll (theme::window);
        g.setColour (held() ? theme::warn : theme::border); g.drawRect (all, 1);
        // ---- the processors
        const auto& cores = cpuCoresForUi();
        int n = 0; for (auto& c : cores) n += (int) c.logical.size();
        auto bars = barsArea();
        if (n > 0)
        {
            const int coreGap = 4, gap = 1;
            const int bw = juce::jlimit (2, 9, (bars.getWidth() - coreGap * ((int) cores.size() - 1) - gap * n) / n);
            int x = bars.getX();
            for (size_t ci = 0; ci < cores.size(); ++ci)
            {
                const bool audio = std::find (audioCores.begin(), audioCores.end(), cores[ci].number) != audioCores.end();
                const int x0 = x;
                for (int l : cores[ci].logical)
                {
                    const double v = l >= 0 && (size_t) l < busy.size() ? juce::jlimit (0.0, 100.0, busy[(size_t) l]) : 0.0;
                    const juce::Rectangle<int> well (x, bars.getY(), bw, bars.getHeight() - 4);
                    g.setColour (theme::wellDark); g.fillRect (well);
                    const int h = juce::roundToInt ((double) well.getHeight() * v / 100.0);
                    g.setColour (audio ? theme::accent : (v > 85.0 ? theme::warn : theme::dimText));
                    g.fillRect (well.withTop (well.getBottom() - h));
                    x += bw + gap;
                }
                if (audio) { g.setColour (theme::accent); g.fillRect (x0, bars.getBottom() - 2, x - gap - x0, 2); }      // (the audio's cores: a line under them)
                x += coreGap;
            }
        }
        else
        {
            g.setColour (theme::dimText); g.setFont (juce::FontOptions (11.5f));
            g.drawText ("This PC's cores cannot be shown here.", bars, juce::Justification::centredLeft, false);
        }
        // ---- the figures
        g.setFont (juce::FontOptions (12.0f));
        g.setColour (warnLine ? theme::warn : theme::text);
        g.drawFittedText (line1, all.withTop (bars.getBottom() + 3).withHeight (15).reduced (6, 0), juce::Justification::centredLeft, 1, 0.8f);
        g.setColour (theme::dimText); g.setFont (juce::FontOptions (11.5f));
        g.drawFittedText (line2, all.withTop (bars.getBottom() + 19).withHeight (15).reduced (6, 0), juce::Justification::centredLeft, 1, 0.8f);
    }
    void paintOverChildren (juce::Graphics& g) override
    {
        if (! held()) return;                                                    // the held role's key: ringed (the lit one is the role the program is IN)
        const int i = app.heldRole == (int) CoreRole::recording ? 1 : app.heldRole == (int) CoreRole::playing ? 2 : 3;
        g.setColour (theme::warn); g.drawRoundedRectangle (roleBtn[i].getBounds().toFloat().expanded (1.0f), theme::kCorner, 2.0f);
    }
    void resized() override
    {
        auto top = getLocalBounds().reduced (5, 4).removeFromTop (22);
        closeBtn.setBounds (top.removeFromRight (22)); top.removeFromRight (3);
        openBtn.setBounds (top.removeFromRight (26)); top.removeFromRight (6);
        const int w[4] = { 50, 64, 68, 66 };
        for (int i = 0; i < 4; ++i) { roleBtn[i].setBounds (top.removeFromLeft (juce::jmin (w[i], top.getWidth()))); top.removeFromLeft (3); }
    }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { menu(); return; }
        dragger.startDraggingComponent (this, e);
    }
    void mouseDrag (const juce::MouseEvent& e) override { if (! e.mods.isPopupMenu()) dragger.dragComponent (this, e, nullptr); }
    void mouseUp (const juce::MouseEvent&) override
    {
        auto& p = *app.props.getUserSettings();
        p.setValue ("cpuMonitorX", getX()); p.setValue ("cpuMonitorY", getY());
    }

    static constexpr int kW = 392, kH = 104;

private:
    bool held() const { return app.heldRole != kHoldNone; }
    juce::Rectangle<int> barsArea() const { return getLocalBounds().reduced (6, 0).withTop (31).withHeight (32); }
    /** In front of everything and a little see-through. Not by Component::setAlwaysOnTop: the program's dialogs make themselves "always on
        top" as soon as any window of the program is (so that a pinned window cannot hide them) - with this monitor open that would lift
        every dialog over every other program. Its window alone is told. */
    void inFront()
    {
        if (auto* peer = getPeer()) peer->setAlwaysOnTop (true);
        setAlpha ((float) opacity / 100.0f);
    }
    void close()
    {
        app.props.getUserSettings()->setValue ("cpuMonitorOpen", false);
        setVisible (false);
        if (closed) closed();
    }
    void menu()
    {
        juce::PopupMenu m;
        for (int v : { 100, 85, 70, 55 }) m.addItem (v, v == 100 ? juce::String ("Solid") : juce::String (100 - v) + "% see-through", true, opacity == v);
        m.addSeparator();
        m.addItem (1, "The CPU cores window...");
        m.addItem (2, "Close the monitor");
        juce::Component::SafePointer<CpuCoresMonitor> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe] (int r)
        {
            if (safe == nullptr || r == 0) return;
            if (r == 1) { if (safe->app.showCpuCores) safe->app.showCpuCores(); }
            else if (r == 2) safe->close();
            else { safe->opacity = r; safe->app.props.getUserSettings()->setValue ("cpuMonitorAlpha", r); safe->inFront(); }
        });
    }
    void timerCallback() override
    {
        refresh();
        if (++ticks % 2 == 0)
        {
            busy = CoreReservation::get().processorBusy();
            if (cpuPreviewCores > 0) { busy.assign ((size_t) cpuPreviewCores * 2, 0.0); for (size_t i = 0; i < busy.size(); ++i) busy[i] = (double) ((i * 37 + 11) % 97); }
        }
        if (ticks % 8 == 0) if (auto* peer = getPeer()) peer->setAlwaysOnTop (true);      // (kept in front of a window that was made topmost after it)
        repaint();
    }
    void refresh()
    {
        auto& cr = CoreReservation::get();
        const auto role = cr.role();
        const int lit = role == CoreRole::recording ? 1 : role == CoreRole::playing ? 2 : 3;
        for (int i = 0; i < 4; ++i)
        {
            const bool on = i == 0 ? ! held() : i == lit;
            roleBtn[i].setColour (juce::TextButton::buttonColourId, on ? theme::accent : theme::button);
            roleBtn[i].setColour (juce::TextButton::textColourOffId, on ? theme::inkOn (theme::accent) : theme::text);
        }
        audioCores = cpuPreviewCores > 0 ? std::vector<int> { 9, 10, 11 } : cr.plannedAudioCores();
        const int late = app.lateLastMinute(), calls = app.lateCallsLastMinute(), slow = app.slowLastMinute();
        warnLine = late > 0 || calls > 0;
        line1 = app.engine.isRunning()
              ? "load " + juce::String (juce::roundToInt (app.lastLoad.average)) + "%  peak " + juce::String (juce::roundToInt (app.peakLastTenSeconds())) + "%   last minute: late "
                + juce::String (late) + ", late calls " + juce::String (calls) + ", near " + juce::String (slow)
              : juce::String ("The audio device is not running.");
        const int kept = cr.reservedLogicalProcessors(), busyT = workers::busyThreads();
        juce::String l2 = kept > 0 ? juce::String (kept) + " kept for the audio" : (cr.plannedLogicalProcessors() > 0 ? juce::String ("no core kept now") : juce::String ("CPU cores off"));
        if (held()) l2 << " (held)";
        l2 << "   work: ";
        if (busyT > 0)
        {
            const char* what = workers::busyWhat();
            juce::String w (what != nullptr ? what : "a fix tool");
            if (w.contains ("whole edit")) w = "the whole edit's picture";      // (short, for this little window)
            l2 << busyT << (busyT == 1 ? " thread, " : " threads, ") << w;
        }
        else l2 << "none (may use " << workers::threadsFor (1 << 20) << ")";
        line2 = l2;
        if (cpuPreviewCores > 0)      // (the off-screen check: the longest lines there can be)
        {
            line1 = "load 38%  peak 100%   last minute: late 12, late calls 120, near 60";
            line2 = "6 kept for the audio (held)   work: 17 threads, the whole edit's picture";
        }
    }

    AppContext& app;
    std::function<void()> closed;
    juce::TextButton roleBtn[4], openBtn, closeBtn;
    juce::ComponentDragger dragger;
    std::vector<double> busy;
    std::vector<int> audioCores;
    juce::String line1, line2;
    bool warnLine = false;
    int opacity = 85, ticks = 0;
};
} // namespace td
