#pragma once
#include "AppContext.h"
#include "FitLayout.h"
#include "../core/AudioFormats.h"
#include "../core/MasterLevels.h"
#include <map>

namespace td
{
/** fermata 4.8.0 (asked for on 29 December 2026: "I basically need a way of being able to see all the tracks at once with their relative
    levels and being able to play them with no gaps between so I can hear the loudness and A/B the differences to make the clear decisions
    about loudness. At the moment switching between them is a bit long"): the LEVELS page of the Mastering window.

    Every piece in a row: as its preview render measures (loudness, its loudest three seconds, true peak), its OWN LEVEL (MasterItem::levelDb,
    set here), and what its file will come to under the level setting of the kind of file chosen at the top (the Virtual Master's, the
    DDP's, the listening copies', or none) - with a bar for each on one scale, the album's loudness as a line through them all.

    Play plays the previews back to back as the files will stand to each other (each at the gain its file gets, never above full scale), and
    going to another piece - a click on its row, Up / Down, F to flip back to the one before - is a jump WITHOUT stopping: the sound crosses
    over in 20 ms (AbPlan). A level changed while it plays is heard at once; nothing is rendered for it.

    The owner (MasteringComponent) gives the pieces as its renders stand (setPieces) and gives them again when asked (onKind). The measuring
    is done once per render on a thread of this panel's, and kept beside the render (MasterLevels.h). */
class MasterLevelsPanel : public juce::Component, private juce::Timer, private juce::Thread
{
public:
    struct Piece
    {
        juce::Uuid id; juce::String name;
        juce::File file; double rate = 0.0; juce::int64 frames = 0;      // its render, when 'rendered'
        bool rendered = false;                                             // there is a render of it to show and play
        juce::String state;                                                // "": that render is up to date; else what it is ("out of date", "previous render") or, with none, why ("not rendered", "rendering...")
        juce::String key;                                                  // (set here: the render as it is now - its path, size and time)
    };

    MasterLevelsPanel (AppContext& a, std::function<void()> touchedFn, std::function<int()> outFirstFn)
        : juce::Thread ("Levels measuring"), app (a), touched (std::move (touchedFn)), outFirst (std::move (outFirstFn)), table (*this)
    {
        registerAudioFormats (formats);
        auto caption = [this] (juce::Label& l, const juce::String& t, bool bold = false, juce::Justification j = juce::Justification::centredLeft)
        {
            l.setText (t, juce::dontSendNotification); l.setFont (juce::FontOptions (13.0f, bold ? juce::Font::bold : juce::Font::plain));
            l.setColour (juce::Label::textColourId, bold ? theme::text : theme::dimText); l.setJustificationType (j); l.setMinimumHorizontalScale (1.0f);
            addAndMakeVisible (l);
        };
        playBtn.setColour (juce::TextButton::buttonColourId, theme::accent);
        playBtn.setTooltip ("Plays the previews one after another with no gap, each at the level its file will have (Space). While it plays: click a piece, or Up / Down, "
                            "to go to it without stopping; F goes back to the piece you were on before.");
        playBtn.onClick = [this] { togglePlay(); table.grabKeyboardFocus(); };
        addAndMakeVisible (playBtn);
        caption (kindCap, "Shown and heard as");
        kindBox.addItem ("The Virtual Master's files", 1); kindBox.addItem ("The DDP (the disc)", 2); kindBox.addItem ("The listening copies", 3);
        kindBox.addItem ("No level setting (own levels only)", 4);
        kindBox.setTooltip ("Each kind of file has its own level setting (on its own page). The figures on the right, and what you hear, are the pieces as that kind of file will have them.");
        caption (goCap, "Going to a piece takes you to");
        goBox.addItem ("its loudest three seconds", 1); goBox.addItem ("the same time into it", 2); goBox.addItem ("its start", 3);
        goBox.setTooltip ("Where in a piece a click on it, Up / Down or F lands while it plays.");
        if (auto* st = app.props.getUserSettings())
        {
            kindBox.setSelectedId (juce::jlimit (1, 4, st->getIntValue ("levelsKind", 1)), juce::dontSendNotification);
            goBox.setSelectedId (juce::jlimit (1, 3, st->getIntValue ("levelsGoTo", 1)), juce::dontSendNotification);
        }
        else { kindBox.setSelectedId (1, juce::dontSendNotification); goBox.setSelectedId (1, juce::dontSendNotification); }
        kindBox.onChange = [this]
        {
            if (auto* st = app.props.getUserSettings()) st->setValue ("levelsKind", kindBox.getSelectedId());
            stop(); if (onKind) onKind(); table.grabKeyboardFocus();
        };
        goBox.onChange = [this] { if (auto* st = app.props.getUserSettings()) st->setValue ("levelsGoTo", goBox.getSelectedId()); table.grabKeyboardFocus(); };
        addAndMakeVisible (kindBox); addAndMakeVisible (goBox);
        caption (status, {}); status.setJustificationType (juce::Justification::centredRight); fit::markMayShrink (status);
        caption (setting, {}); fit::markMayShrink (setting);
        caption (groupRaw, "As rendered", true, juce::Justification::centred); caption (groupOut, "In the files", true, juce::Justification::centred);
        const char* heads[kCols] = { "", "#", "Piece", "Length", "LUFS", "Loudest 3 s", "True peak", "Own level", "Gain", "LUFS", "Loudest 3 s", "True peak" };
        const char* tips[kCols] = { "", "", "", "The length of the piece's file (its tail included).",
            "The loudness of the whole piece as it was rendered (integrated, EBU R 128).", "Its loudest three seconds as rendered (the highest short-term loudness).",
            "The highest true peak as rendered (dBTP: what a converter makes of it between the samples).",
            "The piece's own level, in every stereo file of it: on top of what the level setting gives. Drag, type, or the - and + keys beside it (0.1 dB; with Shift 0.5 dB). "
            "With the keyboard: Left / Right change the chosen piece's level. Double-click puts it back to 0. Heard at once while it plays; nothing is rendered again.",
            "What the file gets in all: the level setting's gain and the piece's own level.", "The loudness the file will have.", "The loudest three seconds of the file.",
            "The true peak the file will have. Orange: over the ceiling of the loudness setting (the export will ask what to do). Red: over full scale." };
        for (int c = 0; c < kCols; ++c)
        {
            caption (head[c], heads[c], true, c == 2 ? juce::Justification::centredLeft : juce::Justification::centred);
            head[c].setTooltip (tips[c]);
        }
        caption (album, {}, true); fit::markMayShrink (album);
        caption (hint, "Space: play / stop.   Click a piece, or Up / Down: go to it (no stop while it plays).   F: back to the piece before.   Left / Right: the chosen piece's level.   Double-click a piece: play from it.");
        fit::markMayShrink (hint);
        view.setViewedComponent (&table, false); view.setScrollBarsShown (true, false);
        addAndMakeVisible (view);
        table.setWantsKeyboardFocus (true);
        setWantsKeyboardFocus (true);
        startThread (juce::Thread::Priority::low);
        startTimerHz (30);
    }
    ~MasterLevelsPanel() override
    {
        stopTimer();
        stop();
        stopMeasuring.store (true); notify();
        stopThread (8000);
    }

