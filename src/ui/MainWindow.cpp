#include "MainWindow.h"
#include "PaintProfile.h"
#include "BusyWindow.h"
#include "../core/FileSync.h"
#include <set>
#include "WinOwner.h"
#include "FixTools.h"
#include "RxLink.h"
#include "PreampSetup.h"
#include "TakeSheetExport.h"
#include "ProjectRateDialog.h"
#include "ThemeSwitch.h"
#include "HelpMenu.h"
#include "RecPrePanel.h"
#include "TakeMatchPanel.h"
#include "TakeListWindow.h"
#include "CpuCoresPanel.h"

namespace td
{
/** One driver input, drawn as a strip of the desk: a coloured bar, a black display with your own second name and the driver's name, the gain knob with its value,
    the preamp keys (MIC / 48V / phase / low cut / PAD / Z HI / BOOST, with little pictures), a live meter, the monitor keys E / S / S-L / T and CR.
    The preamp controls belong to the physical input, so there is exactly one set no matter how many mixers or tracks use it. */
/** 3.70.0: the right-click menu of an input strip's headroom: reset it or every input's, and show the headroom or the peak (every strip; kept in
    the settings). */
inline void showPeakMenu (juce::Component* over, AppContext& app, int idx)
{
    juce::PopupMenu m;
    m.addItem (1, "Reset this input's peak");
    m.addItem (2, "Reset every input's peak  (RESET PEAKS)");
    m.addSeparator();
    m.addItem (3, "Show the headroom  (16.9 dB below 0 dBFS)", true, ! desk::PeakHold::showPeak());
    m.addItem (4, "Show the peak  (-16.9 dBFS)", true, desk::PeakHold::showPeak());
    auto* a = &app;
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (over).withMousePosition(), [a, idx] (int r)
    {
        if (r == 1) a->resetHeldPeaks (idx);
        else if (r == 2) a->resetHeldPeaks();
        else if (r == 3 || r == 4)
        {
            desk::PeakHold::showPeak() = r == 4;
            if (auto* st = a->props.getUserSettings()) { st->setValue ("inputPeakShown", r == 4 ? "peak" : "headroom"); a->props.saveIfNeeded(); }
        }
    });
}

class InputRow : public juce::Component
{
public:
    InputRow (AppContext& a, int index) : app (a), idx (index)
    {
        using desk::Ic;
        colour = desk::stripColour (idx);
        driver.setJustificationType (juce::Justification::centredLeft);
        driver.setFont (theme::figureFont (9.0f, juce::Font::plain));
        driver.setColour (juce::Label::textColourId, colour);
        driver.setMinimumHorizontalScale (0.6f);
        driver.setInterceptsMouseClicks (true, false);           // (so its tooltip - the device and the full driver name - shows)
        driver.setTooltip ("The name the audio driver gives this input (it cannot be changed)");
        alias.setFont (juce::FontOptions (12.5f, juce::Font::bold));
        alias.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        alias.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        alias.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
        alias.setColour (juce::TextEditor::textColourId, juce::Colours::white);
        alias.setIndents (0, 0); alias.setBorder (juce::BorderSize<int> (0));
        alias.setTextToShowWhenEmpty ("name", juce::Colours::white.withAlpha (0.35f));
        alias.setTooltip ("Your own name for this input (click to type it). It is shown next to the driver name everywhere.");
        auto commit = [this]
        {
            if (idx >= (int) app.project.inputs.size()) return;
            app.project.setInputName (idx, alias.getText());
        };
        alias.onReturnKey = [this, commit] { commit(); alias.giveAwayKeyboardFocus(); };       // Enter: done (the box no longer has the keyboard)
        alias.onEscapeKey = [this]
        {
            if (idx < (int) app.project.inputs.size()) alias.setText (app.project.inputs[(size_t) idx].name, juce::dontSendNotification);
            alias.giveAwayKeyboardFocus();
        };
        alias.onFocusLost = commit;
        alias.setPopupMenuEnabled (false);                       // (3.60.0: a right-click on the strip - its name too - opens the strip's menu)
        for (auto* c : std::initializer_list<juce::Component*> { &driver, &alias, &meter, &scale, &readout, &peakHold }) addAndMakeVisible (c);
        scale.fine = true;                                       // (3.60.0: more marks when the meter runs the strip's length - 3.70.0: on every strip)
        peakHold.onReset = [this] { app.resetHeldPeaks (idx); };
        peakHold.onMenu = [this] { showPeakMenu (this, app, idx); };
        linkTag.setFont (juce::FontOptions (9.0f, juce::Font::bold));
        linkTag.setJustificationType (juce::Justification::centred);
        linkTag.setColour (juce::Label::textColourId, juce::Colours::black);
        linkTag.setColour (juce::Label::backgroundColourId, juce::Colour (0xff35c8e8));
        linkTag.setBorderSize (juce::BorderSize<int> (0));
        addChildComponent (linkTag);
        addMouseListener (this, true);                           // (the strip's right-click menu, wherever on the strip - not on its keys or knob)

        gain.setRange (0.0, 66.0, 0.5);
        gain.setDoubleClickReturnValue (true, 20.0);
        gain.setRing (colour);
        gain.setTooltip ("Preamp gain: drag up or down (double-click for 20 dB; the mouse wheel never changes it)");
        gain.onValueChange = [this] { updateReadout(); push(); };
        addAndMakeVisible (gain);
        readout.setTooltip ("Preamp gain in dB. Double-click to type a value.");
        readout.onDouble = [this]
        {
            juce::Component::SafePointer<InputRow> safe (this);
            const double off = shownOffset();                                            // (the MT48's Pad moves the scale: the figure typed is on that scale)
            valueentry::ask (readout, "Gain in dB (" + juce::String (off, 0) + " to " + juce::String (66.0 + off, 0) + ")", juce::String (gain.getValue() + off, 1), [safe, off] (const juce::String& t)
            {
                double v = 0.0;
                if (safe != nullptr && valueentry::parseDb (t, off, off, 66.0 + off, v)) safe->gain.setValue (v - off, juce::sendNotificationSync);
            });
        };

        // the monitor mode applies to every track that is fed by this input (ARM lives in the Take window)
        static const char* tips[] = { "E - Editing: the live input is only heard while it is ARMed.",
                                      "S - Session: always heard, armed or not. While a take plays back it is muted and you hear the recording.",
                                      "S-L - Session Live: always heard, even while a take plays back.",
                                      "T - Talkback (conductor's microphone): always heard between takes, completely off while recording." };
        for (int m = 0; m < 4; ++m)
        {
            auto* b = monButtons.add (new desk::DeskKey (monitorLabel ((Monitor) m), Ic::None, 3.0f));
            b->setRadioGroupId (4700 + idx);
            b->setTooltip (tips[m]);
            b->setLed (m == 3 ? juce::Colour (0xffff8a2e) : juce::Colour (0xff35e07a));
            b->onClick = [this, m] { if (updating) return; for (auto* t : tracksOnInput()) t->setMonitor ((Monitor) m); app.project.markDirty(); };
            addAndMakeVisible (b);
        }

        crButton.setTooltip ("Talkback mic: this input is part of the control-room (talkback) microphone. Switch it on for as many inputs as you like: they are all heard together. Numpad + opens it to the TB (talkback) outputs: tap to latch, hold for as long as the key is held.");
        crButton.onClick = [this] { if (! updating) app.setCrMicInput (idx, crButton.getToggleState()); };
        addAndMakeVisible (crButton);
        mic = make ("MIC", Ic::Mic, "Mic / Line: lit = LINE input, off = MIC input", juce::Colour (0xffffb02e));
        v48 = make ("48V", Ic::Bolt, "Phantom power (+48 V)", juce::Colour (0xffff4a3d));
        pol = make (juce::String (juce::CharPointer_UTF8 ("\xc3\x98")), Ic::None, "Polarity invert", juce::Colour (0xffffb02e));
        lc  = make ("LC", Ic::Ramp, "Low cut filter", juce::Colour (0xffffb02e));
        pad = make ("PAD", Ic::Pillow, "Pad: the mic preamp's input attenuator", juce::Colour (0xffffb02e));
        zhi = make ("Z HI", Ic::None, "High input impedance (the device's Z in switch)", juce::Colour (0xffffb02e));
        boost = make ("BOOST", Ic::Rocket, "Boost: the mic preamp's extra-gain setting (Hapi: Mic / Boost). Sent to the device as its 'lift' switch.", juce::Colour (0xffffb02e));
        refreshFromModel();
        checkPreampShown();
    }

    bool aliasHasFocus() const { return alias.hasKeyboardFocus (false); }
    void focusAlias() { alias.grabKeyboardFocus(); alias.selectAll(); }
    void refreshFromModel()
    {
        using desk::Ic;
        if (idx >= (int) app.project.inputs.size()) return;
        auto& in = app.project.inputs[(size_t) idx];
        updating = true;
        const auto drv = app.project.inputTag (idx);   // "36-BHAP-12": ASIO number, device, channel in the device; else the driver's name
        if (driver.getText() != drv)
        {
            driver.setText (drv, juce::dontSendNotification);
            const auto dev = app.project.inputDeviceLabel (idx);
            driver.setTooltip ((dev.isNotEmpty() ? "Device " + dev + " (from the Preamps setup / ANEMAN's patching). " : juce::String()) + "The audio driver's own name for this input: " + in.driverName);
        }
        if (! alias.hasKeyboardFocus (false) && alias.getText() != in.name) { alias.setText (in.name, juce::dontSendNotification); alias.moveCaretToTop (false); }
        if (std::abs (gain.getValue() - in.preamp.gainDb) > 0.01 && ! gain.isMouseButtonDown()) gain.setValue (in.preamp.gainDb, juce::dontSendNotification);
        gain.setDoubleClickReturnValue (true, juce::jlimit (0.0, 66.0, 20.0 - (double) in.preamp.shownGainOffset()));      // (20 dB as the readout shows it: the MT48's Pad moves the scale)
        updateReadout();
        const bool lo = in.preamp.lineOnly;                                         // a fixed line input (Anubis jack 3/4): only gain, phase, low cut and Line / Instrument
        if (lo)                                                                     // the first key is the Line / Instrument switch: LINE (plain) or INSTR (lit)
        {
            mic->setToggleState (in.preamp.zHigh, juce::dontSendNotification);
            mic->setButtonText (in.preamp.zHigh ? "INSTR" : "LINE");
            mic->setIcon (Ic::Jack);
            mic->setEnabled (in.preamp.hasInstrument);
            mic->setTooltip ("Line / Instrument: lit = INSTRUMENT input, plain = LINE input");
        }
        else
        {
            mic->setToggleState (in.preamp.line, juce::dontSendNotification);
            mic->setButtonText (in.preamp.line ? "LINE" : "MIC");
            mic->setIcon (in.preamp.line ? Ic::Jack : Ic::Mic);
            mic->setEnabled (true);
            mic->setTooltip ("Mic / Line: lit = LINE input, off = MIC input");
        }
        const bool stepped = in.preamp.steppedPad;                                 // the MT48's mic inputs: a three-position Pad, no Boost / Z HI
        v48->setVisible (preampShown && ! lo);
        pad->setVisible (preampShown && ! lo && ! (stepped && in.preamp.line));    // (the MT48 offers no Pad in Line mode)
        boost->setVisible (preampShown && ! lo && ! stepped);
        zhi->setVisible (preampShown && ! lo && ! stepped);
        v48->setToggleState (in.preamp.phantom, juce::dontSendNotification);
        pol->setToggleState (in.preamp.polarity, juce::dontSendNotification);
        lcHzNow = in.preamp.lowCut ? (in.preamp.lowCutChoice ? in.preamp.lowCutHz : 80) : 0;
        lc->setToggleState (in.preamp.lowCut, juce::dontSendNotification);
        lc->setButtonText (in.preamp.lowCutChoice && in.preamp.lowCut ? juce::String (in.preamp.lowCutHz) + " Hz" : juce::String ("LC"));
        lc->setTooltip (in.preamp.lowCutChoice ? "Low cut: click to step OFF -> 40 Hz -> 60 Hz -> 80 Hz -> OFF" : "Low cut filter");
        boost->setToggleState (in.preamp.boost, juce::dontSendNotification);
        padStepNow = in.preamp.padStep();
        pad->setToggleState (stepped ? padStepNow > 0 : in.preamp.pad, juce::dontSendNotification);
        pad->setButtonText (stepped ? (padStepNow == 0 ? juce::String ("PAD") : padStepNow == 1 ? juce::String ("-12") : juce::String ("-24")) : juce::String ("PAD"));
        pad->setTooltip (stepped ? "Pad (MT48): click to step OFF (gain 12 to 78 dB) -> -12 dB (0 to 66 dB) -> -24 dB (-12 to 54 dB) -> OFF. It moves the gain's scale; the gain knob stays where it is."
                                 : "Pad: the mic preamp's input attenuator");
        zhi->setToggleState (in.preamp.zHigh, juce::dontSendNotification);
        crButton.setToggleState (app.project.isCrMic (idx), juce::dontSendNotification);
        {   // 3.60.0: a stereo-linked preamp - "ST L" / "ST R" in the display
            const int other = app.project.preampPartner (idx);
            const bool left = app.project.isPreampLeft (idx);
            const juce::String t = other < 0 ? juce::String() : juce::String (left ? "ST L" : "ST R");
            if (linkTag.getText() != t || linkTag.isVisible() != (other >= 0))
            {
                linkTag.setText (t, juce::dontSendNotification);
                linkTag.setTooltip (other < 0 ? juce::String()
                                              : "Stereo-linked preamp: input " + juce::String ((left ? idx : other) + 1) + " is the left channel, input " + juce::String ((left ? other : idx) + 1)
                                                + " the right. Their preamp controls (gain, 48V, pad, low cut ...) move together. Right-click the strip to unlink them.");
                linkTag.setVisible (other >= 0);
                resized();
            }
        }
        updating = false;
    }
    /** 3.60.0: the main window starts the pick of the right channel (the next click on another strip). */
    std::function<void (int)> onMakeLeft;
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! e.mods.isPopupMenu() || e.eventTime == lastMenuClick) return;      // (the strip listens to its own clicks too: once each)
        lastMenuClick = e.eventTime;
        if (dynamic_cast<juce::Button*> (e.eventComponent) != nullptr || e.eventComponent == &gain || e.eventComponent == &readout || e.eventComponent == &peakHold) return;   // (keys, the knob, the headroom: theirs)
        if (e.eventComponent == &alias) alias.giveAwayKeyboardFocus();
        showStripMenu();
    }
    void showStripMenu()
    {
        if (idx >= (int) app.project.inputs.size()) return;
        juce::PopupMenu m;
        m.addSectionHeader ("Input " + app.project.inputLabel (idx));
        const int other = app.project.preampPartner (idx);
        if (other < 0)
            m.addItem (1, hasPreamp() ? juce::String ("Make left channel of stereo input")
                                      : juce::String ("Make left channel of stereo input (no preamp controls on this input)"), hasPreamp(), false);
        else
        {
            const bool left = app.project.isPreampLeft (idx);
            const int l = left ? idx : other, r = left ? other : idx;
            m.addItem (2, "Unlink stereo input (" + juce::String (l + 1) + " left, " + juce::String (r + 1) + " right)");
        }
        juce::Component::SafePointer<InputRow> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [safe] (int res)
        {
            if (safe == nullptr) return;
            if (res == 1 && safe->onMakeLeft) safe->onMakeLeft (safe->idx);
            if (res == 2)
            {
                const int o = safe->app.project.preampPartner (safe->idx);
                safe->app.project.unlinkPreamps (safe->idx);
                safe->app.setNotice ("Inputs " + juce::String (safe->idx + 1) + " and " + juce::String (o + 1) + " are no longer stereo-linked: each preamp is set on its own again.");
            }
        });
    }

    void tick (const std::vector<float>& inPk)
    {
        checkPreampShown();
        meter.setLevel (juce::isPositiveAndBelow (idx, (int) inPk.size()) ? inPk[(size_t) idx] : 0.0f);
        peakHold.setPeak (app.heldPeak (idx));
        const auto fed = tracksOnInput();
        const bool any = ! fed.empty();
        updating = true;
        for (int m = 0; m < monButtons.size(); ++m)
        {
            monButtons[m]->setEnabled (any);
            const bool on = any && (int) fed.front()->monitor() == m;
            if (monButtons[m]->getToggleState() != on) monButtons[m]->setToggleState (on, juce::dontSendNotification);
        }
        updating = false;
    }

    /** The strip's measurements: full size (squeeze 0) down to the most compact (squeeze 1), for a screen without the height for the full strip
        (for example 1920 x 1080 at 150 %). In between, everything shrinks evenly. */
    struct Sizes { int top, disp, gainCap, knob, afterKnob, readout, gap1, key, keyGap, gap2, lower, monGap, gap3, talk, bottom; };
    static Sizes sizesFor (float t)
    {
        auto l = [t] (int full, int compact) { return juce::roundToInt ((float) full + ((float) compact - (float) full) * juce::jlimit (0.0f, 1.0f, t)); };
        return { l (12, 9), l (50, 40), l (16, 13), l (72, 48), l (2, 1), l (22, 18), l (10, 6), l (32, 26), l (3, 2), l (10, 6), l (105, 72), l (3, 2), l (8, 5), l (24, 20), l (10, 8) };
    }
    /** The height of a strip at a given squeeze. */
    static int heightFor (float t)
    {
        const auto z = sizesFor (t);
        return z.top + z.disp + z.gainCap + z.knob + z.afterKnob + z.readout + z.gap1 + 4 * z.key + 3 * z.keyGap + z.gap2 + z.lower + z.gap3 + z.talk + z.bottom;
    }
    void setSqueeze (float t) { if (std::abs (t - squeeze) > 0.001f) { squeeze = t; resized(); repaint(); } }

    void resized() override
    {
        // 3.70.0 (asked for on 26 November 2026): the meter runs the length of EVERY strip - from under the display down to the TALK key, its scale
        // beside it, on the left - with or without preamp controls (it was a short meter at the bottom of a preamp's strip). The strip is wider
        // for it (84 -> 112): the preamp controls keep their width in the column to the right. At the bottom of that column: the headroom held
        // since the last reset (PeakHold), then the four monitor keys two by two.
        constexpr int padX = 6, meterW = 10, scaleW = 19;
        const auto z = sizesFor (squeeze);
        auto r = getLocalBounds().reduced (padX, 0);
        r.removeFromTop (z.top);
        dispArea = r.removeFromTop (z.disp);
        alias.setBounds (dispArea.reduced (6, 0).removeFromTop (juce::roundToInt (z.disp * 0.6f)).withTrimmedTop (z.disp >= 46 ? 5 : 3));
        driver.setBounds (dispArea.reduced (3, 0).removeFromBottom (juce::jmin (18, z.disp / 3)));     // (the whole width of the display: a long name shrinks before it is cut)
        if (linkTag.isVisible())
        {   // 3.60.1 (asked for on 23 November 2026): ST L / ST R in the middle of the display, between your name (its line of text) and the driver's
            const int nameBottom = alias.getY() + juce::roundToInt (alias.getFont().getHeight()) + 1;
            const int driverTop = driver.getY() + (driver.getHeight() - 10) / 2;
            const int h = juce::jlimit (9, 12, driverTop - nameBottom);
            linkTag.setBounds (juce::Rectangle<int> (30, h).withCentre ({ dispArea.getCentreX(), (nameBottom + driverTop + 1) / 2 }));
        }
        const int keysH = 4 * z.key + 3 * z.keyGap;
        auto body = r.removeFromTop (z.gainCap + z.knob + z.afterKnob + z.readout + z.gap1 + keysH + z.gap2 + z.lower);
        {   // the meter and its scale, the strip's whole length
            auto col = body.removeFromLeft (meterW + scaleW).withTrimmedTop (z.gap1);
            meter.setBounds (col.removeFromLeft (meterW));
            scale.setBounds (col.withTrimmedLeft (1));
            body.removeFromLeft (3);
        }
        {   // the bottom of the column: the headroom, then the monitor keys (E S / S-L T)
            auto lower = body.removeFromBottom (z.lower);
            const int hh = juce::roundToInt ((float) z.lower * 0.28f);
            peakHold.setBounds (lower.removeFromTop (hh));
            lower.removeFromTop (z.monGap + 1);
            const int mh = (lower.getHeight() - z.monGap) / 2, mw = (lower.getWidth() - 3) / 2;
            for (int i = 0; i < monButtons.size(); ++i)
                monButtons[i]->setBounds (lower.getX() + (i % 2) * (mw + 3), lower.getY() + (i / 2) * (mh + z.monGap), i % 2 == 0 ? mw : lower.getWidth() - mw - 3, mh);
        }
        if (! preampShown) gainCapArea = {};                                           // (no GAIN over nothing)
        else
        {
            gainCapArea = body.removeFromTop (z.gainCap);                              // "GAIN" is drawn here
            gain.setBounds (body.removeFromTop (z.knob).withSizeKeepingCentre (juce::jmin (z.knob, body.getWidth()), juce::jmin (z.knob, body.getWidth())));
            body.removeFromTop (z.afterKnob);
            readout.setBounds (body.removeFromTop (z.readout));
            body.removeFromTop (z.gap1);
            // the preamp keys: two columns, BOOST across both
            auto keys = body.removeFromTop (keysH);
            const int w = (keys.getWidth() - 3) / 2;
            auto row = [&] (desk::DeskKey* a, desk::DeskKey* b)
            {
                auto line = keys.removeFromTop (z.key); keys.removeFromTop (z.keyGap);
                a->setBounds (line.removeFromLeft (w)); line.removeFromLeft (3); b->setBounds (line);
            };
            row (mic, v48); row (pol, lc); row (pad, zhi);
            boost->setBounds (keys.removeFromTop (z.key));
        }
        r.removeFromTop (z.gap3);
        crButton.setBounds (r.removeFromTop (z.talk));
    }

    void paint (juce::Graphics& g) override
    {
        const auto& p = desk::pal();
        auto b = getLocalBounds();
        juce::Graphics::ScopedSaveState rounded (g);                        // (3.73.0: the strip's corners rounded - its colour bars follow them)
        { juce::Path shape; shape.addRoundedRectangle (b.toFloat(), theme::kCorner); g.reduceClipRegion (shape); }
        g.setColour (p.strip); g.fillRect (b);
        g.setColour (p.stripEdge); theme::drawBox (g, b);
        g.setColour (colour); g.fillRect (0, 0, b.getWidth(), 4); g.fillRect (0, b.getHeight() - 4, b.getWidth(), 4);
        g.setColour (p.disp); theme::fillBox (g, dispArea);
        g.setColour (p.dispEdge); theme::drawBox (g, dispArea);
        if (! gainCapArea.isEmpty())
        {
            g.setColour (p.cream); g.setFont (juce::FontOptions (juce::jmin (10.5f, (float) gainCapArea.getHeight() * 0.75f), juce::Font::bold));
            g.drawText ("GAIN", gainCapArea.getX(), gainCapArea.getY() + 1, gainCapArea.getWidth(), gainCapArea.getHeight() - 2, juce::Justification::centred, false);
        }
    }

    static constexpr int kStripW = 112;                     // (3.70.0: 84 -> 112, for the meter the strip's whole length beside the controls)
    bool hasPreamp() const { return app.project.preampDriver != nullptr && app.project.preampDriver->controls (idx); }
