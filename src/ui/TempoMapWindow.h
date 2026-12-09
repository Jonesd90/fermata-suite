#pragma once
#include "AppContext.h"
#include "OutputPicker.h"
#include "FermataLookAndFeel.h"

namespace td
{
/** fermata 4.0.0 - a take window's Tempo map window (asked for on 5 and 6 December 2026; the map itself: src/core/TempoMap.h).

    The table: one line for each stretch of bars - how many bars, the time signature, the tempo, and (if the tempo is to change over those bars)
    the tempo it ends up at. A line whose tempo changes can have its change drawn by hand ("Custom speed change") on the graph, and smoothed.
    The selected lines can be listened to on their own; Start bar / End bar say what the take window's 0 key plays, and the map's Count-in
    (so many bars or beats, in the start bar's tempo and time signature or in its own) is played before it.
    The map is a file in the project's "Tempo maps" folder: the list at the top shows the ones there; Import copies one in from anywhere, Export
    writes this one out. What the click sounds like and where it goes is the take window's own (the same choices as the Click window).

    The map being worked on is kept by the program (AppContext::tempoWorkFor), not by this window: closing the window loses nothing, and the 0 key
    plays the map as it stands, saved or not. */
class TempoMapComponent : public juce::Component, private juce::Timer
{
public:
    TempoMapComponent (AppContext& a, const juce::Uuid& takeWindowId)
        : app (a), windowId (takeWindowId), outputs (a, [this]() -> std::vector<int>& { return click().outputs; }, [this] { settingsChanged(); }), graph (*this)
    {
        setWantsKeyboardFocus (true);
        auto caption = [this] (juce::Label& l, const juce::String& t)
        {
            l.setText (t, juce::dontSendNotification); l.setFont (juce::FontOptions (12.5f, juce::Font::bold)); l.setColour (juce::Label::textColourId, theme::text);
            l.setJustificationType (juce::Justification::centredLeft); addAndMakeVisible (l);
        };
        auto button = [this] (juce::TextButton& b, const juce::String& tip, std::function<void()> f)
        {
            b.setTooltip (tip); b.setWantsKeyboardFocus (false); b.onClick = std::move (f); addAndMakeVisible (b);
        };
        caption (mapCap, "Map"); caption (startCap, "Start bar"); caption (endCap, "End bar"); caption (countCap, "Count-in"); caption (soundCap, "Sound"); caption (quaverCap, "Quavers");
        caption (outCap, "Plays to"); caption (levelCap, "Level");

        mapBox.setTooltip ("The tempo maps in this project's \"Tempo maps\" folder. Choosing one makes it this take window's map.");
        mapBox.onChange = [this] { mapChosen(); };
        addAndMakeVisible (mapBox);
        button (newButton, "A new, empty map for this take window", [this] { leaveMap ([this] { app.loadTempoWork (windowId, {}); selected.clear(); rebuild(); }); });
        button (saveButton, "Save this map in the project's \"Tempo maps\" folder (a map that has no name yet is asked for one)", [this] { save (false, nullptr); });
        button (saveAsButton, "Save this map under another name: this take window then uses the copy, and the map it came from stays as it was", [this] { save (true, nullptr); });
        button (importButton, "Bring in a tempo map file from anywhere (another project, a colleague): it is copied into this project's \"Tempo maps\" folder and used here", [this] { importMap(); });
        button (exportButton, "Write this map to a file anywhere you choose, to send or to use in another project", [this] { exportMap(); });

        rowsView.setViewedComponent (&rowsHolder, false); rowsView.setScrollBarsShown (true, false);
        addAndMakeVisible (rowsView);
        button (addButton, "A new line after the last one (or after the selected line): the same bar and the tempo the line before it ends at", [this] { addLine(); });
        button (dupButton, "A copy of the selected line(s), straight after", [this] { duplicateLines(); });
        button (upButton, "Move the selected line up", [this] { moveLine (-1); });
        button (downButton, "Move the selected line down", [this] { moveLine (1); });
        button (delButton, "Delete the selected line(s)", [this] { deleteLines(); });
        customButton.setClickingTogglesState (true);
        customButton.setColour (juce::TextButton::buttonOnColourId, theme::accent);
        button (customButton, "Custom speed change: draw how the tempo gets from this line's tempo to its \"Tempo change\" tempo, by hand, on the graph below (select one line that has a tempo change). "
                              "Off: the change is even - every beat the same percentage faster or slower than the one before.", [this] { toggleCustom(); });
        button (smoothButton, "Smooth the drawn change out nicely (press again for more); its start and end stay where they are", [this] { if (auto* s = drawnSection()) { s->smoothCurve(); mapChanged(); } });
        button (evenButton, "Back to the even change (as a curve you can draw on)", [this] { if (auto* s = drawnSection()) { s->makeCurve(); mapChanged(); } });
        addAndMakeVisible (graph);

        for (auto* l : { &startBar, &endBar, &countAmount, &countSig, &countBpm })
        {
            l->setEditable (true, true, false); l->setColour (juce::Label::backgroundColourId, theme::field); l->setColour (juce::Label::textColourId, theme::text);
            l->setColour (juce::Label::outlineColourId, theme::border); l->setJustificationType (juce::Justification::centred); addAndMakeVisible (*l);
        }
        startBar.setTooltip ("The bar the 0 key starts the click at (click and type)");
        endBar.setTooltip ("The bar it plays to the end of, and then stops by itself. Empty or \"end\": the map's last bar.");
        startBar.onTextChange = [this]
        {
            auto& d = click();
            d.startBar = juce::jlimit (1, juce::jmax (1, map().totalBars()), startBar.getText().getIntValue());
            if (d.endBar > 0 && d.endBar < d.startBar) d.endBar = 0;                      // (an end before the start: to the map's end)
            settingsChanged();
        };
        endBar.onTextChange = [this] { const int v = endBar.getText().getIntValue(); click().endBar = v <= 0 || v >= map().totalBars() ? 0 : juce::jmax (click().startBar, v); settingsChanged(); };
        // the map's own count-in (6 December 2026): bars (or beats) heard before the start bar, in that bar's tempo and time signature or in its own
        countAmount.setTooltip ("How many bars (or beats) are counted in before the start bar. 0: no count-in.");
        countAmount.onTextChange = [this] { map().countIn.amount = juce::jmax (0, countAmount.getText().getIntValue()); mapChanged(); };
        countUnit.addItem ("bars", 1); countUnit.addItem ("beats", 2);
        countUnit.setTooltip ("Count in whole bars, or a number of beats. Beats end where a bar would: 2 beats of 4/4 are heard as the bar's 3rd and 4th.");
        countUnit.onChange = [this]
        {
            auto& c = map().countIn; const bool beats = countUnit.getSelectedId() == 2;
            if (beats == c.inBeats) return;
            int n, per, unit; double tempo; map().countInFor (click().startBar, n, per, unit, tempo);       // the same length, said the other way (1 bar of 4/4 = 4 beats)
            c.amount = beats ? n : (n + per - 1) / juce::jmax (1, per); c.inBeats = beats;
            mapChanged();
        };
        addAndMakeVisible (countUnit);
        countOwn.setTooltip ("Off: the count-in is in the tempo and time signature of the bar the click starts at. On: type the count-in's own time signature and tempo in the two boxes.");
        countOwn.onClick = [this]
        {
            auto& c = map().countIn;
            if (countOwn.getToggleState() && ! c.own) { int n, per, unit; double tempo; map().countInFor (click().startBar, n, per, unit, tempo); c.beatsPerBar = per; c.beatUnit = unit; c.bpm = tempo; }   // (it starts out as it was)
            c.own = countOwn.getToggleState();
            mapChanged();
        };
        addAndMakeVisible (countOwn);
        countSig.setTooltip ("The count-in's own time signature (4/4, 3/4, 6/8 ...)");
        countBpm.setTooltip ("The count-in's own tempo, in beats a minute");
        countSig.onTextChange = [this]
        {
            auto& c = map().countIn;
            const auto t = juce::StringArray::fromTokens (countSig.getText(), "/ ", "");
            if (t.size() >= 1 && t[0].getIntValue() > 0) c.beatsPerBar = t[0].getIntValue();
            if (t.size() >= 2 && t[1].getIntValue() > 0) c.beatUnit = t[1].getIntValue();
            mapChanged();
        };
        countBpm.onTextChange = [this] { const double v = countBpm.getText().replaceCharacter (',', '.').getDoubleValue(); if (v > 0.0) map().countIn.bpm = v; mapChanged(); };
        countNote.setFont (juce::FontOptions (12.0f)); countNote.setColour (juce::Label::textColourId, theme::dimText);
        addAndMakeVisible (countNote);
        button (playButton, "Start or stop the click: the count-in, then Start bar to End bar. The 0 key does the same while this window or its take window has the keyboard - "
                            "recording or not; stopping it does not stop a recording, and stopping the recording stops it.", [this] { play (false); });
        button (playLinesButton, "Listen to the selected line(s) only, straight in with no count-in: from the first bar of the first selected line to the last bar of the last one", [this] { play (true); });
        position.setFont (juce::FontOptions (13.0f, juce::Font::bold)); position.setColour (juce::Label::textColourId, theme::text);
        addAndMakeVisible (position);

        for (int s = 0; s < ClickTrack::NumSounds; ++s)
        {
            auto* b = soundButtons.add (new juce::TextButton (ClickTrack::soundName (s)));
            b->setRadioGroupId (4712); b->setClickingTogglesState (true); b->setColour (juce::TextButton::buttonOnColourId, theme::accent);
            b->setTooltip (ClickTrack::soundInfo (s));
            b->onClick = [this, s] { if (soundButtons[s]->getToggleState()) { click().sound = s; settingsChanged(); } };
            b->setWantsKeyboardFocus (false);
            addAndMakeVisible (b);
        }
        accentToggle.onClick = [this] { click().accent = accentToggle.getToggleState(); settingsChanged(); };
        addAndMakeVisible (accentToggle);
        quaverToggle.setTooltip ("A hi-hat tick on every quaver (eighth note), under whichever sound is chosen. The slider sets its level against the beat.");
        quaverToggle.onClick = [this] { click().quaverTicks = quaverToggle.getToggleState(); settingsChanged(); };
        addAndMakeVisible (quaverToggle);
        for (auto* sl : { &tickLevel, &level })
        {
            sl->setSliderStyle (juce::Slider::LinearHorizontal); sl->setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 22); sl->setTextValueSuffix (" dB"); addAndMakeVisible (*sl);
        }
        tickLevel.setRange (-40.0, 20.0, 0.5);       // (4.2.13: it was -40 .. -6) tickLevel.setDoubleClickReturnValue (true, -20.0);
        tickLevel.setTooltip ("The hi-hat's level against the beat: below it (minus) or above it (plus), -40 to +20 dB. It is never louder than full level, however high this is. Double-click for -20 dB.");
        tickLevel.onValueChange = [this] { click().tickDb = (float) tickLevel.getValue(); settingsChanged(); };
        level.setRange (-40.0, 0.0, 0.5);
        level.onValueChange = [this] { click().levelDb = (float) level.getValue(); settingsChanged(); };
        addAndMakeVisible (outputs);
        setUpTalkbackButton (tbButton, "the tempo map's click", "Click");
        tbButton.onClick = [this]
        {
            click().toTalkback = tbButton.getToggleState(); settingsChanged();
            if (click().toTalkback && app.project.tbOutputs.empty()) app.setNotice ("To talkback is on, but no talkback output is chosen: press TB under one of the main window's outputs.");
        };
        addAndMakeVisible (tbButton);
        status.setFont (juce::FontOptions (12.0f)); status.setColour (juce::Label::textColourId, theme::warn);
        addAndMakeVisible (status);
        info.setText ("A click that follows a map of tempos, for this take window. It is heard on the outputs under Plays to and is never recorded.\n\n"
                      "THE LINES. Each line is a stretch of bars: how many bars, the time signature, and the tempo (of the beat the time signature names: a quarter note in 4/4, "
                      "an eighth in 6/8). Click a box to type in it. \"Add line\" carries on from the line before. Example: 20 bars of 4/4 at 120, then 60 bars of 5/4 at 120.\n\n"
                      "TEMPO CHANGE. Type the tempo a line should END UP at in its \"Tempo change\" box: the tempo then slides across that line's bars and arrives there on the first "
                      "beat of the next line (so write the next line at that tempo to stay there). The slide is even to the ear. For another shape - slow at first, then "
                      "quickly - select the line, press \"Custom speed change\" and draw the tempo on the graph; \"Smooth\" tidies what was drawn. Empty the box for no change.\n\n"
                      "COUNT-IN. Every map has its own: so many bars - or beats - heard before the start bar, to give the tempo. Left alone it is in the tempo and time "
                      "signature of the bar the click starts at; tick \"Its own time signature and tempo\" to type others. 0 bars: no count-in. It is saved with the map.\n\n"
                      "LISTENING. \"Play\" - and the 0 key in the take window - plays the count-in and then Start bar to End bar, and stops by itself at the end. Press again "
                      "to stop it. It can be started while recording or not; stopping it never stops the recording, and stopping the recording stops it. To hear some lines "
                      "on their own, click a line's number (Ctrl or Shift + click for several) and press \"Play selected lines\": they start straight away, with no count-in.\n\n"
                      "FILES. A map is a file of its own in the project's \"Tempo maps\" folder, and the list at the top shows the ones there. Save writes this map; Save as "
                      "makes a copy for this take window (two take windows that use the same map share its changes). Import copies a map in from anywhere; Export writes this "
                      "one out. Saving the project saves the maps that have changes too. Between saves, a map's changes are kept beside it as \"<name> (automatic backup)\" - "
                      "choose that one from the list after a crash - and a map changed and not saved when the project closes is kept as \"<name> (not saved)\".");
        addAndMakeVisible (info);
        rebuild();
        startTimerHz (30);
        setSize (900, 800);
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::panel);
        g.setColour (theme::text); g.setFont (FermataLookAndFeel::displayFont (17.0f));
        g.drawText ("Tempo map" + (takeWindow() != nullptr ? "  -  " + takeWindow()->name : juce::String()), 16, 10, getWidth() - 60, 24, juce::Justification::centredLeft, false);
        // the table's headings
        g.setFont (juce::FontOptions (11.5f, juce::Font::bold)); g.setColour (theme::dimText);
        const int y = rowsView.getY() - 18, x0 = rowsView.getX();
        const char* heads[] = { "Line", "Bars", "No. of bars", "Time", "Tempo (bpm)", "Tempo change (to bpm)", "Change", "Lasts" };
        for (int c = 0; c < kCols; ++c) g.drawText (heads[c], x0 + colX (c) + 4, y, colW (c) - 4, 16, juce::Justification::centredLeft, false);
        g.setColour (theme::border); g.drawRect (rowsView.getBounds().expanded (1));
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (16, 10);
        info.placeTopRight (*this, 8);
        r.removeFromTop (34);
        {
            auto row = r.removeFromTop (26);
            mapCap.setBounds (row.removeFromLeft (44)); mapBox.setBounds (row.removeFromLeft (juce::jmin (300, row.getWidth() - 5 * 84))); row.removeFromLeft (10);
            for (auto* b : { &newButton, &saveButton, &saveAsButton, &importButton, &exportButton }) { b->setBounds (row.removeFromLeft (80)); row.removeFromLeft (4); }
        }
        r.removeFromTop (26);
        // below the table and the graph: everything else has a fixed height
        const int below = 30 + 6 + 26 + 8 + 30 + 8 + 28 + 8 + 26 + 8 + juce::jmax (26, outputs.heightFor (r.getWidth() - 70 - 140)) + 8 + 26 + 22;
        const int rest = juce::jmax (140, r.getHeight() - below - 30 - 12);
        rowsView.setBounds (r.removeFromTop (juce::jmax (70, rest * 55 / 100)));
        layoutRows();
        r.removeFromTop (4);
        {
            auto row = r.removeFromTop (26);
            for (auto* b : { &addButton, &dupButton, &upButton, &downButton, &delButton }) { b->setBounds (row.removeFromLeft (b == &addButton || b == &dupButton ? 84 : 64)); row.removeFromLeft (4); }
            evenButton.setBounds (row.removeFromRight (90)); row.removeFromRight (4); smoothButton.setBounds (row.removeFromRight (74)); row.removeFromRight (4);
            customButton.setBounds (row.removeFromRight (156));
        }
        r.removeFromTop (6);
        graph.setBounds (r.removeFromTop (juce::jmax (60, rest - rowsView.getHeight())));
        r.removeFromTop (8);
        {
            auto row = r.removeFromTop (30);
            playButton.setBounds (row.removeFromLeft (120)); row.removeFromLeft (6); playLinesButton.setBounds (row.removeFromLeft (150)); row.removeFromLeft (14);
            startCap.setBounds (row.removeFromLeft (62)); startBar.setBounds (row.removeFromLeft (54).reduced (0, 3)); row.removeFromLeft (10);
            endCap.setBounds (row.removeFromLeft (54)); endBar.setBounds (row.removeFromLeft (54).reduced (0, 3));
        }
        r.removeFromTop (6);
        {
            auto row = r.removeFromTop (26);
            countCap.setBounds (row.removeFromLeft (70)); countAmount.setBounds (row.removeFromLeft (44).reduced (0, 1)); row.removeFromLeft (4);
            countUnit.setBounds (row.removeFromLeft (74).reduced (0, 1)); row.removeFromLeft (12);
            countOwn.setBounds (row.removeFromLeft (232)); countSig.setBounds (row.removeFromLeft (56).reduced (0, 1)); row.removeFromLeft (4);
            countBpm.setBounds (row.removeFromLeft (64).reduced (0, 1)); row.removeFromLeft (10);
            countNote.setBounds (row);
        }
        r.removeFromTop (2);
        position.setBounds (r.removeFromTop (22));
        r.removeFromTop (6);
        {
            auto row = r.removeFromTop (28);
            soundCap.setBounds (row.removeFromLeft (70));
            for (auto* b : soundButtons) b->setBounds (row.removeFromLeft (104).reduced (2, 0));
            row.removeFromLeft (10); accentToggle.setBounds (row);
        }
        r.removeFromTop (8);
        {
            auto row = r.removeFromTop (26);
            quaverCap.setBounds (row.removeFromLeft (70)); quaverToggle.setBounds (row.removeFromLeft (240)); row.removeFromLeft (10); tickLevel.setBounds (row.removeFromLeft (250));
        }
        r.removeFromTop (8);
        {
            auto row = r.removeFromTop (juce::jmax (26, outputs.heightFor (r.getWidth() - 70 - 140)));
            outCap.setBounds (row.removeFromLeft (70).withHeight (24));
            tbButton.setBounds (row.removeFromRight (126).withHeight (26)); row.removeFromRight (14);
            outputs.setBounds (row);
        }
        r.removeFromTop (8);
        {
            auto row = r.removeFromTop (26);
            levelCap.setBounds (row.removeFromLeft (70)); level.setBounds (row.removeFromLeft (300));
        }
        status.setBounds (r.removeFromTop (22));
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (! k.getModifiers().isAnyModifierKeyDown() && (k.getTextCharacter() == '0' || k.getKeyCode() == juce::KeyPress::numberPad0)) { play (false); return true; }
        return false;
    }