    /** 0 the Virtual Master's files, 1 the DDP, 2 the listening copies, 3 as rendered. */
    int kind() const { return juce::jlimit (0, 3, kindBox.getSelectedId() - 1); }
    std::function<void()> onKind;                       // the kind of file was changed: the owner gives the pieces again

    /** The pieces of the kind of file shown, in its order, as their renders stand now. */
    void setPieces (std::vector<Piece> v)
    {
        for (auto& p : v)
            p.key = p.rendered && p.file.existsAsFile() ? p.file.getFullPathName() + "|" + juce::String (p.file.getSize()) + "|" + juce::String (p.file.getLastModificationTime().toMilliseconds()) : juce::String();
        bool same = v.size() == pieces.size();
        for (size_t i = 0; same && i < v.size(); ++i) same = v[i].id == pieces[i].id && v[i].key == pieces[i].key && v[i].name == pieces[i].name && v[i].state == pieces[i].state;
        if (playing && ! same) stop();                  // (what is being played is not what is there any more)
        const auto chosenId = juce::isPositiveAndBelow (chosen, (int) pieces.size()) ? pieces[(size_t) chosen].id : juce::Uuid::null();
        pieces = std::move (v);
        chosen = -1;
        for (size_t i = 0; i < pieces.size(); ++i) if (pieces[i].id == chosenId) chosen = (int) i;
        if (chosen < 0 && ! pieces.empty()) chosen = 0;
        {   // what is not measured yet goes to the thread; figures of renders that have gone are dropped
            const juce::ScopedLock sl (jobLock);
            todo.clear();
            for (auto& p : pieces) if (p.key.isNotEmpty() && measured.find (p.key) == measured.end()) todo.push_back ({ p.key, p.file });
            for (auto it = measured.begin(); it != measured.end();)
            {
                bool used = false; for (auto& p : pieces) used = used || p.key == it->first;
                it = used ? std::next (it) : measured.erase (it);
            }
        }
        notify();
        if (! same) rebuildRows();
        recompute();
    }
    /** A level was changed somewhere else (undo, another page): the rows show the project again. */
    void refreshLevels() { for (int i = 0; i < sliders.size() && i < (int) pieces.size(); ++i) sliders[i]->setValue (ownLevel (i), juce::dontSendNotification); recompute(); }
    void stop()
    {
        if (! playing) return;
        if (mine()) app.stopPlayback();
        playing = false; ab.reset(); playMap.clear(); before = -1;
        playBtn.setButtonText ("Play");
        table.repaint();
    }
    bool isPlaying() const { return playing; }