private:
    /** The tracks that record from this input (any channel of the track). */
    std::vector<TrackDef*> tracksOnInput()
    {
        std::vector<TrackDef*> v;
        for (auto& t : app.project.tracks)
            for (int c = 0; c < t.channelCount(); ++c)
                if (t.inputOf (c) == idx) { v.push_back (&t); break; }
        return v;
    }
    desk::DeskKey* make (const juce::String& text, desk::Ic ic, const juce::String& tip, juce::Colour led)
    {
        auto* b = buttons.add (new desk::DeskKey (text, ic, 10.0f));
        b->setLed (led);
        b->setTooltip (tip);
        b->onClick = [this, b]
        {
            if (updating || idx >= (int) app.project.inputs.size()) return;
            const auto& cur = app.project.inputs[(size_t) idx].preamp;
            padStepNow = cur.padStep(); lcHzNow = cur.lowCut ? cur.lowCutHz : 0;                              // (from what the device says now, not what the key last showed)
            if (b == pad && cur.steppedPad) padStepNow = (padStepNow + 1) % 3;                               // OFF -> -12 -> -24 -> OFF
            if (b == lc && cur.lowCutChoice) lcHzNow = lcHzNow == 0 ? 40 : lcHzNow == 40 ? 60 : lcHzNow == 60 ? 80 : 0;   // OFF -> 40 -> 60 -> 80 -> OFF
            push();
            refreshFromModel();                                                                               // (the key shows its new position)
        };
        addAndMakeVisible (b);
        return b;
    }
    /** What is added to the gain for the figure shown: the MT48's Pad scale (0 for everything else). */
    double shownOffset() const { return idx < (int) app.project.inputs.size() ? (double) app.project.inputs[(size_t) idx].preamp.shownGainOffset() : 0.0; }
    void updateReadout() { readout.setValueText (juce::String (gain.getValue() + shownOffset(), 1)); }
    void push()
    {
        if (updating || idx >= (int) app.project.inputs.size()) return;
        PreampSettings s;
        const bool lo = app.project.inputs[(size_t) idx].preamp.lineOnly;
        s.gainDb = (float) gain.getValue(); s.line = lo ? true : mic->getToggleState(); s.phantom = v48->getToggleState();
        s.polarity = pol->getToggleState(); s.lowCut = lc->getToggleState(); s.boost = boost->getToggleState(); s.pad = pad->getToggleState(); s.zHigh = lo ? mic->getToggleState() : zhi->getToggleState();
        const auto& cur = app.project.inputs[(size_t) idx].preamp;
        s.lineOnly = cur.lineOnly; s.hasInstrument = cur.hasInstrument; s.lowCutChoice = cur.lowCutChoice; s.steppedPad = cur.steppedPad;
        s.lowCutHz = cur.lowCutHz;
        if (cur.lowCutChoice) { s.lowCut = lcHzNow != 0; if (lcHzNow != 0) s.lowCutHz = lcHzNow; }          // the LC key's position (OFF / 40 / 60 / 80)
        if (cur.steppedPad) { s.setPadStep (padStepNow); s.zHigh = false; }                                   // the Pad's position, as the two switches the MT48 wants
        app.project.setPreamp (idx, s);
    }

    void checkPreampShown()
    {
        const bool hw = hasPreamp(); if (hw == preampShown) return;
        preampShown = hw; gain.setVisible (hw); readout.setVisible (hw);
        for (auto* b : { mic, v48, pol, lc, pad, zhi, boost }) b->setVisible (hw);
        refreshFromModel(); resized();
    }

    AppContext& app; int idx; bool updating = false, preampShown = true;
    int padStepNow = 0, lcHzNow = 0;                        // the MT48's Pad position (0 OFF, 1 -12, 2 -24) and low cut (0 = off, else Hz), as the keys show them
    float squeeze = 0.0f;                                   // 0 = full size, 1 = the most compact (see sizesFor)
    juce::Rectangle<int> dispArea, gainCapArea;
    juce::Colour colour;
    juce::Label driver; juce::TextEditor alias; LevelMeter meter { true }; desk::DeskScale scale; desk::DeskEncoder gain; desk::DeskReadout readout;
    desk::PeakHold peakHold;                                 // 3.70.0: the headroom since the last reset
    juce::Label linkTag;                                     // 3.60.0: ST L / ST R on a stereo-linked preamp
    juce::Time lastMenuClick;
    juce::OwnedArray<desk::DeskKey> buttons, monButtons;
    desk::TalkKey crButton;
    desk::DeskKey *mic = nullptr, *v48 = nullptr, *pol = nullptr, *lc = nullptr, *boost = nullptr, *pad = nullptr, *zhi = nullptr;
};

/** One driver output, drawn as a wider desk strip: a coloured bar, a black display with your own second name, the driver's name, the TB (talkback) key with its
    megaphone, which mixer feeds it, and a live meter. */
class OutputRow : public juce::Component
{
public:
    OutputRow (AppContext& a, int index) : app (a), idx (index)
    {
        colour = desk::stripColour (idx + 3);
        driver.setFont (theme::figureFont (9.5f, juce::Font::plain));
        driver.setColour (juce::Label::textColourId, desk::pal().cream);
        driver.setMinimumHorizontalScale (0.7f);
        driver.setInterceptsMouseClicks (false, false);
        driver.setTooltip ("The name the audio driver gives this output (it cannot be changed)");
        alias.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        alias.setColour (juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
        alias.setColour (juce::TextEditor::outlineColourId, juce::Colours::transparentBlack);
        alias.setColour (juce::TextEditor::focusedOutlineColourId, juce::Colours::transparentBlack);
        alias.setColour (juce::TextEditor::textColourId, juce::Colours::white);
        alias.setIndents (0, 0); alias.setBorder (juce::BorderSize<int> (0));
        alias.setTextToShowWhenEmpty ("name", juce::Colours::white.withAlpha (0.35f));
        alias.setTooltip ("Your own name for this output (click to type it).");
        auto commit = [this]
        {
            if (idx >= (int) app.project.outputs.size()) return;
            if (app.project.outputs[(size_t) idx].name != alias.getText()) { app.project.outputs[(size_t) idx].name = alias.getText(); app.project.changed(); }
        };
        alias.onReturnKey = [this, commit] { commit(); alias.giveAwayKeyboardFocus(); };
        alias.onEscapeKey = [this]
        {
            if (idx < (int) app.project.outputs.size()) alias.setText (app.project.outputs[(size_t) idx].name, juce::dontSendNotification);
            alias.giveAwayKeyboardFocus();
        };
        alias.onFocusLost = commit;
        fedBy.setColour (juce::Label::textColourId, desk::pal().cyan.withMultipliedBrightness (0.85f));
        fedBy.setFont (juce::FontOptions (10.5f));
        fedBy.setBorderSize (juce::BorderSize<int> (0));
        fedBy.setMinimumHorizontalScale (0.8f);
        fedBy.setInterceptsMouseClicks (false, false);
        for (auto* c : std::initializer_list<juce::Component*> { &driver, &alias, &meter, &fedBy }) addAndMakeVisible (c);
        tbButton.setLed (juce::Colour (0xffff8a2e));
        tbButton.setTooltip ("TB: make this output and the next one a stereo talkback pair (to the studio). Any outputs, any number of pairs; on the last output it is mono. Only the talkback mic, recorded playback, and the click and pitch pipe (when their To talkback button is on) can ever reach it - never live microphones. Click again to turn the pair off.");
        tbButton.onClick = [this] { if (! updating) app.setTbPair (tbFirst(), ! isTbNow()); };
        addAndMakeVisible (tbButton);
        refreshFromModel();
    }
    bool aliasHasFocus() const { return alias.hasKeyboardFocus (false); }
    void focusAlias() { alias.grabKeyboardFocus(); alias.selectAll(); }
    void refreshFromModel()
    {
        if (idx >= (int) app.project.outputs.size()) return;
        auto& o = app.project.outputs[(size_t) idx];
        updating = true;
        const bool isTb = isTbNow(), asLeft = hasPair (idx);
        tbButton.setToggleState (isTb, juce::dontSendNotification);
        tbButton.setButtonText (isTb ? (asLeft ? "TB L" : "TB R") : "TB");
        tbButton.setEnabled (true);
        fedBy.setColour (juce::Label::textColourId, desk::pal().cyan.withMultipliedBrightness (0.85f));   // (follows the desk colour)
        updating = false;
        const auto drv = juce::String (idx + 1) + juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")) + o.driverName;
        if (driver.getText() != drv) driver.setText (drv, juce::dontSendNotification);
        if (! alias.hasKeyboardFocus (false) && alias.getText() != o.name) { alias.setText (o.name, juce::dontSendNotification); alias.moveCaretToTop (false); }
        const auto fed = app.project.outputFedBy (idx);
        const auto t = fed.isEmpty() ? juce::String() : juce::String (juce::CharPointer_UTF8 ("\xe2\x86\x90 ")) + fed;
        if (fedBy.getText() != t) fedBy.setText (t, juce::dontSendNotification);
    }
    void tick (const std::vector<float>& outPk) { meter.setLevel (juce::isPositiveAndBelow (idx, (int) outPk.size()) ? outPk[(size_t) idx] : 0.0f); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (8, 0);
        r.removeFromTop (9);
        auto disp = r.removeFromTop (36).reduced (7, 0);                // the display: your name, and under it which mixer feeds the output
        alias.setBounds (disp.removeFromTop (20).withTrimmedTop (4));
        fedBy.setBounds (disp.withTrimmedBottom (2));
        r.removeFromTop (4);
        {
            auto line = r.removeFromTop (24);
            tbButton.setBounds (line.removeFromRight (58));
            driver.setBounds (line);
        }
        r.removeFromTop (4);
        meter.setBounds (r.removeFromTop (6));
    }
    void paint (juce::Graphics& g) override
    {
        const auto& p = desk::pal();
        auto b = getLocalBounds();
        juce::Graphics::ScopedSaveState rounded (g);                        // (3.73.0: the strip's corners rounded - its colour bars follow them)
        { juce::Path shape; shape.addRoundedRectangle (b.toFloat(), theme::kCorner); g.reduceClipRegion (shape); }
        g.setColour (p.strip); g.fillRect (b);
        g.setColour (p.stripEdge); theme::drawBox (g, b);
        g.setColour (colour); g.fillRect (0, 0, b.getWidth(), 4);
        auto disp = juce::Rectangle<int> (8, 9, b.getWidth() - 16, 36);
        g.setColour (p.disp); theme::fillBox (g, disp);
        g.setColour (p.dispEdge); theme::drawBox (g, disp);
    }
    static constexpr int kStripW = 170, kStripH = 88;
private:
    bool hasPair (int first) const { auto& v = app.project.tbOutputs; return std::find (v.begin(), v.end(), first) != v.end(); }
    bool isTbNow() const { return hasPair (idx) || hasPair (idx - 1); }
    int tbFirst() const { return hasPair (idx) ? idx : hasPair (idx - 1) ? idx - 1 : idx; }       // the right-hand output of a pair switches that pair off
    AppContext& app; int idx; bool updating = false;
    juce::Colour colour;
    desk::DeskKey tbButton { "TB", desk::Ic::Mega, 10.0f };
    juce::Label driver, fedBy; juce::TextEditor alias; LevelMeter meter { false };
};

/** 3.60.0 (asked for on 23 November 2026): after "Make left channel of stereo input" on an input strip, the next click on another strip makes
    that input the right channel. This lies over the inputs until then: the left strip is marked L, the strip under the mouse R. Esc, a right-click
    or a click on the left strip itself cancels; a strip with no preamp controls is refused (the pick goes on). */
class StereoPickOverlay : public juce::Component
{
public:
    StereoPickOverlay (int leftInput, std::function<int (juce::Point<int>)> stripAtFn, std::function<juce::Rectangle<int> (int)> boundsOfFn,
                       std::function<void (int)> doneFn, std::function<void (const juce::MouseEvent&, const juce::MouseWheelDetails&)> wheelFn)
        : left (leftInput), stripAt (std::move (stripAtFn)), boundsOf (std::move (boundsOfFn)), done (std::move (doneFn)), wheel (std::move (wheelFn))
    {
        setWantsKeyboardFocus (true);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
    }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.38f));
        auto mark = [&] (int i, juce::Colour c, const juce::String& t)
        {
            const auto r = boundsOf (i);
            if (r.isEmpty()) return;
            g.setColour (c.withAlpha (0.16f)); theme::fillBox (g, r);
            g.setColour (c); theme::drawBox (g, r, 3.0f);
            auto tag = juce::Rectangle<int> (r.getCentreX() - 16, r.getCentreY() - 16, 32, 32);
            g.fillEllipse (tag.toFloat());
            g.setColour (juce::Colours::black); g.setFont (juce::FontOptions (18.0f, juce::Font::bold));
            g.drawText (t, tag, juce::Justification::centred, false);
        };
        mark (left, juce::Colour (0xff35c8e8), "L");
        if (hover >= 0 && hover != left) mark (hover, juce::Colour (0xffffc83d), "R");
        const juce::String text = "Click the input that becomes the RIGHT channel of input " + juce::String (left + 1) + "   (Esc: cancel)";
        const juce::Font f (juce::FontOptions (14.0f, juce::Font::bold));
        const int w = juce::GlyphArrangement::getStringWidthInt (f, text) + 28;
        auto banner = juce::Rectangle<int> ((getWidth() - w) / 2, 8, w, 28);
        g.setColour (juce::Colour (0xf0101418)); g.fillRoundedRectangle (banner.toFloat(), 6.0f);
        g.setColour (juce::Colour (0xffffc83d)); g.drawRoundedRectangle (banner.toFloat(), 6.0f, 1.5f);
        g.setColour (juce::Colours::white); g.setFont (f); g.drawText (text, banner, juce::Justification::centred, false);
    }
    void mouseMove (const juce::MouseEvent& e) override { const int h = stripAt (e.getPosition()); if (h != hover) { hover = h; repaint(); } }
    void mouseExit (const juce::MouseEvent&) override { if (hover >= 0) { hover = -1; repaint(); } }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { done (-1); return; }
        const int i = stripAt (e.getPosition());
        if (i == left) { done (-1); return; }
        if (i >= 0) done (i);
    }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { if (wheel) wheel (e, w); repaint(); }
    bool keyPressed (const juce::KeyPress& k) override { if (k == juce::KeyPress::escapeKey) { done (-1); return true; } return false; }