private:
    // ---------------------------------------------------------------------------------------------------------------- what it works on
    TakeWindowDef* takeWindow() const { return app.project.findTakeWindow (windowId); }
    TempoClickDef& click() { if (auto* w = takeWindow()) return w->tempoClick; return spare; }
    AppContext::TempoWork& work() { return app.tempoWorkFor (windowId); }
    TempoMapDef& map() { return work().map; }
    /** The one selected line, when its change is drawn by hand. */
    TempoSection* drawnSection()
    {
        if (selected.size() != 1) return nullptr;
        const int i = *selected.begin();
        return juce::isPositiveAndBelow (i, (int) map().sections.size()) && map().sections[(size_t) i].drawn() ? &map().sections[(size_t) i] : nullptr;
    }
    void mapChanged()
    {
        map().tidy(); work().dirty = true;
        app.project.markDirty();                                 // (the project has something to save: Save writes the map, and an automatic save backs it up)
        if (click().startBar > map().totalBars()) click().startBar = 1;
        if (click().endBar >= map().totalBars()) click().endBar = 0;
        refresh();
    }
    void settingsChanged() { app.project.markDirty(); app.applyTempoClick (windowId); refresh(); }

    // ---------------------------------------------------------------------------------------------------------------- the table
    static constexpr int kCols = 8, kRowH = 26;
    static int colW (int c) { static const int w[kCols] = { 44, 96, 84, 70, 96, 150, 70, 80 }; return w[c]; }
    static int colX (int c) { int x = 0; for (int i = 0; i < c; ++i) x += colW (i); return x; }
    static juce::String bpmText (double v) { return juce::String (v, 2).trimCharactersAtEnd ("0").trimCharactersAtEnd ("."); }
    static juce::String timeText (double s) { const int m = (int) (s / 60.0); return juce::String (m) + ":" + juce::String (s - 60.0 * m, 1).paddedLeft ('0', 4); }

    struct Row : public juce::Component
    {
        Row (TempoMapComponent& o, int i) : owner (o), index (i)
        {
            for (auto* l : { &bars, &sig, &bpm, &change })
            {
                l->setEditable (true, true, false); l->setColour (juce::Label::backgroundColourId, theme::field); l->setColour (juce::Label::textColourId, theme::text);
                l->setColour (juce::Label::outlineColourId, theme::border); l->setJustificationType (juce::Justification::centred); addAndMakeVisible (*l);
            }
            bars.setTooltip ("How many bars this line lasts");
            sig.setTooltip ("The time signature: beats in a bar / the note that gets a beat (4/4, 5/4, 6/8 ...)");
            bpm.setTooltip ("The tempo this line starts at, in beats a minute");
            change.setTooltip ("Tempo change: the tempo this line ends up at. The tempo slides there across the line's bars. Empty: no change.");
            bars.onTextChange = [this] { if (auto* s = sec()) { s->bars = bars.getText().getIntValue(); owner.mapChanged(); } };
            sig.onTextChange = [this]
            {
                if (auto* s = sec())
                {
                    const auto t = juce::StringArray::fromTokens (sig.getText(), "/ ", "");
                    if (t.size() >= 1 && t[0].getIntValue() > 0) s->beatsPerBar = t[0].getIntValue();
                    if (t.size() >= 2 && t[1].getIntValue() > 0) s->beatUnit = t[1].getIntValue();
                    owner.mapChanged();
                }
            };
            bpm.onTextChange = [this] { if (auto* s = sec()) { const double v = bpm.getText().replaceCharacter (',', '.').getDoubleValue(); if (v > 0.0) { s->bpm = v; s->tidy(); s->pinCurve(); } owner.mapChanged(); } };
            change.onTextChange = [this]
            {
                if (auto* s = sec())
                {
                    const double v = change.getText().replaceCharacter (',', '.').getDoubleValue();
                    s->endBpm = v > 0.0 ? v : 0.0; s->tidy();
                    if (s->custom) s->pinCurve();
                    owner.mapChanged();
                }
            };
        }
        TempoSection* sec() { auto& m = owner.map(); return juce::isPositiveAndBelow (index, (int) m.sections.size()) ? &m.sections[(size_t) index] : nullptr; }
        void refresh()
        {
            auto* s = sec(); if (s == nullptr) return;
            auto set = [] (juce::Label& l, const juce::String& t) { if (! l.isBeingEdited() && l.getText() != t) l.setText (t, juce::dontSendNotification); };
            set (bars, juce::String (s->bars)); set (sig, juce::String (s->beatsPerBar) + "/" + juce::String (s->beatUnit)); set (bpm, bpmText (s->bpm));
            set (change, s->endBpm > 0.0 ? bpmText (s->endBpm) : juce::String());
            repaint();
        }
        void resized() override
        {
            bars.setBounds (colX (2) + 2, 2, colW (2) - 4, getHeight() - 4); sig.setBounds (colX (3) + 2, 2, colW (3) - 4, getHeight() - 4);
            bpm.setBounds (colX (4) + 2, 2, colW (4) - 4, getHeight() - 4); change.setBounds (colX (5) + 2, 2, colW (5) - 4, getHeight() - 4);
        }
        void paint (juce::Graphics& g) override
        {
            auto* s = sec(); if (s == nullptr) return;
            const bool sel = owner.selected.count (index) > 0;
            if (sel) { g.setColour (theme::accent.withAlpha (0.28f)); g.fillRect (getLocalBounds()); }
            g.setColour (theme::border.withAlpha (0.5f)); g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());
            const int first = owner.map().firstBarOf (index);
            g.setColour (theme::text); g.setFont (juce::FontOptions (13.0f, sel ? juce::Font::bold : juce::Font::plain));
            g.drawText (juce::String (index + 1), colX (0) + 4, 0, colW (0) - 4, getHeight(), juce::Justification::centredLeft, false);
            g.setFont (juce::FontOptions (13.0f));
            g.drawText (juce::String (first) + (s->bars > 1 ? " - " + juce::String (first + s->bars - 1) : juce::String()), colX (1) + 4, 0, colW (1) - 4, getHeight(), juce::Justification::centredLeft, false);
            g.setColour (theme::dimText);
            g.drawText (s->drawn() ? "drawn" : s->changes() ? "even" : "", colX (6) + 4, 0, colW (6) - 4, getHeight(), juce::Justification::centredLeft, false);
            g.drawText (timeText (owner.map().seconds (first, first + s->bars - 1)), colX (7) + 4, 0, colW (7) - 4, getHeight(), juce::Justification::centredLeft, false);
        }
        void mouseDown (const juce::MouseEvent& e) override { owner.selectRow (index, e.mods); }
        TempoMapComponent& owner; int index;
        juce::Label bars, sig, bpm, change;
    };

    void layoutRows()
    {
        const int w = juce::jmax (colX (kCols - 1) + colW (kCols - 1), rowsView.getWidth() - rowsView.getScrollBarThickness());
        rowsHolder.setSize (w, juce::jmax (1, rows.size()) * kRowH);
        for (int i = 0; i < rows.size(); ++i) rows[i]->setBounds (0, i * kRowH, w, kRowH);
    }
    void selectRow (int i, const juce::ModifierKeys& mods)
    {
        if (mods.isShiftDown() && ! selected.empty())
        {
            const int a = juce::jmin (*selected.begin(), i), b = juce::jmax (*selected.rbegin(), i);
            for (int k = a; k <= b; ++k) selected.insert (k);
        }
        else if (mods.isCtrlDown() || mods.isCommandDown()) { if (selected.count (i) > 0) selected.erase (i); else selected.insert (i); }
        else if (selected.size() == 1 && selected.count (i) > 0) selected.clear();
        else { selected.clear(); selected.insert (i); }
        refresh();
    }
    void addLine()
    {
        auto& ss = map().sections;
        const int after = selected.empty() ? (int) ss.size() - 1 : *selected.rbegin();
        TempoSection s;
        if (juce::isPositiveAndBelow (after, (int) ss.size())) { const auto& p = ss[(size_t) after]; s.beatsPerBar = p.beatsPerBar; s.beatUnit = p.beatUnit; s.bpm = p.endTempo(); s.bars = p.bars; }
        ss.insert (ss.begin() + juce::jlimit (0, (int) ss.size(), after + 1), s);
        selected.clear(); selected.insert (juce::jlimit (0, (int) ss.size() - 1, after + 1));
        mapChanged();
        if (auto* r = rows[*selected.begin()]) rowsView.setViewPosition (0, juce::jmax (0, r->getBottom() - rowsView.getHeight()));
    }
    void duplicateLines()
    {
        if (selected.empty()) return;
        auto& ss = map().sections;
        std::vector<TempoSection> copy; for (int i : selected) if (juce::isPositiveAndBelow (i, (int) ss.size())) copy.push_back (ss[(size_t) i]);
        const int at = *selected.rbegin() + 1;
        ss.insert (ss.begin() + juce::jlimit (0, (int) ss.size(), at), copy.begin(), copy.end());
        selected.clear(); for (int k = 0; k < (int) copy.size(); ++k) selected.insert (at + k);
        mapChanged();
    }
    void moveLine (int dir)
    {
        if (selected.size() != 1) { status.setText ("Select one line to move.", juce::dontSendNotification); return; }
        auto& ss = map().sections; const int i = *selected.begin(), j = i + dir;
        if (! juce::isPositiveAndBelow (i, (int) ss.size()) || ! juce::isPositiveAndBelow (j, (int) ss.size())) return;
        std::swap (ss[(size_t) i], ss[(size_t) j]); selected.clear(); selected.insert (j);
        mapChanged();
    }
    void deleteLines()
    {
        if (selected.empty()) return;
        auto& ss = map().sections;
        for (auto it = selected.rbegin(); it != selected.rend(); ++it) if (juce::isPositiveAndBelow (*it, (int) ss.size())) ss.erase (ss.begin() + *it);
        selected.clear();
        mapChanged();
    }
    void toggleCustom()
    {
        if (selected.size() != 1) { customButton.setToggleState (false, juce::dontSendNotification); status.setText ("Select one line (click its number) to draw its tempo change.", juce::dontSendNotification); return; }
        auto& s = map().sections[(size_t) juce::jlimit (0, (int) map().sections.size() - 1, *selected.begin())];
        if (s.endBpm <= 0.0) { customButton.setToggleState (false, juce::dontSendNotification); status.setText ("Type the tempo this line ends up at in its \"Tempo change\" box first.", juce::dontSendNotification); return; }
        s.custom = ! s.custom;
        if (s.custom) { if (s.curve.size() < 2) s.makeCurve(); else s.pinCurve(); }       // (an earlier drawing of this line comes back; "Even again" starts afresh)
        status.setText ({}, juce::dontSendNotification);
        mapChanged();
    }

    // ---------------------------------------------------------------------------------------------------------------- the graph
    /** The tempo along the map (every line, the selected ones lit) - or, when the one selected line's change is drawn by hand, that line alone,
        to draw on: drag across it with the mouse. */
    struct Graph : public juce::Component
    {
        explicit Graph (TempoMapComponent& o) : owner (o) { setMouseCursor (juce::MouseCursor::CrosshairCursor); }
        juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced (1.0f).withTrimmedLeft (44.0f).withTrimmedBottom (16.0f).withTrimmedTop (6.0f).withTrimmedRight (8.0f); }
        void range (double& lo, double& hi)
        {
            if (dragging) { lo = dragLo; hi = dragHi; return; }
            lo = 1.0e9; hi = 0.0;
            for (auto& s : owner.map().sections)
            {
                lo = juce::jmin (lo, s.bpm, s.endTempo()); hi = juce::jmax (hi, s.bpm, s.endTempo());
                if (s.drawn()) for (double v : s.curve) { lo = juce::jmin (lo, v); hi = juce::jmax (hi, v); }
            }
            const double pad = juce::jmax (10.0, 0.2 * (hi - lo));
            lo = juce::jmax (10.0, std::floor ((lo - pad) / 10.0) * 10.0); hi = juce::jmin (420.0, std::ceil ((hi + pad) / 10.0) * 10.0);
        }
        void paint (juce::Graphics& g) override
        {
            g.setColour (theme::field); g.fillRect (getLocalBounds());
            g.setColour (theme::border); g.drawRect (getLocalBounds());
            auto& m = owner.map();
            const auto p = plot();
            double lo, hi; range (lo, hi);
            auto yOf = [&] (double bpm) { return p.getBottom() - (float) ((bpm - lo) / juce::jmax (1.0, hi - lo)) * p.getHeight(); };
            g.setFont (juce::FontOptions (10.5f));
            const double stepY = hi - lo > 160.0 ? 40.0 : hi - lo > 80.0 ? 20.0 : 10.0;
            for (double v = std::ceil (lo / stepY) * stepY; v <= hi + 1e-9; v += stepY)
            {
                g.setColour (theme::border.withAlpha (0.45f)); g.drawHorizontalLine ((int) yOf (v), p.getX(), p.getRight());
                g.setColour (theme::dimText); g.drawText (juce::String ((int) v), 2, (int) yOf (v) - 7, 38, 14, juce::Justification::centredRight, false);
            }
            auto* one = owner.drawnSection();
            const int total = juce::jmax (1, m.totalBars());
            juce::Path line;
            if (one != nullptr)                                  // the one line, to draw on
            {
                const int first = m.firstBarOf (*owner.selected.begin());
                for (int b = 0; b <= one->bars; ++b)
                {
                    const float x = p.getX() + p.getWidth() * (float) b / (float) one->bars;
                    g.setColour (theme::border.withAlpha (0.45f)); g.drawVerticalLine ((int) x, p.getY(), p.getBottom());
                    if (b < one->bars && (one->bars <= 16 || b % juce::jmax (1, one->bars / 8) == 0))
                    { g.setColour (theme::dimText); g.drawText (juce::String (first + b), (int) x + 2, (int) p.getBottom() + 1, 40, 14, juce::Justification::centredLeft, false); }
                }
                for (size_t i = 0; i < one->curve.size(); ++i)
                {
                    const float x = p.getX() + p.getWidth() * (float) i / (float) (one->curve.size() - 1), y = yOf (one->curve[i]);
                    if (i == 0) line.startNewSubPath (x, y); else line.lineTo (x, y);
                }
                g.setColour (theme::dimText); g.drawText ("Drag to draw the tempo change of line " + juce::String (*owner.selected.begin() + 1), p.toNearestInt().reduced (6, 2), juce::Justification::topRight, false);
            }
            else                                                  // the whole map
            {
                int first = 1;
                for (int i = 0; i < (int) m.sections.size(); ++i)
                {
                    const auto& s = m.sections[(size_t) i];
                    const float xa = p.getX() + p.getWidth() * (float) (first - 1) / (float) total, xb = p.getX() + p.getWidth() * (float) (first - 1 + s.bars) / (float) total;
                    if (owner.selected.count (i) > 0) { g.setColour (theme::accent.withAlpha (0.22f)); g.fillRect (juce::Rectangle<float> (xa, p.getY(), xb - xa, p.getHeight())); }
                    g.setColour (theme::border.withAlpha (0.6f)); g.drawVerticalLine ((int) xa, p.getY(), p.getBottom());
                    if (xb - xa > 26.0f) { g.setColour (theme::dimText); g.drawText (juce::String (first), (int) xa + 2, (int) p.getBottom() + 1, 40, 14, juce::Justification::centredLeft, false); }
                    const int steps = s.changes() || s.drawn() ? 32 : 1;
                    for (int k = 0; k <= steps; ++k)
                    {
                        const double x01 = (double) k / (double) steps;
                        const float x = xa + (xb - xa) * (float) x01, y = yOf (k == steps && ! s.changes() ? s.bpm : s.tempoAt (x01));
                        if (line.isEmpty()) line.startNewSubPath (x, y); else line.lineTo (x, y);
                    }
                    first += s.bars;
                }
            }
            g.setColour (theme::accent.brighter (0.2f)); g.strokePath (line, juce::PathStrokeType (2.0f));
            // where it is playing
            if (owner.app.tempoClickRunning (owner.windowId))
            {
                const auto& mc = owner.app.engine.auxSounds().mapClick;
                const double barPos = (double) (mc.barNow() - 1) + (double) mc.beatNow() / (double) juce::jmax (1, mc.perBarNow());
                float x = -1.0f;
                if (mc.barNow() >= 1)
                {
                    if (one != nullptr) { const int first = m.firstBarOf (*owner.selected.begin()); x = p.getX() + p.getWidth() * (float) ((barPos - (first - 1)) / (double) one->bars); }
                    else x = p.getX() + p.getWidth() * (float) (barPos / (double) total);
                }
                if (x >= p.getX() && x <= p.getRight()) { g.setColour (theme::playhead); g.drawVerticalLine ((int) x, p.getY(), p.getBottom()); }
            }
        }
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (owner.drawnSection() == nullptr) return;
            range (dragLo, dragHi); dragging = true; lastIdx = -1;
            mouseDrag (e);
        }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            auto* s = owner.drawnSection();
            if (s == nullptr || ! dragging) return;
            const auto p = plot(); const int n = (int) s->curve.size();
            const int idx = juce::jlimit (0, n - 1, (int) std::lround ((double) (e.position.x - p.getX()) / (double) p.getWidth() * (double) (n - 1)));
            const double bpm = juce::jlimit (TempoSection::kMinBpm, TempoSection::kMaxBpm, dragLo + (double) (p.getBottom() - e.position.y) / (double) p.getHeight() * (dragHi - dragLo));
            // every point between the last place and this one (a quick drag skips pixels)
            const int a = lastIdx < 0 ? idx : lastIdx; const double va = lastIdx < 0 ? bpm : lastBpm;
            for (int k = juce::jmin (a, idx); k <= juce::jmax (a, idx); ++k)
                s->curve[(size_t) k] = a == idx ? bpm : va + (bpm - va) * (double) (k - a) / (double) (idx - a);
            lastIdx = idx; lastBpm = bpm;
            s->curve.front() = s->bpm;                           // the line starts at its tempo; where the drawing ends is its new end tempo
            s->endBpm = std::round (s->curve.back() * 10.0) / 10.0; s->curve.back() = s->endBpm;
            owner.work().dirty = true;
            owner.refresh();
        }
        void mouseUp (const juce::MouseEvent&) override { if (dragging) { dragging = false; owner.mapChanged(); } }
        TempoMapComponent& owner;
        bool dragging = false; double dragLo = 0.0, dragHi = 0.0, lastBpm = 0.0; int lastIdx = -1;
    };

    // ---------------------------------------------------------------------------------------------------------------- the files
    /** Before another map takes this one's place: changes that are not saved are asked about. */
    void leaveMap (std::function<void()> then)
    {
        if (! work().dirty) { then(); return; }
        juce::Component::SafePointer<TempoMapComponent> safe (this);
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon).withTitle ("Tempo map")
                                          .withMessage ("\"" + map().name + "\" has changes that are not saved.").withButton ("Save").withButton ("Don't save").withButton ("Cancel"),
                                      [safe, then] (int r)
                                      {
                                          if (safe == nullptr) return;
                                          if (r == 1) safe->save (false, then);
                                          else if (r == 2) { safe->work().dirty = false; then(); }
                                          else safe->rebuild();
                                      });
    }
    void save (bool asNew, std::function<void()> then)
    {
        if (app.project.projectFile == juce::File()) { showError ("Tempo map", "Save the project first: the map is kept in the project's folder."); return; }
        if (! asNew && work().file.isNotEmpty()) { juce::String err; if (app.saveTempoWork (windowId, work().file, err)) { rebuild(); if (then) then(); } else showError ("Tempo map", "The map could not be saved.\n\n" + err); return; }
        auto* aw = new juce::AlertWindow (asNew ? "Save the tempo map as" : "Save the tempo map", "The map's name (it is kept in this project's \"Tempo maps\" folder):", juce::MessageBoxIconType::NoIcon, this);
        aw->addTextEditor ("n", work().file.isNotEmpty() ? map().name + " 2" : (takeWindow() != nullptr ? takeWindow()->name : map().name));
        aw->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<TempoMapComponent> safe (this);
        aw->enterModalState (true, juce::ModalCallbackFunction::create ([aw, safe, then] (int res)
        {
            const auto n = aw->getTextEditorContents ("n").trim();
            delete aw;
            if (safe == nullptr || res != 1 || n.isEmpty()) { if (safe != nullptr) safe->rebuild(); return; }
            const auto file = juce::File::createLegalFileName (n) + TempoMapDef::kExtension;
            auto write = [safe, n, then]
            {
                if (safe == nullptr) return;
                juce::String err;
                if (safe->app.saveTempoWork (safe->windowId, n, err)) { safe->rebuild(); if (then) then(); } else showError ("Tempo map", "The map could not be saved.\n\n" + err);
            };
            if (safe->app.project.tempoMapsFolder().getChildFile (file).existsAsFile() && ! file.equalsIgnoreCase (safe->work().file))
                confirmAsync ("Tempo map", "There is already a map called \"" + n + "\" in this project. Replace it?", "Replace it", write);
            else write();
        }));
    }
    void mapChosen()
    {
        const int id = mapBox.getSelectedId();
        if (id <= 0 || id > files.size()) return;
        const auto file = files[id - 1];
        if (file == work().file) return;
        leaveMap ([this, file]
        {
            if (! app.loadTempoWork (windowId, file)) showError ("Tempo map", "That map could not be read:\n\n" + file);
            selected.clear(); rebuild();
        });
    }
    void importMap()
    {
        if (app.project.projectFile == juce::File()) { showError ("Tempo map", "Save the project first: an imported map is copied into the project's folder."); return; }
        leaveMap ([this]
        {
            chooser = std::make_unique<juce::FileChooser> ("Choose a tempo map file", juce::File(), juce::String ("*") + TempoMapDef::kExtension);
            juce::Component::SafePointer<TempoMapComponent> safe (this);
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe] (const juce::FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (safe == nullptr || f == juce::File()) return;
                TempoMapDef m;
                if (! TempoMapDef::load (f, m)) { showError ("Tempo map", "That file is not a tempo map fermata can read:\n\n" + f.getFullPathName()); return; }
                const auto folder = safe->app.project.tempoMapsFolder();
                auto name = f.getFileNameWithoutExtension();
                if (f.getParentDirectory() != folder)             // copied in under a name that is free
                {
                    for (int i = 2; folder.getChildFile (name + TempoMapDef::kExtension).existsAsFile(); ++i) name = f.getFileNameWithoutExtension() + " (" + juce::String (i) + ")";
                    m.name = name;
                    juce::String err;
                    if (! m.save (folder.getChildFile (name + TempoMapDef::kExtension), &err)) { showError ("Tempo map", "The map could not be copied into the project.\n\n" + err); return; }
                }
                safe->app.loadTempoWork (safe->windowId, name + TempoMapDef::kExtension);
                safe->selected.clear(); safe->rebuild();
                safe->app.setNotice ("Tempo map \"" + name + "\" imported into this project.");
            });
        });
    }
    void exportMap()
    {
        chooser = std::make_unique<juce::FileChooser> ("Export the tempo map to", juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile (juce::File::createLegalFileName (map().name) + TempoMapDef::kExtension),
                                                       juce::String ("*") + TempoMapDef::kExtension);
        juce::Component::SafePointer<TempoMapComponent> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting, [safe] (const juce::FileChooser& fc)
        {
            auto f = fc.getResult();
            if (safe == nullptr || f == juce::File()) return;
            if (! f.hasFileExtension (TempoMapDef::kExtension)) f = f.withFileExtension (TempoMapDef::kExtension);
            auto copy = safe->map(); copy.name = f.getFileNameWithoutExtension();
            juce::String err;
            if (copy.save (f, &err)) safe->app.setNotice ("Tempo map exported to " + f.getFullPathName()); else showError ("Tempo map", "The map could not be exported.\n\n" + err);
        });
    }

    // ---------------------------------------------------------------------------------------------------------------- playing
    void play (bool selectedLines)
    {
        juce::String why;
        if (app.tempoClickRunning (windowId)) { app.stopTempoClick(); refresh(); return; }
        bool ok;
        if (selectedLines)
        {
            if (selected.empty()) { status.setText ("Select the line(s) to listen to first: click a line's number (Ctrl or Shift + click for several).", juce::dontSendNotification); return; }
            const int a = *selected.begin(), b = *selected.rbegin();
            ok = app.startTempoClick (windowId, map().firstBarOf (a), map().firstBarOf (b) + map().sections[(size_t) juce::jlimit (0, (int) map().sections.size() - 1, b)].bars - 1, &why);
        }
        else ok = app.startTempoClick (windowId, 0, 0, &why);
        status.setText (why, juce::dontSendNotification);
        juce::ignoreUnused (ok);
        refresh();
    }

    // ---------------------------------------------------------------------------------------------------------------- keeping the window in step
    /** The list of the project's maps. */
    void refreshFiles()
    {
        files = app.tempoMapFiles();
        mapBox.clear (juce::dontSendNotification);
        for (int i = 0; i < files.size(); ++i) mapBox.addItem (files[i].upToLastOccurrenceOf (".", false, false), i + 1);
        const int at = files.indexOf (work().file);
        if (at >= 0) mapBox.setSelectedId (at + 1, juce::dontSendNotification);
        mapBox.setTextWhenNothingSelected (files.isEmpty() ? "(no maps saved in this project yet)" : "(a new map, not saved yet)");
        shownFile = work().file;
    }
    /** Everything again: the list of maps, the rows, the boxes. */
    void rebuild()
    {
        refreshFiles();
        rows.clear();
        for (int i = 0; i < (int) map().sections.size(); ++i) rowsHolder.addAndMakeVisible (rows.add (new Row (*this, i)));
        layoutRows();
        refresh();
    }
    void refresh()
    {
        if ((int) map().sections.size() != rows.size())
        {
            rows.clear();
            for (int i = 0; i < (int) map().sections.size(); ++i) rowsHolder.addAndMakeVisible (rows.add (new Row (*this, i)));
            layoutRows();
        }
        for (auto it = selected.begin(); it != selected.end();) if (*it >= rows.size()) it = selected.erase (it); else ++it;
        for (auto* r : rows) r->refresh();
        const auto& d = click();
        auto set = [] (juce::Label& l, const juce::String& t) { if (! l.isBeingEdited() && l.getText() != t) l.setText (t, juce::dontSendNotification); };
        set (startBar, juce::String (d.startBar)); set (endBar, d.endBar <= 0 ? juce::String ("end") : juce::String (d.endBar));
        {
            const auto& c = map().countIn;
            int n, per, unit; double tempo; map().countInFor (d.startBar, n, per, unit, tempo);
            set (countAmount, juce::String (c.amount));
            countUnit.setSelectedId (c.inBeats ? 2 : 1, juce::dontSendNotification);
            countOwn.setToggleState (c.own, juce::dontSendNotification);
            set (countSig, juce::String (per) + "/" + juce::String (unit)); set (countBpm, bpmText (std::round (tempo * 100.0) / 100.0));      // (not its own: the start bar's, shown greyed)
            countSig.setEnabled (c.own); countBpm.setEnabled (c.own);
            countSig.setAlpha (c.own ? 1.0f : 0.55f); countBpm.setAlpha (c.own ? 1.0f : 0.55f);
            const auto note = n <= 0 ? juce::String ("No count-in: the click starts on the start bar.")
                                     : juce::String (n) + (n == 1 ? " beat, " : " beats, ") + timeText ((double) n * 60.0 / tempo) + (c.own ? juce::String() : "  (as bar " + juce::String (d.startBar) + ")");
            if (countNote.getText() != note) countNote.setText (note, juce::dontSendNotification);
        }
        for (int s = 0; s < soundButtons.size(); ++s) soundButtons[s]->setToggleState (d.sound == s, juce::dontSendNotification);
        accentToggle.setToggleState (d.accent, juce::dontSendNotification); quaverToggle.setToggleState (d.quaverTicks, juce::dontSendNotification);
        tickLevel.setValue (d.tickDb, juce::dontSendNotification); tickLevel.setEnabled (d.quaverTicks); level.setValue (d.levelDb, juce::dontSendNotification);
        tbButton.setToggleState (d.toTalkback, juce::dontSendNotification);
        auto* one = selected.size() == 1 ? &map().sections[(size_t) juce::jlimit (0, (int) map().sections.size() - 1, *selected.begin())] : nullptr;
        customButton.setToggleState (one != nullptr && one->drawn(), juce::dontSendNotification);
        customButton.setEnabled (one != nullptr && one->endBpm > 0.0);
        smoothButton.setEnabled (drawnSection() != nullptr); evenButton.setEnabled (drawnSection() != nullptr);
        dupButton.setEnabled (! selected.empty()); delButton.setEnabled (! selected.empty() && map().sections.size() > selected.size());
        upButton.setEnabled (selected.size() == 1); downButton.setEnabled (selected.size() == 1); playLinesButton.setEnabled (! selected.empty());
        saveButton.setButtonText (work().dirty ? "Save *" : "Save");
        const bool on = app.tempoClickRunning (windowId);
        playButton.setButtonText (on ? "Stop  (0)" : "Play  (0)");
        playButton.setColour (juce::TextButton::buttonColourId, on ? juce::Colour (0xffb3261e) : juce::Colour (0xff1f7a46));
        playButton.setColour (juce::TextButton::textColourOffId, juce::Colours::white);
        shownRunning = on; shownDirty = work().dirty;
        updatePosition();
        graph.repaint(); repaint();
    }
    void updatePosition()
    {
        juce::String t;
        const auto& mc = app.engine.auxSounds().mapClick;
        if (app.tempoClickRunning (windowId))
            t = (mc.barNow() >= 1 ? "Bar " + juce::String (mc.barNow()) : juce::String ("Count-in")) + ", beat " + juce::String (mc.beatNow() + 1) + "   " + bpmText (std::round ((double) mc.bpmNow() * 10.0) / 10.0) + " bpm";
        else
            t = juce::String (map().totalBars()) + " bars in " + juce::String ((int) map().sections.size()) + (map().sections.size() == 1 ? " line" : " lines") + ", " + timeText (map().seconds())
              + "   -   bars " + juce::String (click().startBar) + " to " + juce::String (click().endBar <= 0 ? map().totalBars() : click().endBar) + ": " + timeText (map().seconds (click().startBar, click().endBar));
        if (position.getText() != t) position.setText (t, juce::dontSendNotification);
    }
    void timerCallback() override
    {
        const bool on = app.tempoClickRunning (windowId);
        if (work().file != shownFile || (++ticks % 90 == 0 && app.tempoMapFiles() != files)) refreshFiles();      // (saved under a name with the project; a file put in the folder. The boxes are left alone: one may be being typed in)
        if (on != shownRunning || work().dirty != shownDirty || (int) map().sections.size() != rows.size()) refresh();
        const int c = app.engine.auxSounds().mapClick.beatCount();
        if (on && c != lastCount) { lastCount = c; updatePosition(); graph.repaint(); }
    }

    AppContext& app;
    juce::Uuid windowId;
    TempoClickDef spare;                                  // (written to when the take window has gone: never shown)
    std::set<int> selected;
    juce::StringArray files;
    juce::String shownFile;
    bool shownRunning = false, shownDirty = false;
    int lastCount = 0, ticks = 0;

    juce::Label mapCap, startCap, endCap, countCap, soundCap, quaverCap, outCap, levelCap, startBar, endBar, countAmount, countSig, countBpm, countNote, position, status;
    juce::ComboBox mapBox, countUnit;
    juce::ToggleButton countOwn { "Its own time signature and tempo:" };
    juce::TextButton newButton { "New" }, saveButton { "Save" }, saveAsButton { "Save as..." }, importButton { "Import..." }, exportButton { "Export..." };
    juce::TextButton addButton { "Add line" }, dupButton { "Duplicate" }, upButton { "Up" }, downButton { "Down" }, delButton { "Delete" };
    juce::TextButton customButton { "Custom speed change" }, smoothButton { "Smooth" }, evenButton { "Even again" };
    juce::TextButton playButton { "Play  (0)" }, playLinesButton { "Play selected lines" }, tbButton { "To talkback" };
    juce::ToggleButton accentToggle { "Accent the first beat of the bar" }, quaverToggle { "Hi-hat on every quaver" };
    juce::Slider tickLevel, level;
    juce::OwnedArray<juce::TextButton> soundButtons;
    OutputPicker outputs;
    juce::Viewport rowsView;
    juce::Component rowsHolder;
    juce::OwnedArray<Row> rows;
    Graph graph;
    InfoNote info;
    std::unique_ptr<juce::FileChooser> chooser;
};
} // namespace td