    bool keyPressed (const juce::KeyPress& k) override
    {
        const auto mods = k.getModifiers();
        if (mods.isCommandDown() || mods.isAltDown()) return false;
        const int code = k.getKeyCode();
        if (code == juce::KeyPress::spaceKey) { if (! spaceIsForRecording()) togglePlay(); return true; }
        if (code == juce::KeyPress::upKey)   { goTo (juce::jmax (0, current() - 1)); return true; }
        if (code == juce::KeyPress::downKey) { goTo (juce::jmin ((int) pieces.size() - 1, current() + 1)); return true; }
        if (code == juce::KeyPress::leftKey || code == juce::KeyPress::rightKey) { nudge (chosen, (code == juce::KeyPress::leftKey ? -1.0 : 1.0) * (mods.isShiftDown() ? 0.5 : 0.1)); return true; }
        if (code == 'f' || code == 'F') { if (playing && juce::isPositiveAndBelow (before, (int) pieces.size())) goTo (before); return true; }
        if (code == juce::KeyPress::homeKey) { goTo (0); return true; }
        return false;
    }

    void paint (juce::Graphics& g) override
    {
        g.fillAll (theme::window);
        // the scale over the bars
        const auto gr = graphHead;
        if (gr.getWidth() > 60)
        {
            g.setFont (juce::FontOptions (11.0f)); g.setColour (theme::dimText);
            for (int d = (int) kScaleLo; d <= 0; d += 6)
            {
                const int x = gr.getX() + xOfDb ((double) d, gr.getWidth());
                g.drawText (juce::String (d), x - 16, gr.getBottom() - 14, 32, 13, juce::Justification::centred);
            }
            g.setFont (juce::FontOptions (13.0f, juce::Font::bold)); g.setColour (theme::text);
            g.drawText (gr.getWidth() >= 400 ? "The files on one scale (LUFS; the mark is the true peak, dBTP)" : gr.getWidth() >= 230 ? "The files on one scale (LUFS)" : "On one scale (LUFS)",
                        gr.withTrimmedBottom (14), juce::Justification::centred);
        }
    }

    void resized() override
    {
        auto r = getLocalBounds();
        {
            auto top = r.removeFromTop (grid::rowH);
            playBtn.setBounds (top.removeFromLeft (96).withSizeKeepingCentre (96, grid::btnH + 2)); top.removeFromLeft (14);
            kindCap.setBounds (top.removeFromLeft (134)); kindBox.setBounds (top.removeFromLeft (330).withSizeKeepingCentre (330, grid::btnH)); top.removeFromLeft (18);
            goCap.setBounds (top.removeFromLeft (200)); goBox.setBounds (top.removeFromLeft (200).withSizeKeepingCentre (200, grid::btnH)); top.removeFromLeft (14);
            status.setBounds (top);
        }
        setting.setBounds (r.removeFromTop (22));
        hint.setBounds (r.removeFromBottom (22));
        album.setBounds (r.removeFromBottom (26));
        r.removeFromBottom (4);
        layoutColumns (r.getWidth() - view.getScrollBarThickness());
        {
            auto groups = r.removeFromTop (20);
            groupRaw.setBounds (groups.getX() + colX[4], groups.getY(), colX[7] - colX[4], 20);
            groupOut.setBounds (groups.getX() + colX[8], groups.getY(), colX[kCols] - colX[8], 20);
        }
        {
            auto hr = r.removeFromTop (30);
            for (int c = 0; c < kCols; ++c) head[c].setBounds (hr.getX() + colX[c], hr.getY(), colX[c + 1] - colX[c], 30);
            graphHead = { hr.getX() + graphX, hr.getY() - 20, graphW, 50 };
        }
        view.setBounds (r);
        layoutTable();
    }

private:
    // ---------------------------------------------------------------- the rows
    struct Table : public juce::Component
    {
        explicit Table (MasterLevelsPanel& p) : owner (p) {}
        void paint (juce::Graphics& g) override { owner.paintRows (g); }
        void mouseDown (const juce::MouseEvent& e) override { grabKeyboardFocus(); owner.rowClicked (e.y / kRow, false); }
        void mouseDoubleClick (const juce::MouseEvent& e) override { owner.rowClicked (e.y / kRow, true); }
        MasterLevelsPanel& owner;
    };
    static constexpr int kRow = 32, kCols = 12;
    static constexpr double kScaleLo = -42.0;