private:
    int left, hover = -1;
    std::function<int (juce::Point<int>)> stripAt;
    std::function<juce::Rectangle<int> (int)> boundsOf;
    std::function<void (int)> done;
    std::function<void (const juce::MouseEvent&, const juce::MouseWheelDetails&)> wheel;
};

/** Shown when Fermata starts: nothing can be done until the project's folder is chosen (or an existing project opened). */
class StartPanel : public juce::Component
{
public:
    std::function<void()> onNew, onOpen, onLast, onQuit;
    StartPanel (const juce::File& last)
    {
        newBtn.setButtonText ("New project...");
        openBtn.setButtonText ("Open an existing project...");
        quitBtn.setButtonText ("Quit");
        for (auto* c : std::initializer_list<juce::Component*> { &newBtn, &openBtn, &quitBtn }) addAndMakeVisible (c);
        if (last != juce::File())
        {
            lastBtn.setButtonText ("Open the last project:  " + last.getFileNameWithoutExtension());
            addAndMakeVisible (lastBtn); hasLast = true;
        }
        newBtn.onClick = [this] { if (onNew) onNew(); };
        openBtn.onClick = [this] { if (onOpen) onOpen(); };
        lastBtn.onClick = [this] { if (onLast) onLast(); };
        quitBtn.onClick = [this] { if (onQuit) onQuit(); };
        setWantsKeyboardFocus (false);
    }
    void paint (juce::Graphics& g) override { g.fillAll (theme::window); }
    bool keyPressed (const juce::KeyPress&) override { return true; }       // the program's keys do nothing until a project exists
    void resized() override
    {
        auto r = getLocalBounds().withSizeKeepingCentre (juce::jmin (760, getWidth() - 40), (hasLast ? 4 : 3) * 54);
        const int bw = juce::jmin (420, r.getWidth());
        auto place = [&] (juce::Component& c) { c.setBounds (r.removeFromTop (44).withSizeKeepingCentre (bw, 44)); r.removeFromTop (10); };
        place (newBtn); place (openBtn);
        if (hasLast) place (lastBtn);
        place (quitBtn);
    }
private:
    juce::TextButton newBtn, openBtn, lastBtn, quitBtn; bool hasLast = false;
};

void MainComponent::showStartPanel()
{
    auto p = std::make_unique<StartPanel> (app.lastProjectFile());
    p->onNew = [this] { newProjectDialog(); };
    p->onOpen = [this] { openProjectDialog(); };
    p->onLast = [this] { const auto f = app.lastProjectFile(); if (f != juce::File()) app.openProject (f); };
    p->onQuit = [] { if (auto* a = juce::JUCEApplicationBase::getInstance()) a->systemRequestedQuit(); };
    startPanel = std::move (p);
    addAndMakeVisible (*startPanel);
    startPanel->setBounds (getLocalBounds());
    startPanel->toFront (false);
}

MainComponent::MainComponent (AppContext& a) : app (a), controllerBox (a)
{
    setWantsKeyboardFocus (true);                                 // (the keys come here, never into the first input's name box: see ToolWindow::FocusKeeper)
    addAndMakeVisible (auditionIcon);
    addAndMakeVisible (logo);
    addChildComponent (stagePanel);
    takeBox.setCompact (true);                                    // the take counter lives in the menu bar
    addAndMakeVisible (dock);
    dock.onChange = [this] { resized(); };
    menuStrip = std::make_unique<MenuBarStrip>();                  // the menu bar floats above every window (see MenuBarStrip)
    for (auto* b : menuItems()) menuStrip->addAndMakeVisible (b);
    menuStrip->addAndMakeVisible (takeBox);
    for (StatusFlag* f : { static_cast<StatusFlag*> (&flagPre), &flagCr, &flagPb }) menuStrip->addAndMakeVisible (f);
    for (auto* f : { &flagT, &flagE, &flagM }) menuStrip->addAndMakeVisible (f);
    flagT.onClick = [this] { if (app.focusRecent) app.focusRecent ("take"); };
    flagE.onClick = [this] { if (app.focusRecent) app.focusRecent ("edit"); };
    flagM.onClick = [this] { if (app.focusRecent) app.focusRecent ("mixer"); };
    menuStrip->addAndMakeVisible (ltcInLamp); menuStrip->addAndMakeVisible (ltcOutLamp);
    ltcInLamp.onClick = [this] { showLtcInMenu(); };
    ltcOutLamp.onClick = [this] { showLtcOutMenu(); };
    app.findMissingAudio = [this] { relinkAudioDialog (false, juce::Uuid::null()); };
    menuBarRaise() = [this] { if (menuStrip != nullptr && menuStrip->isVisible() && juce::Process::isForegroundProcess()) menuStrip->toFront (false); };
    menuBarAvoidArea() = [this] { return menuStrip != nullptr && menuStrip->isVisible() ? menuStrip->getBounds() : juce::Rectangle<int>(); };
    editsButton.onClick = [this] { showEditsMenu(); };
    projectButton.onClick = [this] { showProjectMenu(); };
    designButton.onClick  = [this] { if (app.showDesign) app.showDesign(); };
    // 4.1.0 (asked for on 6 December 2026: "Between Project Designer and Take Window ... an option called 'Main Window'. Pressing it minimizes all
    // open windows to the bottom of the Main Window Page"): the same as the controller's "minimise all" - pressed again, the windows come back
    mainWinButton.onClick = [this] { if (app.deskWindowToggle) app.deskWindowToggle ("minimiseall"); };
    mainWinButton.setTooltip ("Main Window: every other open window goes to the rail along the bottom. Press again to bring them back.");
    mainWinButton.setColour (juce::TextButton::buttonOnColourId, theme::accent.withAlpha (0.55f));
    takesButton.onClick   = [this] { showTakesMenu(); };
    mixersButton.onClick  = [this] { showMixersMenu(); };
    bridgeButton.onClick  = [this] { if (app.showBridge) app.showBridge(); };
    preampsButton.onClick = [this] { showPreampSetup (app); };
    mediaButton.onClick   = [this] { if (app.showMedia) app.showMedia(); };
    // 3.76.0 (asked for on 28 November 2026): Mastering is the spectrogram window - the peaks, the gain boxes, the plug-in, the figures and meters -
    // and what was the Mastering window (Listening copy, Virtual Master, DDP, Atmos) is Exports, beside it
    masteringButton.onClick = [this] { if (app.showMasteringNow) app.showMasteringNow(); };
    exportsButton.onClick = [this] { if (app.showMastering) app.showMastering(); };
    exportsButton.setTooltip ("Exports: a listening copy to send out, the edits as audio files (Virtual Master), a CD laid out and made into a DDP, or a Dolby Atmos master");
    helpButton.onClick = [this] { showHelpMenu (app, helpButton); };                       // 3.14.0
    helpButton.setTooltip ("The manual, the keys, the log file, crash reports and About Fermata");
    masteringButton.setTooltip ("Mastering: a piece's spectrogram with its highest true peaks marked, gain boxes to bring them down on the tracks themselves, a plug-in on chosen tracks, its loudness figures and meters");
    takeDisplayButton.onClick = [this] { if (app.showTakeDisplay) app.showTakeDisplay(); };
    takeDisplayButton.setTooltip ("Show the take number, time of day and time left in the session, full screen, on another display");
    organiserButton.onClick = [this] { if (app.showOrganiser) app.showOrganiser(); };
    organiserButton.setTooltip ("Arrange Fermata's windows on this screen: choose a shape and a window for each part (or a saved layout), then Arrange");
    pitchPipeButton.onClick = [this] { if (app.showPitchPipe) app.showPitchPipe(); };
    pitchPipeButton.setTooltip ("Pitch pipe: a keyboard that plays a note or a chord on the outputs you choose (the stage speakers, or your control-room speakers alone), in seven tunings at any A (key U opens and closes it)");
    clickButton.onClick = [this] { if (app.showClick) app.showClick(); };
    clickButton.setTooltip ("Click: a metronome on the outputs you choose, switched on and off by hand (lit while it runs; key I opens and closes the window)");
    clickButton.setClickingTogglesState (false);
    clickButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff1f7a46));
    // the squares at the right of the bar are buttons (3.18.0: the first is the Rec | Pre button - two buttons in one)
    flagPre.onRec = [this] { app.setRecMode (! app.recMode()); };
    flagPre.onPre = [this] { app.setSessionMode (! app.sessionMode()); };
    flagPre.onPreMenu = [this] { showPrePopup (app, flagPre); };
    flagCr.onClick  = [this]
    {
        if (! app.talkbackReady()) { juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Talkback mic", "Set up the talkback first: choose at least one control-room mic input and one talkback output pair in the Project Designer.", {}, place::anchor()); return; }
        app.crClickLatch = ! app.crClickLatch;
    };
    flagPb.onClick  = [this]
    {
        if (app.project.tbOutputs.empty()) { juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Talkback playback", "Set up a talkback output pair first in the Project Designer.", {}, place::anchor()); return; }
        app.remotePlayback();
    };
    if (auto* st = app.props.getUserSettings())
    {
        app.engine.setPreRollSeconds (st->getIntValue ("preRollSeconds", AudioEngine::kPreRollDefault));      // (3.18.0: before Pre is switched on, so the memory is made once)
        if (st->getBoolValue ("sessionMode", false)) app.engine.setSessionMode (true);
    }
    mediaButton.setTooltip ("A folder tree of where every file of the project is saved");
    preampsButton.setTooltip ("Set up the Anubis / Hapi / MT48 devices whose preamps Fermata controls");
    bridgeButton.setTooltip ("Meter bridge: a meter for every driver input and output (Ctrl+B)");
    mixersButton.setTooltip ("Mixers. Key M opens or closes the processing mixer.");

    projectBox.setFontHeight (15.0f);
    for (auto* b : { &projectBox, &rateBox, &depthBox, &diskBox }) addAndMakeVisible (b);
    addAndMakeVisible (matchBox);                                    // 3.18.0: the take matching
    matchBox.onClick = [this] { showTakeMatchPanel (app, matchBox); };
    matchBox.setTooltip ("Take matching (for J and Find other versions): how many takes of the take windows switched on are analysed. It never runs while Rec is on. "
                         "Click to see how far it has got, pause it, and switch it on or off for each take window.");
    addAndMakeVisible (controllerCaption); addAndMakeVisible (controllerBox); addAndMakeVisible (controllerLamp);     // the control surface (S1)
    controllerLamp.onClick = [this] { if (app.showSurfacePanel) app.showSurfacePanel(); };
    {   // 3.70.0: the headroom on the input strips - reset every input's, and how it is shown (the strips' right-click menu sets it)
        resetPeaksKey.setClickingTogglesState (false);
        resetPeaksKey.setTooltip ("Resets the headroom held on every input strip (each strip shows the highest peak since its last reset; click a strip's own headroom to reset just that one)");
        resetPeaksKey.onClick = [this] { app.resetHeldPeaks(); };
        addAndMakeVisible (resetPeaksKey);
        if (auto* st = app.props.getUserSettings()) desk::PeakHold::showPeak() = st->getValue ("inputPeakShown") == "peak";
    }
    if (auto* st = app.props.getUserSettings())                     // the second recording drive (Project menu)
    {
        const auto path = st->getValue ("backupFolder");
        if (path.isNotEmpty() && juce::File::isAbsolutePath (path)) app.engine.setBackupFolder (juce::File (path));
    }
    statusLabel.setFont (juce::FontOptions (12.5f));
    statusLabel.details = [this] { return statusDetails(); };
    addAndMakeVisible (statusLabel);
    inputsCaption.setText ("DRIVER INPUTS", juce::dontSendNotification);
    inputsCaption.setJustificationType (juce::Justification::centredLeft);
    outputsCaption.setText ("DRIVER OUTPUTS", juce::dontSendNotification);
    for (auto* l : { &inputsCaption, &outputsCaption })
    {
        l->setColour (juce::Label::textColourId, desk::pal().cream);
        l->setFont (juce::FontOptions (12.5f, juce::Font::bold));
        addAndMakeVisible (l);
    }
    for (auto* v : { &inputsViewport, &outputsViewport }) { v->setScrollBarsShown (true, true); v->setScrollBarThickness (10); addAndMakeVisible (v); }
    inputsViewport.setViewedComponent (&inputsHolder, false);
    outputsViewport.setViewedComponent (&outputsHolder, false);
    rebuildRows(); rebuildAuditionBar();
    app.project.structure.addChangeListener (this);
    app.project.addChangeListener (this);
    startTimerHz (30);
    app.peakListeners.add (this);
    if (! app.hasProject()) showStartPanel();                      // nothing can be done until the project's folder is chosen
    setSize (juce::jmax (1440, menuBarWidth() + 4), fullHeight());    // the full-size layout (on a smaller screen Main.cpp makes it fit, and the strips shrink)
}

void MainComponent::parentHierarchyChanged()
{
    auto* top = getTopLevelComponent();
    if (top != nullptr && top != this && top != watchedTop.getComponent())
    {
        if (watchedTop != nullptr) watchedTop->removeComponentListener (this);
        watchedTop = top;
        top->addComponentListener (this);
    }
    syncMenuStrip();
}

void MainComponent::syncMenuStrip()
{
    if (menuStrip == nullptr) return;
    auto* peer = getPeer();
    if (peer == nullptr) return;
    if (peer->isMinimised()) return;                                // the bar stays where it was while the window is minimised
    const auto r = localAreaToGlobal (juce::Rectangle<int> (0, 0, getWidth(), menuBarH));
    if (menuStrip->getBounds() != r) menuStrip->setBounds (r);
    if (! menuStrip->isVisible()) menuStrip->setVisible (true);
    if (auto* top = getTopLevelComponent(); top != nullptr && top != this) makeOwnedBy (*menuStrip, *top);       // the main window owns the strip: it minimises and hides with it, and is never above another program
    if (juce::Process::isForegroundProcess()) menuStrip->toFront (false);
}

MainComponent::~MainComponent()
{
    menuBarAvoidArea() = nullptr; menuBarRaise() = nullptr;
    if (watchedTop != nullptr) watchedTop->removeComponentListener (this);
    app.peakListeners.remove (this);
    app.project.structure.removeChangeListener (this);
    app.project.removeChangeListener (this);
}

static constexpr int kLampW = 13;                 // the window lights after Take Window / Edit Window / Mixer

/** The width the menu bar's entries need at a given writing size and space round each entry (the squares and lamps included). */
static int menuNeed (const std::vector<MenuBarButton*>& items, const std::vector<WindowLamp*>& squares, const std::vector<StatusFlag*>& flags,
                     const std::vector<LtcLamp*>& lamps, int takeBoxW, float font, int pad)
{
    const auto keep = menuStyle();
    menuStyle() = { font, pad };
    int w = 6 + takeBoxW;
    for (auto* b : items) w += MenuBarButton::widthFor (b->getButtonText()) + 1;
    w += (int) squares.size() * (kLampW + 2);
    for (auto* l : lamps) w += l->wantedWidth() + 3;
    for (auto* f : flags) w += f->wantedWidth() + 3;
    menuStyle() = keep;
    return w + 8;
}

int MainComponent::menuBarWidth() const
{
    auto* self = const_cast<MainComponent*> (this);
    return menuNeed (self->menuItems(), { &self->flagT, &self->flagE, &self->flagM }, { &self->flagPre, &self->flagCr, &self->flagPb },
                     { &self->ltcInLamp, &self->ltcOutLamp }, kTakeBoxW, 10.5f, 4);           // the smallest the bar can be made
}

void MainComponent::layoutMenuBar()
{
    constexpr int lineH = 30;
    menuBarH = lineH + 4;
    const std::vector<WindowLamp*> squares { &flagT, &flagE, &flagM };
    const std::vector<StatusFlag*> flags { &flagPre, &flagCr, &flagPb };
    const std::vector<LtcLamp*> lamps { &ltcInLamp, &ltcOutLamp };
    // as large as the width allows: first the space round each entry gets smaller, then the writing
    float font = 14.0f; int pad = 14;
    while (menuNeed (menuItems(), squares, flags, lamps, kTakeBoxW, font, pad) > getWidth() && (pad > 4 || font > 10.5f))
    {
        if (pad > 6) pad -= 2;
        else if (font > 10.5f) { font -= 0.5f; pad = juce::jmax (4, pad - 1); }
        else pad = 4;
    }
    menuStyle() = { font, pad };
    std::vector<int> seps;
    int x = 4;
    const int y = 2;
    takeBox.setBounds (x, y + 1, kTakeBoxW - 6, lineH - 2);      // the take counter: a small box at the left end of the bar
    x += kTakeBoxW - 2;
    // the status squares and the LTC lamps at the right end
    int rx = getWidth() - 3;
    for (auto it = flags.rbegin(); it != flags.rend(); ++it) { const int w = (*it)->wantedWidth(); (*it)->setBounds (rx - w, y, w, lineH); rx -= w + 3; }
    for (auto it = lamps.rbegin(); it != lamps.rend(); ++it) { const int w = (*it)->wantedWidth(); (*it)->setBounds (rx - w, y, w, lineH); rx -= w + 3; }
    // every entry from the left, in order (Media and Mastering are the last two); the space left over sits before the lamps at the right
    auto widthOf = [] (MenuBarButton* b) { return MenuBarButton::widthFor (b->getButtonText()); };
    for (auto* b : menuItems())
    {
        seps.push_back (x); x += 1;
        const int w = widthOf (b);
        b->setBounds (x, y, w, lineH);
        x += w;
        if (auto* lamp = flagFor (b)) { lamp->setBounds (x - menuStyle().pad + 2, y, kLampW, lineH); x += kLampW + 2 - menuStyle().pad + 2; }   // its light, just after the words
    }
    seps.push_back (x);
    menuStrip->separators = seps;
    menuStrip->setSize (getWidth(), menuBarH);
    menuStrip->repaint();
    syncMenuStrip();
}

int MainComponent::fullHeight() const
{
    return 34 + 4 + StageSpeakerPanel::kHeight + 7 + InputRow::heightFor (0.0f) + 4 + 26 + OutputRow::kStripH + 4 + kRailFull;
}

int MainComponent::menuBarBottomOnScreen() const { return localAreaToGlobal (juce::Rectangle<int> (0, 0, 1, menuBarH)).getBottom(); }

void MainComponent::paint (juce::Graphics& g)
{
    const auto& p = desk::pal();
    theme::paintPanel (g, getLocalBounds(), p.window);                                   // (the Manuscript UI: a glow from the top of the page)
    g.setColour (p.menu); g.fillRect (0, 0, getWidth(), menuBarH);                       // the menu bar
    g.setColour (p.menuEdge); g.fillRect (0, menuBarH - 1, getWidth(), 1);
    // the line under the top row (the Fermata mark, project and displays, the stage speaker boxes)
    if (headerLineY > 0)
    {
        g.setColour (p.cream.withAlpha (0.55f)); g.fillRect (kCheekW + 10, headerLineY, getWidth() - 2 * (kCheekW + 10), 1);
        g.setColour (juce::Colours::black.withAlpha (0.25f)); g.fillRect (kCheekW + 10, headerLineY + 1, getWidth() - 2 * (kCheekW + 10), 1);
    }
    for (int x : headerSeps)                                                              // the thin lines between the parts of the top row
    {
        g.setColour (p.cream.withAlpha (0.45f)); g.fillRect (x, headerLine.getY() + 6, 1, headerLine.getHeight() - 12);
        g.setColour (juce::Colours::black.withAlpha (0.25f)); g.fillRect (x + 1, headerLine.getY() + 6, 1, headerLine.getHeight() - 12);
    }
    // the wooden side panels, and the rail along the bottom with the maker's name
    const int top = menuBarH, bottom = getHeight() - railH;
    desk::paintCheek (g, { 0, top, kCheekW, bottom - top }, true);
    desk::paintCheek (g, { getWidth() - kCheekW, top, kCheekW, bottom - top }, false);
    desk::paintRail (g, { 0, bottom, getWidth(), railH });
    desk::paintNameplate (g, { kCheekW + 12, bottom + (railH - 22) / 2, getWidth() - 2 * kCheekW - 24, 22 });
}

void MainComponent::resized()
{
    if (startPanel != nullptr) startPanel->setBounds (getLocalBounds());
    layoutMenuBar();                                                    // the menu bar: always one line
    // ---- does everything fit at full size? If not (a 16:9 screen at 150 %, say) the rail gets thinner and the input strips shrink to fit
    const bool showStage = stagePanel.wanted();
    laidOutStageW = showStage ? stagePanel.wantedWidth() : -1;
    const int headH = StageSpeakerPanel::kHeight;                      // always the stage speaker boxes' height, so the top row never moves when they come and go
    const int innerW = getWidth() - 2 * (kCheekW + 10);
    const bool outScroll = (int) outputRows.size() * (OutputRow::kStripW + 2) > innerW;
    const bool inScroll  = (int) inputRows.size()  * (InputRow::kStripW + 2)  > innerW;
    constexpr int sb = 10;
    const int outH = OutputRow::kStripH + (outScroll ? sb : 0);
    const int fixedH = menuBarH + 4 + headH + 7 + (inScroll ? sb : 0) + 4 + 26 + outH + 4;     // everything but the input strips and the rail
    railH = getHeight() >= fixedH + InputRow::heightFor (0.0f) + kRailFull ? kRailFull : kRailCompact;
    {
        const int room = getHeight() - fixedH - railH;                  // what the input strips can have
        const int full = InputRow::heightFor (0.0f), compact = InputRow::heightFor (1.0f);
        squeeze = room >= full ? 0.0f : juce::jlimit (0.0f, 1.0f, (float) (full - room) / (float) (full - compact));
        for (auto* row : inputRows) row->setSqueeze (squeeze);
    }
    // ---- the wooden rail along the bottom: the minimised windows sit on it, the maker's name at its right
    {
        auto rail = getLocalBounds().removeFromBottom (railH).reduced (kCheekW + 12, 0);
        rail.removeFromRight (190);
        dock.setBounds (rail.withSizeKeepingCentre (rail.getWidth(), juce::jmin (30, railH - 8)));
    }
    auto r = getLocalBounds().withTrimmedTop (menuBarH).withTrimmedBottom (railH).reduced (kCheekW + 10, 0);
    r.removeFromTop (4); r.removeFromBottom (4);
    // ---- the top row: the Fermata mark and name (DRIVER INPUTS under it) | project | the driver and recording state | the stage speaker boxes at the right
    headerSeps.clear();
    stagePanel.setVisible (showStage);
    auto head = r.removeFromTop (headH);
    headerLine = head;
    {   // left to right: the mark, the displays, the driver line; everything to the right of that is the stage speaker boxes' room
        // (they sit at the right-hand end and only scroll sideways when they fill all of it)
        auto line = head;
        {   // the mark and name, with DRIVER INPUTS under it (the caption of the strips just below)
            auto mark = line.removeFromLeft (148);
            logo.setBounds (mark.removeFromTop (42).withTrimmedTop (2));
            inputsCaption.setBounds (mark.removeFromTop (20));
        }
        line.removeFromLeft (8); headerSeps.push_back (line.getX()); line.removeFromLeft (9);      // (a thin line between the mark and the displays)
        // the displays: the project, rate and depth on the top row, the free disk space (and, while recording, the time left) under them
        const int topW = juce::jmin (330, juce::jmax (180, projectBox.wantedWidth())) + 10 + rateBox.wantedWidth() + 10 + depthBox.wantedWidth() + 10 + matchBox.wantedWidth();
        const int colW = juce::jmin (juce::jmax (topW, controllerRowWidth()), juce::jmax (200, line.getWidth() / 2));
        auto col = line.removeFromLeft (colW).withSizeKeepingCentre (colW, 54);
        {
            auto top = col.removeFromTop (26);
            const int pw = juce::jmax (120, top.getWidth() - rateBox.wantedWidth() - depthBox.wantedWidth() - matchBox.wantedWidth() - 30);
            projectBox.setBounds (top.removeFromLeft (juce::jmin (pw, juce::jmax (180, projectBox.wantedWidth()))));
            top.removeFromLeft (10); rateBox.setBounds (top.removeFromLeft (rateBox.wantedWidth()).withSizeKeepingCentre (rateBox.wantedWidth(), 22));
            top.removeFromLeft (10); depthBox.setBounds (top.removeFromLeft (depthBox.wantedWidth()).withSizeKeepingCentre (depthBox.wantedWidth(), 22));
            top.removeFromLeft (10); matchBox.setBounds (top.removeFromLeft (juce::jmin (top.getWidth(), matchBox.wantedWidth())).withSizeKeepingCentre (juce::jmin (top.getWidth(), matchBox.wantedWidth()), 22));
            col.removeFromTop (6);
            auto row2 = col.removeFromTop (22);                                   // the disk, then the control surface's CONTROLLER box and its lamp
            diskBox.setBounds (row2.removeFromLeft (juce::jmin (row2.getWidth(), diskBox.wantedWidth())));
            row2.removeFromLeft (12);
            controllerCaption.setBounds (row2.removeFromLeft (juce::jmin (row2.getWidth(), controllerCaption.wantedWidth())));
            controllerBox.setBounds (row2.removeFromLeft (juce::jlimit (0, 190, row2.getWidth() - 6 - controllerLamp.wantedWidth())));
            row2.removeFromLeft (6);
            controllerLamp.setBounds (row2.removeFromLeft (juce::jmin (row2.getWidth(), controllerLamp.wantedWidth())));
            row2.removeFromLeft (12);
            resetPeaksKey.setBounds (row2.removeFromLeft (juce::jmin (row2.getWidth(), kResetPeaksW)));          // (3.70.0)
        }
        line.removeFromLeft (8); headerSeps.push_back (line.getX()); line.removeFromLeft (9);      // (and between the displays and the driver lines)
        const int minStage = juce::jmin (StageSpeakerPanel::reservedWidth(), line.getWidth() / 3);          // the boxes always have at least this much
        const int statusW = juce::jmin (statusWidth(), juce::jmax (60, line.getWidth() - minStage - 10));
        statusLabel.setBounds (line.removeFromLeft (statusW).withSizeKeepingCentre (statusW, 38));     // two lines: the driver, then its numbers
        line.removeFromLeft (10);
        if (showStage) stagePanel.setBounds (line.removeFromRight (juce::jmin (line.getWidth(), stagePanel.wantedWidth())));
        projectName.setBounds ({});
    }
    headerLineY = head.getBottom() + 3;                                // the line that separates the top row from the strips (in the middle of the gap)
    r.removeFromTop (7);
    // ---- the driver outputs at the bottom, with the audition buttons on their caption line
    const int stripH = InputRow::heightFor (squeeze);
    const int inH  = juce::jmin (stripH + (inScroll ? sb : 0), juce::jmax (120, r.getHeight() - outH - 30));
    inputsViewport.setBounds (r.removeFromTop (inH));
    r.removeFromTop (4);
    {
        auto capRow = r.removeFromTop (26);
        outputsCaption.setBounds (capRow.removeFromLeft (140));
        auditionIcon.setVisible (! auditionButtons.isEmpty());
        if (! auditionButtons.isEmpty())
        {
            capRow.removeFromLeft (8);
            auditionIcon.setBounds (capRow.removeFromLeft (24).withSizeKeepingCentre (20, 20));
            auditionCaption.setBounds (capRow.removeFromLeft (138));
            for (auto* b : auditionButtons)
            {
                if (capRow.getWidth() < 80) { b->setBounds ({}); continue; }
                const int w = juce::jmin (240, juce::jmax (150, capRow.getWidth() / juce::jmax (1, auditionButtons.size())));
                b->setBounds (capRow.removeFromLeft (w).reduced (2, 1));
            }
        }
    }
    outputsViewport.setBounds (r.removeFromTop (outH));

    auto fill = [] (juce::Viewport& vp, juce::Component& holder, auto& rowList, int stripW, int stripH)
    {
        constexpr int gap = 2;
        const int w = juce::jmax (1, (int) rowList.size()) * (stripW + gap);
        holder.setSize (juce::jmax (w, vp.getMaximumVisibleWidth()), stripH);
        int x = 0;
        for (auto* row : rowList) { row->setBounds (x, 0, stripW, stripH); x += stripW + gap; }
    };
    fill (inputsViewport, inputsHolder, inputRows, InputRow::kStripW, stripH);
    fill (outputsViewport, outputsHolder, outputRows, OutputRow::kStripW, OutputRow::kStripH);
    if (stereoPick != nullptr) stereoPick->setBounds (inputsViewport.getBounds());
    repaint();
}

/** 3.60.0: the pick of a stereo input's right channel (StereoPickOverlay). */
void MainComponent::startStereoPick (int left)
{
    stereoPick.reset();
    juce::Component::SafePointer<MainComponent> safe (this);
    auto stripRect = [safe] (int i) -> juce::Rectangle<int>              // (in the overlay's own coordinates, as much of it as is in view)
    {
        if (safe == nullptr || ! juce::isPositiveAndBelow (i, safe->inputRows.size())) return {};
        auto* row = safe->inputRows[i];
        const auto r = safe->getLocalArea (row, row->getLocalBounds()).getIntersection (safe->inputsViewport.getBounds());
        return r.translated (-safe->inputsViewport.getX(), -safe->inputsViewport.getY());
    };
    auto stripAt = [safe, stripRect] (juce::Point<int> p)
    {
        if (safe == nullptr) return -1;
        for (int i = 0; i < safe->inputRows.size(); ++i) if (stripRect (i).contains (p)) return i;
        return -1;
    };
    auto done = [safe, left] (int right)
    {
        if (safe == nullptr) return;
        if (right >= 0)
        {
            if (! (safe->app.project.preampDriver != nullptr && safe->app.project.preampDriver->controls (right)))
            {
                safe->app.setNotice ("Input " + juce::String (right + 1) + " has no preamp controls here, so it cannot be the right channel. Click another input (Esc cancels).");
                return;                                                  // (the pick goes on)
            }
            if (safe->app.project.linkPreamps (left, right))
                safe->app.setNotice ("Inputs " + juce::String (left + 1) + " (left) and " + juce::String (right + 1) + " (right) are a stereo pair: input " + juce::String (right + 1)
                                     + " took input " + juce::String (left + 1) + "'s preamp settings, and from now on a preamp control changed on either is changed on both. Right-click either strip to unlink them.");
        }
        else safe->app.setNotice ("Stereo input: cancelled.");
        juce::MessageManager::callAsync ([safe] { if (safe != nullptr) { safe->stereoPick.reset(); safe->repaint(); } });   // (not from inside the overlay's own click)
    };
    auto wheel = [safe] (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
    {
        if (safe != nullptr) safe->inputsViewport.mouseWheelMove (e.getEventRelativeTo (&safe->inputsViewport), w);
    };
    stereoPick = std::make_unique<StereoPickOverlay> (left, stripAt, stripRect, done, wheel);
    addAndMakeVisible (*stereoPick);
    stereoPick->setBounds (inputsViewport.getBounds());
    stereoPick->grabKeyboardFocus();
    app.setNotice ("Stereo input: now click the input that becomes the RIGHT channel of input " + juce::String (left + 1) + " (Esc cancels).");
}

void MainComponent::rebuildRows()
{
    int focusIn = -1, focusOut = -1;                                     // naming the inputs one after another: Tab hands the focus on and the name just typed rebuilds the rows - the focus must survive that
    for (int i = 0; i < inputRows.size(); ++i)  if (inputRows[i]->aliasHasFocus())  focusIn = i;
    for (int i = 0; i < outputRows.size(); ++i) if (outputRows[i]->aliasHasFocus()) focusOut = i;
    inputRows.clear();
    inputsHolder.removeAllChildren();
    for (int i = 0; i < (int) app.project.inputs.size(); ++i)
    {
        inputRows.add (new InputRow (app, i)); inputsHolder.addAndMakeVisible (inputRows.getLast());
        inputRows.getLast()->onMakeLeft = [this] (int left) { startStereoPick (left); };      // 3.60.0
    }
    outputRows.clear();
    outputsHolder.removeAllChildren();
    for (int i = 0; i < (int) app.project.outputs.size(); ++i) { outputRows.add (new OutputRow (app, i)); outputsHolder.addAndMakeVisible (outputRows.getLast()); }
    resized();
    if (juce::isPositiveAndBelow (focusIn, inputRows.size()))   inputRows[focusIn]->focusAlias();
    else if (juce::isPositiveAndBelow (focusOut, outputRows.size())) outputRows[focusOut]->focusAlias();
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster* src)
{
    const auto t0 = paintprof::enabled() ? juce::Time::getMillisecondCounterHiRes() : 0.0;
    paintprof::Scope prof ("main change", "stage panel");
    // The layout is only redone when something it depends on changed: the stage speaker panel (its strips, its width, whether it is shown) or the
    // rows themselves. Laying out every strip (and repainting the whole window) on every change of the project cost ~30 ms per click on a 40-input rig.
    const bool stageRebuilt = stagePanel.rebuildIfNeeded();
    const int stageW = stagePanel.wanted() ? stagePanel.wantedWidth() : -1;
    if (src == &app.project.structure) { prof.next ("rebuild rows"); rebuildRows(); rebuildAuditionBar(); }       // (rebuildRows lays everything out)
    else
    {
        if (stageRebuilt || stageW != laidOutStageW) { prof.next ("resized"); resized(); }
        prof.next ("refresh rows"); for (auto* r : inputRows) r->refreshFromModel(); for (auto* r : outputRows) r->refreshFromModel();   // a second name or a preamp setting changed
    }
    prof.finish();
    if (paintprof::enabled()) paintprof::paintDone ("main change", juce::Time::getMillisecondCounterHiRes() - t0);
}

void MainComponent::peaksUpdated()
{
    for (auto* r : inputRows)  r->tick (app.inPeaks);
    for (auto* r : outputRows) r->tick (app.outPeaks);
}

void MainComponent::timerCallback()
{
    if (startPanel != nullptr && app.hasProject()) startPanel.reset();           // a project was chosen
    else if (startPanel == nullptr && ! app.hasProject()) showStartPanel();      // the project was closed (Project > Close)
    // The menu bar (with the Rec | Pre button and the Talkback / Playback squares) is always there, in front of the other Fermata windows (not other programs), and goes with the main window when it is minimised.
    if (menuStrip != nullptr && getPeer() != nullptr && ! getPeer()->isMinimised() && ! menuStrip->isVisible()) menuStrip->setVisible (true);
    flagPre.setState (app.recMode(), app.sessionMode(), app.engine.getPreRollSeconds()); flagCr.set (app.crMicOpen()); flagPb.set (app.tbPlaybackOn());
    if (++matchTick % 15 == 0)   // 3.18.0: the MATCHING box (3.18.2: twice a second, like the lamps - it counts every take of the windows switched on)
    {
        auto look = takematchui::Look::Off;
        const auto t = takematchui::boxText (app, look);
        const int before = matchBox.wantedWidth();
        matchBox.setText (t, look == takematchui::Look::Off ? theme::dimText : takematchui::colourOf (look));
        if (matchBox.wantedWidth() != before) resized();
    }
    if (const bool clickOn = app.engine.auxSounds().click.running(); clickButton.getToggleState() != clickOn) clickButton.setToggleState (clickOn, juce::dontSendNotification);
    {
        const auto kind = app.activeKind ? app.activeKind() : juce::String();
        auto light = [&] (const char* k) { return app.windowLight ? app.windowLight (k) : (kind == k ? 2 : 0); };
        flagT.set (light ("take")); flagE.set (light ("edit")); flagM.set (light ("mixer"));
    }
    if (const bool away = app.deskWindowState && app.deskWindowState ("minimiseall") == 3; away != mainWinButton.getToggleState()) mainWinButton.setToggleState (away, juce::dontSendNotification);   // (4.1.0)
    if (auto* sf = app.surface) controllerLamp.set (sf->connected() && sf->target() != SurfaceController::Target::Off, sf->statusText());
    {
        const auto& p = app.project;
        const auto st = app.engine.ltcInStatus();
        // 3.56.0: timecode as MIDI. A port that is wanted but not there (rtpMIDI started after fermata, the Hapi off) is tried again every few seconds.
        const bool midiIn = p.ltcInput == AudioEngine::kLtcFromMidi, inMissing = midiIn && ! app.engine.ltcMidiInputOpen();
        const bool outMissing = p.ltcOutPort.isNotEmpty() && ! app.engine.ltcMidiOutputOpen();
        // (3.67.0: and a port that was open but has gone from the system's list - its rtpMIDI session taken away - is closed, so that it is opened
        // afresh when it is back: it used to stay "open" and silent)
        if (++ltcPortRetry >= 90) ltcPortRetry = 0;
        if (ltcPortRetry % 30 == 0)                                       // (about once a second)
        {
            if (ltcPortRetry == 0 && (midiIn || p.ltcOutPort.isNotEmpty())) app.engine.closeLtcMidiPortsThatAreGone();      // (every third time)
            if (inMissing || outMissing) app.applyLtc();
        }
        ltcInLamp.set (p.ltcInput >= 0 && st.present,
                       inMissing ? "the MIDI port " + p.ltcInPort + " is not there"
                                 : (midiIn ? "MIDI timecode from " + p.ltcInPort + ", " : juce::String()) + fpsName (st.fps, st.drop) + " fps");
        ltcOutLamp.set (p.ltcOutOn && app.engine.ltcOutActive(),
                        LtcGenerator::formatName (p.ltcOutFormat)
                        + (p.ltcOutPort.isEmpty() ? juce::String() : outMissing ? ", the MIDI port " + p.ltcOutPort + " is not there" : ", also as MIDI timecode to " + p.ltcOutPort));
    }
    for (int i = 0; i < auditionButtons.size() && i + 1 < app.project.cueEnd(); ++i)
    {
        auto& m = *app.project.mixers[(size_t) i + 1];
        const bool on = app.isAuditioning (m.id);
        if (auditionButtons[i]->getToggleState() != on) { auditionButtons[i]->setToggleState (on, juce::dontSendNotification); auditionButtons[i]->setButtonText ((on ? "AUDITIONING: " : "") + m.name + " Audition"); }
    }
    const bool rec = app.engine.isRecording();
    const auto now2 = juce::Time::getMillisecondCounter();
    { int n = 1; const bool tr = app.takeBoxInfo (n); takeBox.set (tr, n); }
    {   // the displays in the top row
        const auto pn = app.project.name.toUpperCase().replace (" - ", juce::String (juce::CharPointer_UTF8 (" \xc2\xb7 ")));
        const int before = projectBox.wantedWidth();
        projectBox.setText (pn.isEmpty() ? juce::String ("NO PROJECT") : pn);
        projectBox.setTooltip (app.project.projectFile.getFullPathName());
        auto* dev = app.devices.getCurrentAudioDevice();
        const int rateBefore = rateBox.wantedWidth();
        auto kHz = [] (double r) { return juce::String (r / 1000.0, (std::fmod (r, 1000.0) == 0.0 ? 0 : 1)); };
        if (dev != nullptr && app.engine.isConverting())          // 3.8.0: the project's rate, converted to the device's on the way out
        {
            rateBox.setText (kHz (app.engine.getSampleRate()) + " -> " + kHz (app.engine.getDeviceRate()) + " KHZ", theme::warn);
            rateBox.setTooltip (app.converterNote());
        }
        else
        {
            rateBox.setText (dev != nullptr ? kHz (dev->getCurrentSampleRate()) + " KHZ" : juce::String ("-"));
            rateBox.setTooltip ("The audio device's sample rate");
        }
        if (rateBox.wantedWidth() != rateBefore) resized();
        depthBox.setText (dev != nullptr ? juce::String (dev->getCurrentBitDepth()) + " BIT" : juce::String ("-"));
        const auto now = juce::Time::getMillisecondCounter();
        if (now - lastDiskCheck > 2000 || lastDiskCheck == 0)              // the free space on the project's drive (asked every 2 seconds)
        {
            lastDiskCheck = now;
            auto folder = app.project.projectFile.getParentDirectory();
            if (rec && app.engine.recordingFolder() != juce::File()) folder = app.engine.recordingFolder();     // (while recording: the drive the take goes to)
            diskAlarm.clear();
            if (app.hasProject() && folder.isDirectory())
            {
                const auto freeBytes = folder.getBytesFreeOnVolume();
                const double gb = (double) freeBytes / (1024.0 * 1024.0 * 1024.0);
                juce::String txt = gb >= 1000.0 ? juce::String (gb / 1024.0, 1) + " TB" : juce::String (juce::roundToInt (gb)) + " GB";
                juce::String tip = "Free space on the drive of the project (" + folder.getFullPathName() + ")";
                bool warn = gb < 10.0;
                if (const double bps = app.engine.recordingBytesPerSecond(); rec && bps > 0.0)
                {   // while recording: how long the drive can go on at this rate
                    const double left = (double) freeBytes / bps;
                    const int mins = (int) (left / 60.0);
                    txt << (mins >= 60 ? "  " + juce::String (mins / 60) + " h " + juce::String (mins % 60).paddedLeft ('0', 2) + " min" : "  " + juce::String (mins) + " min") << " left";
                    tip << " - about " << juce::String (mins) << " minutes of recording left at this rate";
                    warn = warn || left < 15.0 * 60.0;
                    if (left < 5.0 * 60.0) diskAlarm = "DISK NEARLY FULL - about " + juce::String (mins) + " min of recording left";
                }
                diskBox.setText (txt, warn ? juce::Colour (0xffff5a4a) : juce::Colour());
                diskBox.setTooltip (tip + (warn ? ": nearly full!" : ""));
            }
            else diskBox.setText ("-");
            // (the second recording drive's problems, and the device's notes, are gathered by AppContext::tickRecordMonitor since 3.2.0: the notices come from there)
        }
        if (projectBox.wantedWidth() != before || diskBox.wantedWidth() != lastDiskW) { lastDiskW = diskBox.wantedWidth(); resized(); }
    }

    // two lines: what is happening and the driver on the first, the driver's numbers (buffer, channels, load) on the second
    // (4.1.0: each is drawn on one line, narrowed or cut to fit; a click shows everything in full - statusDetails)
    juce::String s, nums;
    statusNow.clearQuick();
    if (auto* dev = app.devices.getCurrentAudioDevice())
    {
        s = dev->getTypeName() + ": " + dev->getName();
        if (dev->getTypeName() != "ASIO") s += "  (not ASIO)";
        nums = "buffer " + juce::String (dev->getCurrentBufferSizeSamples())
             + "   in " + juce::String (dev->getActiveInputChannels().countNumberOfSetBits())
             + " / out " + juce::String (dev->getActiveOutputChannels().countNumberOfSetBits());
        if (app.engine.getBackupFolder() != juce::File()) nums += "   2nd drive on";
        if (app.engine.isConverting())                                  // 3.8.0
            nums += "   CONVERTING " + juce::String (app.engine.getSampleRate() / 1000.0, 1).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " -> "
                  + juce::String (dev->getCurrentSampleRate() / 1000.0, 1).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " kHz, no recording";      // (4.1.0: shorter; the full sentence is in the details)
        if (rec && app.engine.overruns() > 0) { const auto w = "DISK OVERRUN - " + lostText (app.engine.samplesLost(), app.engine.getSampleRate()) + " of audio lost (silence in its place)"; statusNow.add (w); s = w + "   " + s; }
        if (rec && diskAlarm.isNotEmpty()) { statusNow.add (diskAlarm); s = diskAlarm + "   " + s; }
        if (const auto problem = app.engine.recordingProblem(); rec && problem.isNotEmpty())
        {
            statusNow.add ("RECORDING HAS STOPPED REACHING THE DISK - " + problem);
            s = "RECORDING HAS STOPPED REACHING THE DISK - " + problem + "   " + s;
            if (! problemNoticed) { problemNoticed = true; app.setNotice ("RECORDING PROBLEM: " + problem + ". Stop, free space or change drive, then record again."); juce::Logger::writeToLog ("Recording: " + problem); }
        }
        else if (! rec) problemNoticed = false;
        // the device itself has stopped, or is "running" but has delivered nothing for two seconds (a hung driver): the take is getting no sound. It
        // used to look like any other take - the clock simply stood still (3.1.5)
        if (rec && (! app.engine.isRunning() || app.quietSeconds >= 2))
        {
            const juce::String w = app.engine.isRunning() ? "AUDIO DEVICE NOT DELIVERING - no sound is reaching the take (the driver has stalled?)" : "AUDIO DEVICE STOPPED - no sound is reaching the take";
            statusNow.add (w); s = w + "   " + s;
        }
        if (auto* x = dynamic_cast<juce::AudioIODevice*> (dev); x != nullptr && dev->getXRunCount() > 0)
            nums += "   xruns: " + juce::String (dev->getXRunCount());
        if (app.lastLoad.blocks > 0)                                    // the load meter: how much of each block's time the audio thread needs
            nums += "   DSP " + juce::String (juce::roundToInt (app.lastLoad.average)) + "% (peak " + juce::String (juce::roundToInt (app.lastLoad.peak)) + "%)"
                 + (app.lastLoad.late > 0 ? "  LATE BLOCKS: " + juce::String (app.lastLoad.late) : juce::String());
    }
    else { s = rec ? "AUDIO DEVICE STOPPED - no sound is reaching the take" : "No audio device - open Project > Audio settings"; if (rec) statusNow.add (s); }
    if (rec && ! s.startsWith ("DISK") && ! s.startsWith ("RECORDING HAS") && ! s.startsWith ("AUDIO DEVICE")) { s = "RECORDING  -  " + s; statusNow.insert (0, "RECORDING"); }
    if (app.crMicOpen() || app.tbPlaybackOn())
    {
        if (app.crMicOpen()) statusNow.add ("CR MIC OPEN (the control room mic is going to the talkback outputs)");
        if (app.tbPlaybackOn()) statusNow.add ("TB PLAYBACK ON (the playback is going to the talkback outputs)");
        s = juce::String (app.crMicOpen() ? "CR MIC OPEN  " : "") + (app.tbPlaybackOn() ? "TB PLAYBACK ON  " : "") + "-  " + s;
    }
    else if (! app.talkbackReady() && (app.crWanted || app.tbWanted))
    {
        statusNow.add ("Talkback key pressed, but no CR input / TB outputs are chosen (CR button on an input, TB button on an output)");
        s = "Talkback key pressed, but no CR input / TB outputs are chosen (CR button on an input, TB button on an output)  -  " + s;
    }
    const bool noticeOn = juce::Time::getMillisecondCounter() < app.noticeUntil;
    const bool alarmLine = s.startsWith ("DISK") || s.startsWith ("No audio") || s.startsWith ("RECORDING HAS") || s.startsWith ("AUDIO DEVICE");
    if (noticeOn) s = app.notice;                                       // (a notice has both lines: it wraps)
    else if (nums.isNotEmpty()) s << "\n" << nums;
    statusLabel.setText (s, juce::dontSendNotification);
    if (const int w = statusWidthFor (s); w != lastStatusTextW) { lastStatusTextW = w; resized(); }                                   // (the stage speaker boxes start after the driver line)
    if (noticeOn) statusLabel.setColour (juce::Label::textColourId, juce::Colour (0xff3ee0c0)); else
    statusLabel.setColour (juce::Label::textColourId, rec ? juce::Colour (0xffff5555) : alarmLine ? theme::warn : desk::pal().cream.withAlpha (0.8f));
    if (rec && (s.startsWith ("DISK") || s.startsWith ("RECORDING HAS") || s.startsWith ("AUDIO DEVICE"))) statusLabel.setColour (juce::Label::textColourId, ((now2 / 500) & 1) ? juce::Colour (0xffff5555) : juce::Colours::white);     // (flashes)
}

/** 4.1.0: everything the driver lines stand for, in full, for the panel a click on them opens (StatusLines). Built only while the panel is open. */
juce::String MainComponent::statusDetails() const
{
    auto kHz = [] (double hz) { return juce::String (hz / 1000.0, 1).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " kHz"; };
    auto ms  = [] (int samples, double rate) { return juce::String (1000.0 * samples / juce::jmax (1.0, rate), 1) + " ms"; };
    juce::StringArray out;
    if (juce::Time::getMillisecondCounter() < app.noticeUntil && app.notice.isNotEmpty()) { out.add ("# Message"); out.add (app.notice); out.add ({}); }
    if (! statusNow.isEmpty()) { out.add ("# Now"); out.addArray (statusNow); out.add ({}); }
    out.add ("# Audio device");
    auto* dev = app.devices.getCurrentAudioDevice();
    if (dev == nullptr) { out.add ("No audio device is open: Project > Audio settings."); return out.joinIntoString ("\n"); }
    const auto lamp = app.deviceLamp();
    if (lamp.level >= 1 && ! app.engine.isConverting()) out.add ("Look out: " + lamp.detail);      // (converting: said in full just below)
    out.add ("Driver: " + dev->getTypeName() + (dev->getTypeName() != "ASIO" ? "  (not an ASIO driver)" : ""));
    out.add ("Device: " + dev->getName());
    const double dr = dev->getCurrentSampleRate();
    out.add ("Sample rate: " + kHz (dr) + " (the device)" + (app.hasProject() ? ", " + kHz (app.engine.getSampleRate()) + " (the project)" : juce::String()));
    if (app.engine.isConverting()) out.add ("Converting: " + app.converterNote());
    out.add ("Bit depth: " + juce::String (dev->getCurrentBitDepth()));
    const int buf = dev->getCurrentBufferSizeSamples();
    out.add ("Buffer: " + juce::String (buf) + " samples (" + ms (buf, dr) + ")");
    out.add ("Latency the driver reports: in " + ms (dev->getInputLatencyInSamples(), dr) + ", out " + ms (dev->getOutputLatencyInSamples(), dr));
    out.add ("Channels in use: " + juce::String (dev->getActiveInputChannels().countNumberOfSetBits()) + " of " + juce::String (dev->getInputChannelNames().size()) + " inputs, "
             + juce::String (dev->getActiveOutputChannels().countNumberOfSetBits()) + " of " + juce::String (dev->getOutputChannelNames().size()) + " outputs");
    out.add ("Second recording drive: " + (app.engine.getBackupFolder() != juce::File() ? app.engine.getBackupFolder().getFullPathName() : juce::String ("off")));
    if (const int x = dev->getXRunCount(); x > 0) out.add ("Dropouts the driver has counted (xruns): " + juce::String (x));
    out.add ({});
    out.add ("# Load (the last second)");
    const auto& L = app.lastLoad;
    if (L.blocks > 0)
    {
        out.add ("Audio processing (DSP): " + juce::String (juce::roundToInt (L.average)) + "% on average, " + juce::String (juce::roundToInt (L.peak))
                 + "% at the most - of the time each block of " + juce::String (buf) + " samples lasts");
        out.add ("Late blocks (took longer than the block lasts: a dropout is likely): " + juce::String (L.late));
        if (app.engine.isRecording()) out.add ("Recording buffer: at the most " + juce::String (juce::roundToInt (L.recordBufferPeak)) + "% full (100% would lose audio)");
    }
    else out.add ("Not measured yet.");
    return out.joinIntoString ("\n");
}

/** 3.40.0: Project menu > Post-fader slots - one more insert slot under every fader (Project::postFaderSlots). Switched off while plug-ins sit in
    such slots, it first says which (they stay in their slots, settings and all, but are left out of the sound while the slots are hidden). */
static void setPostFaderSlots (AppContext& app, bool on)
{
    app.project.postFaderSlots = on;
    app.engine.rebuildPlan();                       // (the plan runs the slots, and lines up the paths their plug-ins delay, only while they are on)
    app.project.markDirty();
    app.project.structureChanged();                 // every mixer lays its strips out again: the row under the faders comes or goes
    app.setNotice (on ? juce::String ("Post-fader slots on: every audio track and bus has one more insert slot, under its fader (after the fader and mute, before the output).")
                      : juce::String ("Post-fader slots off: the slots under the faders are hidden, and anything in them is left out of the sound until they are on again."));
}
static void togglePostFaderSlots (AppContext& app)
{
    if (! app.project.postFaderSlots) { setPostFaderSlots (app, true); return; }
    const auto used = app.project.postSlotPlugins();
    if (used.isEmpty()) { setPostFaderSlots (app, false); return; }
    auto* a = &app;
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle ("Post-fader slots")
                                      .withMessage ((used.size() == 1 ? juce::String ("This plug-in sits in a post-fader slot:\n\n") : juce::String ("These plug-ins sit in post-fader slots:\n\n"))
                                                    + used.joinIntoString ("\n") + "\n\nSwitched off, the slots are hidden and " + (used.size() == 1 ? "it is" : "they are")
                                                    + " left out of the sound. " + (used.size() == 1 ? "It stays" : "They stay") + " in " + (used.size() == 1 ? "its slot" : "their slots")
                                                    + " with all " + (used.size() == 1 ? "its" : "their") + " settings, and " + (used.size() == 1 ? "comes" : "come")
                                                    + " back when you switch the slots on again.")
                                      .withButton ("Switch off").withButton ("Cancel"),                      // (the action on the left, Cancel on the right)
                                  [a] (int r) { if (r == 1) setPostFaderSlots (*a, false); });
}

void MainComponent::showProjectMenu()
{
    juce::PopupMenu m;
    m.addItem (1, "New project...");
    m.addItem (2, "Open project...");
    m.addItem (3, "Save");
    // 3.91.0: "Save this window" is gone - the project's files are written whole, by Save, or not at all. In its place: back to the last save.
    // (4.2.32: and so is what was left of it - the window in front was still looked up every time this menu opened, for an item that is not there.)
    m.addItem (22, "Go back to the last save...", app.hasProject() && app.project.dirty.load() && ! app.engine.isRecording());
    m.addItem (6, "Save as...");
    m.addItem (7, "Create copy of entire project...");
    m.addItem (10, "Close", app.hasProject());
    m.addSeparator();
    m.addItem (4, "Show project folder");
    m.addItem (5, "Rename project...");
    {
        const double pr = app.project.audioRate();
        m.addItem (18, "Project sample rate" + (pr > 0.0 ? ": " + juce::String (pr / 1000.0, std::fmod (pr, 1000.0) == 0.0 ? 0 : 1) + " kHz" : juce::String (" (not chosen yet)"))
                       + (app.project.hasTakes() ? juce::String() : juce::String ("...")), app.hasProject());
    }
    m.addItem (24, "Post-fader slots (one more insert slot under every fader)", app.hasProject(), app.project.postFaderSlots);     // 3.40.0
    m.addItem (26, "Audio settings...");                                         // 3.76.0: out of the top row (asked for on 28 November 2026), into this menu
    m.addItem (29, "CPU cores...");                                              // 4.10.0 (asked for on 30 December 2026): a window of its own - it was a key of Audio settings
    m.addItem (30, "CPU cores monitor");                                         // 4.11.0 (31 December 2026): the small window that floats over everything
    m.addSeparator();
    const auto workKey = app.lastWorkWindowKey ? app.lastWorkWindowKey() : juce::String();
    m.addItem (28, "Import a session recorded in another program (all its audio files, into take windows)...", app.hasProject());      // 4.7.0
    m.addItem (9, "Import AAF as edit windows...");
    m.addItem (25, "Import source tracks to project folders...", app.hasProject());           // 3.62.0: audio played from outside the folder, copied in
    m.addItem (15, "Take sheet of every take window (PDF and CSV)...", app.hasProject());
    m.addItem (8, "Re-draw all waveforms in current window", workKey.isNotEmpty());
    if (! app.project.ignoredMissing.empty())                                    // 3.15.0
        m.addItem (19, "Look for the ignored missing files again (" + juce::String ((int) app.project.ignoredMissing.size()) + ")...");
    m.addSeparator();
    {
        const auto bf = app.engine.getBackupFolder();
        m.addItem (12, bf == juce::File() ? juce::String ("Second recording drive...") : "Second recording drive: " + bf.getFullPathName() + "   (change...)");
        if (bf != juce::File()) m.addItem (13, "Stop recording to the second drive");
    }
    m.addItem (17, "Recording monitor (drives, device, dropouts)...");         // 3.2.0: the floating window with the three lamps and the take's events
    m.addSeparator();
    m.addItem (14, "Mixer controller (Avid S1 / Mackie Control)...");
    m.addItem (23, "Programs for Export for Processing (" + juce::String ((int) rxlink::programs (app).size()) + " linked)...");     // 3.24.0: RX, Melodyne ...
    m.addSeparator();
    m.addItem (16, "HotKeys...");                                         // every key and what it does (3.69.0: and changing them)
    m.addSeparator();
    auto picked = std::make_shared<int> (-1);
    m.addItem (27, "Names on buttons (take and edit windows)", true, IconButton::showNames());      // 4.1.0: each picture button's name written in it
    {
        juce::PopupMenu style;                                                   // the look of the whole program: the desk, or the illuminated manuscript
        for (int i = 0; i < 2; ++i) style.addItem (20 + i, theme::styleName (i), true, theme::styleIndex() == i);
        m.addSubMenu ("UI style", style);
    }
    m.addCustomItem (11, std::make_unique<desk::SwatchRow> (desk::themeIndex(), picked), nullptr, "Colour theme");
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&projectButton), [this, workKey, picked] (int r)
    {
        if (r == 22)
        {
            juce::Component::SafePointer<MainComponent> safe (this);
            juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::WarningIcon).withTitle ("Go back to the last save")
                                              .withMessage ("Everything you have done in \"" + app.project.name + "\" since you last saved it is let go of: its take windows, edits and mixers go back to how they were then.\n\n"
                                                            "New recordings are always kept. This cannot be undone.")
                                              .withButton ("Go back to the last save").withButton ("Cancel"),
                                          [safe] (int a)
                                          {
                                              if (safe == nullptr || a != 1) return;
                                              if (safe->app.goBackToLastSave()) safe->app.setNotice ("Back at your last save.");
                                              else showError ("Go back to the last save", "That could not be done just now (a recording or a fix that is being tried out is in the way, or the new takes could not be saved: see the log).");
                                          });
            return;
        }
        if (r == 24) { togglePostFaderSlots (app); return; }
        if (r == 27)                                                             // 4.1.0 (the take and edit windows see the change on their next tick and lay out again)
        {
            IconButton::showNames() = ! IconButton::showNames();
            if (auto* st = app.props.getUserSettings()) { st->setValue ("buttonNames", IconButton::showNames()); app.props.saveIfNeeded(); }
            app.setNotice (IconButton::showNames() ? "Names on buttons: on - each picture button in the take and edit windows has its name under its picture."
                                                   : "Names on buttons: off - the take and edit windows' buttons are pictures only, and smaller.");
            return;
        }
        if (r == 26) { if (app.showAudioSettings) app.showAudioSettings(); return; }
        if (r == 29) { showCpuCoresPanel (app); return; }
        if (r == 30) { if (app.showCpuMonitor) app.showCpuMonitor(); return; }
        if (r == 11) { if (*picked >= 0) pickColour (*picked); return; }
        if (r == 20 || r == 21) { pickStyle (r - 20); return; }
        if (r == 12) { chooseBackupFolder(); return; }
        if (r == 14) { if (app.showSurfacePanel) app.showSurfacePanel(); return; }
        if (r == 23) { rxlink::showProgramsMenu (app, &projectButton); return; }
        if (r == 16) { if (app.showHotKeys) app.showHotKeys(); return; }
        if (r == 17) { if (app.showRecordMonitor) app.showRecordMonitor(); return; }
        if (r == 19) { app.askUnignoreMissingAudio(); return; }
        if (r == 18) { app.askProjectRate ("Choose the sample rate this project records and plays at (it can be changed only while the project has no takes).", true); return; }
        if (r == 15) { exportTakeSheet (app, juce::Uuid::null()); return; }
        if (r == 13)
        {
            app.engine.setBackupFolder ({});
            if (auto* st = app.props.getUserSettings()) { st->setValue ("backupFolder", juce::String()); app.props.saveIfNeeded(); }
            app.setNotice ("Takes are recorded to the main drive only.");
            return;
        }
        if (r == 8) { app.redrawWaveforms (app.audioFilesOfWindow (workKey)); return; }
        if (r == 9) { fixtools::importAaf (app, this); return; }
        if (r == 25) { fixtools::gatherAudio (app, this); return; }
        if (r == 28) { fixtools::importSession (app, this); return; }                    // 4.7.0
        if (r == 10) { closeProjectDialog(); return; }
        if (r == 1) newProjectDialog();
        else if (r == 2) openProjectDialog();
        else if (r == 3)
        {
            if (app.saveHold > 0) { showError ("A fix is being tried out", "A ReTouch or Pitch window is still trying something out. Write it back or close it first, then save."); return; }   // (3.27.1)
            app.saveNow (false, nullptr, true);                           // (3.19.0: a save the person asked for keeps every window)
        }
        else if (r == 6) fixtools::copyProject (app, this, true);
        else if (r == 7) fixtools::copyProject (app, this, false);
        else if (r == 4) app.project.projectFile.getParentDirectory().revealToUser();
        else if (r == 5)
        {
            auto* aw = new juce::AlertWindow ("Rename project", "Project name:", juce::MessageBoxIconType::NoIcon, place::anchor());
            aw->addTextEditor ("n", app.project.name);
            aw->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
            aw->addButton ("Close", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            aw->enterModalState (true, juce::ModalCallbackFunction::create ([this, aw] (int res)
            {
                if (res == 1 && aw->getTextEditorContents ("n").isNotEmpty()) { app.project.name = aw->getTextEditorContents ("n"); app.project.changed(); }
                delete aw;
            }));
        }
    });
}