    void layoutColumns (int w)
    {
        // marker, #, name (what is left), length | as rendered: LUFS, loudest 3 s, true peak | own level | in the files: gain, LUFS, loudest 3 s, true peak | the bars
        const int fixed[kCols] = { 26, 34, 0, 112, 70, 96, 88, 250, 70, 70, 96, 88 };
        int sum = 0; for (int f : fixed) sum += f;
        graphW = juce::jlimit (160, 460, (w - sum) / 2);
        const int name = juce::jmax (120, w - sum - graphW - 12);
        int x = 0;
        for (int c = 0; c < kCols; ++c) { colX[c] = x; x += c == 2 ? name : fixed[c]; }
        colX[kCols] = x;
        graphX = x + 12;
    }
    void layoutTable()
    {
        const int w = juce::jmax (200, view.getWidth() - view.getScrollBarThickness());
        table.setSize (w, juce::jmax (view.getHeight(), (int) pieces.size() * kRow));
        for (int i = 0; i < sliders.size(); ++i)
        {
            const int y = i * kRow + (kRow - grid::btnH) / 2, x = colX[7];
            minus[i]->setBounds (x + 4, y, 24, grid::btnH);
            sliders[i]->setBounds (x + 30, y, colX[8] - x - 62, grid::btnH);
            plus[i]->setBounds (colX[8] - 28, y, 24, grid::btnH);
        }
        table.repaint();
    }
    void rebuildRows()
    {
        sliders.clear(); minus.clear(); plus.clear();
        for (int i = 0; i < (int) pieces.size(); ++i)
        {
            auto* s = sliders.add (new juce::Slider());
            s->setSliderStyle (juce::Slider::LinearHorizontal);
            s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 66, grid::btnH);
            s->setRange ((double) MasterItem::kMinLevelDb, (double) MasterItem::kMaxLevelDb, 0.1); s->setTextValueSuffix (" dB");
            s->setDoubleClickReturnValue (true, 0.0); s->setScrollWheelEnabled (false); s->setWantsKeyboardFocus (false);
            s->setValue (ownLevel (i), juce::dontSendNotification);
            s->setTooltip ("This piece's own level in every stereo file of it. Double-click: 0 dB.");
            s->onValueChange = [this, i, s] { setOwnLevel (i, s->getValue()); };
            s->onDragStart = [this, i] { choose (i); };
            table.addAndMakeVisible (s);
            for (int dir = 0; dir < 2; ++dir)
            {
                auto* b = (dir == 0 ? minus : plus).add (new juce::TextButton (dir == 0 ? "-" : "+"));
                b->setTooltip (dir == 0 ? "0.1 dB down (with Shift: 0.5 dB)" : "0.1 dB up (with Shift: 0.5 dB)");
                b->setWantsKeyboardFocus (false);
                b->onClick = [this, i, dir] { choose (i); nudge (i, (dir == 0 ? -1.0 : 1.0) * (juce::ModifierKeys::currentModifiers.isShiftDown() ? 0.5 : 0.1)); };
                table.addAndMakeVisible (b);
            }
        }
        layoutTable();
    }

    // ---------------------------------------------------------------- the figures
    MasteringDef& def() const { return app.project.mastering; }
    double ownLevel (int i) const
    {
        if (! juce::isPositiveAndBelow (i, (int) pieces.size())) return 0.0;
        auto* it = def().findItem (pieces[(size_t) i].id);
        return it != nullptr ? (double) it->levelDb : 0.0;
    }
    const PieceLevels* levelsOf (int i) const
    {
        if (! juce::isPositiveAndBelow (i, (int) pieces.size()) || pieces[(size_t) i].key.isEmpty()) return nullptr;
        auto it = measured.find (pieces[(size_t) i].key);
        return it != measured.end() && it->second.valid() ? &it->second : nullptr;
    }
    void setOwnLevel (int i, double db)
    {
        if (! juce::isPositiveAndBelow (i, (int) pieces.size())) return;
        auto* it = def().findItem (pieces[(size_t) i].id);
        if (it == nullptr) return;
        const float v = juce::jlimit (MasterItem::kMinLevelDb, MasterItem::kMaxLevelDb, (float) (std::round (db * 10.0) / 10.0));
        if (v == it->levelDb) return;
        it->levelDb = v;
        if (touched) touched();
        recompute();
    }
    void nudge (int i, double by)
    {
        if (! juce::isPositiveAndBelow (i, sliders.size())) return;
        sliders[i]->setValue (ownLevel (i) + by, juce::sendNotificationSync);
    }
    /** What every file comes to, what is heard, and the lines of text. */
    void recompute()
    {
        const int n = (int) pieces.size();
        std::vector<const PieceLevels*> ps; std::vector<double> own;
        int notRendered = 0, waiting = 0, stale = 0;
        for (int i = 0; i < n; ++i)
        {
            ps.push_back (levelsOf (i)); own.push_back (ownLevel (i));
            if (! pieces[(size_t) i].rendered) ++notRendered; else if (ps.back() == nullptr) ++waiting;
            if (pieces[(size_t) i].rendered && (pieces[(size_t) i].state == "out of date" || pieces[(size_t) i].state == "rendering...")) ++stale;
        }
        const auto rule = levelSettingOf (def(), kind());
        plan = planLevels (rule, ps, own);
        // heard: the gain the file gets - never so much that its true peak passes full scale; until all are measured, the own levels only
        heard.assign ((size_t) n, 0.0);
        for (int i = 0; i < n; ++i)
        {
            double g = plan.complete ? plan.gainDb[(size_t) i] : own[(size_t) i];
            if (ps[(size_t) i] != nullptr && ps[(size_t) i]->truePeakDb > -99.0) g = juce::jmin (g, -ps[(size_t) i]->truePeakDb);
            heard[(size_t) i] = g;
        }
        if (ab != nullptr)
            for (size_t k = 0; k < playMap.size(); ++k)
                ab->setGain ((int) k, juce::Decibels::decibelsToGain ((float) heard[(size_t) playMap[k]]));
        // the lines
        setting.setText (levelSettingText (rule, kind() == 1) + (kind() == 3 ? juce::String() : "   (Set on " + juce::String (kind() == 0 ? "the Virtual Master" : kind() == 1 ? "the DDP" : "the Listening copy") + " page.)"),
                         juce::dontSendNotification);
        juce::String st; bool warn = false;
        if (n == 0) st = kind() == 1 ? "No tracks are ticked on the DDP page." : "No pieces are ticked.";
        else if (notRendered > 0) { st = juce::String (notRendered) + (notRendered == 1 ? " piece has" : " pieces have") + " no preview yet: press Render previews (top right)."; warn = true; }
        else if (waiting > 0) st = "Measuring " + juce::String (n - waiting + 1) + " of " + juce::String (n) + "...";
        else if (stale > 0) { st = juce::String (stale) + (stale == 1 ? " preview is" : " previews are") + " out of date: you see and hear the last render. Press Render previews (top right)."; warn = true; }
        status.setColour (juce::Label::textColourId, warn ? theme::warn : theme::dimText);
        status.setText (st, juce::dontSendNotification);
        juce::String al;
        if (plan.complete && n > 0)
        {
            auto db = [] (double v) { return v <= -99.0 ? juce::String ("silent") : (v > 0.0 ? "+" : "") + juce::String (v, 1); };
            juce::int64 total = 0; double rate = 48000.0; int overs = 0, clips = 0;
            for (int i = 0; i < n; ++i) { total += ps[(size_t) i]->frames; rate = ps[(size_t) i]->rate; if (plan.over[(size_t) i]) ++overs; if (plan.truePeakDb[(size_t) i] > 0.005) ++clips; }
            const double sec = (double) total / juce::jmax (1.0, rate);
            al = "The " + juce::String (n) + (n == 1 ? " file" : " files") + " as one programme (" + juce::String ((int) (sec / 60.0)) + ":" + juce::String ((int) sec % 60).paddedLeft ('0', 2) + "):   "
               + db (plan.albumLufs) + " LUFS,   highest true peak " + db (plan.albumTruePeakDb) + " dBTP.";
            if (clips > 0) al << "   " << clips << (clips == 1 ? " file passes" : " files pass") << " full scale (heard no louder than full scale).";
            else if (overs > 0) al << "   " << overs << (overs == 1 ? " file cannot" : " files cannot") << " reach the target under the ceiling: the export will ask.";
            album.setColour (juce::Label::textColourId, clips > 0 ? juce::Colour (0xffff6b5e) : overs > 0 ? theme::warn : theme::text);
        }
        album.setText (al, juce::dontSendNotification);
        table.repaint(); repaint (graphHead);
    }

    // ---------------------------------------------------------------- measuring (this panel's thread)
    void run() override
    {
        while (! threadShouldExit())
        {
            std::pair<juce::String, juce::File> job;
            {
                const juce::ScopedLock sl (jobLock);
                if (! todo.empty()) { job = todo.front(); todo.erase (todo.begin()); }
            }
            if (job.first.isEmpty()) { wait (500); continue; }
            PieceLevels L;
            if (! readPieceLevels (job.second, L))
            {
                std::unique_ptr<juce::AudioFormatReader> r (formats.createReaderFor (job.second));
                if (r != nullptr) L = measurePieceLevels (*r, &stopMeasuring);
                if (L.valid()) writePieceLevels (job.second, L);
            }
            if (threadShouldExit()) return;
            juce::Component::SafePointer<MasterLevelsPanel> safe (this);
            juce::MessageManager::callAsync ([safe, key = job.first, L] () mutable
            {
                if (safe == nullptr) return;
                bool wanted = false; for (auto& p : safe->pieces) wanted = wanted || p.key == key;
                if (! wanted) return;
                safe->measured[key] = std::move (L);            // (not valid: it could not be read - it shows as "cannot be read")
                safe->recompute();
            });
        }
    }