void MainComponent::chooseBackupFolder()
{
    const auto current = app.engine.getBackupFolder();
    chooser = std::make_unique<juce::FileChooser> ("Choose a folder on the second drive (every take is copied there while it records, in a folder named after the project)",
                                                   current != juce::File() ? current : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& fc)
    {
        const auto dir = fc.getResult();
        if (dir == juce::File() || ! dir.isDirectory()) return;
        const auto main = app.project.projectFile.getParentDirectory();
        if (app.hasProject() && (dir == main || dir.isAChildOf (main)))
        {
            showError ("Second recording drive", "Choose a folder outside the project's own folder, ideally on another drive: the copy is there in case the main drive fails.");
            return;
        }
        app.engine.setBackupFolder (dir);
        if (auto* st = app.props.getUserSettings()) { st->setValue ("backupFolder", dir.getFullPathName()); app.props.saveIfNeeded(); }
        app.setNotice ("Every take is now also copied to " + dir.getFullPathName() + " while it records.");
    });
}

void MainComponent::pickStyle (int style)
{
    if (style == theme::styleIndex()) return;
    applyStyle (style);                                              // every window takes the new look
    if (auto* st = app.props.getUserSettings()) { st->setValue ("uiStyle", theme::styleIndex()); app.props.saveIfNeeded(); }
    for (auto* r : inputRows) r->refreshFromModel();
    for (auto* r : outputRows) r->refreshFromModel();
    resized(); repaint();
    if (menuStrip != nullptr) menuStrip->repaint();
    for (StatusFlag* f : { static_cast<StatusFlag*> (&flagPre), &flagCr, &flagPb }) f->repaint();
    for (auto* f : { &flagT, &flagE, &flagM }) f->repaint();
    for (auto* b : { &projectBox, &rateBox, &depthBox, &diskBox }) b->repaint();
}