    // ---------------------------------------------------------------- playing
    bool mine() const { return app.isPlaying() && app.playInfo.kind == AppContext::PlayInfo::Kind::Other && app.playInfo.id == token; }
    /** The piece being heard (while it plays), else the chosen one. */
    int current() const
    {
        if (playing && ab != nullptr) { const int k = ab->pieceAt (ab->now()); if (juce::isPositiveAndBelow (k, (int) playMap.size())) return playMap[(size_t) k]; }
        return juce::jmax (0, chosen);
    }
    /** Where in piece i a visit lands, in seconds (the choice at the top). */
    double placeIn (int i) const
    {
        const int mode = goBox.getSelectedId();
        const auto* L = levelsOf (i);
        const double len = juce::isPositiveAndBelow (i, (int) pieces.size()) && pieces[(size_t) i].rate > 0.0 ? (double) pieces[(size_t) i].frames / pieces[(size_t) i].rate : 0.0;
        if (mode == 1 && L != nullptr) { double at = 0.0; shortTermMaxLufs (*L, &at); return juce::jlimit (0.0, juce::jmax (0.0, len - 0.5), at); }
        if (mode == 2 && playing && ab != nullptr)
        {
            const int k = ab->pieceAt (ab->now());
            if (juce::isPositiveAndBelow (k, (int) ab->pieces.size()) && pieces[(size_t) i].rate > 0.0)
                return juce::jlimit (0.0, juce::jmax (0.0, len - 1.0), (double) (ab->now() - ab->pieces[(size_t) k].begin) / pieces[(size_t) i].rate);
        }
        return 0.0;
    }
    void say (const juce::String& t, bool warn = true) { status.setColour (juce::Label::textColourId, warn ? theme::warn : theme::dimText); status.setText (t, juce::dontSendNotification); }
    void choose (int i) { if (juce::isPositiveAndBelow (i, (int) pieces.size()) && chosen != i) { chosen = i; table.repaint(); } }
    void togglePlay() { if (playing) stop(); else startAt (juce::jmax (0, chosen)); }
    void startAt (int i)
    {
        if (app.engine.isRecording()) { say ("Stop recording first."); return; }
        std::vector<AppContext::RenderPlayItem> items; std::vector<int> map; int from = -1;
        double rate = 0.0; int otherRate = 0;
        for (int k = 0; k < (int) pieces.size(); ++k)
        {
            const auto& p = pieces[(size_t) k];
            if (! p.rendered || p.frames <= 0 || p.rate <= 0.0 || ! p.file.existsAsFile()) continue;
            if (rate <= 0.0) rate = p.rate; else if (std::abs (p.rate - rate) > 0.5) { ++otherRate; continue; }
            if (k == i) from = (int) items.size();
            items.push_back ({ p.file, 0.0, p.rate, p.frames, juce::Decibels::decibelsToGain ((float) heard[(size_t) k]) });
            map.push_back (k);
        }
        if (items.empty()) { say ("There is nothing to play yet: press Render previews (top right)."); return; }
        const double sec = from >= 0 ? placeIn (i) : 0.0;
        std::shared_ptr<AbPlan> p;
        const auto err = app.playAb (items, juce::jmax (0, from), sec, token, outFirst ? outFirst() : 0, p);
        if (err.isNotEmpty() || p == nullptr) { say (err.isNotEmpty() ? err : juce::String ("It could not be played.")); return; }
        ab = std::move (p); playMap = std::move (map); playing = true; before = -1;
        playBtn.setButtonText ("Stop");
        if (otherRate > 0) say (juce::String (otherRate) + (otherRate == 1 ? " piece is" : " pieces are") + " at another sample rate and cannot be played with the others.");
        else if (! plan.complete) say ("Until every piece is measured you hear the pieces with their own levels only.", false);
        table.repaint();
    }
    /** Piece i: while it plays, the sound goes there without stopping; otherwise it is the chosen one (Play starts on it). */
    void goTo (int i)
    {
        if (! juce::isPositiveAndBelow (i, (int) pieces.size())) return;
        if (playing && ab != nullptr)
        {
            int k = -1; for (size_t m = 0; m < playMap.size(); ++m) if (playMap[m] == i) k = (int) m;
            if (k >= 0)
            {
                const int was = current();
                const double sec = placeIn (i);
                ab->jump (ab->pieces[(size_t) k].begin + (juce::int64) std::llround (sec * pieces[(size_t) i].rate));
                if (was != i) before = was;
            }
        }
        chosen = i;
        {   // the row is brought into view
            const int lo = juce::jmax (0, (i + 1) * kRow - view.getHeight()), hi = i * kRow;
            if (lo <= hi) view.setViewPosition (view.getViewPositionX(), juce::jlimit (lo, hi, view.getViewPositionY()));
        }
        table.repaint();
    }
    void rowClicked (int row, bool twice)
    {
        if (! juce::isPositiveAndBelow (row, (int) pieces.size())) return;
        if (twice) { if (! playing) { chosen = row; startAt (row); } return; }      // (the first click of the two has gone there already)
        goTo (row);
    }
    void timerCallback() override
    {
        if (! playing) return;
        if (! mine() || app.engine.playbackFinished())
        {
            if (mine()) app.stopPlayback();
            playing = false; ab.reset(); playMap.clear(); before = -1;
            playBtn.setButtonText ("Play");
        }
        table.repaint();
    }

    // ---------------------------------------------------------------- drawing the rows
    static int xOfDb (double db, int w) { return juce::roundToInt ((double) w * juce::jlimit (0.0, 1.0, (db - kScaleLo) / (0.0 - kScaleLo))); }
    static juce::String lengthOf (juce::int64 frames, double rate)
    {
        if (frames <= 0 || rate <= 0.0) return {};
        const double s = (double) frames / rate;
        return juce::String ((int) (s / 60.0)) + ":" + juce::String ((int) s % 60).paddedLeft ('0', 2);
    }
    void paintRows (juce::Graphics& g)
    {
        const int w = table.getWidth();
        const auto clip = g.getClipBounds();
        auto num = [] (double v) { return v <= -99.0 ? juce::String ("silent") : juce::String (v, 1); };
        auto signedNum = [] (double v) { return (v > 0.0 ? "+" : "") + juce::String (v, 1); };
        const int nowPiece = playing ? current() : -1;
        const auto rule = levelSettingOf (def(), kind());
        const bool byLoudness = rule.normalise && rule.loudnessMode != 0;
        const juce::Colour red (0xffff6b5e);
        for (int i = 0; i < (int) pieces.size(); ++i)
        {
            const juce::Rectangle<int> row (0, i * kRow, w, kRow);
            if (! row.intersects (clip)) continue;
            const auto& p = pieces[(size_t) i];
            g.setColour (i == chosen ? theme::selected : (i % 2 == 0 ? theme::row : theme::rowAlt)); g.fillRect (row);
            if (i == nowPiece) { g.setColour (theme::accent); g.fillRect (row.withWidth (4)); }
            auto cell = [&] (int c) { return juce::Rectangle<int> (colX[c], row.getY(), colX[c + 1] - colX[c], kRow).reduced (4, 0); };
            g.setFont (juce::FontOptions (13.5f));
            // the marker: playing here / the piece F goes back to
            if (i == nowPiece)
            {
                juce::Path tri; const auto m = cell (0).toFloat().withSizeKeepingCentre (10.0f, 12.0f);
                tri.addTriangle (m.getX(), m.getY(), m.getX(), m.getBottom(), m.getRight(), m.getCentreY());
                g.setColour (theme::text); g.fillPath (tri);
            }
            else if (playing && i == before) { g.setColour (theme::dimText); g.drawText ("F", cell (0), juce::Justification::centred); }
            g.setColour (theme::dimText); g.drawText (juce::String (i + 1), cell (1), juce::Justification::centred);
            {
                auto nc = cell (2);
                if (p.rendered && p.state.isNotEmpty())                          // (its render is not the piece as it is now)
                {
                    const int sw = juce::jmin (nc.getWidth() / 2, 112);
                    g.setColour (theme::warn); g.drawText (p.state, nc.removeFromRight (sw), juce::Justification::centredRight, true);
                }
                g.setColour (theme::text); g.drawText (p.name, nc, juce::Justification::centredLeft, true);
            }
            const auto* L = levelsOf (i);
            juce::String len = lengthOf (p.frames, p.rate);
            if (i == nowPiece && ab != nullptr && p.rate > 0.0)
            {
                const int k = ab->pieceAt (ab->now());
                if (juce::isPositiveAndBelow (k, (int) ab->pieces.size()))
                {
                    const double in = (double) (ab->now() - ab->pieces[(size_t) k].begin) / p.rate;
                    len = juce::String ((int) (in / 60.0)) + ":" + juce::String ((int) in % 60).paddedLeft ('0', 2) + " / " + len;
                    // how far through the piece it is: a line along the foot of the row
                    const double part = juce::jlimit (0.0, 1.0, (double) (ab->now() - ab->pieces[(size_t) k].begin) / (double) juce::jmax ((juce::int64) 1, ab->pieces[(size_t) k].frames));
                    g.setColour (theme::accent.withAlpha (0.9f)); g.fillRect (row.getX() + 4, row.getBottom() - 3, juce::roundToInt ((double) (w - 4) * part), 3);
                }
            }
            g.setColour (theme::dimText); g.drawText (len, cell (3), juce::Justification::centred);
            if (! p.rendered || p.key.isEmpty())
            {
                g.setColour (theme::warn);
                g.drawText (p.state.isNotEmpty() ? p.state : juce::String ("not rendered"), juce::Rectangle<int> (colX[4], row.getY(), colX[7] - colX[4], kRow), juce::Justification::centred);
            }
            else if (L == nullptr)
            {
                const bool failed = measured.find (p.key) != measured.end();
                g.setColour (failed ? theme::warn : theme::dimText);
                g.drawText (failed ? "cannot be read" : "measuring...", juce::Rectangle<int> (colX[4], row.getY(), colX[7] - colX[4], kRow), juce::Justification::centred);
            }
            else
            {
                g.setColour (theme::dimText);
                g.drawText (num (L->lufs), cell (4), juce::Justification::centred);
                g.drawText (num (shortTermMaxLufs (*L)), cell (5), juce::Justification::centred);
                g.drawText (num (L->truePeakDb), cell (6), juce::Justification::centred);
            }
            // the bars' ground, with the scale's lines
            const juce::Rectangle<int> gr (graphX, row.getY() + 5, graphW, kRow - 10);
            g.setColour (theme::wellDark); g.fillRect (gr);
            g.setColour (theme::grid.withAlpha (0.7f));
            for (int d = (int) kScaleLo + 6; d < 0; d += 6) g.fillRect (gr.getX() + xOfDb ((double) d, gr.getWidth()), gr.getY(), 1, gr.getHeight());
            if (plan.complete && (size_t) i < plan.gainDb.size())
            {
                const size_t k = (size_t) i;
                g.setFont (juce::FontOptions (13.5f, juce::Font::bold));
                g.setColour (theme::text);
                g.drawText (signedNum (plan.gainDb[k]), cell (8), juce::Justification::centred);
                g.drawText (num (plan.lufs[k]), cell (9), juce::Justification::centred);
                g.drawText (num (plan.shortMaxLufs[k]), cell (10), juce::Justification::centred);
                const bool clipsNow = plan.truePeakDb[k] > 0.005;
                g.setColour (clipsNow ? red : plan.over[k] ? theme::warn : theme::text);
                g.drawText (plan.truePeakDb[k] > 0.0 ? signedNum (plan.truePeakDb[k]) : num (plan.truePeakDb[k]), cell (11), juce::Justification::centred);
                // the file on the scale: its loudest three seconds (pale), its loudness (full), its true peak (a mark)
                if (plan.shortMaxLufs[k] > -99.0) { g.setColour (theme::accent.withAlpha (0.35f)); g.fillRect (gr.withWidth (xOfDb (plan.shortMaxLufs[k], gr.getWidth())).reduced (0, 3)); }
                if (plan.lufs[k] > -99.0) { g.setColour (theme::accent); g.fillRect (gr.withWidth (xOfDb (plan.lufs[k], gr.getWidth())).reduced (0, 3)); }
                if (plan.truePeakDb[k] > -99.0)
                {
                    g.setColour (clipsNow ? red : plan.over[k] ? theme::warn : theme::text);
                    g.fillRect (gr.getX() + juce::jmin (gr.getWidth() - 3, xOfDb (plan.truePeakDb[k], gr.getWidth())), gr.getY(), 3, gr.getHeight());
                }
                if (byLoudness) { g.setColour (juce::Colour (0xff3fbf6a)); g.fillRect (gr.getX() + xOfDb ((double) rule.wantedLufs(), gr.getWidth()), row.getY(), 1, kRow); }
                if (plan.albumLufs > -99.0) { g.setColour (theme::text.withAlpha (0.85f)); for (int y = row.getY(); y < row.getBottom(); y += 4) g.fillRect (gr.getX() + xOfDb (plan.albumLufs, gr.getWidth()), y, 1, 2); }
            }
            g.setColour (theme::border); g.fillRect (row.getX(), row.getBottom() - 1, w, 1);
        }
    }