void MainComponent::pickColour (int index)
{
    applyDeskColour (index);                                         // every window takes the new colour
    if (auto* st = app.props.getUserSettings()) { st->setValue ("deskColour", desk::themeIndex()); app.props.saveIfNeeded(); }
    for (auto* r : inputRows) r->refreshFromModel();
    for (auto* r : outputRows) r->refreshFromModel();
    repaint();
    if (menuStrip != nullptr) menuStrip->repaint();
    for (StatusFlag* f : { static_cast<StatusFlag*> (&flagPre), &flagCr, &flagPb }) f->repaint();
    for (auto* f : { &flagT, &flagE, &flagM }) f->repaint();
    for (auto* b : { &projectBox, &rateBox, &depthBox, &diskBox }) b->repaint();
}

void MainComponent::closeProjectDialog()
{
    if (! app.hasProject()) return;
    if (app.engine.isRecording()) { showError ("Recording", "Stop recording first."); return; }
    juce::Component::SafePointer<MainComponent> safe (this);
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle ("Close project")
                                      .withMessage ("Do you want to save \"" + app.project.name + "\" before closing it?\n\n"
                                                    "\"Close without saving\" lets go of everything since your last save (new recordings are always kept). Fermata stays open, ready for a new or another project.")
                                      .withButton ("Save and close").withButton ("Close without saving").withButton ("Cancel"),
                                  [safe] (int r)
                                  {
                                      if (safe == nullptr) return;
                                      if (r == 1) safe->app.closeProject (true);
                                      else if (r == 2) safe->app.closeProject (false);
                                  });
}

void MainComponent::newProjectDialog()
{
    if (app.engine.isRecording()) { showError ("Recording", "Stop recording first."); return; }
    auto start = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Fermata");
    start.createDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Where do you want to save your project? Choose the place, then type a name: a folder with that name is created there and everything goes inside it", start.getChildFile ("New project.fermata"), "*.fermata;*.takedaw");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File()) return;
        const auto name = f.getFileNameWithoutExtension();
        auto folder = f.getParentDirectory().getChildFile (name);
        // 3.46.1: a project of this name is already there: said now, before the sample rate is asked for (see AppContext::newProjectProblem)
        if (const auto problem = AppContext::newProjectProblem (folder.getChildFile (name + ".fermata")); problem.isNotEmpty()) { showError ("New project", problem); return; }
        // 3.9.0: the sample rate is chosen on purpose, nothing picked to begin with (a 48 kHz project made by accident instead of a 96 kHz one)
        juce::Component::SafePointer<MainComponent> safe (this);
        chooseProjectRate (app, "Sample rate for \"" + name + "\"", "Choose the sample rate this project records and plays at. Every take in it is recorded at this "
                           "rate; it cannot be changed once the project has takes.", 0.0, "Create the project", true,
                           [safe, folder, name] (double rate)
        {
            if (safe == nullptr || rate <= 0.0) return;                      // (Cancel: no project is made)
            safe->app.newProject (folder.getChildFile (name + ".fermata"), rate);
        }, this);
    });
}

void MainComponent::openProjectDialog()
{
    if (app.engine.isRecording()) { showError ("Recording", "Stop recording first."); return; }
    auto start = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Fermata");
    chooser = std::make_unique<juce::FileChooser> ("Open a project (or a project's .bak: the save before)", start, "*.fermata;*.takedaw;*.fermata.bak;*.takedaw.bak");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (! f.existsAsFile()) return;
        if (! f.hasFileExtension ("bak")) { app.openProject (f); return; }
        // a .bak: the project as it was saved the time before. It is put back as the project file (the current one is kept beside it, nothing is deleted)
        const auto target = filesync::projectFileForBackup (f);
        if (target == juce::File()) { showError ("Open", f.getFileName() + " is not the backup of a project file (that would be called Name.fermata.bak)."); return; }
        const auto when = f.getLastModificationTime().formatted ("%d %b %Y, %H:%M");
        confirmAsync ("Open the save before",
                      f.getFileName() + " is " + target.getFileNameWithoutExtension() + " as it was saved at " + when + ".\n\n"
                      "Fermata puts it back as the project file and opens it. The project file there now is kept beside it as \""
                      + target.getFileNameWithoutExtension() + " (replaced <date> <time>)" + target.getFileExtension() + ".bak\": nothing is deleted, "
                      "and opening that file the same way goes back.\n\n"
                      "The take windows, edits and mixers have files of their own, which are not changed: they open as they are now.",
                      "Open the save before", [this, f] { app.openBackupProject (f); });
    });
}

void MainComponent::importWindowFileDialog (bool isEdit)
{
    if (app.engine.isRecording()) { showError ("Recording", "Stop recording first."); return; }
    auto start = app.project.projectFolder().getChildFile (isEdit ? "Edit Windows" : "Take Windows");
    if (! start.isDirectory()) start = app.project.projectFolder();
    chooser = std::make_unique<juce::FileChooser> (isEdit ? "Choose an edit file (.fmedit, or its .bak: the save before)" : "Choose a take window file (.fmtake, or its .bak: the save before)", start,
                                                   isEdit ? "*.fmedit;*.fmedit.bak" : "*.fmtake;*.fmtake.bak");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, isEdit] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (! f.existsAsFile()) return;
        juce::String msg; juce::Uuid id; int missing = 0;
        if (! app.project.importWindowFile (f, msg, &id, &missing)) { showError ("Import", msg); return; }
        app.saveNow();
        if (missing == 0)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Imported", msg, {}, place::anchor());
            if (isEdit) { if (app.showEdit) app.showEdit (id); } else if (app.showTakeWindow) app.showTakeWindow (id);
            return;
        }
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle ("Imported - audio not found")
                                          .withMessage (msg + "\n\nDo you want to point Fermata at the folder that holds the audio files? It looks in that folder and all the folders inside it, by file name; "
                                                        "a file that was renamed is taken when its length, sample rate, bit depth and channels say it is the one.")
                                          .withButton ("Find the audio files...").withButton ("Later"),
                                      [this, isEdit, id] (int r)
        {
            if (r != 1) { if (isEdit) { if (app.showEdit) app.showEdit (id); } else if (app.showTakeWindow) app.showTakeWindow (id); return; }
            relinkAudioDialog (isEdit, id);
        });
    });
}

void MainComponent::relinkAudioDialog (bool isEdit, const juce::Uuid& openAfter)
{
    auto openIt = [this, isEdit, openAfter]
    {
        if (openAfter.isNull()) return;
        if (isEdit) { if (app.showEdit) app.showEdit (openAfter); } else if (app.showTakeWindow) app.showTakeWindow (openAfter);
    };
    if (app.engine.isRecording()) { showError ("Recording", "Stop recording first."); return; }
    int missing = 0;
    {   // every file is asked about here (the quick check at the open trusts the takes found whole last time: a file gone from one of those shows up only now)
        size_t takes = 0; for (auto& w : app.project.takeWindows) takes += w->groups.size();
        std::unique_ptr<busy::Scope> wait;
        if (takes > 300) wait = std::make_unique<busy::Scope> ("Checking the audio files", "Looking for every audio file the project uses");   // (thousands of files: a moment)
        missing = app.project.missingAudioCount();
    }
    if (missing == 0)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Audio files", "Nothing is missing: every audio file this project uses is where the project expects it.", {}, place::anchor());
        openIt();
        return;
    }
    chooser = std::make_unique<juce::FileChooser> ("Choose the folder that holds the audio files (it and all the folders inside it are searched)", app.project.projectFolder(), "*");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this, openIt] (const juce::FileChooser& fc)
    {
        auto folder = fc.getResult();
        if (folder.isDirectory() && app.engine.isRecording()) { showError ("Recording", "A recording started while the folder was being chosen. Stop it, then choose the folder again."); openIt(); return; }
        if (folder.isDirectory())
        {
            app.stopPlayback();
            Project::RelinkReport rep;
            {
                busy::Scope wait ("Finding the audio files", "Listing the audio files in " + folder.getFileName());
                rep = app.project.relinkAudio (folder, [] (const juce::String& what, double p) { busy::step (what, p); });
            }
            if (rep.byName + rep.renamed > 0) app.saveNow();
            juce::String text = rep.summary();
            if (! rep.found.isEmpty())
            {
                text << "\n\nFound:\n";
                for (int i = 0; i < rep.found.size() && i < 12; ++i) text << "   " << rep.found[i] << "\n";
                if (rep.found.size() > 12) text << "   ... and " << juce::String (rep.found.size() - 12) << " more (every one is in the log)\n";
            }
            if (! rep.unsureLines.isEmpty())
            {
                text << "\nFits several files - give the right one its old name, or move the others out of the folder, then search again:\n";
                for (int i = 0; i < rep.unsureLines.size() && i < 8; ++i) text << "   " << rep.unsureLines[i] << "\n";
                if (rep.unsureLines.size() > 8) text << "   ... and " << juce::String (rep.unsureLines.size() - 8) << " more (every one is in the log)\n";
            }
            if (! rep.missing.isEmpty())
            {
                text << "\nStill missing (choose another folder from the same menu, \"Find missing audio files...\"):\n";
                for (int i = 0; i < rep.missing.size() && i < 8; ++i) text << "   " << rep.missing[i] << "\n";
                if (rep.missing.size() > 8) text << "   ... and " << juce::String (rep.missing.size() - 8) << " more (every one is in the log)\n";
            }
            if (rep.byName + rep.renamed > 0) text << "\nThe project was saved with the files found. Ctrl+Z does not undo this; the save before it is the project's .bak file.\n";
            const bool allGood = rep.unsure == 0 && rep.stillMissing == 0;
            juce::AlertWindow::showMessageBoxAsync (allGood ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon, "Audio files", text, {}, place::anchor());
        }
        openIt();
    });
}

void MainComponent::showTakesMenu()
{
    juce::PopupMenu m, del;
    int i = 1;
    for (auto& w : app.project.takeWindows) { m.addItem (i, "Open: " + w->name); del.addItem (2000 + i, w->name); ++i; }
    m.addSeparator();
    m.addItem (1000, "New take window...");
    m.addItem (1001, "Import a take window file (.fmtake, or its .bak)...");
    m.addItem (1002, "Find missing audio files...");
    m.addItem (1003, "Import a take list (PDF): the takes' bars and notes...", i > 1);          // 3.85.0 (TakeListWindow.h)
    if (i > 1) { m.addSeparator(); m.addSubMenu ("Delete a take window", del); }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&takesButton), [this] (int r)
    {
        if (r == 1000)
        {
            auto& w = app.project.addTakeWindow ("Piece " + juce::String ((int) app.project.takeWindows.size() + 1));
            app.recordTarget = w.id;
            if (app.showTakeWindow) app.showTakeWindow (w.id);
        }
        else if (r == 1001) importWindowFileDialog (false);
        else if (r == 1002) relinkAudioDialog (false, juce::Uuid::null());
        else if (r == 1003) importTakeListDialog (app);
        else if (r > 2000 && (size_t) (r - 2000) <= app.project.takeWindows.size())
        {
            const auto id = app.project.takeWindows[(size_t) r - 2001]->id; const auto nm = app.project.takeWindows[(size_t) r - 2001]->name;
            confirmAsync ("Delete take window",
                          "Do you really want to delete the take window \"" + nm + "\" and its file?\n\nThe take window is removed from this project and its .fmtake file goes to the recycle bin. "
                          "Your audio recordings are NOT deleted, and edits already made from it keep working.\n\nThis cannot be undone with Ctrl+Z.",
                          "Yes, I do want to delete it", [this, id] { app.deleteWindowAndFile (false, id); });
        }
        else if (r >= 1 && (size_t) r <= app.project.takeWindows.size() && app.showTakeWindow)
            app.showTakeWindow (app.project.takeWindows[(size_t) r - 1]->id);
    });
}

void MainComponent::showEditsMenu()
{
    juce::PopupMenu m, del;
    int i = 1;
    for (auto& e : app.project.edits) { m.addItem (i, "Open: " + e->name); del.addItem (2000 + i, e->name); ++i; }
    m.addSeparator();
    m.addItem (1000, "New empty edit");
    m.addItem (1001, "Import an edit file (.fmedit, or its .bak)...");
    m.addItem (1002, "Find missing audio files...");
    if (i > 1) { m.addSeparator(); m.addSubMenu ("Delete an edit", del); }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&editsButton), [this] (int r)
    {
        if (r == 1000)
        {
            auto& e = app.makeEdit ("Edit " + juce::String ((int) app.project.edits.size() + 1));
            if (app.showEdit) app.showEdit (e.id);
        }
        else if (r == 1001) importWindowFileDialog (true);
        else if (r == 1002) relinkAudioDialog (true, juce::Uuid::null());
        else if (r > 2000 && (size_t) (r - 2000) <= app.project.edits.size())
        {
            const auto id = app.project.edits[(size_t) r - 2001]->id; const auto nm = app.project.edits[(size_t) r - 2001]->name;
            bool inMastering = false;
            for (auto& it : app.project.mastering.items) if (it.editId == id) inMastering = true;
            confirmAsync ("Delete edit",
                          "Do you really want to delete the edit \"" + nm + "\" and its file?\n\nThe edit is removed from this project" + (inMastering ? ", and from the Exports list," : "") +
                          " and its .fmedit file goes to the recycle bin. Your audio recordings are NOT deleted.\n\nThis cannot be undone with Ctrl+Z.",
                          "Yes, I do want to delete it", [this, id] { app.deleteWindowAndFile (true, id); });
        }
        else if (r >= 1 && (size_t) r <= app.project.edits.size() && app.showEdit)
            app.showEdit (app.project.edits[(size_t) r - 1]->id);
    });
}

void MainComponent::rebuildAuditionBar()
{
    auditionButtons.clear();
    const auto& mx = app.project.mixers;
    for (size_t i = 1; i < (size_t) app.project.cueEnd(); ++i)
    {
        auto* b = auditionButtons.add (new juce::TextButton());
        const auto id = mx[i]->id;
        b->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffd9822b));
        b->setTooltip ("Listen to this mixer on your own outputs, and edit it, until you press this again");
        b->onClick = [this, id] { app.setAudition (id); if (app.isAuditioning (id) && app.showMixer) app.showMixer (id); };
        addAndMakeVisible (b);
    }
    auditionCaption.setText (auditionButtons.isEmpty() ? juce::String() : "Audition a cue mixer:", juce::dontSendNotification);
    addAndMakeVisible (auditionCaption);
    for (int i = 0; i < auditionButtons.size(); ++i)
    {
        auto& m = *mx[(size_t) i + 1];
        const bool on = app.isAuditioning (m.id);
        auditionButtons[i]->setButtonText ((on ? "AUDITIONING: " : "") + m.name + " Audition");
        auditionButtons[i]->setToggleState (on, juce::dontSendNotification);
    }
    resized();
}