    AppContext& app;
    std::function<void()> touched; std::function<int()> outFirst;
    juce::AudioFormatManager formats;
    std::vector<Piece> pieces;
    std::map<juce::String, PieceLevels> measured;       // by Piece::key; message thread
    LevelPlan plan;
    std::vector<double> heard;                          // what each piece is played at, dB
    int chosen = -1, before = -1;                       // the chosen row; the piece F goes back to (while it plays)
    juce::CriticalSection jobLock;
    std::vector<std::pair<juce::String, juce::File>> todo;
    std::atomic<bool> stopMeasuring { false };
    // playing
    bool playing = false;
    juce::Uuid token;
    std::shared_ptr<AbPlan> ab;
    std::vector<int> playMap;                           // the plan's pieces as rows of 'pieces'
    // the page
    juce::TextButton playBtn { "Play" };
    juce::Label kindCap, goCap, status, setting, groupRaw, groupOut, head[kCols], album, hint;
    juce::ComboBox kindBox, goBox;
    juce::Viewport view;
    Table table;
    juce::OwnedArray<juce::Slider> sliders;
    juce::OwnedArray<juce::TextButton> minus, plus;
    int colX[kCols + 1] = {}, graphX = 0, graphW = 200;
    juce::Rectangle<int> graphHead;
};
} // namespace td