void MainComponent::showMixersMenu()
{
    juce::PopupMenu m;
    const int ce = app.project.cueEnd();
    for (int i = 0; i < ce; ++i) m.addItem (i + 1, "Open: " + app.project.mixers[(size_t) i]->name + (i == 0 ? "   (processing mixer, key M)" : "   (cue mixer)"));
    if (ce < (int) app.project.mixers.size())
    {
        m.addSeparator();
        m.addSectionHeader ("Edit mixers (each Edit plays through its own)");
        for (int i = ce; i < (int) app.project.mixers.size(); ++i) m.addItem (i + 1, "Open: " + app.project.mixers[(size_t) i]->name + "   (edit mixer)");
    }
    m.addSeparator();
    m.addItem (1000, "New cue mixer");
    m.addItem (1001, "Import a mixer file (.fmmix) as a new mixer...");
    if (ce > 1)
    {
        juce::PopupMenu del;
        for (int k = 1; k < ce; ++k) del.addItem (2000 + k, app.project.mixers[(size_t) k]->name);
        m.addSubMenu ("Delete a cue mixer", del);
    }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&mixersButton), [this] (int r)
    {
        if (r > 2000 && r - 2000 < app.project.cueEnd() && (size_t) (r - 2000) < app.project.mixers.size())      // (3.46.1: only ever a cue mixer - the list is looked at again, now that the menu has closed)
        {
            const auto id = app.project.mixers[(size_t) (r - 2000)]->id;
            confirmAsync ("Delete cue mixer", "Delete the cue mixer '" + app.project.mixers[(size_t) (r - 2000)]->name + "'?\n\nIts levels, sends and plug-ins are lost. Nothing else is touched.", "Delete", [this, id] { app.deleteMixer (id); });
            return;
        }
        if (r == 1001)
        {
            if (app.engine.isRecording()) { showError ("Recording", "Stop recording first."); return; }
            auto start = app.project.projectFolder().getChildFile ("Mixer Windows");
            if (! start.isDirectory()) start = app.project.projectFolder();
            chooser = std::make_unique<juce::FileChooser> ("Choose a mixer file (.fmmix)", start, "*.fmmix");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
            {
                auto f = fc.getResult();
                if (! f.existsAsFile()) return;
                juce::String msg;
                if (! app.project.importMixerFile (f, msg)) { showError ("Import", msg); return; }
                app.saveNow();
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Imported", msg, {}, place::anchor());
            });
            return;
        }
        if (r == 1000)
        {
            auto& mx = app.project.addMixer ("Cue mixer " + juce::String (app.project.cueEnd()));
            if (app.showMixer) app.showMixer (mx.id);
        }
        else if (r >= 1 && (size_t) r <= app.project.mixers.size() && app.showMixer)
            app.showMixer (app.project.mixers[(size_t) r - 1]->id);
    });
}

// ---------------------------------------------------------------------------------------------------------------- LTC menus
void MainComponent::showLtcInMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("LTC input (timecode as audio)");
    m.addItem (1, "None", true, app.project.ltcInput < 0);
    const int n = juce::jmin ((int) app.project.inputs.size(), AudioEngine::kLtcFromMidi);
    for (int i = 0; i < n; ++i) m.addItem (100 + i, "Input " + juce::String (i + 1) + "  -  " + app.project.inputLabel (i), true, app.project.ltcInput == i);
    // 3.56.0: or as MIDI timecode, on a MIDI port (a Hapi's or Horus's LTC_in, through rtpMIDI): fermata makes LTC from it for the LTC track
    m.addSectionHeader ("Or as MIDI timecode (MTC), on a MIDI port");
    auto ports = AudioEngine::midiInputNames();
    const bool midiIn = app.project.ltcInput == AudioEngine::kLtcFromMidi;
    if (midiIn && app.project.ltcInPort.isNotEmpty() && ! ports.contains (app.project.ltcInPort)) ports.add (app.project.ltcInPort);       // (chosen, not there now)
    if (ports.isEmpty()) m.addItem (3, "(no MIDI input ports - for a Hapi, connect its LTC_in in rtpMIDI, then restart fermata)", false);
    for (int i = 0; i < ports.size(); ++i) m.addItem (1000 + i, ports[i], true, midiIn && app.project.ltcInPort == ports[i]);
    // 3.67.0: the offset of MIDI timecode - how late it arrives (the network, rtpMIDI) - typed, or measured against the same timecode as LTC on an input
    {
        const double off = app.mtcInOffsetMs();
        m.addItem (5, "MIDI timecode offset: " + juce::String (off > 0.0 ? "+" : "") + juce::String (off, 1) + " ms  (type it...)", midiIn);
        juce::PopupMenu mm;
        mm.addItem (6, "Feed the same timecode to the MIDI port and, as LTC, to one of these inputs; then choose that input:", false);
        for (int i = 0; i < n; ++i) mm.addItem (2000 + i, "Input " + juce::String (i + 1) + "  -  " + app.project.inputLabel (i));
        m.addSubMenu ("Measure the offset against LTC on an input", mm, midiIn && n > 0);
    }
    m.addSeparator();
    m.addItem (2, "It is recorded with every take, on the track named LTC (show it with the LTC triangle in the take and edit windows)", false);
    m.addItem (4, "MIDI timecode is made into LTC for that track, placed by when it arrives and by the offset: measure the offset once for your set-up", false);
    juce::Component::SafePointer<MainComponent> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&ltcInLamp).withMinimumWidth (320), [safe, ports] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& p = safe->app.project;
        if (r == 1) { p.ltcInPort = {}; safe->app.setLtcInput (-1); }
        else if (r == 5) safe->typeMtcOffset();
        else if (r >= 2000) safe->measureMtcOffset (r - 2000);
        else if (r >= 1000 && r - 1000 < ports.size()) { p.ltcInPort = ports[r - 1000]; safe->app.setLtcInput (AudioEngine::kLtcFromMidi); }
        else if (r >= 100 && r < 1000) { p.ltcInPort = {}; safe->app.setLtcInput (r - 100); }
    });
}

// 3.67.0: the offset of MIDI timecode coming in. What it is: the LTC track's timecode is made from the MIDI timecode by when each message arrives,
// and the messages arrive a little late (the Hapi's own work, the network, rtpMIDI: a few milliseconds, the same every time). The offset is that
// lateness, added back. It belongs to the computer and its network, not to a project (AppContext::mtcInOffsetMs).
void MainComponent::typeMtcOffset()
{
    auto* aw = new juce::AlertWindow ("MIDI timecode offset",
                                      "How late the MIDI timecode arrives, in milliseconds. The LTC track's timecode is moved later by this much "
                                      "(a number below 0 moves it earlier).\n\nIt is best measured: LTC IN > Measure the offset against LTC on an input.",
                                      juce::MessageBoxIconType::NoIcon, place::anchor());
    aw->addTextEditor ("ms", juce::String (app.mtcInOffsetMs(), 2), "Offset in ms");
    aw->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw] (int res)
    {
        if (res != 1 || safe == nullptr) return;
        const auto text = aw->getTextEditorContents ("ms").trim().replaceCharacter (',', '.');
        if (text.isEmpty() || ! text.containsOnly ("+-.0123456789")) { safe->app.setNotice ("That is not a number of milliseconds. The offset was left as it was."); return; }
        const double ms = text.getDoubleValue();
        if (std::abs (ms) > 500.0) { safe->app.setNotice ("The offset can be half a second at most. It was left as it was."); return; }
        safe->app.setMtcInOffsetMs (ms);
        safe->app.setNotice ("MIDI timecode offset: " + juce::String (ms, 2) + " ms");
    }), true);
}

void MainComponent::measureMtcOffset (int inputChannel)
{
    if (app.project.ltcInput != AudioEngine::kLtcFromMidi) return;
    const juce::String inName = "input " + juce::String (inputChannel + 1);
    app.engine.setLtcCompareInput (inputChannel);
    auto* aw = new juce::AlertWindow ("Measuring the MIDI timecode offset",
                                      "Listening for 8 seconds to the MIDI timecode and to the LTC on " + inName + ".\n\nBoth must carry the same timecode, running, for all of that time.",
                                      juce::MessageBoxIconType::NoIcon, place::anchor());
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<MainComponent> safe (this);
    juce::Component::SafePointer<juce::AlertWindow> box (aw);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, inName] (int res)
    {
        if (safe == nullptr) return;
        const auto r = safe->app.engine.ltcCompareResult();
        safe->app.engine.setLtcCompareInput (-1);
        if (res != 2) return;                                                       // (cancelled)
        const double was = safe->app.mtcInOffsetMs(), by = 1000.0 * r.mean, now = was + by, spread = 1000.0 * r.spread;
        juce::Logger::writeToLog ("MIDI timecode in, measured against the LTC on " + inName + ": " + juce::String (r.frames) + " frames, the LTC made from MIDI "
                                  + juce::String (by, 3) + " ms behind (below 0: ahead), steady to " + juce::String (spread, 3) + " ms, with the offset at " + juce::String (was, 2) + " ms");
        auto say = [&] (const juce::String& text)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "MIDI timecode offset", text, "OK", place::anchor());
        };
        if (r.frames < 50)
        {
            say ("Nothing could be compared: " + juce::String (r.frames == 0 ? "no LTC was read on " + inName + ", or no MIDI timecode was arriving, or the two were not the same timecode"
                                                                               : "only " + juce::String (r.frames) + " frames of LTC were read on " + inName + " (it should be about 200)")
                 + ".\n\nThe offset was left at " + juce::String (was, 1) + " ms.");
            return;
        }
        if (std::abs (now) > 100.0)
        {
            say ("The LTC made from the MIDI timecode and the LTC on " + inName + " are " + juce::String (std::abs (by), 0) + " ms apart. That is more than a network's delay: "
                 "they do not look like the same timecode from the same source.\n\nThe offset was left at " + juce::String (was, 1) + " ms.");
            return;
        }
        juce::String text = "Over " + juce::String (r.frames) + " frames, the LTC made from the MIDI timecode was "
                            + (std::abs (by) < 0.05 ? juce::String ("level with") : juce::String (std::abs (by), 1) + (by > 0.0 ? " ms behind" : " ms ahead of"))
                            + " the LTC on " + inName + " (steady to within " + juce::String (juce::jmax (0.1, 2.0 * spread), 1) + " ms).\n\n"
                            + "The offset is " + juce::String (was, 1) + " ms now. At " + juce::String (now, 1) + " ms the two agree.";
        if (spread > 2.0) text += "\n\nThe two did not stay a steady distance apart, so this figure is rough: measure again, and if it is the same again, the network is the cause.";
        auto* ask = new juce::AlertWindow ("MIDI timecode offset", text, juce::MessageBoxIconType::NoIcon, place::anchor());
        ask->addButton ("Set the offset to " + juce::String (now, 1) + " ms", 1, juce::KeyPress (juce::KeyPress::returnKey));
        ask->addButton ("Leave it at " + juce::String (was, 1) + " ms", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        ask->enterModalState (true, juce::ModalCallbackFunction::create ([safe, now] (int res2)
        {
            if (res2 != 1 || safe == nullptr) return;
            safe->app.setMtcInOffsetMs (now);
            safe->app.setNotice ("MIDI timecode offset: " + juce::String (now, 1) + " ms");
        }), true);
    }), true);
    juce::Timer::callAfterDelay (8000, [box] { if (box != nullptr && box->isCurrentlyModal()) box->exitModalState (2); });
}

static bool parseTimecodeText (const juce::String& text, double fps, double& seconds)
{
    juce::StringArray p; p.addTokens (text.trim(), ":;.", "");
    p.removeEmptyStrings();
    if (p.size() != 4) return false;
    const int h = p[0].getIntValue(), mi = p[1].getIntValue(), s = p[2].getIntValue(), f = p[3].getIntValue();
    if (h < 0 || h > 23 || mi < 0 || mi > 59 || s < 0 || s > 59 || f < 0 || f > 59) return false;
    seconds = h * 3600.0 + mi * 60.0 + s + f / fps;
    return true;
}

void MainComponent::showLtcOutMenu()
{
    juce::PopupMenu m;
    m.addSectionHeader ("LTC output");
    m.addItem (1, "Send LTC", app.project.ltcOutput >= 0 || app.project.ltcOutPort.isNotEmpty(), app.project.ltcOutOn);
    juce::PopupMenu outs;
    outs.addItem (50, "None", true, app.project.ltcOutput < 0);
    for (int i = 0; i < (int) app.project.outputs.size(); ++i) outs.addItem (200 + i, "Output " + juce::String (i + 1) + "  -  " + app.project.outputLabel (i), true, app.project.ltcOutput == i);
    m.addSubMenu ("Output channel (route it in Aneman to the Hapi TC output)", outs);
    // 3.56.0: and/or as MIDI timecode on a MIDI port (a Hapi's or Horus's LTC_out, through rtpMIDI, which plays it out as LTC)
    juce::PopupMenu mo;
    auto ports = AudioEngine::midiOutputNames();
    if (app.project.ltcOutPort.isNotEmpty() && ! ports.contains (app.project.ltcOutPort)) ports.add (app.project.ltcOutPort);
    mo.addItem (60, "None", true, app.project.ltcOutPort.isEmpty());
    for (int i = 0; i < ports.size(); ++i) mo.addItem (400 + i, ports[i], true, app.project.ltcOutPort == ports[i]);
    mo.addSeparator();
    mo.addItem (61, "MIDI timecode has no codes for 23.976 and 29.97 non-drop: they go as 24 and 30 (the frames come at the right speed)", false);
    m.addSubMenu ("MIDI timecode (MTC) port", mo);
    juce::PopupMenu fm;
    for (int c : { 1, 0, 3, 2, 4, 5 }) fm.addItem (10 + c, LtcGenerator::formatName (c) + (c == 2 ? "  (drop-frame)" : ""), true, app.project.ltcOutFormat == c);
    m.addSubMenu ("Frame rate", fm);
    juce::PopupMenu sm;
    sm.addItem (20, "The time of day on this computer", true, app.project.ltcOutStartMode == 0);
    sm.addItem (21, "00:00:00:00", true, app.project.ltcOutStartMode == 1 && app.project.ltcOutStartSeconds < 0.5);
    sm.addItem (22, "01:00:00:00", true, app.project.ltcOutStartMode == 1 && std::abs (app.project.ltcOutStartSeconds - 3600.0) < 0.5);
    sm.addItem (23, "Type a start time...");
    m.addSubMenu ("Starts at", sm);
    m.addItem (3, "Restart now", app.project.ltcOutOn);
    juce::Component::SafePointer<MainComponent> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&ltcOutLamp).withMinimumWidth (260), [safe, ports] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& a = safe->app; auto& p = a.project;
        if (r == 1) p.ltcOutOn = ! p.ltcOutOn;
        else if (r == 50) { p.ltcOutput = -1; p.ltcOutOn = p.ltcOutOn && p.ltcOutPort.isNotEmpty(); }
        else if (r == 60) { p.ltcOutPort = {}; p.ltcOutOn = p.ltcOutOn && p.ltcOutput >= 0; }
        else if (r >= 400 && r - 400 < ports.size()) { p.ltcOutPort = ports[r - 400]; p.ltcOutOn = true; }
        else if (r >= 200) { p.ltcOutput = r - 200; p.ltcOutOn = true; }
        else if (r >= 10 && r < 20) p.ltcOutFormat = r - 10;
        else if (r == 20) p.ltcOutStartMode = 0;
        else if (r == 21 || r == 22) { p.ltcOutStartMode = 1; p.ltcOutStartSeconds = r == 21 ? 0.0 : 3600.0; }
        else if (r == 23)
        {
            auto* aw = new juce::AlertWindow ("LTC start time", "Type the timecode the LTC starts at (hours:minutes:seconds:frames):", juce::MessageBoxIconType::NoIcon, place::anchor());
            aw->addTextEditor ("tc", "01:00:00:00", "Start");
            aw->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
            aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
            aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw] (int res)
            {
                if (res == 1 && safe != nullptr)
                {
                    double sec = 0.0; double fps = 25.0; int n = 0; bool d = false; LtcGenerator::formatInfo (safe->app.project.ltcOutFormat, fps, n, d);
                    if (parseTimecodeText (aw->getTextEditorContents ("tc"), fps, sec))
                    { safe->app.project.ltcOutStartMode = 1; safe->app.project.ltcOutStartSeconds = sec; safe->app.project.markDirty(); safe->app.applyLtc (true); }
                    else safe->app.setNotice ("That is not a timecode. Type it like 01:00:00:00");
                }
            }), true);
            return;
        }
        p.markDirty();
        a.applyLtc (r == 3 || r == 20 || r == 21 || r == 22);
    });
}
} // namespace td
