#include <array>
#include <limits>
#include "WaveDraw.h"
#include "TakeWindow.h"
#include "PaintProfile.h"
#include "TakeVersions.h"
#include "HeldPicture.h"
#include "FixTools.h"
#include "ColourPicker.h"
#include "MarkerStrip.h"
#include "TakeSheetExport.h"
#include "../core/AudioFormats.h"
#include "ClipName.h"
#include "DirtyRuns.h"
#include "BarStrip.h"
#include "TuningLine.h"
#include "../core/StereoJoin.h"
#include "KeyMap.h"
#include "TrackHead.h"

namespace td
{
static constexpr int kBannerH = 50;      // (3.63.0: the banner strip; the band under the ruler is laneH - the banners and, when shown, the tuning line. 3.72.0: the ruler's
                                         //  height - with the marker strip at its top - is TakeTimeline::rulerH: the strip folds away)
static int kNameW = 170;                          // width of the track-name column (drag its right edge to change it; shared by all take windows)      // (the top 14 pixels of the ruler band are the marker strip)

/** 3.18.4: one word along the bottom of a take ("DUD", "LOST 0.3 s", "ROOM TONE", "Bar 17 - 39"), the shorter forms it may take on a narrow take
    (see fitLabel), and where it ends up. */
struct TakeStripWord { std::vector<juce::String> forms; bool cutLast = true; juce::Colour colour; juce::String text; int x = 0; };

/** The words along the bottom of a take, left to right: DUD in red; CUT SHORT (a file stopped taking data, the drive was full or gone) in red, or
    LOST (a disk overrun while it was recorded: that much silence is in the files) in orange; ROOM TONE and the bars in green-blue. */
static std::vector<TakeStripWord> takeStripWords (const TakeGroup& grp)
{
    std::vector<TakeStripWord> v;
    const auto add = [&v] (std::vector<juce::String> forms, bool cutLast, juce::Colour colour)
    {
        TakeStripWord w; w.forms = std::move (forms); w.cutLast = cutLast; w.colour = colour; v.push_back (std::move (w));
    };
    const juce::Colour red (0xffff3b3b), orange (0xffffa030), teal (0xff3ee0c0);
    if (grp.dud) add ({ "DUD" }, true, red);
    if (grp.writeFailed) add ({ "CUT SHORT" }, true, red);
    else if (grp.lostSamples > 0) add ({ "LOST " + lostText (grp.lostSamples, grp.sampleRate), "LOST" }, true, orange);
    if (grp.roomTone && grp.roomToneIn >= 0.0) add ({ "ROOM TONE " + juce::String (grp.roomToneIn, 1) + " - " + juce::String (grp.roomToneOut, 1) + " s", "ROOM TONE" }, true, teal);
    else if (grp.roomTone) add ({ "ROOM TONE" }, true, teal);
    if (grp.barIn > 0) add (barsLabelForms (grp.barIn, grp.barOut), false, teal);     // (a bar number is never cut in half)
    return v;
}

/** Lays the words out in a strip at most 'maxW' wide and returns the strip's width (0: not even one letter fits). When everything fits it looks as
    it always has (5 px either side, 10 px between words). On a narrower take the spacing tightens and each word in turn takes the longest of its
    forms that fits in what is left, the line ending at the first that cannot show anything: a narrow take keeps what it can (the bars lose the
    word "Bar" first) instead of losing the whole line. */
static int layoutTakeStrip (std::vector<TakeStripWord>& words, const juce::Font& font, int maxW)
{
    const auto widthOf = [&font] (const juce::String& s) { return juce::GlyphArrangement::getStringWidthInt (font, s); };
    int x = 5, right = 0;
    for (auto& w : words) { w.text = w.forms.empty() ? juce::String() : w.forms.front(); w.x = x; right = x + widthOf (w.text); x = right + 10; }
    if (right > 0 && right + 5 <= maxW) return right + 5;
    x = 2; right = 0;
    for (auto& w : words) w.text.clear();
    for (auto& w : words)
    {
        w.text = fitLabel (w.forms, w.cutLast, maxW - 1 - x, widthOf);
        if (w.text.isEmpty()) break;
        w.x = x; right = x + widthOf (w.text); x = right + 6;
    }
    return right > 0 ? juce::jmin (maxW, right + 1) : 0;
}

/** The scrolling content: ruler, one lane of take names, then one row per track. */
/** The little non-modal box for a take (right-click it): IN Bar / OUT Bar side by side, and a Notes box under them (so it can be filled in while recording, with the
    keyboard already in the IN box). Enter in IN goes to OUT, Enter in OUT saves; Tab goes on to Notes (Enter there is a new line, Ctrl + Enter saves).
    3.21.0, outOnly (the N key): only the OUT Bar, filled in and selected - type the bar and press Enter (the IN Bar and the notes stay as they are). */
class BarsPopup : public juce::Component
{
public:
    BarsPopup (const juce::String& title, int bin, int bout, const juce::String& notes, std::function<void (int, int, const juce::String&)> ok, std::function<void()> more, std::function<void()> close,
               bool outOnly = false)
        : onOk (std::move (ok)), onMore (std::move (more)), onClose (std::move (close)), origIn (juce::jmax (0, bin)), origOut (juce::jmax (0, bout)), origNotes (notes.trim()), onlyOut (outOnly)
    {
        setSize (400, 196);
        titleLabel.setText (title, juce::dontSendNotification); titleLabel.setFont (juce::FontOptions (12.5f, juce::Font::bold)); titleLabel.setColour (juce::Label::textColourId, theme::text);
        inLabel.setText ("IN Bar", juce::dontSendNotification); outLabel.setText ("OUT Bar", juce::dontSendNotification); notesLabel.setText ("Notes", juce::dontSendNotification);
        for (auto* l : { &inLabel, &outLabel, &notesLabel }) { l->setColour (juce::Label::textColourId, theme::text); addAndMakeVisible (l); }
        for (auto* e : { &inEd, &outEd })
        {
            e->setInputRestrictions (5, "0123456789"); e->setSelectAllWhenFocused (true); e->setJustification (juce::Justification::centredLeft);
            e->onEscapeKey = [this] { if (onClose) onClose(); };
            addAndMakeVisible (e);
        }
        notesEd.setMultiLine (true, true); notesEd.setReturnKeyStartsNewLine (true); notesEd.setTabKeyUsedAsCharacter (false);
        notesEd.setInputRestrictions (2000); notesEd.setScrollbarsShown (true);
        notesEd.setTextToShowWhenEmpty ("a note about this take (shown when you point at it, and on the take sheet)", theme::text.withAlpha (0.4f));
        notesEd.setText (notes, false);
        notesEd.onEscapeKey = [this] { if (onClose) onClose(); };
        notesEd.onCtrlReturn = [this] { commit(); };
        addAndMakeVisible (notesEd);
        inEd.setText (bin > 0 ? juce::String (bin) : juce::String(), false); outEd.setText (bout > 0 ? juce::String (bout) : juce::String(), false);
        inEd.onReturnKey = [this] { outEd.grabKeyboardFocus(); outEd.selectAll(); };
        outEd.onReturnKey = [this] { commit(); };
        okBtn.onClick = [this] { commit(); };
        moreBtn.onClick = [this] { if (onMore) onMore(); };
        for (auto* b : { &okBtn, &moreBtn }) addAndMakeVisible (b);
        addAndMakeVisible (titleLabel);
        setFocusContainerType (FocusContainerType::keyboardFocusContainer);       // (Tab goes IN -> OUT -> Notes -> the buttons, and round)
        if (onlyOut)                                                              // (the IN box keeps the take's IN Bar, unseen: OK passes it on as it was)
        {
            for (juce::Component* c : { (juce::Component*) &inLabel, (juce::Component*) &inEd, (juce::Component*) &notesLabel, (juce::Component*) &notesEd, (juce::Component*) &moreBtn }) c->setVisible (false);
            setSize (260, 70);
        }
    }
    void focusFirst() { auto& first = onlyOut ? outEd : inEd; first.grabKeyboardFocus(); first.selectAll(); }
    /** What is typed in the box now; true when it differs from what the box opened with. */
    bool typed (int& bin, int& bout, juce::String& notes) const
    {
        bin = inEd.getText().getIntValue(); bout = outEd.getText().getIntValue(); notes = notesEd.getText().trim();
        return bin != origIn || bout != origOut || notes != origNotes;
    }
    void paint (juce::Graphics& g) override
    {
        g.setColour (theme::panel); g.fillRoundedRectangle (getLocalBounds().toFloat(), 6.0f);
        g.setColour (juce::Colour (0xff19d3b5)); g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.0f), 6.0f, 2.0f);
    }
    void resized() override
    {
        auto r = getLocalBounds().reduced (10, 8);
        titleLabel.setBounds (r.removeFromTop (20)); r.removeFromTop (4);
        if (onlyOut)
        {
            auto a = r.removeFromTop (26);
            outLabel.setBounds (a.removeFromLeft (62)); outEd.setBounds (a.removeFromLeft (70)); a.removeFromLeft (12);
            okBtn.setBounds (a.removeFromLeft (60).withSizeKeepingCentre (60, juce::jmin (26, grid::btnH)));
            return;
        }
        auto a = r.removeFromTop (26);                                                                  // IN and OUT side by side
        inLabel.setBounds (a.removeFromLeft (52)); inEd.setBounds (a.removeFromLeft (70)); a.removeFromLeft (22);
        outLabel.setBounds (a.removeFromLeft (62)); outEd.setBounds (a.removeFromLeft (70)); r.removeFromTop (6);
        notesLabel.setBounds (r.removeFromTop (18));
        notesEd.setBounds (r.removeFromTop (70)); r.removeFromTop (8);
        auto c = r.removeFromTop (grid::btnH); okBtn.setBounds (c.removeFromLeft (70)); c.removeFromLeft (6); moreBtn.setBounds (c.removeFromLeft (90));
    }
    bool keyPressed (const juce::KeyPress& k) override { if (k == juce::KeyPress::escapeKey) { if (onClose) onClose(); return true; } return false; }
private:
    /** A multi-line box where Enter is a new line and Ctrl + Enter saves the whole popup. */
    struct NotesEditor : public juce::TextEditor
    {
        bool keyPressed (const juce::KeyPress& k) override
        {
            if ((k.getKeyCode() == juce::KeyPress::returnKey) && (k.getModifiers().isCtrlDown() || k.getModifiers().isCommandDown())) { if (onCtrlReturn) onCtrlReturn(); return true; }
            return juce::TextEditor::keyPressed (k);
        }
        std::function<void()> onCtrlReturn;
    };
    void commit() { if (onOk) onOk (inEd.getText().getIntValue(), outEd.getText().getIntValue(), notesEd.getText().trim()); }
    juce::Label titleLabel, inLabel, outLabel, notesLabel;
    juce::TextEditor inEd, outEd;
    NotesEditor notesEd;
    juce::TextButton okBtn { "OK" }, moreBtn { "More..." };
    std::function<void (int, int, const juce::String&)> onOk; std::function<void()> onMore, onClose;
    const int origIn, origOut; const juce::String origNotes;
    const bool onlyOut;
};

/** 3.64.0 (asked for on 24 November 2026): moving a track's clips onto another track also says what then happens to the track they came from -
    "'remove the current track from take window' and 'Delete track from the project' ... there would also be a 'keep audio track' option too" - with
    the answer given last time as the default. The three answers, in the Move clips box. */
class ThenTrackChoice : public juce::Component
{
public:
    enum { keep = 0, remove = 1, erase = 2 };
    ThenTrackChoice (bool several, int initial)
    {
        const juce::String texts[3] = { several ? "Keep the tracks" : "Keep the track",
                                        several ? "Remove them from this take window" : "Remove it from this take window",
                                        several ? "Delete them from the project (each one with no audio left anywhere)"
                                                : "Delete it from the project (if it has no audio left anywhere)" };
        for (int i = 0; i < 3; ++i)
        {
            auto& b = buttons[(size_t) i];
            b.setButtonText (texts[i]);
            b.setRadioGroupId (7364);
            b.setToggleState (i == juce::jlimit (0, 2, initial), juce::dontSendNotification);
            addAndMakeVisible (b);
        }
        setSize (480, 3 * 26 + 6);
    }
    int chosen() const { for (int i = 0; i < 3; ++i) if (buttons[(size_t) i].getToggleState()) return i; return keep; }
    void resized() override { for (int i = 0; i < 3; ++i) buttons[(size_t) i].setBounds (0, 3 + i * 26, getWidth(), 24); }
private:
    std::array<juce::ToggleButton, 3> buttons;
};

class TakeTimeline : public juce::Component, public juce::TooltipClient, private juce::ChangeListener, private juce::Timer
{
public:
    /** Pointing at a take that has notes shows them. */
    juce::String getTooltip() override
    {
        if (const auto t = masterTip (getMouseXYRelative()); t.isNotEmpty()) return t;       // 4.1.0
        if (const auto t = foldTip (getMouseXYRelative()); t.isNotEmpty()) return t;         // 3.72.0
        if (const auto t = tuningTipAt (getMouseXYRelative()); t.isNotEmpty()) return t;      // 3.63.0
        if (auto* g = groupAt (getMouseXYRelative(), true))
            if (g->notes.isNotEmpty()) return "Take " + pad3 (g->number) + " notes (right-click the take to change them):\n" + g->notes;
        return {};
    }

    TakeTimeline (AppContext& a, const juce::Uuid& wid, juce::Viewport& vp)
        : app (a), windowId (wid), viewport (vp)
    {
        td::registerAudioFormats (formatManager);
        setWantsKeyboardFocus (true);
        startTimerHz (30);
        app.project.addChangeListener (this);
    }
    ~TakeTimeline() override { app.project.removeChangeListener (this); }

    /** The viewport would use the arrow keys to scroll: hand every key straight to the take window instead (it zooms with them). */
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (auto* w = findParentComponentOfClass<TakeWindowComponent>()) return w->keyPressed (k);
        return false;
    }

    double pixelsPerSecond = 12.0;
    int barHighlight = 0;                       // "Search for bar": takes that contain this bar get a blue-green frame (0 = off)
    std::vector<juce::Uuid> selectedTakes;      // takes picked for Bounce Out (click one; Ctrl + click adds or removes) - drawn a little darker
    juce::Uuid lastClickedTake = juce::Uuid::null();     // the take clicked last, with any button - also the one being recorded, which cannot be selected (B: its bars, 3.8.0)
    std::vector<juce::Uuid> selectedTracks;     // track names picked (click; Shift + click: every track in between; Ctrl + click: one more / less) - right-click: remove them
    juce::Uuid trackAnchor;
    /** A click on a track's name: on its own = only this track (or none, if it was the only one); Shift = every track from the last one clicked to
        this one; Ctrl = this one in or out. */
    void clickTrackName (const juce::Uuid& id, const juce::ModifierKeys& mods)
    {
        const auto shown = shownTracks();
        auto rowOfId = [&] (const juce::Uuid& t) { for (size_t i = 0; i < shown.size(); ++i) if (shown[i]->id == t) return (int) i; return -1; };
        const bool ctrl = mods.isCtrlDown() || mods.isCommandDown();
        const int a = rowOfId (trackAnchor), b = rowOfId (id);
        auto has = [this] (const juce::Uuid& t) { return std::find (selectedTracks.begin(), selectedTracks.end(), t) != selectedTracks.end(); };
        if (mods.isShiftDown() && a >= 0 && b >= 0)
        {
            if (! ctrl) selectedTracks.clear();
            for (int i = juce::jmin (a, b); i <= juce::jmax (a, b); ++i) if (! has (shown[(size_t) i]->id)) selectedTracks.push_back (shown[(size_t) i]->id);
        }
        else if (ctrl)
        {
            if (has (id)) selectedTracks.erase (std::remove (selectedTracks.begin(), selectedTracks.end(), id), selectedTracks.end());
            else selectedTracks.push_back (id);
            trackAnchor = id;
        }
        else
        {
            if (! mods.isShiftDown() && selectedTracks.size() == 1 && selectedTracks.front() == id) selectedTracks.clear();
            else selectedTracks.assign (1, id);
            trackAnchor = id;
        }
        repaint();
    }
    bool trackSelected (const juce::Uuid& id) const { return std::find (selectedTracks.begin(), selectedTracks.end(), id) != selectedTracks.end(); }
    bool isTakeSelected (const juce::Uuid& id) const { return std::find (selectedTakes.begin(), selectedTakes.end(), id) != selectedTakes.end(); }
    /** 3.63.0: the band under the ruler: the take banners (kBannerH) and, while the tuning line is shown, its lane under them (tuning::kLaneH). */
    int laneH = kBannerH;
    int tuneH() const { return laneH - kBannerH; }
    /** 3.72.0: the lanes above the tracks fold (LaneFold.h): the marker strip at the top of the ruler (away altogether) and the tuning line (to one
        thin line). The window owns the folds; refreshBand() works the heights out again. */
    lanefold::Folds* folds = nullptr;
    bool isFolded (const char* lane) const { return folds != nullptr && folds->isFolded (lane); }
    int markH = markerui::kStripH, rulerH = 34 + markerui::kStripH + barui::stripHeight (false);
    int barsH = barui::stripHeight (false);  // 4.2.11: the bars lane (BarStrip.h), between the marker strip and the times: y markH .. markH + barsH (0: folded away)
    /** The bars lane's height now: folded away, for the bar numbers alone, or with the line above them that the repeat marks ("2nd") stand on. */
    int wantBarsH() const
    {
        if (isFolded ("bars")) return 0;
        bool anyRepeat = false;
        if (auto* w = const_cast<TakeTimeline*> (this)->def()) for (auto& g : w->groups) for (auto& m : g.barMarks) anyRepeat = anyRepeat || m.repeat > 0;
        return barui::stripHeight (anyRepeat);
    }
    int wantLaneH() const { return kBannerH + (app.tuningShow ? (isFolded ("tuning") ? lanefold::kFoldedH : (folds != nullptr ? folds->height ("tuning", tuning::kLaneH) : tuning::kLaneH)) : 0); }
    // ---- 3.79.0: the tuning lane's height, by dragging the line under it (LaneFold.h: onJoin)
    bool onTuneJoin (const juce::MouseEvent& e) const       // (e: in the band's own coordinates)
    {
        return folds != nullptr && tuneH() > 0 && ! isFolded ("tuning") && lanefold::onJoin (e.y, rulerH + laneH)
               && std::abs (e.x - (viewport.getViewPositionX() + kNameW)) > 4;                  // (not the names column's own width handle)
    }
    bool laneDrag = false; int laneDragH0 = 0, laneDragY0 = 0;
    void laneDragTo (int screenY, bool done)
    {
        const int room = viewport.getMaximumVisibleHeight() - 80 - rulerH - kBannerH;           // (the tracks keep 80 pixels at least)
        folds->setHeight ("tuning", juce::jlimit (46, juce::jmax (46, room), laneDragH0 + (screenY - laneDragY0)), done);
        refreshBand();
    }
    void refreshBand (bool relayout = true)
    {
        markH = isFolded ("markers") ? 0 : markerui::kStripH;
        barsH = wantBarsH(); rulerH = 34 + markH + barsH;
        laneH = wantLaneH();
        if (relayout) { applyHeightLevel(); repaint(); }
    }
    std::function<int()> lanesFolded;                               // how many of the window's lanes are folded (lights the LANES key)
    std::function<void (juce::Rectangle<int>)> onLanesKey;         // the LANES key clicked: the window shows its menu (by this area, on the screen)
    juce::Rectangle<int> lanesKeyBox (int sx) const { return lanefold::keyBox (sx, markH + barsH + 8); }      // (in the names column, beside the ruler)
    bool foldGesture = false;
    /** A click on a lane's triangle, on the folded tuning lane or on the LANES key does that (true: it was one of them). e: in the band's own
        coordinates (shifted down by 'shift' when the band is held at the top of a scrolled window). */
    bool foldClick (const juce::MouseEvent& e, int shift)
    {
        if (e.y >= 0 && e.y < rulerH + laneH && ! e.mods.isPopupMenu() && masterClick (e.getPosition())) return true;      // 4.1.0: the master M / S
        if (folds == nullptr || e.y < 0 || e.y >= rulerH + laneH) return false;
        const int sx = viewport.getViewPositionX();
        const auto p = e.getPosition();
        const bool inNames = e.x >= sx && e.x < sx + kNameW - 4;
        if (inNames && lanesKeyBox (sx).contains (p))
        {
            if (onLanesKey) onLanesKey (localAreaToGlobal (lanesKeyBox (sx).translated (0, shift)));
            return true;
        }
        auto tri = [&] (int top) { return inNames && lanefold::triangleBox (sx, kNameW, top).expanded (3, 0).contains (p); };
        auto fold = [&] (const char* lane, bool f) { if (e.mods.isPopupMenu()) { if (onLanesKey) onLanesKey (localAreaToGlobal (juce::Rectangle<int> (p.x, p.y + shift, 1, 1))); } else folds->set (lane, f); return true; };
        if (markH > 0 && e.y < markH && tri (0)) return fold ("markers", true);
        if (barsH > 0 && e.y >= markH && e.y < markH + barsH && tri (markH)) return fold ("bars", true);      // (4.2.11)
        const int tt = rulerH + kBannerH;
        if (tuneH() > 0 && e.y >= tt && e.y < tt + tuneH())
        {
            if (isFolded ("tuning")) { if (inNames) fold ("tuning", false); return true; }     // (folded: its name opens it; the rest of its line does nothing)
            if (tri (tt)) return fold ("tuning", true);
        }
        return false;
    }
    juce::String foldTip (juce::Point<int> p) const
    {
        if (folds == nullptr) return {};
        const int sy = viewport.getViewPositionY(), sx = viewport.getViewPositionX();
        if (sy > 0 && p.y >= sy && p.y < sy + rulerH + laneH) p.y -= sy;
        if (p.y >= rulerH + laneH || p.x < sx || p.x >= sx + kNameW) return {};
        if (lanesKeyBox (sx).contains (p)) return lanefold::keyTip();
        const int tt = rulerH + kBannerH;
        if (tuneH() > 0 && p.y >= tt && p.y < tt + tuneH())
        {
            if (isFolded ("tuning")) return "Folded: click to open the tuning lane again (the LANES key, beside the ruler, opens them all).";
            if (lanefold::triangleBox (sx, kNameW, tt).expanded (3, 0).contains (p)) return "Fold the tuning lane away, to give the tracks more room (right-click: the lanes' menu).";
        }
        if (markH > 0 && p.y < markH && lanefold::triangleBox (sx, kNameW, 0).expanded (3, 0).contains (p))
            return "Fold the marker strip away, to give the tracks more room (the LANES key, beside the ruler, brings it back).";
        if (barsH > 0 && p.y >= markH && p.y < markH + barsH)
            return lanefold::triangleBox (sx, kNameW, markH).expanded (3, 0).contains (p)
                     ? juce::String ("Fold the bars lane away, to give the tracks more room (the LANES key, beside the ruler, brings it back).")
                     : juce::String ("The bars lane: press 9 to mark the bar at the playhead. Right-click a bar mark for its number, a repeat mark, or to delete it; drag it to move it.");
        return {};
    }
    int shownTuningGen = -1, shownLiveGen = -1;
    tuning::Mode shownTuningMode = tuning::Mode::relative; double shownTuningA = 440.0;
    /** The reading nearest the mouse in the tuning lane (for the tooltip), or "". */
    juce::String tuningTipAt (juce::Point<int> p)
    {
        if (tuneH() <= 0 || isFolded ("tuning")) return {};
        const int sy = viewport.getViewPositionY();
        const int y = (sy > 0 && p.y >= sy && p.y < sy + rulerH + laneH) ? p.y - sy : p.y;
        if (y < rulerH + kBannerH || y >= rulerH + laneH || p.x <= viewport.getViewPositionX() + kNameW) return {};
        auto* w = def();
        if (w == nullptr) return {};
        const double at = (double) (p.x - kNameW) / pixelsPerSecond;
        for (auto& grp : w->groups)
        {
            const bool live = app.engine.isRecording() && grp.id == app.engine.currentTakeId();
            const double len = live ? app.engine.recordedSeconds() : grp.lengthSeconds();
            if (at < grp.startSeconds || at > grp.startSeconds + len) continue;
            auto line = app.tuningOf (grp);
            const juce::String name = "Take " + pad3 (grp.number);
            if (line == nullptr) return name + ": the tuning line is being measured.";
            if (line->pts.empty()) return name + ": no steady pitch to measure (it needs held notes).";
            const tuning::Point* best = nullptr;
            for (auto& q : line->pts) if (best == nullptr || std::abs ((double) q.t - (at - grp.startSeconds)) < std::abs ((double) best->t - (at - grp.startSeconds))) best = &q;
            if (best == nullptr || std::abs ((double) best->t - (at - grp.startSeconds)) > 3.0) return name + ": no reading here (nothing steady enough to measure).";
            auto rel = app.tuningSet; rel.mode = tuning::Mode::relative;
            auto abs = app.tuningSet; abs.mode = tuning::Mode::absolute;
            const auto mins = [] (double s) { return juce::String ((int) s / 60) + ":" + juce::String ((int) s % 60).paddedLeft ('0', 2); };
            return name + " at " + mins ((double) best->t) + ":  " + tuning::centsText (tuning::shown (*line, best->cents, rel)) + " from where the take started;  "
                   + tuning::centsText (tuning::shown (*line, best->cents, abs)) + " from A = " + juce::String (app.tuningSet.aHz, app.tuningSet.aHz == std::floor (app.tuningSet.aHz) ? 0 : 1)
                   + " Hz.\n(Measured over 4 s from " + juce::String (best->n) + " steady peaks; they spread over " + juce::String (best->spread, 1) + " c.)";
        }
        return {};
    }
    static constexpr int kHeightLevels = 8;          // 0 = smallest (32 tracks per page) ... 7 = largest (one stereo track per page)
    int heightLevel = 3;
    int rowH = 56;

    /** For the small-screen check (4.2.22): tall rows, then where the first row's name line and meter stand, and a click on its M - where it is
        drawn (it must take) and where it used to be (it must not). */
    void checkHeads()
    {
        const auto shown = shownTracks();
        if (shown.empty()) { juce::Logger::writeToLog ("check: heads (take window) - WRONG: no rows"); return; }
        rowH = 150; updateSize();
        const int sx = viewport.getViewPositionX(), rowTop = rulerH + laneH, mid = rowTop + rowH / 2;
        const auto H = trackhead::row (sx, rowTop, kNameW, rowH, 32, true);
        const bool placed = H.name.getBottom() == mid - 2 && H.meter.getY() == mid + 2 && H.meter.getHeight() == 24 && H.mute.getY() == H.name.getY() && H.right.getY() == H.name.getY();
        juce::String clicks = "no M here"; bool clicked = true;
        if (auto* st = stripOf (shown[0]->id))
        {
            auto click = [this] (juce::Point<int> at)
            {
                const auto now = juce::Time::getCurrentTime();
                const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(), juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier),
                                          juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                                          juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY, this, this, now, at.toFloat(), now, 1, false);
                mouseDown (e); mouseUp (e);
            };
            const bool was = st->mute.get();
            click ({ H.mute.getCentreX(), rowTop + 3 + 8 });                                 // where the M used to be, at the top of the box
            const bool oldPlace = st->mute.get() != was;
            st->mute.set (was);
            click (H.mute.getCentre());
            const bool newPlace = st->mute.get() != was;
            st->mute.set (was);
            clicked = newPlace && ! oldPlace;
            clicks = juce::String ("a click on the M where it is drawn ") + (newPlace ? "takes" : "does NOT take") + ", one where it used to be " + (oldPlace ? "STILL takes" : "does not");
        }
        juce::Logger::writeToLog ("check: heads (take window) - rows " + juce::String (rowH) + " high: the name line ends " + juce::String (mid - H.name.getBottom()) + " px above the middle, the meter begins "
                                  + juce::String (H.meter.getY() - mid) + " px below it; " + clicks + (placed && clicked ? ": as it should be" : ": WRONG"));
        repaint();
    }
    /** Row height for a level: geometric steps between "32 rows fill the page" and "one row fills the page, with a peek of the next". */
    void applyHeightLevel()
    {
        const int avail = juce::jmax (120, viewport.getMaximumVisibleHeight() - rulerH - laneH);
        const double rowMin = juce::jmax (10.0, (double) avail / 32.0), rowMax = juce::jmax (rowMin * 2.0, (double) avail - 24.0);
        rowH = (int) std::round (rowMin * std::pow (rowMax / rowMin, (double) heightLevel / (kHeightLevels - 1)));
        updateSize();
        repaint();
    }
    void changeHeightLevel (int delta)
    {
        const double keep = rowToKeepInTheMiddle();
        heightLevel = juce::jlimit (0, kHeightLevels - 1, heightLevel + delta);
        applyHeightLevel();
        // 3.48.0 (asked for on 10 November 2026): the rows grow or shrink round the track that was clicked - it is put in the middle of the window
        // (as in the Edit window: the window used to keep its place in pixels, so taller rows showed the tracks nearer the top).
        const int visH = viewport.getMaximumVisibleHeight(), rowsH = visH - rulerH - laneH;
        viewport.setViewPosition (viewport.getViewPositionX(), juce::jlimit (0, juce::jmax (0, getHeight() - visH), (int) std::lround (keep * (double) rowH - (double) rowsH * 0.5)));
        repaint();
    }
    /** 3.48.0: the row the up / down arrows keep in the middle of the window, in rows from the first one's top: the row last clicked while any of it
        can be seen; otherwise whatever is in the middle now. */
    int clickedRow = -1;
    double rowToKeepInTheMiddle() const
    {
        const int sy = viewport.getViewPositionY(), rowsH = viewport.getMaximumVisibleHeight() - rulerH - laneH, h = juce::jmax (1, rowH);
        if (juce::isPositiveAndBelow (clickedRow, (int) shownTracks().size()) && (clickedRow + 1) * h > sy && clickedRow * h < sy + rowsH) return (double) clickedRow + 0.5;
        return ((double) sy + (double) rowsH * 0.5) / (double) h;
    }
    void noteClickedRow (const juce::MouseEvent& e)                // (the event as it came: the band at the top is pinned over the rows under it)
    {
        if (e.y - viewport.getViewPositionY() < rulerH + laneH) return;
        const int row = (e.y - rulerH - laneH) / juce::jmax (1, rowH);
        if (juce::isPositiveAndBelow (row, (int) shownTracks().size())) clickedRow = row;
    }

    /** Zooms in / out around the playhead (where it is recording or playing, otherwise where you put it) and puts that point in the MIDDLE of the
        screen. If the playhead is off screen, the middle of what is shown is the centre instead. */
    void zoom (double factor)
    {
        const int visW = viewport.getMaximumVisibleWidth();
        const int keep = kNameW + (visW - kNameW) / 2;                              // the middle of the time area
        double anchor = anchorSeconds();
        const int off = xOf (anchor) - viewport.getViewPositionX();
        if (off < kNameW || off > visW) anchor = (double) (viewport.getViewPositionX() + keep - kNameW) / pixelsPerSecond;
        pixelsPerSecond = juce::jlimit (juce::jmin (1.0, juce::jmax (0.01, (double) (visW - kNameW) / timelineSeconds())), 800.0, pixelsPerSecond * factor);   // out as far as the whole timeline fits
        updateSize();
        viewport.setViewPosition (juce::jmax (0, xOf (anchor) - keep), viewport.getViewPositionY());
        repaint();
    }

    /** Scrolls sideways (if needed) so that this time can be seen. */
    void scrollTo (double seconds)
    {
        const int x = xOf (seconds), vx = viewport.getViewPositionX(), right = vx + viewport.getMaximumVisibleWidth() - 6;
        if (x < vx + kNameW || x > right) viewport.setViewPosition (juce::jmax (0, x - kNameW - 40), viewport.getViewPositionY());
    }
    /** C: scrolls so that the playhead is in the middle of the window; the zoom stays the same. */
    void centreOnPlayhead()
    {
        const int visW = viewport.getMaximumVisibleWidth();
        viewport.setViewPosition (juce::jmax (0, xOf (anchorSeconds()) - (kNameW + (visW - kNameW) / 2)), viewport.getViewPositionY());
    }

    /** The tracks shown in this take window (the ones you removed from it are left out). */
    std::vector<const TrackDef*> shownTracks() const
    {
        std::vector<const TrackDef*> v;
        auto* w = const_cast<TakeTimeline*> (this)->def();
        for (auto& t : app.project.tracks) if (w == nullptr || (! w->isHidden (t.id) && (w->showLtc || ! t.isLtc))) v.push_back (&t);
        return v;
    }

    /** How long the timeline is: the material (or the playhead, if that is further) and then as much empty room again (at least 10 minutes), so there is
        always space after the end to drag more audio onto. At most 24 hours. */
    double timelineSeconds()
    {
        auto* w = def();
        const double content = juce::jmax (juce::jmax (0.0, w ? w->endSeconds() : 0.0), juce::jmax (livePosition(), w ? w->playheadSeconds : 0.0));
        return juce::jmin (86400.0, content + juce::jmax (600.0, content));
    }
    void updateSize()
    {
        const double end = timelineSeconds();
        // always at least as big as the visible area, so the ruler, the grid and the empty rows fill the whole window
        const int contentW = (int) (end * pixelsPerSecond) + kNameW;
        const int contentH = rulerH + laneH + juce::jmax (1, (int) shownTracks().size()) * rowH + 8;
        setSize (juce::jmax (contentW, viewport.getMaximumVisibleWidth()), juce::jmax (contentH, viewport.getMaximumVisibleHeight()));
    }

    /** The top band (marker strip, ruler, take banners, In / Out flags) stays at the top of the window however far you scroll down:
        the picture is painted once where it is, then the band is painted again over the top of the visible part. */
    void paint (juce::Graphics& g) override
    {
        BusyLabel busyLabel ("drawing a take window");
        // 3.52.0: while a process window (noise mode, ReTouch ...) plays, this window holds the picture it has: see HeldPicture.h
        const auto visible = viewport.getViewArea();
        const auto tPaint0 = paintprof::enabled() ? juce::Time::getMillisecondCounterHiRes() : 0.0;
        if (! app.engine.isRecording() && held.show (g, visible, app.isPlaying()))        // (never while recording: a recording is always drawn)
        {
            if (paintprof::enabled()) paintprof::paintDone ("take window (held picture)", juce::Time::getMillisecondCounterHiRes() - tPaint0, g.getClipBounds().getWidth(), g.getClipBounds().getHeight());
            return;
        }
        wavesDrawn = thumbsMade = 0;
        const int parts = paintDirtyRuns (g, [this] (juce::Graphics& gg) { paintNow (gg); });       // (4.2.8: each separate part of what is to be drawn by itself - DirtyRuns.h)
        // 4.2.4: a slow redraw says in the log what it was drawing (PaintProfile.h)
        paintprof::paintDone ("take window", juce::Time::getMillisecondCounterHiRes() - tPaint0, g.getClipBounds().getWidth(), g.getClipBounds().getHeight(), [this, parts]
        {
            juce::String n;
            const auto* w = def();
            const int rows = (int) shownTracks().size(), takes = w != nullptr ? (int) w->groups.size() : 0;
            n << wavesDrawn << " waveforms drawn (" << thumbsMade << " asked for for the first time: they are read in the background); "
              << (parts > 1 ? juce::String (parts) + " separate parts drawn; " : juce::String())
              << rows << " tracks shown, rows " << rowH << " high, " << takes << " takes, " << juce::String (pixelsPerSecond, 2) << " pixels a second, window "
              << viewport.getWidth() << " x " << viewport.getHeight()
              << (app.waveColourOn (windowId) ? ", WaveColour on" : "") << (app.waveCompress[AppContext::waveTake] > 0 ? ", compressed waveforms on" : "")
              << (app.isPlaying() ? ", playing" : "") << (app.engine.isRecording() ? ", recording" : "");
            if (auto* peer = getPeer()) { const auto e = peer->getAvailableRenderingEngines(); const int i = peer->getCurrentRenderingEngine(); if (juce::isPositiveAndBelow (i, e.size())) n << ", drawn by " << e[i]; }
            return n;
        });
        held.keep (g, visible, [this] (juce::Graphics& ig) { paintNow (ig); });       // (only while a process window is in use)
    }
    HeldPicture held;
    clipname::Cache nameCache;               // (4.2.8: the files' names, laid out once)
    int wavesDrawn = 0, thumbsMade = 0;      // (4.2.4: counted for one redraw, for the log's line about a slow one)
    void paintNow (juce::Graphics& g)
    {
        headerPass = false;
        paintAll (g);
        const int sy = viewport.getViewPositionY();
        if (sy > 0)
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (juce::Rectangle<int> (0, sy, getWidth(), rulerH + laneH));
            g.setOrigin (0, sy);
            headerPass = true;
            paintAll (g);
            headerPass = false;
        }
        if (lassoMoved)                                              // Alt + drag: the lasso
        {
            const auto lr = lassoRect();
            g.setColour (theme::accent.withAlpha (0.13f)); theme::fillBox (g, lr);
            g.setColour (theme::accent.withAlpha (0.9f));  theme::drawBox (g, lr);
        }
        if (moveActive && moveMoved) paintMoveGhost (g);             // Ctrl + Shift + drag: where the clips will go
    }
    // ---- Alt + drag: a lasso; every take it touches is selected (whole takes)
    bool lassoActive = false, lassoMoved = false; juce::Point<int> lassoFrom, lassoTo;
    // ---- Ctrl + Shift + drag up or down: the clips the selected takes have on one track moved onto another track (the takes stay where they are in time;
    // an import that put the audio on new tracks of its own). Takes the mouse is on; the selected ones if it is one of them. A click without a drag is a Ctrl + click.
    bool moveActive = false, moveMoved = false; int moveRow0 = -1, moveRow = -1, moveDownY = 0;
    juce::Uuid moveFrom, moveClickTake; std::vector<juce::Uuid> moveTakes; juce::Point<int> moveMouse; juce::Rectangle<int> moveLabelArea;
    /** Ctrl + A: every take of the window (not the one being recorded). */
    void selectAllTakes()
    {
        selectedTakes.clear();
        if (auto* w = def())
            for (auto& grp : w->groups) if (! (app.engine.isRecording() && grp.id == app.engine.currentTakeId())) selectedTakes.push_back (grp.id);
        repaint();
    }
    juce::Rectangle<int> lassoRect() const
    {
        return juce::Rectangle<int>::leftTopRightBottom (juce::jmin (lassoFrom.x, lassoTo.x), juce::jmin (lassoFrom.y, lassoTo.y),
                                                         juce::jmax (lassoFrom.x, lassoTo.x) + 1, juce::jmax (lassoFrom.y, lassoTo.y) + 1);
    }
    /** The takes that 'box' touches: its banner or any of its tracks' rows. */
    std::vector<juce::Uuid> takesIn (juce::Rectangle<int> box)
    {
        std::vector<juce::Uuid> out;
        auto* w = def();
        if (w == nullptr) return out;
        const auto shown = shownTracks();
        std::map<juce::Uuid, int> rowOf;
        for (size_t i = 0; i < shown.size(); ++i) rowOf[shown[i]->id] = (int) i;
        const int top = rulerH + laneH;
        for (auto& grp : w->groups)
        {
            if (app.engine.isRecording() && grp.id == app.engine.currentTakeId()) continue;      // (the take being recorded cannot be selected, as with a click)
            const int x0 = xOf (grp.startSeconds), x1 = x0 + juce::jmax (4, (int) (grp.lengthSeconds() * pixelsPerSecond));
            if (x1 < box.getX() || x0 > box.getRight()) continue;
            bool hit = juce::Rectangle<int> (x0, rulerH, x1 - x0, laneH).intersects (box);
            for (auto& f : grp.files)
                if (auto it = rowOf.find (f.trackId); ! hit && it != rowOf.end()) hit = juce::Rectangle<int> (x0, top + it->second * rowH, x1 - x0, rowH).intersects (box);
            if (hit) out.push_back (grp.id);
        }
        return out;
    }
    // ---- what Ctrl / Alt / Shift do here, while they are held: an opaque box over the top right of the takes, below the band that stays in sight
    // at the top (4.2.28: it was drawn see-through into the corner above the first track's name, too small to read - modhint::Box)
    int shownMods = 0;
    modhint::Box hintBox;
    void placeHintBox()
    {
        if (hintBox.getParentComponent() != &viewport) viewport.addChildComponent (hintBox);
        const int visW = viewport.getMaximumVisibleWidth(), visH = viewport.getMaximumVisibleHeight();
        hintBox.place (shownMods, shownMods != 0 ? modifierHints (shownMods) : juce::StringArray(),
                       { visW - 12, juce::jmin (rulerH + laneH, juce::jmax (0, visH - 60)) + 8 }, visW - kNameW - 24, visH - 4);
    }
public:
    /** For tools/fit-check: the box as the keys 'bits' would show it (0: hidden), and what it says. */
    void showHintsFor (int bits) { shownMods = bits; fitHold = bits != 0; placeHintBox(); }
    /** For tools/fit-check (4.2.28): the box for every mix of the keys, one after another - shown, saying what modifierHints says, inside the view,
        clear of the names and below the band at the top (where there is room) - then left showing Shift's, the longest, for the picture. */
    /** For tools/fit-check (4.2.39): what the playing line costs here - as EditTimeline::checkLineCost, see there. */
    void checkLineCost()
    {
        struct LineCost : juce::Timer
        {
            juce::Component::SafePointer<TakeTimeline> tl; int n = 0, x = 0; juce::int64 paints0 = 0; double ms0 = 0.0;
            void timerCallback() override
            {
                auto& t = paintprof::totals ("take window");
                if (tl == nullptr || n >= 120)
                {
                    stopTimer();
                    const int paints = (int) (t.everPaints - paints0);
                    if (tl != nullptr)
                        juce::Logger::writeToLog ("check: line cost - the take window drew the playing line's two strips " + juce::String (paints) + " times, in "
                                                  + juce::String (paints > 0 ? (t.everMs - ms0) / (double) paints : 0.0, 2) + " ms each on average"
                                                  + (paints >= 60 ? "" : " - WRONG: too few drawings to say"));
                    delete this; return;
                }
                const int h = juce::jmax (1, tl->getHeight() - tl->rulerH);
                tl->repaint (theme::playheadStrip (x, tl->rulerH, h)); x += 6; tl->repaint (theme::playheadStrip (x, tl->rulerH, h));
                ++n;
            }
        };
        auto* lc = new LineCost(); lc->tl = this; lc->x = 320;
        auto& t = paintprof::totals ("take window"); lc->paints0 = t.everPaints; lc->ms0 = t.everMs;
        lc->startTimer (25);
    }
    void checkKeys()
    {
        using namespace modhint;
        auto note = [] (const juce::String& what, bool ok, const juce::String& detail)
        { juce::Logger::writeToLog ("check: keys box - " + what + ": " + detail + (ok ? " - as it should be" : " - WRONG")); };
        const int band = rulerH + laneH;
        const int mixes[] = { ctrl, alt, shift, ctrl | alt, alt | shift, ctrl | shift, ctrl | alt | shift, shift };
        for (int bits : mixes)
        {
            showHintsFor (bits);
            const auto b = hintBounds();
            const int visW = viewport.getMaximumVisibleWidth(), visH = viewport.getMaximumVisibleHeight();
            const bool says = ! b.isEmpty() && hintBox.keysShown() == bits && hintBox.linesShown() == modifierHints (bits);
            const bool inView = juce::Rectangle<int> (0, 0, visW, visH).contains (b);
            const bool clear = b.getX() >= kNameW && (b.getY() >= band || b.getBottom() >= visH - 6);
            note (keysText (bits), says && inView && clear, (says ? juce::String ((int) modifierHints (bits).size()) + " lines" : juce::String ("not what the keys do"))
                                                              + ", " + juce::String (b.getWidth()) + " x " + juce::String (b.getHeight()) + " at " + juce::String (b.getX()) + ", " + juce::String (b.getY())
                                                              + (inView ? "" : " (outside the view)") + (clear ? "" : " (over the names or the band)"));
        }
    }

    juce::String hintsText() const { return hintBox.isVisible() ? modhint::keysText (hintBox.keysShown()) + ": " + hintBox.linesShown().joinIntoString (" | ") : juce::String(); }
    juce::Rectangle<int> hintBounds() const { return hintBox.isVisible() ? hintBox.getBounds() : juce::Rectangle<int>(); }
    bool fitHold = false;                                // (for tools/fit-check: the box stays as asked for, though no key is held)
    static juce::StringArray modifierHints (int bits)
    {
        using namespace modhint;
        switch (bits)
        {
            case ctrl:         return { "Click a take or a track's name: add it to the selection or take it out", "Ctrl + A: select every take", "Ctrl + Z / Ctrl + Y: undo / redo" };
            case alt:          return { "Drag: lasso - selects every take it touches" };
            case ctrl | alt:   case ctrl | alt | shift:
                               return { "Drag over a take: mark 1 - 2 on only the tracks you drag over", "Click a track inside marks 1 - 2: mark only that track, or add one / take one out" };
            case alt | shift:  return { "Drag: lasso - selects every take it touches" };
            case shift:        return { "Click a track's name: select every track from the last one clicked", "Left / Right arrow: nudge the playhead by 10 ms", "4: send the marked part to the edit's playhead as an INSERT (the rest moves later; 4 alone replaces)" };
            case ctrl | shift: return { "Drag a clip up or down: the selected takes' clips on that track go onto another track (they stay where they are in time)",
                                        "Click a track's name: add every track from the last one clicked to the selection", "Ctrl + Shift + Z: redo" };     // (4.2.28: checked; the name click added)
            default:           return {};
        }
    }
    bool headerPass = false;
    int hdrShift = 0;
    int stickyShift (const juce::MouseEvent& e) const
    {
        const int sy = viewport.getViewPositionY();
        return (sy > 0 && e.y >= sy && e.y < sy + rulerH + laneH) ? sy : 0;
    }
    juce::MouseEvent shifted (const juce::MouseEvent& e, int by) const { return by == 0 ? e : e.withNewPosition (e.position - juce::Point<float> (0.0f, (float) by)); }
    void mouseDown (const juce::MouseEvent& e0) override
    {
        if (const int sh = stickyShift (e0); foldClick (shifted (e0, sh), sh)) { foldGesture = true; grabKeyboardFocus(); return; }       // 3.72.0
        foldGesture = false; laneDrag = false;
        if (onTuneJoin (shifted (e0, stickyShift (e0))) && ! e0.mods.isPopupMenu())           // 3.79.0: the line under the tuning lane - its height
        {
            if (e0.getNumberOfClicks() >= 2) { folds->clearHeight ("tuning"); refreshBand(); return; }      // (a double-click: back to its usual height)
            laneDrag = true; laneDragH0 = tuneH(); laneDragY0 = e0.getScreenY();
            return;
        }
        noteClickedRow (e0); hdrShift = stickyShift (e0); mouseDownImpl (shifted (e0, hdrShift));
    }
    void mouseDrag (const juce::MouseEvent& e0) override { if (laneDrag) { laneDragTo (e0.getScreenY(), false); return; } if (foldGesture) return; mouseDragImpl (shifted (e0, hdrShift)); }
    void mouseUp (const juce::MouseEvent& e0) override
    {
        if (laneDrag) { laneDragTo (e0.getScreenY(), true); laneDrag = false; return; }
        if (foldGesture) { foldGesture = false; return; }
        const int by = hdrShift; hdrShift = 0; mouseUpImpl (shifted (e0, by));
    }
    void mouseMove (const juce::MouseEvent& e0) override
    {
        const auto e = shifted (e0, stickyShift (e0));
        if (onTuneJoin (e)) { setMouseCursor (juce::MouseCursor::UpDownResizeCursor); return; }      // 3.79.0
        mouseMoveImpl (e);
    }

    void paintAll (juce::Graphics& g)
    {
        g.fillAll (theme::wave);
        auto* w = def();
        if (w == nullptr) return;
        const auto tracks = headerPass ? std::vector<const TrackDef*>() : shownTracks();
        const int top = rulerH + laneH;
        const int rowsBottom = top + juce::jmax (1, (int) tracks.size()) * rowH;

        paintprof::Scope profGrid ("take window", "row backgrounds");       // (4.2.4: every part of the drawing is timed - PaintProfile.h)
        for (size_t i = 0; i < tracks.size(); ++i)
        {
            g.setColour ((i & 1) ? theme::waveAlt : theme::wave);
            g.fillRect (0, top + (int) i * rowH, getWidth(), rowH);
            theme::paintStaff (g, { 0, top + (int) i * rowH, getWidth(), rowH });                                         // (the Manuscript UI: staves)
        }
        for (int i = (int) tracks.size(), y = top + (int) tracks.size() * rowH; y < getHeight(); ++i, y += rowH)       // empty rows carry on to the bottom of the window
        {
            g.setColour (((i & 1) ? theme::waveAlt : theme::wave).withMultipliedBrightness (0.97f));
            g.fillRect (0, y, getWidth(), rowH);
        }

        profGrid.next ("grid");
        g.setColour (theme::ruler); g.fillRect (0, 0, getWidth(), rulerH);
        if (markH > 0) { g.setColour (juce::Colours::black.withAlpha (0.22f)); g.fillRect (0, 0, getWidth(), markH); }   // the marker strip (3.72.0: unless folded away)
        if (barsH > 0) { g.setColour (juce::Colours::black.withAlpha (0.12f)); g.fillRect (0, markH, getWidth(), barsH); g.setColour (theme::border.withAlpha (0.6f)); g.fillRect (0, markH, getWidth(), 1); }   // the bars lane (4.2.11)
        // the labelled lines, and fainter unlabelled ones between them: 5 s -> every 1 s, 1 s -> every 0.5 s, then 0.25 s (two zoom steps), then 0.1 s however far in.
        // 3.23.0: far out the labels step on past 5 minutes (10, 15, 30 min, 1 h ...) so the times never run into each other (timefmt::rulerSteps)
        const auto ruler = timefmt::rulerSteps (pixelsPerSecond);
        const double step = ruler.step, minor = ruler.minor;
        const int minorPer = juce::jmax (1, (int) std::lround (step / minor));
        for (int n = 0; (double) n * minor * pixelsPerSecond < getWidth(); ++n)
        {
            if (n % minorPer == 0) continue;
            g.setColour (theme::grid.withAlpha (0.45f)); g.drawVerticalLine (kNameW + (int) ((double) n * minor * pixelsPerSecond), (float) rulerH - 6, (float) getHeight());
        }
        g.setFont (11.0f);
        for (double s = 0; s * pixelsPerSecond < getWidth(); s += step)
        {
            const int x = kNameW + (int) (s * pixelsPerSecond);
            g.setColour (theme::grid); g.drawVerticalLine (x, (float) rulerH - 12, (float) getHeight());
            g.setColour (theme::dimText); g.setFont (12.0f); g.drawText (formatTimeShort (s, 0), x + 3, 3 + markH + barsH, 64, 16, juce::Justification::left);
        }
        g.setColour (theme::border); g.fillRect (0, rulerH - 1, getWidth(), 1);
        profGrid.next ("takes");

        const bool recordingHere = app.engine.isRecording() && w->findGroup (app.engine.currentTakeId()) != nullptr;
        const double playhead = app.playheadSeconds();
        struct UseFlag { int x, y0, y1; bool isIn; int number; bool snip = false; };
        std::vector<UseFlag> useFlags;
        // Only what is inside the clip is drawn: a take wholly left or right of it is skipped, and so are the rows above and below it. With 60 takes
        // of 20 tracks in a window this is what keeps the 30 Hz meter repaint (a 150 px column) from costing as much as the whole picture.
        const auto clip = g.getClipBounds();
        std::map<juce::Uuid, int> rowOf; std::vector<juce::Colour> rowColour;          // track -> its row, and each row's colour (looked up once per paint, not per clip)
        for (size_t i = 0; i < tracks.size(); ++i) { rowOf[tracks[i]->id] = (int) i; rowColour.push_back (chan::of (app.project, tracks[i]->id)); }
        const auto rowOfTrack = [&] (const juce::Uuid& id) { auto it = rowOf.find (id); return it != rowOf.end() ? it->second : -1; };
        const bool lanesVisible = clip.getY() < top;                                      // the banner strip and the flags are above the rows
        const juce::Font stripFont { juce::FontOptions (11.5f, juce::Font::bold) };     // (the words along the bottom of each take)
        const auto versionSearch = takeversions::of (app, windowId);                      // (4.2.7: the other versions of a marked part, when looked for)
        const auto* usedMap = app.usedParts.partsOf (windowId);                           // (4.2.9: the parts of the takes whose music is already in the edit - UsedParts.h)
        for (auto& grp : w->groups)
        {
            const bool live = recordingHere && grp.id == app.engine.currentTakeId();
            const bool finishing = ! live && app.engine.isFinishing (grp.id);   // stopped, its files still being finished on the disk: its live waveform stays until they are
            const double len = live ? app.engine.recordedSeconds() : grp.lengthSeconds();
            const int x0 = xOf (grp.startSeconds);
            const int wpx = juce::jmax (4, (int) (len * pixelsPerSecond));
            if (! live && (x0 - 60 > clip.getRight() || x0 + wpx + 60 < clip.getX())) continue;        // (60 px: the flags and the fade corners reach outside the take)

            auto lane = juce::Rectangle<int> (x0, rulerH + 16, wpx, 20);      // under the row of marks 1 / 2 flags and above the row of In / Out flags
            const bool picked = isTakeSelected (grp.id);
            if (lanesVisible)
            {
                const auto plate = live ? juce::Colour (0xffb03030) : (picked ? theme::accent.darker (0.45f) : theme::accent);
                g.setColour (plate);
                theme::fillBox (g, lane);                                                   // (3.73.0: rounded)
                g.setColour (theme::manuscript() ? theme::inkOn (plate) : juce::Colours::white); g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
                const bool hasNote = grp.notes.isNotEmpty() && lane.getWidth() >= 44;
                g.drawText (w->displayName (grp), lane.reduced (6, 0).withTrimmedRight (hasNote ? 16 : 0), juce::Justification::centredLeft, true);
                if (hasNote)                                    // a little page with a turned corner: this take has notes (point at it to read them)
                {
                    const auto pg = juce::Rectangle<float> ((float) lane.getRight() - 16.0f, (float) lane.getY() + 4.0f, 11.0f, 13.0f);
                    juce::Path page; page.startNewSubPath (pg.getX(), pg.getY()); page.lineTo (pg.getRight() - 3.5f, pg.getY()); page.lineTo (pg.getRight(), pg.getY() + 3.5f);
                    page.lineTo (pg.getRight(), pg.getBottom()); page.lineTo (pg.getX(), pg.getBottom()); page.closeSubPath();
                    g.setColour (juce::Colour (0xfffff3b0)); g.fillPath (page);
                    g.setColour (juce::Colour (0xff6b5a10));
                    for (int ln = 0; ln < 3; ++ln) g.fillRect (pg.getX() + 2.0f, pg.getY() + 4.5f + (float) ln * 2.8f, ln == 2 ? 4.0f : 7.0f, 1.0f);
                }
            }
            if (! live && lanesVisible)                     // the take's fades (25 ms unless changed): drag the top corners
            {
                g.setColour (juce::Colours::white.withAlpha (0.85f));
                auto corner = [&] (bool left, double fadeSec)
                {
                    const float px = juce::jmax (0.0f, (float) (fadeSec * pixelsPerSecond));
                    const float xe = left ? (float) lane.getX() : (float) lane.getRight(), dir = left ? 1.0f : -1.0f;
                    juce::Path tri; tri.addTriangle (xe, (float) lane.getY(), xe + dir * 8.0f, (float) lane.getY(), xe, (float) lane.getY() + 8.0f);
                    g.fillPath (tri);
                    if (px >= 2.0f) g.drawLine (xe, (float) lane.getBottom() - 1.0f, xe + dir * px, (float) lane.getY() + 1.0f, 1.0f);
                };
                corner (true, grp.fadeInSeconds); corner (false, grp.fadeOutSeconds);
            }

            int firstRow = 1 << 20, lastRow = -1;
            for (auto& tf : grp.files) { const int row = rowOfTrack (tf.trackId); if (row >= 0) { firstRow = juce::jmin (firstRow, row); lastRow = juce::jmax (lastRow, row); } }
            const bool hasStrip = grp.barIn > 0 || grp.dud || grp.writeFailed || grp.lostSamples > 0 || grp.roomTone;
            std::vector<TakeStripWord> stripWords; int stripW = -1;          // (laid out once for all the take's tracks - they are all as wide - when the first is drawn)
            for (auto& tf : grp.files)
            {
                const int row = rowOfTrack (tf.trackId);
                if (row < 0) continue;
                auto r = juce::Rectangle<int> (x0, top + row * rowH + (rowH > 24 ? 3 : 1), wpx, rowH - (rowH > 24 ? 6 : 2));
                if (r.getBottom() < clip.getY() || r.getY() > clip.getBottom()) continue;       // the row is off the screen
                const auto tc = rowColour[(size_t) row];
                g.setColour (live ? juce::Colour (0xff6a3434) : chan::clipFill (tc, picked));      // the track's own colour, darker when the take is selected
                theme::fillBox (g, r);                                                      // (3.73.0: rounded)
                if (live) drawLiveWave (g, r.reduced (1), tf.trackId);
                else if (finishing) drawLiveWave (g, r.reduced (1), tf.trackId, grp.id);
                else
                {
                    paintprof::Scope profWave ("take window", "waveform lookup");       // (the saved outline and colours: the disc, the first time a file is shown)
                    setWaveColour (g, chan::waveColour (tc));
                    juce::Graphics::ScopedSaveState ss (g); g.reduceClipRegion (r.reduced (1));
                    auto* th = thumbnailFor (tf.file);
                    const double total = th != nullptr ? th->getTotalLength() : 0.0;
                    const auto wcd = app.waveColourOf (windowId, tf.file);
                    profWave.next ("waveforms"); ++wavesDrawn;
                    if (total > 0.0 && ! directWave.draw (g, r.reduced (1), tf.file, 0.0, total, app.waveZoom, wcd.get(), grp.sampleRate, app.waveShape (AppContext::waveTake)))
                        drawThumbnailEnvelope (g, r.reduced (1), *th, 0.0, total, app.waveZoom, wcd.get(), app.waveShape (AppContext::waveTake));
                }
                if (! live)                                                                          // parts sent out with "Export for Processing": no waveform, a hatched block
                    for (auto& wp : grp.waiting)
                        if (wp.active() && grp.sampleRate > 0 && (wp.tracks.empty() || std::find (wp.tracks.begin(), wp.tracks.end(), tf.trackId) != wp.tracks.end()))
                        {
                            const int wx0 = x0 + (int) ((double) wp.from / grp.sampleRate * pixelsPerSecond), wx1 = x0 + (int) ((double) wp.to / grp.sampleRate * pixelsPerSecond);
                            auto wr = juce::Rectangle<int> (wx0, r.getY(), juce::jmax (3, wx1 - wx0), r.getHeight()).getIntersection (r);
                            g.setColour (theme::window); g.fillRect (wr.reduced (0, 1));
                            drawWaitingBlock (g, wr.reduced (1), wp.name, theme::text);
                        }
                g.setColour (live ? theme::text.withAlpha (0.7f) : tc.withAlpha (picked ? 1.0f : 0.85f));
                theme::drawBox (g, r, picked ? 2.0f : 1.0f);
                { paintprof::Scope profName ("take window", "file names");
                  clipname::draw (g, r.reduced (1).withTrimmedBottom (hasStrip ? 16 : 0), tf.file, viewport.getViewPositionX() + kNameW, &nameCache); }  // 3.62.0: the file this track of the take plays (clear of the words along the bottom)
                // "DUD   LOST 0.3 s   Bar 17 - 39" along the bottom of the take (takeStripWords). 3.18.4: on a take of any width, as much of it as fits
                // (layoutTakeStrip): it used to vanish on a take 50 px wide or less
                if (hasStrip && r.getHeight() >= 22 && clip.intersects (r.withTop (r.getBottom() - 16)))
                {
                    if (stripW < 0) { stripWords = takeStripWords (grp); stripW = layoutTakeStrip (stripWords, stripFont, r.getWidth() - 4); }
                    if (stripW > 0)
                    {
                        const auto strip = juce::Rectangle<int> (r.getX() + 2, r.getBottom() - 16, stripW, 14);
                        g.setColour (juce::Colour (0xcc000000)); theme::fillBox (g, strip, 3.0f);
                        juce::Graphics::ScopedSaveState ss (g); g.reduceClipRegion (strip);                 // (nothing reaches past the take)
                        g.setFont (stripFont);
                        for (auto& sw : stripWords)
                            if (sw.text.isNotEmpty()) { g.setColour (sw.colour); g.drawText (sw.text, strip.withTrimmedLeft (sw.x), juce::Justification::centredLeft, false); }
                    }
                }
            }

            if (lastRow < 0) continue;
            const int y0 = top + firstRow * rowH, y1 = top + (lastRow + 1) * rowH;
            if (barHighlight > 0 && barsContain (grp.barIn, grp.barOut, barHighlight))           // "Search for bar": this take contains the bar
            {
                g.setColour (juce::Colour (0xff19d3b5)); theme::drawBox (g, juce::Rectangle<int> (x0, y0, wpx, y1 - y0).expanded (3), 3.0f, 6.0f);
                g.setColour (juce::Colour (0xff1e8fff)); theme::drawBox (g, juce::Rectangle<int> (x0, y0, wpx, y1 - y0).expanded (1));
            }

            // 4.2.7: where the marked part is in this take (the other versions of it): the bar search's blue frame, round that part only - dashed
            // when it is only possibly the same music (a false start, or a take with no bars searched from end to end)
            if (versionSearch != nullptr)
                for (auto& h : versionSearch->hits)
                {
                    if (h.pending || h.takeId != grp.id) continue;
                    const int hx0 = x0 + (int) (h.start * pixelsPerSecond), hx1 = x0 + juce::jmax ((int) (h.start * pixelsPerSecond) + 6, (int) (h.end * pixelsPerSecond));
                    const auto box = juce::Rectangle<int> (hx0, y0, hx1 - hx0, y1 - y0);
                    if (! clip.intersects (box.expanded (6))) continue;
                    g.setColour (juce::Colour (0xff1e8fff).withAlpha (0.13f)); g.fillRect (box);
                    if (h.possible || h.noBars)
                    {
                        juce::Path edge, dashed; edge.addRoundedRectangle (box.toFloat().expanded (1.5f), 4.0f);
                        const float dashes[] = { 7.0f, 5.0f };
                        juce::PathStrokeType (2.5f).createDashedStroke (dashed, edge, dashes, 2);
                        g.setColour (juce::Colour (0xff19d3b5)); g.fillPath (dashed);
                    }
                    else
                    {
                        g.setColour (juce::Colour (0xff19d3b5)); theme::drawBox (g, box.expanded (3), 3.0f, 6.0f);
                        g.setColour (juce::Colour (0xff1e8fff)); theme::drawBox (g, box.expanded (1));
                    }
                }

            // 4.2.9 (asked for on 7 December 2026: "a light green overlay, that automatically covers every take ... that contains audio that I've
            // already put into the edit window ... So I can just put my playhead down just where the green overlay finishes into the next bit"):
            // light green over the parts of this take whose music is in the edit already - the stretches taken from this very take, and where
            // the same music was found in it (UsedParts.h). A line down each end, so where the green stops is plain; a part found less surely
            // ("possible") is paler, its ends dashed.
            if (usedMap != nullptr && ! live && ! finishing && y1 > y0)
                if (auto up = usedMap->find (grp.id); up != usedMap->end())
                    for (auto& part : up->second)
                    {
                        const int xa = x0 + (int) (part.start * pixelsPerSecond), xb = juce::jmax (xa + 2, x0 + (int) (part.end * pixelsPerSecond));
                        if (xb < clip.getX() || xa > clip.getRight()) continue;
                        const juce::Colour green (0xff5fe08a);
                        g.setColour (green.withAlpha (part.possible ? 0.11f : 0.27f)); g.fillRect (xa, y0, xb - xa, y1 - y0);
                        g.setColour (green.withAlpha (part.possible ? 0.6f : 0.9f));
                        if (! part.possible) { g.fillRect (xa, y0, 1, y1 - y0); g.fillRect (xb - 1, y0, 1, y1 - y0); }
                        else for (int y = juce::jmax (y0, clip.getY() - 8); y < juce::jmin (y1, clip.getBottom() + 8); y += 8) { g.fillRect (xa, y, 1, 4); g.fillRect (xb - 1, y, 1, 4); }
                    }
            // edit marks (keys 1 and 2)
            if (w->editTake == grp.id)
            {
                const juce::Colour cin (0xff1e6fd9), cout (0xffe08a00);
                if (w->editIn >= 0 && w->editOut > w->editIn)
                {
                    g.setColour (juce::Colour (0x2a3b8cff));
                    const int mx = x0 + (int) (w->editIn * pixelsPerSecond), mw = (int) ((w->editOut - w->editIn) * pixelsPerSecond);
                    if (w->editTracks.empty()) g.fillRect (juce::Rectangle<int> (mx, y0, mw, y1 - y0));
                    else for (auto& tf : grp.files) { const int row = rowOfTrack (tf.trackId); if (row >= 0 && w->editUses (tf.trackId)) g.fillRect (juce::Rectangle<int> (mx, rulerH + laneH + row * rowH, mw, rowH)); }
                }
                auto flag = [&] (double sec, juce::Colour c, const char* t, bool left)
                {
                    const int x = x0 + (int) (sec * pixelsPerSecond);
                    g.setColour (c); g.fillRect (x - 1, rulerH, 2, y1 - rulerH);
                    const int fw = 48; juce::Rectangle<int> f (left ? x : x - fw, rulerH, fw, 13);
                    theme::fillBox (g, f, 3.0f); g.setColour (juce::Colours::white); g.setFont (juce::FontOptions (10.0f, juce::Font::bold));
                    g.drawText (t, f, juce::Justification::centred);
                };
                if (w->editIn >= 0)  flag (w->editIn, cin, "Mark 1", true);
                if (w->editOut >= 0) flag (w->editOut, cout, "Mark 2", false);
            }
            // where this take has been used: "In 3" where a piece of it starts in the edit, "Out 4" where it ends (drawn after all the takes, below)
            if (auto* usedEdit = app.project.findEdit (w->targetEdit))
                for (size_t ri = 0; ri < usedEdit->regions.size(); ++ri)
                {
                    const auto& rg = usedEdit->regions[ri];
                    if (rg.takeId != grp.id || rg.sampleRate <= 0) continue;
                    useFlags.push_back ({ x0 + (int) ((double) rg.srcIn / rg.sampleRate * pixelsPerSecond), y0, y1, true, usedEdit->editNumberAt ((int) ri), usedEdit->isSnipJoin ((int) ri) });     // the same numbers as the edit window shows
                    useFlags.push_back ({ x0 + (int) ((double) rg.srcOut / rg.sampleRate * pixelsPerSecond), y0, y1, false, usedEdit->editNumberAt ((int) ri + 1), usedEdit->isSnipJoin ((int) ri + 1) });
                }
            // 4.2.0 (asked for on 6 December 2026: "a sort of overlay, that shows where the audio content of each take begins and stops ... a subtle
            // greying out of the area before the music starts and after the music stops of each take. The user will be able to click and drag the area
            // in the case that fermata got it wrong"): while the music finder is on for this window, the part of each take that is not music is veiled
            // in grey; the two edges of the music have a line that can be dragged. A take with no music is veiled all over and says so.
            if (w->findMusic && ! live && ! finishing && grp.musicState != 0 && grp.sampleRate > 0.0 && y1 > y0)
            {
                const auto veil = juce::Colour (0xff8a9099).withAlpha (0.42f);
                if (grp.hasMusic())
                {
                    const int xa = x0 + (int) ((double) grp.musicIn / grp.sampleRate * pixelsPerSecond), xb = x0 + (int) ((double) grp.musicOut / grp.sampleRate * pixelsPerSecond);
                    g.setColour (veil);
                    if (xa > x0) g.fillRect (x0, y0, xa - x0, y1 - y0);
                    if (x0 + wpx > xb) g.fillRect (xb, y0, x0 + wpx - xb, y1 - y0);
                    const bool held = musicDrag != 0 && musicDragTake == grp.id;
                    g.setColour (juce::Colours::white.withAlpha (held ? 0.95f : grp.musicByHand ? 0.75f : 0.5f));
                    g.fillRect (xa, y0, 1, y1 - y0); g.fillRect (xb - 1, y0, 1, y1 - y0);
                    juce::Path in, out;                                               // (small corners at the top, pointing into the music: where to take hold)
                    in.addTriangle ((float) xa, (float) y0, (float) xa + 7.0f, (float) y0, (float) xa, (float) y0 + 7.0f);
                    out.addTriangle ((float) xb, (float) y0, (float) xb - 7.0f, (float) y0, (float) xb, (float) y0 + 7.0f);
                    g.fillPath (in); g.fillPath (out);
                }
                else
                {
                    g.setColour (veil); g.fillRect (x0, y0, wpx, y1 - y0);
                    if (wpx > 60) { g.setColour (juce::Colours::white.withAlpha (0.8f)); g.setFont (juce::FontOptions (11.5f, juce::Font::bold)); g.drawText ("no music", x0 + 4, y0 + 2, wpx - 8, 16, juce::Justification::centredLeft, true); }
                }
            }
            // playhead
            if (shownPhX != kNoLine && playhead >= 0 && app.playInfo.kind != AppContext::PlayInfo::Kind::Edit && ! app.playInfo.windowTimeline && app.playInfo.windowId == windowId && app.playInfo.id == grp.id)
                theme::paintPlayhead (g, shownPhX, rulerH, y1 - rulerH);    // (where movePlayhead last put it)
            if (live)                                           // while recording the playhead is the end of the growing take
            {
                g.setColour (juce::Colour (0xffd32f2f));
                g.fillRect (x0 + (int) (len * pixelsPerSecond), rulerH, 2, y1 - rulerH);
            }
        }

        profGrid.next ("flags and names");
        // The In / Out flags of every take: all the Out flags first and the In flags over them, so an In flag is never hidden under the Out flag of the
        // piece before it. A join with no edit number ("fx", only a crossfade) gets a small grey tag, "I fx" / "O fx", just big enough for its text.
        for (int pass = 0; pass < 2; ++pass)
            for (auto& u : useFlags)
            {
                if (u.isIn != (pass == 1)) continue;
                if (u.number > 0)
                {
                    const auto c = u.isIn ? juce::Colour (0xff1a9c8a) : juce::Colour (0xff8a5cd0);
                    g.setColour (c.withAlpha (0.55f)); g.fillRect (u.x, u.y0, 1, u.y1 - u.y0);
                    const int fw = 38; juce::Rectangle<int> f (u.isIn ? u.x : u.x - fw, rulerH + kBannerH - 13, fw, 11);       // its own row at the bottom of the strip, clear of mark 1 / 2s
                    g.setColour (c); theme::fillBox (g, f, 3.0f);
                    g.setColour (juce::Colours::white); g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
                    g.drawText ((u.isIn ? "In " : "Out ") + juce::String (u.number), f, juce::Justification::centred);
                }
                else
                {
                    const juce::Colour grey (0xff7d848c);
                    g.setColour (grey.withAlpha (0.45f)); g.fillRect (u.x, u.y0, 1, u.y1 - u.y0);
                    const juce::String t (u.snip ? (u.isIn ? "I sn" : "O sn") : (u.isIn ? "I fx" : "O fx"));
                    const juce::FontOptions fo (8.5f, juce::Font::bold);
                    const int fw = juce::GlyphArrangement::getStringWidthInt (fo, t) + 4;
                    juce::Rectangle<int> f (u.isIn ? u.x : u.x - fw, rulerH + kBannerH - 12, fw, 10);
                    g.setColour (grey); theme::fillBox (g, f, 3.0f);
                    g.setColour (juce::Colours::white); g.setFont (fo);
                    g.drawText (t, f, juce::Justification::centred, false);
                }
            }

        if (tuneH() > 0 && lanesVisible)                                  // 3.63.0: the tuning line, in its lane under the banners (TuningLine.h)
        {
            const auto laneR = juce::Rectangle<int> (0, rulerH + kBannerH, getWidth(), tuneH());
            if (isFolded ("tuning")) lanefold::paintFoldedBand (g, laneR);           // (3.72.0: folded - one thin line)
            else
            {
                tuning::paintLaneBack (g, laneR, app.tuningSet.scale);
                const auto plot = laneR.reduced (0, 2);
                const int visibleLeft = viewport.getViewPositionX() + kNameW;
                const auto set = app.tuningSet;
                const juce::String arrow (juce::CharPointer_UTF8 (" \xe2\x86\x92 "));
                for (auto& grp : w->groups)
                {
                    const bool live = recordingHere && grp.id == app.engine.currentTakeId();
                    const double len = live ? app.engine.recordedSeconds() : grp.lengthSeconds();
                    const int x0 = xOf (grp.startSeconds), x1 = x0 + juce::jmax (4, (int) (len * pixelsPerSecond));
                    if (x0 > clip.getRight() || x1 < clip.getX()) continue;
                    g.setColour (juce::Colours::white.withAlpha (0.05f)); g.fillRect (x0, plot.getY(), x1 - x0, plot.getHeight());       // (the take's own stretch of the lane)
                    const auto line = app.tuningOf (grp);
                    const int tx = juce::jmax (x0, visibleLeft) + 3;
                    if (line == nullptr || line->pts.empty())
                    {
                        if (x1 - tx > 90)
                        {
                            g.setColour (theme::text.withAlpha (0.4f)); g.setFont (juce::FontOptions (10.0f));
                            g.drawText (line == nullptr ? (live ? "measuring as it records..." : "measuring...") : "no steady pitch", tx, plot.getY() + 1, juce::jmin (160, x1 - tx), 12, juce::Justification::centredLeft, true);
                        }
                        continue;
                    }
                    const auto& L = *line;
                    tuning::paintLine (g, plot, L, 0.0, 1.0e9, [&] (double t) { return (float) xOf (grp.startSeconds + t); }, [&] (float c) { return tuning::shown (L, c, set); }, set.scale);
                    const float first = tuning::shown (L, L.pts.front().cents, set), last = tuning::shown (L, L.pts.back().cents, set);
                    const juce::String tag = set.mode == tuning::Mode::relative ? juce::String (live ? "now " : "end ") + tuning::centsText (last)
                                                                                : tuning::centsText (first) + arrow + tuning::centsText (last);
                    if (x1 - tx > 80) tuning::paintTag (g, tx, plot.getY() + 1, tag, tuning::colourFor (last));
                }
            }
        }
        if (shownPhX != kNoLine && playhead >= 0 && app.playInfo.kind == AppContext::PlayInfo::Kind::Take && app.playInfo.windowTimeline && app.playInfo.windowId == windowId)
            theme::paintPlayhead (g, shownPhX, rulerH, getHeight() - rulerH);    // the whole window is playing: one moving line across every row
        {   // the playhead: set by clicking the ruler; Space plays from here, IN / OUT are marked here
            const int px = xOf (w->playheadSeconds);
            g.setColour (theme::text); g.fillRect (px, rulerH, 1, getHeight() - rulerH);
            juce::Path tri; tri.addTriangle ((float) px - 6.0f, (float) rulerH - 12.0f, (float) px + 7.0f, (float) rulerH - 12.0f, (float) px + 0.5f, (float) rulerH - 1.0f);
            g.fillPath (tri);
        }

        // 4.2.11: the bar marks - their flags in the bars lane, a faint line down from each (the lines stay when the lane is folded away, as the markers' do)
        if (const auto shown = barsShown(); ! shown.empty())
        {
            const int left = viewport.getViewPositionX() + kNameW;
            if (barsH > 0) barui::paintFlags (g, shown, [this] (double s) { return xOf (s); }, left, markH, barsH, getHeight(), bars.draggedId(), barDigits());
            else for (auto& m : shown) if (const int x = xOf (m.seconds); x >= left) { g.setColour (barui::flagColour().withAlpha (0.32f)); g.fillRect (x, rulerH, 1, juce::jmax (0, getHeight() - rulerH)); }
        }
        if (w->showMarkers && markH > 0) markerui::paintFlags (g, w->markers, [this] (double s) { return xOf (s); }, viewport.getViewPositionX() + kNameW, getHeight(), markers.draggedId());
        else if (w->showMarkers)                                                       // (3.72.0: its strip folded away - the markers' faint lines stay)
            for (auto& m : w->markers)
                if (const int x = xOf (m.seconds); x >= viewport.getViewPositionX() + kNameW) { g.setColour (markerui::flagColour().withAlpha (0.4f)); g.fillRect (x, rulerH, 1, juce::jmax (0, getHeight() - rulerH)); }
        const int sx = viewport.getViewPositionX();
        for (size_t i = 0; i < tracks.size() && sx < clip.getRight() && sx + kNameW > clip.getX(); ++i)
        {
            auto r = juce::Rectangle<int> (sx, top + (int) i * rowH, kNameW, rowH);
            if (r.getBottom() < clip.getY() || r.getY() > clip.getBottom()) continue;
            const auto tc = rowColour[(size_t) i];
            g.setColour (theme::panel); g.fillRect (r);
            g.setColour (tc.withAlpha (0.20f)); g.fillRect (r);                              // the name plate carries the track's colour
            g.setColour (tc); g.fillRect (r.removeFromLeft (6));
            g.setColour (tc.darker (0.3f).withAlpha (0.8f)); g.fillRect (sx, top + (int) i * rowH + rowH - 1, kNameW, 1);
            if (trackSelected (tracks[i]->id))                                               // a selected name (right-click: remove the selected tracks)
            {
                const auto sel = juce::Rectangle<int> (sx, top + (int) i * rowH, kNameW, rowH);
                g.setColour (juce::Colour (0xff29b6ff).withAlpha (0.22f)); theme::fillBox (g, sel.reduced (1));
                g.setColour (juce::Colour (0xff29b6ff)); theme::drawBox (g, sel.reduced (1), 2.0f);
            }
            // 4.1.0: one line - M, S, the name, ARM - and the meter under it, as wide as the box and as high as the row has room for (TrackHead.h).
            // ("mono" / "stereo" is no longer written: the meter has a bar for each channel.)
            const auto H = trackhead::row (sx, top + (int) i * rowH, kNameW, rowH, 32, true);
            trackhead::paintName (g, H.name, tracks[i]->name);
            if (auto* st = stripOf (tracks[i]->id))       // M / S (the same flags as the mixer strip)
            {
                trackhead::paintMute (g, H.mute, st->mute.get(), H.letters);
                trackhead::paintSolo (g, H.solo, st->solo.get(), H.letters);
            }
            {   // the level arriving on this track's inputs: one bar per channel (a stereo track shows left over right)
                const int nch = juce::jlimit (1, kMaxMeterCh, tracks[i]->channelCount());
                const auto& tm = meterOf (tracks[i]->id);
                for (int c = 0; c < nch; ++c)
                {
                    trackhead::paintMeterBar (g, trackhead::meterBar (H.meter, c, nch), tm.level[(size_t) c], tm.hold[(size_t) c]);      // (4.2.13: drawn by TrackHead.h, for the edit window too)
                }
            }
            trackhead::paintArm (g, H.right, tracks[i]->isArmed(), H.rightLetters);      // lit red = it records
            trackhead::paintDivider (g, sx, top + (int) i * rowH + rowH, kNameW, rowH);  // (4.2.22: a solid line between one track and the next)
        }
        g.setColour (theme::panel.withAlpha (0.96f)); g.fillRect (sx, rowsBottom, kNameW, juce::jmax (0, getHeight() - rowsBottom));     // the name column carries on to the bottom
        g.setColour (theme::panel.withAlpha (0.96f)); g.fillRect (sx, 0, kNameW, top);
        {   // 4.1.0: the master M and S, above the first track's: lit when any track here is muted / soloed; a click lets go of them all
            juce::Rectangle<int> mm, ms; bool letters = true; masterRects (sx, mm, ms, letters);
            bool anyM = false, anyS = false;
            for (auto* t : shownTracks()) if (auto* st = stripOf (t->id)) { anyM = anyM || st->mute.get(); anyS = anyS || st->solo.get(); }      // (not 'tracks': that is empty when only the band is drawn)
            trackhead::paintMute (g, mm, anyM, letters); trackhead::paintSolo (g, ms, anyS, letters);      // (4.2.13: "ALL OFF" is no longer written beside them - the tooltip says it)
        }
        if (tuneH() > 0)                                                                                     // 3.63.0 (a click: its menu)
        {
            const juce::Rectangle<int> tb (sx, rulerH + kBannerH, kNameW, tuneH());
            if (isFolded ("tuning")) lanefold::paintFoldedName (g, tb, "TUNING", theme::text);               // (3.72.0: folded)
            else { tuning::paintNameBox (g, tb, app.tuningSet, false); lanefold::paintTriangle (g, lanefold::triangleBox (sx, kNameW, tb.getY()), true, theme::text); }
        }
        if (folds != nullptr)                                                                                // 3.72.0: the marker strip's name and triangle; the LANES key
        {
            if (markH > 0)
            {
                const auto c = w->showMarkers ? markerui::flagColour() : theme::dimText.withAlpha (0.6f);
                g.setColour (c); g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
                g.drawText (w->showMarkers ? "Markers" : "Markers (hidden)", sx + 6, 0, kNameW - 30, markH, juce::Justification::centredLeft, true);
                lanefold::paintTriangle (g, lanefold::triangleBox (sx, kNameW, 0).withHeight (markH), true, c);
            }
            if (barsH > 0)                                                                                   // 4.2.11: the bars lane's name and triangle
            {
                g.setColour (barui::flagColour()); g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
                g.drawText ("Bars  (key 9)", sx + 6, markH, kNameW - 30, barsH, juce::Justification::centredLeft, true);
                lanefold::paintTriangle (g, lanefold::triangleBox (sx, kNameW, markH).withHeight (barsH), true, barui::flagColour());
            }
            lanefold::paintKey (g, lanesKeyBox (sx), lanesFolded ? lanesFolded() : 0);
        }
        // (the keys being held and what they do here: modhint::Box, over the top right of the takes since 4.2.28 - placeHintBox)
    }

    void mouseDownImpl (const juce::MouseEvent& e)
    { BusyLabel busyLabelHere ("the mouse in a take window");
        dragId = juce::Uuid::null(); dragging = false; markDragTake = juce::Uuid::null(); markActive = false; lassoActive = lassoMoved = false; moveActive = moveMoved = false;
        keepAndCloseBarsPopup();                                       // (a click elsewhere keeps what was typed; Esc is the way to throw it away)
        grabKeyboardFocus();
        auto* w = def();
        if (w == nullptr) return;
        if (auto* hit = groupAt (e.getPosition(), true)) lastClickedTake = hit->id;      // (B: the bars of the take clicked last, also one still recording)
        markers.setNameWidth (viewport.getViewPositionX() + kNameW);
        markers.yOffset = hdrShift;
        if (w->showMarkers && markH > 0 && markers.mouseDown (e)) return;                    // the marker strip along the top: right-click for Add Marker / Clear All; drag a marker
        bars.nameW = viewport.getViewPositionX() + kNameW; bars.top = markH; bars.stripH = barsH; bars.yOffset = hdrShift;
        if (barsH > 0 && bars.mouseDown (e)) return;                                         // 4.2.11: the bars lane under it: right-click, double-click or drag a bar mark
        flagDrag = 0;
        if (! e.mods.isPopupMenu() && (flagDrag = editFlagAt (*w, e.getPosition(), ! e.mods.isAnyModifierKeyDown())) != 0) return;       // grab mark 1 / 2 (its flag, or 3.25.0 its line) to move it
        if (! e.mods.isPopupMenu() && ! e.mods.isAnyModifierKeyDown() && (musicDrag = musicEdgeAt (*w, e.getPosition(), musicDragTake)) != 0) return;      // 4.2.0: an edge of a take's music
        if (e.mods.isPopupMenu() && e.x >= kNameW)                         // right-click on a part waiting for corrected audio: re-link it
            if (auto* wg = groupAt (e.getPosition()))
                if (wg->sampleRate > 0)
                {
                    const auto smp = (juce::int64) std::llround ((double) (e.x - xOf (wg->startSeconds)) / pixelsPerSecond * wg->sampleRate);
                    for (size_t wi = 0; wi < wg->waiting.size(); ++wi)
                        if (wg->waiting[wi].active() && smp >= wg->waiting[wi].from && smp < wg->waiting[wi].to && e.y >= rulerH + laneH)
                        {
                            const auto gid = wg->id; const auto wname = wg->waiting[wi].name; const auto wfrom = wg->waiting[wi].from;
                            juce::PopupMenu pm;
                            pm.addSectionHeader ("Waiting for corrected audio: " + wname);
                            pm.addItem (1, "Re-link corrected audio");
                            pm.addItem (2, "Stop waiting: keep the original audio");
                            const auto wid = windowId;
                            juce::Component::SafePointer<juce::Component> self (this);
                            pm.showMenuAsync (juce::PopupMenu::Options(), [this, self, gid, wid, wfrom] (int r)
                            {
                                if (self == nullptr) return;
                                if (r == 1) fixtools::relinkTake (app, wid, gid, wfrom, self.getComponent());
                                else if (r == 2)
                                {
                                    if (auto* tw = app.project.findTakeWindow (wid)) if (auto* gg = tw->findGroup (gid))
                                    { gg->waiting.erase (std::remove_if (gg->waiting.begin(), gg->waiting.end(), [wfrom] (const WaitingPiece& x) { return x.from == wfrom; }), gg->waiting.end()); app.project.changed(); repaint(); }
                                }
                            });
                            return;
                        }
                }
        if (e.mods.isPopupMenu() && e.x >= kNameW)                         // right-click on a take, even one still being recorded: its bars
            if (auto* bg = groupAt (e.getPosition(), true))
            {
                if (e.y < rulerH + laneH) { showBars (bg->id, e.getPosition()); return; }          // the banner: the bars it starts and ends in
                const auto shown = shownTracks();                                                       // the audio: a menu with that and Re-draw waveform
                const int row = (e.y - rulerH - laneH) / juce::jmax (1, rowH);
                const juce::Uuid tid = juce::isPositiveAndBelow (row, (int) shown.size()) ? shown[(size_t) row]->id : juce::Uuid::null();
                std::vector<juce::File> files;
                for (auto& f : bg->files) if (f.trackId == tid) files.push_back (f.file);
                if (files.empty()) for (auto& f : bg->files) files.push_back (f.file);
                juce::PopupMenu pm;
                pm.addItem (1, "Re-draw waveform");
                pm.addItem (2, "Bars it starts and ends in, and notes...");
                pm.addSeparator();
                // the room tone: the take (or the part of it between marks 1 and 2) that holds nothing but the room, for the denoiser (one take per take window)
                const bool marksHere = w->editTake == bg->id && w->editIn >= 0.0 && w->editOut > w->editIn;
                pm.addItem (3, bg->roomTone && bg->roomToneIn < 0.0 ? "This whole take is the room tone  (marked)" : "This whole take is the room tone", true, bg->roomTone && bg->roomToneIn < 0.0);
                pm.addItem (4, "Marks 1 - 2 of this take are the room tone" + (marksHere ? "  (" + juce::String (w->editIn, 1) + " - " + juce::String (w->editOut, 1) + " s)" : juce::String ("  (set marks 1 / 2 in it first)")), marksHere, bg->roomTone && bg->roomToneIn >= 0.0);
                if (bg->roomTone) pm.addItem (5, "Not the room tone");
                // the edit window's visual guide (2.102): this track's clip - marks 1 - 2 of it when they are set in this take
                bool hasClip = false; juce::String clipTrack;
                for (auto& f : bg->files) if (f.trackId == tid) { hasClip = true; clipTrack = f.trackName; }
                if (auto* t = app.project.findTrack (tid)) clipTrack = t->name;
                pm.addSeparator();
                pm.addItem (6, "Use as edit window visual guide track  (" + (hasClip ? clipTrack + (marksHere ? ", marks 1 - 2" : ", the whole take") : juce::String ("right-click a track's clip")) + ")", hasClip);
                // 4.2.7: the other versions of the part between marks 1 and 2 (TakeVersions.h - the edit window's Find other versions, in the take window)
                pm.addSeparator();
                pm.addItem (11, "Highlight other takes with this section" + juce::String (marksHere ? "" : "  (set marks 1 / 2 in it first)"), marksHere);
                pm.addItem (12, "List other versions of this extract...", marksHere);
                pm.addItem (13, "Include takes with no bars set", true, takeversions::includeNoBars (app));
                if (takeversions::of (app, windowId) != nullptr) pm.addItem (14, "Clear the highlights  [Esc]");
                {   // 4.2.0: where the music is (the Complete Session Takes export): say so by hand when the finder has it wrong
                    juce::PopupMenu mm;
                    mm.addItem (7, "The whole take is music", true, bg->musicByHand && bg->musicState == 1 && bg->musicIn == 0 && bg->musicOut == bg->lengthSamples);
                    mm.addItem (8, "No music in this take (left out of the session export)", true, bg->musicByHand && bg->musicState == 2);
                    mm.addItem (9, "Find it again" + juce::String (bg->musicByHand ? "  (forget what I set)" : ""));
                    mm.addSeparator();
                    mm.addItem (10, "Show where the music is in this window's takes (grey outside it)", true, w->findMusic);
                    pm.addSeparator();
                    pm.addSubMenu (bg->musicState == 0 ? juce::String ("Music: not looked at yet") : bg->hasMusic() ? "Music: " + timefmt::minSecText ((double) bg->musicIn / juce::jmax (1.0, bg->sampleRate)) + " to "
                                                                                                                           + timefmt::minSecText ((double) bg->musicOut / juce::jmax (1.0, bg->sampleRate)) + (bg->musicByHand ? "  (set by hand)" : "")
                                                                                                                    : juce::String (bg->musicByHand ? "Music: none  (set by hand)" : "Music: none found"), mm);
                }
                const auto gid = bg->id; const auto pos = e.getPosition();
                juce::Component::SafePointer<juce::Component> self (this);
                pm.showMenuAsync (juce::PopupMenu::Options(), [this, self, files, gid, pos, tid] (int r)
                {
                    if (self == nullptr) return;
                    if (r == 1) app.redrawWaveforms (files);
                    else if (r == 2) showBars (gid, pos);
                    else if (r >= 3 && r <= 5) markRoomTone (gid, r);
                    else if (r >= 7 && r <= 9) { app.setTakeMusic (windowId, gid, r == 7 ? 1 : r == 8 ? 2 : 0); repaint(); }                   // 4.2.0
                    else if (r == 10) { if (auto* tw = def()) app.setFindMusic (windowId, ! tw->findMusic); repaint(); }
                    else if (r == 11 || r == 12)                                                  // 4.2.7
                    {
                        if (auto s = takeversions::begin (app, windowId))
                        {
                            if (r == 12) { if (app.showTakeVersions) app.showTakeVersions (windowId); }
                            else app.setNotice (s->status + (s->hits.empty() ? "" : "  Blue boxes: where it is in the other takes (dashed: possible). Esc clears them."));
                        }
                        repaint();
                    }
                    else if (r == 13) { takeversions::setIncludeNoBars (app, ! takeversions::includeNoBars (app)); if (auto s = takeversions::of (app, windowId)) { s->again(); ++app.takeSearchGen; } repaint(); }
                    else if (r == 14) { takeversions::clear (app, windowId); repaint(); }
                    else if (r == 6)
                    {
                        juce::Uuid eid;
                        const auto err = app.setEditGuide (windowId, gid, tid, &eid);
                        if (err.isNotEmpty()) { showError ("Visual guide", err); return; }
                        if (app.showEditBehind) app.showEditBehind (eid, this);
                        juce::String where = "the edit";
                        if (auto* ed = app.project.findEdit (eid)) where = "\"" + ed->name + "\"";
                        app.setNotice ("The guide is in " + where + ", above its tracks: drag it sideways to line it up; its S plays it on its own.");
                    }
                });
                return;
            }
        const bool inLane = e.y >= rulerH && e.y < rulerH + laneH;
        const int sx = viewport.getViewPositionX();
        if (tuneH() > 0 && e.x >= sx && e.x < sx + kNameW && e.y >= rulerH + kBannerH && e.y < rulerH + laneH) { app.showTuningMenu (nullptr, false); return; }   // 3.63.0
        if (! e.mods.isPopupMenu() && std::abs (e.x - (sx + kNameW)) <= 4 && e.y >= rulerH) { widthDrag = true; return; }          // the right edge of the name column: drag to resize
        if (! e.mods.isPopupMenu() && e.x >= sx && e.x < sx + kNameW && e.y >= rulerH + laneH)    // click on a track's M / S switch
        {
            const auto shown = shownTracks();
            const int row = (e.y - rulerH - laneH) / juce::jmax (1, rowH);
            if (juce::isPositiveAndBelow (row, (int) shown.size()))
                if (auto* st = stripOf (shown[(size_t) row]->id))
                {
                    const int rowTop = rulerH + laneH + row * rowH;
                    if (muteRect (sx, rowTop).expanded (2, 1).contains (e.getPosition())) { st->mute.set (! st->mute.get()); app.project.markDirty(); repaint(); return; }
                    if (soloRect (sx, rowTop).expanded (1, 1).contains (e.getPosition())) { st->solo.set (! st->solo.get()); app.project.markDirty(); repaint(); return; }
                }
        }
        if (! e.mods.isPopupMenu() && e.x >= sx && e.x < sx + kNameW && e.y >= rulerH + laneH)    // click on a track's ARM switch
        {
            const auto shown = shownTracks();
            const int row = (e.y - rulerH - laneH) / juce::jmax (1, rowH);
            if (juce::isPositiveAndBelow (row, (int) shown.size()) && armRect (rulerH + laneH + row * rowH).expanded (2, 1).contains (e.getPosition()))
            {
                if (! app.engine.isRecording())
                {
                    for (auto& t : app.project.tracks) if (t.id == shown[(size_t) row]->id) t.setArmed (! t.isArmed());
                    app.project.changed();
                }
                return;
            }
        }
        if (! e.mods.isPopupMenu() && ! e.mods.isAltDown() && e.x >= sx && e.x < sx + kNameW && e.y >= rulerH + laneH)   // a click on a track's name: select it
        {
            const auto shown = shownTracks();
            const int row = (e.y - rulerH - laneH) / juce::jmax (1, rowH);
            if (juce::isPositiveAndBelow (row, (int) shown.size())) clickTrackName (shown[(size_t) row]->id, e.mods);
            return;
        }
        if (e.mods.isPopupMenu() && e.x >= sx && e.x < sx + kNameW && e.y >= rulerH + laneH)      // right-click on a track name
        {
            const auto shown = shownTracks();
            const int row = (e.y - rulerH - laneH) / juce::jmax (1, rowH);
            if (juce::isPositiveAndBelow (row, (int) shown.size())) showTrackMenu (shown[(size_t) row]->id, shown[(size_t) row]->name);
            return;
        }
        if (e.y < rulerH && e.x >= kNameW && ! e.mods.isPopupMenu())      // the ruler places the playhead (and nothing else does)
        {
            scrubbing = true; scrubMoved = false;
            setPlayheadFromMouse (*w, e.x);
            seekIfPlaying (*w);                                          // playing: carry on from the spot that was clicked
            return;
        }
        if (! e.mods.isPopupMenu())                                        // the top corners of a take: drag the left one right for a longer fade-in, the right one left for a longer fade-out
        {
            bool isIn = true;
            if (auto* fg = fadeHandleAt (*w, e.getPosition(), isIn))
            {
                if (app.isPlaying()) app.stopPlayback();
                fadeDrag = isIn ? 1 : 2; fadeTake = fg->id; fadeBase = isIn ? fg->fadeInSeconds : fg->fadeOutSeconds;
                if (! (selectedTakes.size() == 1 && selectedTakes[0] == fg->id)) selectedTakes.assign (1, fg->id);
                repaint(); return;
            }
        }
        const bool ctrlDown = e.mods.isCommandDown() || e.mods.isCtrlDown();
        if (! e.mods.isPopupMenu() && e.mods.isAltDown() && ! ctrlDown && e.y >= rulerH + laneH && e.x >= sx + kNameW)    // Alt + drag: a lasso
        {
            lassoActive = true; lassoMoved = false; lassoFrom = lassoTo = e.getPosition();
            return;
        }
        if (! inLane && e.getNumberOfClicks() > 1 && e.x >= sx + kNameW && ! e.mods.isPopupMenu())       // double-click on a take: straight into its bars and notes -
            if (auto* any = groupAt (e.getPosition(), true)) { showBars (any->id, e.getPosition()); return; }   // also the take being recorded (as the right-click)
        if (auto* grp = groupAt (e.getPosition(), e.mods.isPopupMenu()))
        {
            if (inLane && e.getNumberOfClicks() > 1) { showSettings (grp->id, false); return; }
            if (ctrlDown && e.mods.isShiftDown() && ! e.mods.isAltDown() && e.y >= rulerH + laneH)    // Ctrl + Shift + drag: its clips onto another track
            {
                const auto shown = shownTracks();
                const int row = (e.y - rulerH - laneH) / juce::jmax (1, rowH);
                if (juce::isPositiveAndBelow (row, (int) shown.size()))
                {
                    moveFrom = shown[(size_t) row]->id; moveRow0 = moveRow = row; moveDownY = e.y; moveMouse = e.getPosition();
                    moveClickTake = grp->id; moveLabelArea = {};
                    moveTakes.clear();
                    if (isTakeSelected (grp->id))
                    {
                        for (auto& id : selectedTakes)
                            if (auto* sg = w->findGroup (id))
                                for (auto& f : sg->files) if (f.trackId == moveFrom) { moveTakes.push_back (id); break; }
                    }
                    else moveTakes.push_back (grp->id);
                    moveActive = true; moveMoved = false;
                    beginDragAutoRepeat (40);                                // (so the window keeps scrolling while the mouse is held at the top or bottom)
                    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
                    return;
                }
            }
            if (ctrlDown && ! e.mods.isAltDown())                          // Ctrl + click: add this take to the selection, or take it out again
            {
                auto it = std::find (selectedTakes.begin(), selectedTakes.end(), grp->id);
                if (it != selectedTakes.end()) selectedTakes.erase (it); else selectedTakes.push_back (grp->id);
                repaint();
                return;
            }
            if (! (selectedTakes.size() == 1 && selectedTakes[0] == grp->id)) { selectedTakes.assign (1, grp->id); repaint(); }
            {   // show where this take's file is in the Media window (the file of the track row that was clicked, else the first one)
                const auto shown = shownTracks();
                const int row = e.y >= rulerH + laneH ? (e.y - rulerH - laneH) / juce::jmax (1, rowH) : -1;
                const juce::Uuid tid = juce::isPositiveAndBelow (row, (int) shown.size()) ? shown[(size_t) row]->id : juce::Uuid::null();
                const TakeFile* hit = nullptr;
                for (auto& f : grp->files) if (f.trackId == tid) hit = &f;
                if (hit == nullptr && ! grp->files.empty()) hit = &grp->files.front();
                if (hit != nullptr) app.revealInMedia (hit->file);
            }
            if (inLane)
            {
                // takes stay where they were recorded, in the order they were made: they cannot be slid left or right here
            }
            else if (e.y >= rulerH + laneH && e.x >= kNameW && e.getNumberOfClicks() < 2 && ! (app.engine.isRecording() && grp->id == app.engine.currentTakeId()))
            {
                markDragTake = grp->id; markAnchor = juce::jmax (0.0, (double) (e.x - kNameW) / pixelsPerSecond - grp->startSeconds); markStartX = e.x;
                markAlt = e.mods.isAltDown() && ctrlDown; markRow0 = (e.y - rulerH - laneH) / juce::jmax (1, rowH);      // Ctrl + Alt + drag: only the track(s) the mouse covers
            }
            // clicking a take only selects it: the playhead stays where it is
        }
        else if (e.y >= rulerH && e.x >= kNameW && ! (e.mods.isCommandDown() || e.mods.isCtrlDown()) && ! selectedTakes.empty())
        {
            selectedTakes.clear();                                         // a click on an empty patch deselects every take
            repaint();
        }
    }

    void mouseDragImpl (const juce::MouseEvent& e)
    { BusyLabel busyLabelHere ("the mouse in a take window");
        auto* w = def();
        if (w == nullptr) return;
        if (widthDrag) { kNameW = juce::jlimit (110, 700, e.x - viewport.getViewPositionX()); markers.setNameWidth (viewport.getViewPositionX() + kNameW); updateSize(); repaint(); return; }
        if (moveActive) { dragMove (e); return; }
        if (lassoActive)
        {
            const auto before = lassoMoved ? lassoRect() : juce::Rectangle<int>();
            lassoTo = e.getPosition();
            if (! lassoMoved && lassoTo.getDistanceFrom (lassoFrom) < 4) return;
            lassoMoved = true;
            auto picked = takesIn (lassoRect());
            if (picked != selectedTakes) { selectedTakes = std::move (picked); repaint(); }       // (the takes change colour: all of it)
            else repaint (before.getUnion (lassoRect()).expanded (2));
            return;
        }
        if (markers.mouseDrag (e)) return;
        if (bars.mouseDrag (e)) return;
        if (fadeDrag != 0)
        {
            if (auto* fg = w->findGroup (fadeTake))
            {
                const double dx = e.getDistanceFromDragStartX() / pixelsPerSecond;
                const double len = juce::jlimit (0.0, fg->lengthSeconds() * 0.5, fadeBase + (fadeDrag == 1 ? dx : -dx));
                (fadeDrag == 1 ? fg->fadeInSeconds : fg->fadeOutSeconds) = len;
                app.project.markDirty(); repaint();
            }
            return;
        }
        if (musicDrag != 0)                                       // 4.2.0: an edge of a take's music goes with the mouse (the finder then leaves this take alone)
        {
            if (auto* mg = w->findGroup (musicDragTake); mg != nullptr && mg->sampleRate > 0.0)
            {
                const auto least = (juce::int64) (0.05 * mg->sampleRate);
                const auto at = juce::jlimit ((juce::int64) 0, mg->lengthSamples, (juce::int64) std::llround ((double) (e.x - xOf (mg->startSeconds)) / pixelsPerSecond * mg->sampleRate));
                if (musicDrag == 1) mg->musicIn = juce::jmax ((juce::int64) 0, juce::jmin (at, mg->musicOut - least));
                else                mg->musicOut = juce::jmin (mg->lengthSamples, juce::jmax (at, mg->musicIn + least));
                mg->musicByHand = true;
                repaint();
            }
            return;
        }
        if (flagDrag != 0)
        {
            if (auto* eg = w->findGroup (w->editTake))
            {
                double sec = juce::jlimit (0.0, eg->lengthSeconds(), (double) (e.x - xOf (eg->startSeconds)) / pixelsPerSecond);
                if (sec * pixelsPerSecond < 5.0) sec = 0.0;                                     // a flag snaps to the very start or end of the take
                if ((eg->lengthSeconds() - sec) * pixelsPerSecond < 5.0) sec = eg->lengthSeconds();
                if (flagDrag == 1) w->editIn  = w->editOut >= 0 ? juce::jmin (sec, w->editOut - 0.001) : sec;
                else               w->editOut = w->editIn  >= 0 ? juce::jmax (sec, w->editIn + 0.001)  : sec;
                app.project.markDirty(); repaint();
            }
            return;
        }
        if (! markDragTake.isNull())
        {
            if (auto* grp = w->findGroup (markDragTake))
            {
                if (! markActive && std::abs (e.x - markStartX) < 4) return;
                markActive = true;
                const double now = juce::jlimit (0.0, grp->lengthSeconds(), (double) (e.x - kNameW) / pixelsPerSecond - grp->startSeconds);
                w->editTake = grp->id; w->editIn = juce::jmin (markAnchor, now); w->editOut = juce::jmax (markAnchor, now);
                w->editTracks.clear();
                if (markAlt)
                {
                    const int r1 = (e.y - rulerH - laneH) / juce::jmax (1, rowH), lo = juce::jmin (markRow0, r1), hi = juce::jmax (markRow0, r1);
                    for (auto& tf : grp->files) { const int row = trackRow (tf.trackId); if (row >= lo && row <= hi) w->editTracks.push_back (tf.trackId); }
                }
                app.project.markDirty(); repaint();
            }
            return;
        }
        if (dragging)
        {
            if (auto* grp = w->findGroup (dragId))
            {
                grp->startSeconds = juce::jmax (0.0, std::round ((dragOriginSeconds + e.getDistanceFromDragStartX() / pixelsPerSecond) * 10.0) / 10.0);
                repaint();
            }
        }
        else if (scrubbing)                                   // dragging along the ruler moves the playhead
        {
            setPlayheadFromMouse (*w, e.x);
            scrubMoved = true;
        }
    }

    void mouseMoveImpl (const juce::MouseEvent& e)
    {
        auto* w = def(); bool isIn = true;
        if (std::abs (e.x - (viewport.getViewPositionX() + kNameW)) <= 4 && e.y >= rulerH) { setMouseCursor (juce::MouseCursor::LeftRightResizeCursor); return; }
        juce::Uuid musicTake;
        setMouseCursor (w != nullptr && (fadeHandleAt (*w, e.getPosition(), isIn) != nullptr || editFlagAt (*w, e.getPosition(), ! e.mods.isAnyModifierKeyDown()) != 0 || musicEdgeAt (*w, e.getPosition(), musicTake) != 0) ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
    }

    void mouseUpImpl (const juce::MouseEvent& e)
    { BusyLabel busyLabelHere ("the mouse in a take window");
        if (widthDrag) { widthDrag = false; setMouseCursor (juce::MouseCursor::NormalCursor); repaint(); return; }
        if (moveActive)
        {
            moveActive = false;
            const bool moved = moveMoved; moveMoved = false;
            setMouseCursor (juce::MouseCursor::NormalCursor);
            repaint();
            if (! moved)                                                     // Ctrl + Shift + click: as Ctrl + click, the take in or out of the selection
            {
                auto it = std::find (selectedTakes.begin(), selectedTakes.end(), moveClickTake);
                if (it != selectedTakes.end()) selectedTakes.erase (it); else selectedTakes.push_back (moveClickTake);
                return;
            }
            const auto shown = shownTracks();
            if (moveRow != moveRow0 && juce::isPositiveAndBelow (moveRow, (int) shown.size())) moveClips (moveFrom, shown[(size_t) moveRow]->id, moveTakes);
            return;
        }
        if (lassoActive)
        {
            if (! lassoMoved) selectedTakes = takesIn (lassoRect());          // Alt + click (no drag): the take under the mouse, or none
            lassoActive = lassoMoved = false;
            repaint(); return;
        }
        if (markers.mouseUp (e)) return;
        if (bars.mouseUp (e)) return;
        if (! markDragTake.isNull() && ! markActive && markAlt)            // 3.25.0: Ctrl + Alt + click (no drag) on a track inside the marks: that track in or out
            if (auto* w = def(); w != nullptr && w->editTake == markDragTake && w->editIn >= 0.0 && w->editOut > w->editIn && markAnchor >= w->editIn && markAnchor <= w->editOut)
                if (auto* grp = w->findGroup (markDragTake))
                {
                    const auto shown = shownTracks();
                    if (juce::isPositiveAndBelow (markRow0, (int) shown.size()))
                    {
                        const auto tid = shown[(size_t) markRow0]->id;
                        bool has = false;
                        for (auto& f : grp->files) if (f.trackId == tid) has = true;
                        if (has)
                        {
                            toggleMarkedTrack (w->editTracks, tid);
                            app.setNotice (w->editTracks.empty() ? juce::String ("Marks 1 - 2 are on every track again.")
                                                                 : "Marks 1 - 2 are on " + juce::String ((int) w->editTracks.size()) + (w->editTracks.size() == 1 ? " track" : " tracks") + " (Ctrl + Alt + click a track to add it or take it out).");
                            app.project.changed(); repaint();
                        }
                    }
                }
        if (markActive) { markActive = false; app.project.changed(); }
        if (musicDrag != 0) { musicDrag = 0; app.project.markDirty(); ++app.musicGen; repaint(); return; }      // (4.2.0)
        if (flagDrag != 0) { flagDrag = 0; app.project.changed(); }
        markDragTake = juce::Uuid::null();
        if (fadeDrag != 0) { fadeDrag = 0; app.project.changed(); }
        if (dragging)
        {
            if (auto* w = def()) w->setPlayhead (w->playheadSeconds);      // the cursor follows the playhead, whichever take it is over now
            app.project.changed(); updateSize();
        }
        if (scrubbing && scrubMoved) if (auto* w = def()) seekIfPlaying (*w);       // after dragging along the ruler: carry on from where it was let go
        dragging = false; scrubbing = false; scrubMoved = false;
        setMouseCursor (juce::MouseCursor::NormalCursor);
    }

    /** Where marks 1 / 2 are set: the live position while recording or playing here, otherwise the playhead. Returns the take and the time inside it. */
    const TakeGroup* markPoint (double& secondsInTake) const
    {
        auto* w = const_cast<TakeTimeline*> (this)->def();
        if (w == nullptr) return nullptr;
        const double live = livePosition();
        const double at = live >= 0.0 ? live : w->playheadSeconds;
        const TakeGroup* g = nullptr;
        if (app.engine.isRecording() && live >= 0.0) g = w->findGroup (app.engine.currentTakeId());
        else if (live >= 0.0 && app.playInfo.windowId == windowId && ! app.playInfo.windowTimeline) g = w->findGroup (app.playInfo.id);
        else g = w->takeAt (at);
        if (g == nullptr) return nullptr;
        secondsInTake = juce::jmax (0.0, at - g->startSeconds);
        return g;
    }

    /** What the window's time readout shows: the live position (recording here, or playing here, moving smoothly), otherwise the playhead. */
    double clockSeconds() const
    {
        const double live = livePosition (true);
        if (live >= 0.0) return live;
        auto* w = const_cast<TakeTimeline*> (this)->def();
        return w != nullptr ? w->playheadSeconds : 0.0;
    }

private:
    TakeWindowDef* def() const { return app.project.findTakeWindow (windowId); }
    /** The ARM switch of the track row that starts at y (it stays at the left edge while the window is scrolled sideways). */
    bool widthDrag = false;
    juce::Rectangle<int> muteRect (int sx, int rowTop) const { return trackhead::row (sx, rowTop, kNameW, rowH, 32, true).mute; }       // (4.1.0: TrackHead.h)
    juce::Rectangle<int> soloRect (int sx, int rowTop) const { return trackhead::row (sx, rowTop, kNameW, rowH, 32, true).solo; }
    /** 4.1.0: the master M and S - at the foot of the banner band in the names column, above the first track's own. */
    void masterRects (int sx, juce::Rectangle<int>& mute, juce::Rectangle<int>& solo, bool& letters) const { trackhead::masters (sx, rulerH + kBannerH - 20, kNameW, mute, solo, letters); }
    /** A click on one of them: every mute (or solo) of this window's tracks is let go of. True: it was one of them. */
    bool masterClick (juce::Point<int> p)
    {
        const int sx = viewport.getViewPositionX();
        juce::Rectangle<int> mm, ms; bool letters = true; masterRects (sx, mm, ms, letters);
        const bool onM = mm.expanded (2, 2).contains (p), onS = ! onM && ms.expanded (1, 2).contains (p);
        if (! onM && ! onS) return false;
        int n = 0;
        for (auto* t : shownTracks())
            if (auto* st = stripOf (t->id))
            {
                if (onM && st->mute.get()) { st->mute.set (false); ++n; }
                if (onS && st->solo.get()) { st->solo.set (false); ++n; }
            }
        if (n > 0) { app.project.markDirty(); app.setNotice (juce::String (onM ? "Mute" : "Solo") + " let go of on " + juce::String (n) + (n == 1 ? " track." : " tracks.")); }
        repaint();
        return true;
    }
    juce::String masterTip (juce::Point<int> p) const
    {
        const int sx = viewport.getViewPositionX(), sy = viewport.getViewPositionY();
        if (sy > 0 && p.y >= sy && p.y < sy + rulerH + laneH) p.y -= sy;
        juce::Rectangle<int> mm, ms; bool letters = true; masterRects (sx, mm, ms, letters);
        if (mm.expanded (2, 2).contains (p)) return "Lit when a track here is muted. Click: every mute off.";
        if (ms.expanded (1, 2).contains (p)) return "Lit when a track here is soloed. Click: every solo off.";
        return {};
    }
    StripState* stripOf (const juce::Uuid& trackId) const          // the processing mixer's strip: the take window plays through it
    {
        return app.project.mixers.empty() ? nullptr : app.project.mixers.front()->stripFor (trackId);
    }
    juce::Rectangle<int> armRect (int rowTop) const
    {
        const int sx = viewport.getViewPositionX();
        return trackhead::row (sx, rowTop, kNameW, rowH, 32, true).right;
    }
    int xOf (double seconds) const { return kNameW + (int) (seconds * pixelsPerSecond); }
    markerui::Controller markers { *this, kNameW,
        [this] () -> std::vector<Marker>* { auto* d = def(); return d != nullptr ? &d->markers : nullptr; },
        [this] (int x) { return juce::jmax (0.0, (double) (x - kNameW) / pixelsPerSecond); },
        [this] (double s) { return xOf (s); },
        [this] { app.project.markDirty(); } };

    // ---- 4.2.11: the bars lane (BarStrip.h). A take window's bar marks belong to their takes (TakeGroup::barMarks, seconds in the take).
    /** Every bar mark of the window, where it is on the window's timeline. */
    std::vector<barui::Shown> barsShown() const
    {
        std::vector<barui::Shown> out;
        if (auto* w = const_cast<TakeTimeline*> (this)->def())
            for (auto& g : w->groups)
                for (auto& m : g.barMarks) out.push_back ({ m.id, g.startSeconds + m.seconds, m.bar, m.repeat });
        return out;
    }
    /** The take a bar mark at that place of the timeline would be on: the one that lies there, or - past the end of what is saved of it - the
        one being recorded. Null: between takes. */
    TakeGroup* barTakeAt (double seconds)
    {
        auto* w = def();
        if (w == nullptr) return nullptr;
        if (auto* at = w->takeAt (seconds)) return w->findGroup (at->id);
        if (app.engine.isRecording())
            if (auto* g = w->findGroup (app.engine.currentTakeId()); g != nullptr && seconds >= g->startSeconds) return g;
        return nullptr;
    }
    /** How many digits this window's bar numbers are written with: those of the highest bar it knows of - the bars in the piece (the Bars
        window), the bars its takes are said to cover, and the bar marks themselves. With hundreds of bars, bar 1 is "001" and 52 "052". */
    int barDigits() const
    {
        int top = 0;
        if (auto* w = const_cast<TakeTimeline*> (this)->def())
        {
            top = juce::jmax (top, w->pieceBars);
            for (auto& g : w->groups) { top = juce::jmax (top, g.barIn, g.barOut); for (auto& m : g.barMarks) top = juce::jmax (top, m.bar); }
        }
        return barui::digitsFor (top);
    }
    barui::Host barsHost()
    {
        barui::Host h;
        h.shown = [this] { return barsShown(); };
        h.digits = [this] { return barDigits(); };
        h.whyNot = [this] (double s) { return barTakeAt (s) != nullptr ? juce::String() : juce::String ("A bar mark goes on a take: put the playhead on one first (or right-click the bars lane above a take)."); };
        h.add = [this] (double s, int bar)
        {
            auto* g = barTakeAt (s);
            if (g == nullptr) return false;
            const double len = g->lengthSeconds();
            addBarMark (g->barMarks, len > 0.0 ? juce::jlimit (0.0, len, s - g->startSeconds) : juce::jmax (0.0, s - g->startSeconds), bar);      // (no length yet: it is being recorded)
            return true;
        };
        h.moveTo = [this] (const juce::Uuid& id, double s)
        {
            if (auto* w = def())
                for (auto& g : w->groups)
                    if (auto* m = findBarMark (g.barMarks, id))
                    {
                        const double len = g.lengthSeconds();
                        m->seconds = len > 0.0 ? juce::jlimit (0.0, len, s - g.startSeconds) : juce::jmax (0.0, s - g.startSeconds);      // (it stays on its take)
                        return true;
                    }
            return false;
        };
        h.set = [this] (const juce::Uuid& id, int bar, int repeat)
        {
            if (auto* w = def()) for (auto& g : w->groups) if (auto* m = findBarMark (g.barMarks, id)) { m->bar = juce::jlimit (0, kBarMarkMaxBar, bar); m->repeat = juce::jlimit (0, kBarMarkMaxRepeat, repeat); }
        };
        h.remove = [this] (const juce::Uuid& id) { if (auto* w = def()) for (auto& g : w->groups) removeBarMark (g.barMarks, id); };
        h.changed = [this]                                                                       // (saved, and an undo step; the lane as high as its marks need)
        {
            if (auto* w = def()) for (auto& g : w->groups) sortBarMarks (g.barMarks);
            if (barsH != wantBarsH()) refreshBand();
            app.project.changed();
        };
        h.say = [this] (const juce::String& t) { app.setNotice (t); };
        return h;
    }
    barui::Controller bars { *this, barsHost(),
        [this] (int x) { return juce::jmax (0.0, (double) (x - kNameW) / pixelsPerSecond); },
        [this] (double s) { return xOf (s); } };
    /** Key 9: the bar number is asked for at the playhead (where the music is, when it plays or records), and the mark made there. */
    void addBarMarkAtPlayhead()
    {
        auto* w = def();
        if (w == nullptr) return;
        if (isFolded ("bars") && folds != nullptr) folds->set ("bars", false);                  // (the lane comes back: the mark is wanted in sight)
        double sec = 0.0;
        const auto* g = markPoint (sec);
        const int sy = viewport.getViewPositionY();
        bars.nameW = viewport.getViewPositionX() + kNameW; bars.top = markH; bars.stripH = barsH; bars.yOffset = sy > 0 ? sy : 0;
        bars.askNew (g != nullptr ? g->startSeconds + sec : juce::jmax (0.0, w->playheadSeconds));
    }

    bool scrubMoved = false;
    /** While a take of this window is playing, moving the playhead makes the music carry on from the new spot (no need to stop first). */
    void seekIfPlaying (TakeWindowDef& w)
    {
        if (! app.isPlaying() || app.engine.isRecording()) return;
        if (app.playInfo.kind != AppContext::PlayInfo::Kind::Take || app.playInfo.windowId != windowId) return;
        const auto err = app.playTakeWindow (windowId, w.playheadSeconds);
        if (err.isNotEmpty()) showError ("Play", err);
    }

    void setPlayheadFromMouse (TakeWindowDef& w, int x)
    {
        w.setPlayhead (juce::jmax (0.0, (double) (x - kNameW) / pixelsPerSecond));
        repaint();
        app.project.changed();
    }

    /** Where the playhead is right now: the end of the growing take while recording, the moving position while playing here, otherwise where you put it.
        smooth: the playing position moves on between the audio blocks (for drawing). */
    double livePosition (bool smooth = false) const
    {
        auto* w = const_cast<TakeTimeline*> (this)->def();
        if (w == nullptr) return -1.0;
        if (app.engine.isRecording())
        {
            if (auto* g = w->findGroup (app.engine.currentTakeId())) return g->startSeconds + app.engine.recordedSeconds();
        }
        else
        {
            const double ph = smooth ? app.playheadSecondsSmooth() : app.playheadSeconds();
            if (ph >= 0.0 && app.playInfo.kind != AppContext::PlayInfo::Kind::Edit && app.playInfo.windowId == windowId)
            {
                if (app.playInfo.windowTimeline) return ph;
                if (auto* g = w->findGroup (app.playInfo.id)) return g->startSeconds + ph;
            }
        }
        return -1.0;
    }
    double anchorSeconds() const
    {
        const double live = livePosition();
        if (live >= 0.0) return live;
        auto* w = const_cast<TakeTimeline*> (this)->def();
        return w != nullptr ? w->playheadSeconds : 0.0;
    }

    int trackRow (const juce::Uuid& id) const
    {
        const auto shown = shownTracks();
        for (size_t i = 0; i < shown.size(); ++i) if (shown[i]->id == id) return (int) i;
        return -1;
    }

    TakeGroup* groupAt (juce::Point<int> p, bool includeLive = false)
    {
        auto* w = def();
        if (w == nullptr || p.x < kNameW) return nullptr;
        const int top = rulerH + laneH;
        for (auto it = w->groups.rbegin(); it != w->groups.rend(); ++it)
        {
            const bool live = app.engine.isRecording() && it->id == app.engine.currentTakeId();
            if (live && ! includeLive) continue;             // no editing marks on a take that is still being recorded (but its bars can be entered)
            const int x0 = xOf (it->startSeconds);
            const int x1 = x0 + juce::jmax (4, (int) ((live ? app.engine.recordedSeconds() : it->lengthSeconds()) * pixelsPerSecond));
            if (p.x < x0 || p.x > x1) continue;
            if (p.y >= rulerH && p.y < top) return &*it;
            for (auto& f : it->files)
            {
                const int row = trackRow (f.trackId);
                if (row >= 0 && p.y >= top + row * rowH && p.y < top + (row + 1) * rowH) return &*it;
            }
        }
        return nullptr;
    }

    /** The waveform of the take being recorded, drawn from the overview the audio thread keeps (updates as you record). 3.59.0: with WaveColour on,
        coloured as it comes in (LiveWaveColours); the newest moment, not worked out yet, stays in the plain colour. */
    void drawLiveWave (juce::Graphics& g, juce::Rectangle<int> r, const juce::Uuid& trackId, const juce::Uuid& groupId = juce::Uuid::null())
    {
        const juce::int16* data = nullptr; int bins = 0, binSamples = 0, nc = 1;
        if (! app.engine.getLivePeaks (trackId, data, bins, binSamples, &nc, groupId) || bins <= 0 || nc <= 0 || app.engine.getSampleRate() <= 0) return;
        const double binSeconds = (double) binSamples / app.engine.getSampleRate();
        const float laneH = (float) r.getHeight() / (float) nc;
        juce::Graphics::ScopedSaveState clipState (g); g.reduceClipRegion (r);
        const juce::Colour plain (0xffffd6cc);
        setWaveColour (g, plain);
        const auto feed = app.waveColourOn (windowId) ? app.engine.getLiveFeed (trackId, groupId) : nullptr;
        std::vector<juce::Colour> cols; bool coloured = false;              // (worked out for the first lane, the same for the others)
        // only the columns inside the clip (3.27.1: the whole take was walked - 14,400 columns of a 20-minute take, per track, 30 times a second - though
        // only the part on the screen is drawn; the finished waveform's drawers start from the clip the same way)
        const auto clip = g.getClipBounds().getIntersection (r);
        if (clip.isEmpty()) return;
        const int xFirst = clip.getX() - r.getX(), xLast = clip.getRight() - r.getX();
        for (int c = 0; c < nc; ++c)                      // one lane per channel, like the finished waveform
        {
            const float mid = (float) r.getY() + laneH * ((float) c + 0.5f), half = laneH * 0.5f - 1.0f;
            std::vector<float> tops, bots;
            for (int x = xFirst; x < xLast; ++x)
            {
                const int b0 = (int) ((double) x / pixelsPerSecond / binSeconds);
                if (b0 >= bins) break;
                const int b1 = juce::jmin (bins, juce::jmax (b0 + 1, (int) ((double) (x + 1) / pixelsPerSecond / binSeconds)));
                int lo = 0, hi = 0;
                for (int b = b0; b < b1; ++b)
                {
                    lo = juce::jmin (lo, (int) data[((size_t) b * (size_t) nc + (size_t) c) * 2]);
                    hi = juce::jmax (hi, (int) data[((size_t) b * (size_t) nc + (size_t) c) * 2 + 1]);
                }
                tops.push_back (mid - waveshape::apply ((float) hi / 32767.0f, app.waveShape (AppContext::waveTake)) * half * app.waveZoom);      // (3.27.0: compressed too, while it records)
                bots.push_back (mid - waveshape::apply ((float) lo / 32767.0f, app.waveShape (AppContext::waveTake)) * half * app.waveZoom);
            }
            if (c == 0 && feed != nullptr)
                coloured = LiveWaveColours::colours (*feed, (double) xFirst / pixelsPerSecond, 1.0 / pixelsPerSecond, (int) tops.size(), cols, plain);
            fillEnvelope (g, (float) (r.getX() + xFirst), tops, bots, coloured && cols.size() == tops.size() ? &cols : nullptr, laneH);
        }
    }

    // ---- moving clips from one track to another (Ctrl + Shift + drag, and the track name's menu)
    juce::Rectangle<int> moveStrip (int row) const { return { 0, rulerH + laneH + row * rowH, getWidth(), rowH }; }
    /** What dropping now would do: "" and the line by the mouse, or why it cannot. */
    juce::String moveWhy (const std::vector<const TrackDef*>& shown)
    {
        if (moveRow == moveRow0 || ! juce::isPositiveAndBelow (moveRow, (int) shown.size())) return {};
        return app.project.canMoveTakeClips (windowId, moveFrom, shown[(size_t) moveRow]->id, moveTakes);
    }
    juce::String moveText (const std::vector<const TrackDef*>& shown, const juce::String& why) const
    {
        if (moveRow == moveRow0 || ! juce::isPositiveAndBelow (moveRow, (int) shown.size())) return "Drag up or down onto another track";
        if (why.isNotEmpty()) return why.upToFirstOccurrenceOf (" Nothing was moved.", false, false);
        const auto* from = app.project.findTrack (moveFrom);
        const int n = (int) moveTakes.size();
        return "Move " + juce::String (n) + (n == 1 ? " clip: " : " clips: ") + (from != nullptr ? from->name : juce::String()) + "  >  " + shown[(size_t) moveRow]->name;
    }
    juce::Rectangle<int> moveLabelRect (const juce::String& text) const
    {
        const int sx = viewport.getViewPositionX(), sy = viewport.getViewPositionY();
        const int w = juce::jmin (640, juce::GlyphArrangement::getStringWidthInt (juce::FontOptions (13.0f, juce::Font::bold), text) + 20), h = 24;
        const int x = juce::jlimit (sx + kNameW + 4, juce::jmax (sx + kNameW + 4, sx + viewport.getMaximumVisibleWidth() - w - 4), moveMouse.x + 16);
        const int y = juce::jlimit (sy + rulerH + laneH + 2, juce::jmax (sy + rulerH + laneH + 2, sy + viewport.getMaximumVisibleHeight() - h - 2), moveMouse.y - h - 8);
        return { x, y, w, h };
    }
    /** The mouse moved (or is held at the top or bottom of the rows: the window scrolls, and this comes again every 40 ms). */
    void dragMove (const juce::MouseEvent& e)
    {
        const auto shown = shownTracks();
        if (shown.empty()) return;
        const int sy = viewport.getViewPositionY(), visH = viewport.getMaximumVisibleHeight();
        const int rowsTop = sy + rulerH + laneH, rowsBottom = sy + visH;           // the rows that can be seen (the band at the top covers the ones under it)
        const auto oldArea = moveStrip (moveRow).getUnion (moveLabelArea);
        const int y = juce::jlimit (rowsTop, juce::jmax (rowsTop, rowsBottom - 1), e.y);
        const int row = juce::jlimit (0, (int) shown.size() - 1, (y - rulerH - laneH) / juce::jmax (1, rowH));
        const juce::Point<int> mouse (e.x, y);
        const bool wasMoved = moveMoved;
        if (! moveMoved && (std::abs (e.y - moveDownY) > 3 || row != moveRow0)) moveMoved = true;
        if (moveMoved && (! wasMoved || row != moveRow || mouse != moveMouse))       // (the auto-repeat calls this every 40 ms: only what changed is drawn again)
        {
            moveRow = row; moveMouse = mouse;
            moveLabelArea = moveLabelRect (moveText (shown, moveWhy (shown))).expanded (2);
            repaint (oldArea); repaint (moveStrip (moveRow).getUnion (moveLabelArea));
        }
        // held at the top or bottom of the rows: scroll that way, faster the further out (at most a row each time)
        int dy = 0;
        if (e.y < rowsTop + 10) dy = -juce::jlimit (4, juce::jmax (4, rowH), (rowsTop + 10 - e.y) / 2);
        else if (e.y > rowsBottom - 10) dy = juce::jlimit (4, juce::jmax (4, rowH), (e.y - (rowsBottom - 10)) / 2);
        if (dy != 0) viewport.setViewPosition (viewport.getViewPositionX(), juce::jlimit (0, juce::jmax (0, getHeight() - visH), sy + dy));
    }
    void paintMoveGhost (juce::Graphics& g)
    {
        auto* w = def();
        const auto shown = shownTracks();
        if (w == nullptr || ! juce::isPositiveAndBelow (moveRow, (int) shown.size())) return;
        const int top = rulerH + laneH, sx = viewport.getViewPositionX(), sy = viewport.getViewPositionY();
        const auto why = moveWhy (shown);
        const auto col = moveRow == moveRow0 ? theme::dimText : why.isEmpty() ? juce::Colour (0xff29b6ff) : juce::Colour (0xffff5a52);
        const int y = top + moveRow * rowH;
        {
            juce::Graphics::ScopedSaveState saved (g);
            g.reduceClipRegion (juce::Rectangle<int> (0, sy + top, getWidth(), juce::jmax (0, getHeight() - sy - top)));      // (not over the band at the top)
            for (auto& id : moveTakes)
                if (auto* grp = w->findGroup (id))
                {
                    const auto r = juce::Rectangle<int> (xOf (grp->startSeconds), y + 2, juce::jmax (4, (int) (grp->lengthSeconds() * pixelsPerSecond)), juce::jmax (4, rowH - 4));
                    g.setColour (col.withAlpha (0.28f)); theme::fillBox (g, r);
                    g.setColour (col); theme::drawBox (g, r, 2.0f);
                }
            g.setColour (col.withAlpha (0.18f)); theme::fillBox (g, juce::Rectangle<int> (sx, y, kNameW, rowH));
            g.setColour (col); theme::drawBox (g, juce::Rectangle<int> (sx, y, kNameW, rowH), 2.0f);
        }
        const auto text = moveText (shown, why);
        const auto lr = moveLabelRect (text);
        g.setColour (juce::Colour (0xee101418)); g.fillRoundedRectangle (lr.toFloat(), 4.0f);
        g.setColour (col); g.drawRoundedRectangle (lr.toFloat().reduced (0.5f), 4.0f, 1.0f);
        g.setColour (juce::Colours::white); g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (text, lr.reduced (10, 0), juce::Justification::centredLeft, true);
    }
    /** Every take of this window that has a clip on this track. */
    std::vector<juce::Uuid> takesWithClipOn (const juce::Uuid& trackId)
    {
        std::vector<juce::Uuid> v;
        if (auto* w = def())
            for (auto& grp : w->groups)
                for (auto& f : grp.files) if (f.trackId == trackId) { v.push_back (grp.id); break; }
        return v;
    }
    /** The clips 'takes' have on 'from' go onto 'to' (Project::moveTakeClips): what it did on the status line, or why not in a message. 'said' (optional)
        gets what was put on the status line. */
    bool moveClips (const juce::Uuid& from, const juce::Uuid& to, const std::vector<juce::Uuid>& takes, bool quiet = false, juce::String* said = nullptr)
    {
        if (app.engine.isRecording()) { showError ("Move clips", "Stop recording first."); return false; }
        if (app.isPlaying()) app.stopPlayback();
        juce::String why; int pieces = 0;
        const int n = app.project.moveTakeClips (windowId, from, to, takes, why, &pieces);
        if (n == 0) { if (! quiet) showError ("Move clips", why); return false; }
        if (! quiet)
        {
            const auto* t = app.project.findTrack (to);
            const auto text = "Moved " + juce::String (n) + (n == 1 ? " clip onto " : " clips onto ") + (t != nullptr ? t->name : juce::String ("the track"))
                              + (pieces > 0 ? " (and " + juce::String (pieces) + (pieces == 1 ? " piece" : " pieces") + " of the edits made from them)" : juce::String()) + ". Ctrl + Z puts them back.";
            app.setNotice (text);
            if (said != nullptr) *said = text;
        }
        updateSize(); repaint();
        return true;
    }

    // ---- 3.64.0: the track the clips came from - kept, removed from this take window, or deleted from the project - asked in the same box as the move
    int lastThen() const
    {
        auto* st = app.props.getUserSettings();
        return juce::jlimit (0, 2, st != nullptr ? st->getIntValue ("moveClipsThen", ThenTrackChoice::keep) : ThenTrackChoice::keep);
    }
    void rememberThen (int then) { if (auto* st = app.props.getUserSettings()) { st->setValue ("moveClipsThen", then); app.props.saveIfNeeded(); } }
    /** Does what was chosen for these tracks (the ones the clips came from) and says it in a few words, for the status line. A track that still has a clip in
        this window is left as it is (removing it from the window would take that clip away). Delete: only a track with no audio left anywhere in the
        project (Project::removeEmptyTracks); one that still has some - in another take window or an edit - is removed from this take window instead. */
    juce::String applyThen (const std::vector<juce::Uuid>& ids, int then, bool* deletedAny = nullptr)
    {
        auto* w = def();
        if (w == nullptr || then == ThenTrackChoice::keep || ids.empty()) return {};
        std::vector<juce::Uuid> toDelete;
        juce::StringArray removed, deleted, stillUsed;
        for (auto& id : ids)
        {
            const auto* t = app.project.findTrack (id);
            if (t == nullptr || t->isLtc || ! takesWithClipOn (id).empty()) continue;
            if (then == ThenTrackChoice::erase && ! app.project.trackHasAudio (id)) { toDelete.push_back (id); deleted.add (t->name); continue; }
            (then == ThenTrackChoice::erase ? stillUsed : removed).add (t->name);
            w->removeTrackClips (id);                                     // (it has no clips here any more: it only leaves this window's list)
        }
        if (! toDelete.empty()) app.project.removeEmptyTracks (toDelete);
        if (deletedAny != nullptr) *deletedAny = ! toDelete.empty();
        for (auto& id : ids) selectedTracks.erase (std::remove (selectedTracks.begin(), selectedTracks.end(), id), selectedTracks.end());
        app.project.changed(); updateSize(); repaint();
        auto list = [] (const juce::StringArray& a) { return a.size() == 1 ? "'" + a[0] + "'" : juce::String (a.size()) + " tracks"; };
        juce::StringArray out;
        if (! deleted.isEmpty())   out.add ("Deleted " + list (deleted) + " from the project (that cannot be undone, so Ctrl + Z leaves their clips where they went now).");
        if (! removed.isEmpty())   out.add ("Removed " + list (removed) + " from this take window.");
        if (! stillUsed.isEmpty()) out.add (list (stillUsed) + (stillUsed.size() == 1 ? " still has" : " still have") + " audio in another take window or an edit, so "
                                            + (stillUsed.size() == 1 ? "it was" : "they were") + " only removed from this take window.");
        return out.joinIntoString (" ");
    }
    /** "Move its clips onto ..." from a track name's menu: asked first, in one box, with what then happens to this track (the answer given last time
        is already chosen). */
    void askMoveClips (const juce::Uuid& from, const juce::Uuid& to)
    {
        const juce::String title ("Move clips");
        if (app.engine.isRecording()) { showError (title, "Stop recording first."); return; }
        const auto takes = takesWithClipOn (from);
        const auto* A = app.project.findTrack (from); const auto* B = app.project.findTrack (to);
        if (takes.empty() || A == nullptr || B == nullptr) return;
        if (const auto why = app.project.canMoveTakeClips (windowId, from, to, takes); why.isNotEmpty()) { showError (title, why); return; }
        const int n = (int) takes.size();
        const auto msg = "Move the " + juce::String (n) + (n == 1 ? " clip" : " clips") + " of '" + A->name + "' onto '" + B->name + "'? The takes stay where they are "
                         "in time, and the pieces of the edits made from them go along. Ctrl + Z puts the clips back - except after Delete: deleting a track "
                         "cannot be undone.\n\nThen the track '" + A->name + "', empty in this take window:";
        auto* aw = new juce::AlertWindow (title, msg, juce::MessageBoxIconType::QuestionIcon, place::anchor (this));
        auto* choice = new ThenTrackChoice (false, lastThen());
        aw->addCustomComponent (choice);
        aw->addButton ("Move", 1, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<TakeTimeline> safe (this);
        aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw, choice, from, to] (int res)
        {
            const int then = choice->chosen();
            delete aw; delete choice;                                     // (the box first: it lays out the choice while it lives)
            if (res != 1 || safe == nullptr) return;
            safe->rememberThen (then);
            juce::String said; bool deleted = false;
            if (! safe->moveClips (from, to, safe->takesWithClipOn (from), false, &said)) return;
            if (const auto more = safe->applyThen ({ from }, then, &deleted); more.isNotEmpty())
                safe->app.setNotice ((deleted ? said.replace (" Ctrl + Z puts them back.", "") : said) + " " + more);
        }));
    }
    /** The tracks of this window with clips whose name names another track ("VivienneSPOT1" -> "SPOT1", "Rorate Caeli SPOT4 19 18" -> "SPOT4"), each with that track. */
    std::vector<std::pair<juce::Uuid, juce::Uuid>> nameMatchPairs()
    {
        std::vector<std::pair<juce::Uuid, juce::Uuid>> v;
        for (auto* t : shownTracks())
            if (! t->isLtc && ! takesWithClipOn (t->id).empty())
                if (auto* m = app.project.trackNamedAtEndOf (t->id)) v.push_back ({ t->id, m->id });
        return v;
    }
    /** All of them at once (asked first, with the list - and, 3.64.0, with what then happens to the tracks the clips came from): what could not be moved
        is listed afterwards. */
    void moveAllByName()
    {
        const juce::String title ("Move clips by name");
        if (app.engine.isRecording()) { showError ("Move clips", "Stop recording first."); return; }
        const auto pairs = nameMatchPairs();
        if (pairs.empty()) return;
        auto nameOf = [this] (const juce::Uuid& id) { auto* t = app.project.findTrack (id); return t != nullptr ? t->name : juce::String ("?"); };
        // one line per track the clips go onto, in the project's order ("AB   <   Rorate Caeli AB 20 19 and 20 more": an import can make hundreds)
        std::map<juce::Uuid, juce::StringArray> from;
        for (auto& pr : pairs) from[pr.second].add (nameOf (pr.first));
        juce::StringArray lines;
        for (auto& t : app.project.tracks)
            if (auto it = from.find (t.id); it != from.end())
                lines.add (t.name + "   <   " + it->second[0] + (it->second.size() > 1 ? " and " + juce::String (it->second.size() - 1) + " more" : juce::String()));
        const auto list = lines.size() <= 30 ? lines.joinIntoString ("\n") : lines.joinIntoString ("\n", 0, 28) + "\n... and " + juce::String (lines.size() - 28) + " more";
        const bool several = pairs.size() > 1;
        auto* aw = new juce::AlertWindow (title, "Move the clips of " + juce::String ((int) pairs.size()) + (several ? " tracks" : " track") + " onto the tracks named in their names? "
                                          "The takes stay where they are in time (the pieces of edits made from them go along).\n\n" + list + "\n\nCtrl + Z puts the clips back - except after "
                                          "Delete: deleting tracks cannot be undone.\n\n"
                                          + (several ? "Then the tracks they came from, empty in this take window:" : "Then the track they came from, empty in this take window:"),
                                          juce::MessageBoxIconType::QuestionIcon, place::anchor (this));
        auto* choice = new ThenTrackChoice (several, lastThen());
        aw->addCustomComponent (choice);
        aw->addButton ("Move them", 1, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<TakeTimeline> safe (this);
        aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw, choice, pairs, nameOf, title] (int res)
        {
            const int then = choice->chosen();
            delete aw; delete choice;
            if (res != 1 || safe == nullptr) return;
            if (safe->app.engine.isRecording()) { showError ("Move clips", "Stop recording first."); return; }
            safe->rememberThen (then);
            int done = 0; juce::StringArray notMoved; std::vector<juce::Uuid> movedFrom;
            for (auto& pr : pairs)
            {
                const auto why = safe->app.project.canMoveTakeClips (safe->windowId, pr.first, pr.second, safe->takesWithClipOn (pr.first));
                if (why.isNotEmpty()) { notMoved.add (nameOf (pr.first) + ": " + why.upToFirstOccurrenceOf (" Nothing was moved.", false, false)); continue; }
                if (! safe->moveClips (pr.first, pr.second, safe->takesWithClipOn (pr.first), true)) continue;
                ++done; movedFrom.push_back (pr.first);
            }
            bool deleted = false;
            const auto more = safe->applyThen (movedFrom, then, &deleted);
            const auto said = "Moved the clips of " + juce::String (done) + (done == 1 ? " track" : " tracks") + " onto the tracks named in their names."
                              + (deleted ? juce::String() : juce::String (" Ctrl + Z puts them back."));
            safe->app.setNotice (more.isEmpty() ? said : said + " " + more);
            if (! notMoved.isEmpty())
                showError (title, "Moved " + juce::String (done) + " of " + juce::String ((int) pairs.size()) + ". Not moved:\n\n" + notMoved.joinIntoString ("\n")
                                   + (more.isNotEmpty() ? "\n\n" + more : juce::String()));
        }));
    }
    /** Asks, then deletes these tracks from the whole project - only ones with no audio on them anywhere (Project::removeEmptyTracks), so nothing is
        lost. 'lead' starts the question; 'noText' is the button that leaves them. */
    void askToDeleteTracks (const std::vector<juce::Uuid>& ids, const juce::String& title, const juce::String& lead, const juce::String& noText = "Cancel")
    {
        juce::StringArray names;
        for (auto& id : ids) if (auto* t = app.project.findTrack (id)) names.add (t->name);
        if (names.isEmpty()) return;
        const int n = names.size();
        const auto list = n <= 16 ? names.joinIntoString (", ") : names.joinIntoString (", ", 0, 14) + " and " + juce::String (n - 14) + " more";
        juce::Component::SafePointer<TakeTimeline> safe (this);
        confirmAsync (title, lead + (n == 1 ? "Delete the track '" + names[0] + "' from the project?" : "Delete these " + juce::String (n) + " tracks from the project?\n\n" + list)
                      + "\n\nThere is no audio on " + (n == 1 ? "it" : "them") + " in any take window or edit, so nothing is lost, and the audio files on the disk "
                      "are not touched. Deleting tracks cannot be undone with Ctrl + Z.",
                      n == 1 ? juce::String ("Delete the track") : "Delete " + juce::String (n) + " tracks",
                      [safe, ids]
                      {
                          if (safe == nullptr) return;
                          if (safe->app.engine.isRecording()) { showError ("Delete tracks", "Stop recording first."); return; }
                          const int gone = safe->app.project.removeEmptyTracks (ids);
                          if (safe == nullptr) return;
                          for (auto& id : ids) safe->selectedTracks.erase (std::remove (safe->selectedTracks.begin(), safe->selectedTracks.end(), id), safe->selectedTracks.end());
                          safe->app.setNotice ("Deleted " + juce::String (gone) + (gone == 1 ? " track" : " tracks") + " from the project.");
                          safe->updateSize(); safe->repaint();
                      }, noText);
    }
    /** Can this track be deleted from the project from here: not the LTC track, and no audio on it anywhere? */
    bool deletable (const juce::Uuid& trackId)
    {
        const auto* t = app.project.findTrack (trackId);
        return t != nullptr && ! t->isLtc && ! app.project.trackHasAudio (trackId);
    }

    /** 3.23.0: the two selected mono tracks become one stereo track (asked first: which is left, the name). One new stereo file per take, in every take window,
        and the pieces of the edits made from them follow; the two mono tracks leave the project (their files stay on the disk). See stereojoin (StereoJoin.h). */
    void askStereoFromSelected()
    {
        const juce::String title ("Make a stereo track");
        if (selectedTracks.size() != 2) return;
        if (app.engine.isRecording()) { showError (title, "Stop recording first."); return; }
        // the upper track (in the project's order) is offered as the left one
        juce::Uuid idA = selectedTracks[0], idB = selectedTracks[1];
        {
            int ia = -1, ib = -1;
            for (int i = 0; i < (int) app.project.tracks.size(); ++i) { if (app.project.tracks[(size_t) i].id == idA) ia = i; if (app.project.tracks[(size_t) i].id == idB) ib = i; }
            if (ia < 0 || ib < 0) return;
            if (ib < ia) std::swap (idA, idB);
        }
        const auto* A = app.project.findTrack (idA); const auto* B = app.project.findTrack (idB);
        if (A == nullptr || B == nullptr) return;
        // how much it touches, for the question
        int takes = 0, windows = 0, pieces = 0, edits = 0; bool frozen = false;
        for (auto& w : app.project.takeWindows)
        {
            int n = 0;
            for (auto& g : w->groups) for (auto& f : g.files) if (f.trackId == idA || f.trackId == idB) { ++n; break; }
            takes += n; if (n > 0) ++windows;
        }
        for (auto& e : app.project.edits)
        {
            int n = 0;
            for (auto* list : { &e->regions, &e->overdubs })
                for (auto& r : *list) for (auto& f : r.files) if (f.trackId == idA || f.trackId == idB) { ++n; break; }
            pieces += n; if (n > 0) ++edits;
            for (auto& v : e->versions)                      // (3.46.1: the frozen versions are converted with it)
                if (v.edit != nullptr)
                    for (auto* list : { &v.edit->regions, &v.edit->overdubs })
                        for (auto& r : *list) for (auto& f : r.files) if (f.trackId == idA || f.trackId == idB) { frozen = true; break; }
        }
        auto plural = [] (int n, const char* one, const char* many) { return juce::String (n) + " " + (n == 1 ? one : many); };
        juce::String msg;
        msg << "Make one stereo track from " << A->name << " and " << B->name << ". Choose which is the left channel (the other is the right) and a name.\n\n"
            << "A new stereo file is written for each of the " << plural (takes, "take", "takes") << " that use them (in " << plural (windows, "take window", "take windows") << ")"
            << (pieces > 0 ? ", and the " + plural (pieces, "piece", "pieces") + " in " + plural (edits, "edit", "edits") + " made from them play it" : juce::String())
            << ". The two mono tracks are then removed from the project; their files stay on the disk, untouched.\n\n"
            << (frozen ? "The frozen versions of an edit (Edit 1, Edit 2 ...) that use these tracks are changed in the same way: their pieces, their automation and the mixer settings kept with them.\n\n" : "")
            << "The new track's mixer strips start with the left track's fader, output and sends (plug-ins are not carried over). "
            << "This cannot be undone with Ctrl + Z.";
        auto* aw = new juce::AlertWindow (title, msg, juce::MessageBoxIconType::QuestionIcon, place::anchor (this));
        aw->addComboBox ("left", { A->name, B->name }, "Left channel");
        aw->addTextEditor ("name", stereojoin::suggestName (A->name, B->name), "Name of the stereo track");
        aw->addButton ("Make the stereo track", 1, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<TakeTimeline> safe (this);
        aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw, idA, idB] (int res)
        {
            const int leftIndex = aw->getComboBoxComponent ("left") != nullptr ? aw->getComboBoxComponent ("left")->getSelectedItemIndex() : 0;
            const auto name = aw->getTextEditorContents ("name").trim();
            delete aw;
            if (res != 1 || safe == nullptr) return;
            safe->makeStereo (leftIndex == 1 ? idB : idA, leftIndex == 1 ? idA : idB, name);
        }));
    }
    void makeStereo (const juce::Uuid& leftId, const juce::Uuid& rightId, const juce::String& name)
    {
        const juce::String title ("Make a stereo track");
        if (app.engine.isRecording()) { showError (title, "Stop recording first."); return; }
        auto plan = std::make_shared<stereojoin::Plan>();
        if (const auto why = stereojoin::plan (app.project, leftId, rightId, name, *plan); why.isNotEmpty()) { showError (title, why + "\n\nNothing was changed."); return; }
        if (app.isPlaying()) app.stopPlayback();
        auto& a = app;
        juce::Component::SafePointer<TakeTimeline> safe (this);
        AudioJob::Work work = [plan] (AudioJob& j) -> juce::String
        {
            juce::AudioFormatManager fm; registerAudioFormats (fm);
            return stereojoin::writeFiles (fm, *plan, &j);
        };
        auto onSuccess = [&a, plan, safe, title]
        {
            auto dropFiles = [plan] { for (auto& j : plan->jobs) j.dest.deleteFile(); };
            if (a.engine.isRecording()) { dropFiles(); showError (title, "A recording started meanwhile, so nothing was changed. Try again once it has stopped."); return; }
            if (a.isPlaying()) a.stopPlayback();
            juce::String why;
            if (! stereojoin::apply (a.project, *plan, why)) { dropFiles(); showError (title, why + "\n\nNothing was changed. Please try again."); return; }
            a.engine.rebuildPlan();
            a.project.changed();
            int livePieces = 0, frozenPieces = 0;            // (3.46.1: the plan lists the frozen versions' pieces too)
            for (auto& u : plan->pieces) ++(u.version == 0 ? livePieces : frozenPieces);
            a.setNotice ("Made the stereo track '" + plan->name + "': " + juce::String ((int) plan->takes.size()) + (plan->takes.size() == 1 ? " take" : " takes")
                         + (livePieces == 0 ? juce::String() : " and " + juce::String (livePieces) + (livePieces == 1 ? " piece of an edit" : " pieces of edits"))
                         + (frozenPieces > 0 ? " (and the frozen versions of the edits)" : "")
                         + ". The mono files are still on the disk.");
            if (safe != nullptr) { safe->selectedTracks.clear(); safe->updateSize(); safe->repaint(); }
        };
        fixtools::runSimpleJob ("Writing " + juce::String ((int) plan->jobs.size()) + (plan->jobs.size() == 1 ? " stereo file..." : " stereo files..."), work, onSuccess, title, this);
    }

    /** Right-click on a track name: remove the track from this take window only. */
    void showTrackMenu (const juce::Uuid& trackId, const juce::String& trackName)
    {
        juce::PopupMenu m;
        const auto where = juce::Rectangle<int> (juce::Desktop::getMousePosition(), juce::Desktop::getMousePosition()).expanded (4);
        m.addItem ("Colour...", [this, trackId, where] { showColourPickerAt (app, trackId, where); });
        m.addSeparator();
        if (const auto withClips = takesWithClipOn (trackId); ! withClips.empty() && ! app.engine.isRecording())       // its clips onto another track
        {
            juce::Component::SafePointer<TakeTimeline> safe (this);
            const int n = (int) withClips.size();
            const juce::String clips = juce::String (n) + (n == 1 ? " clip" : " clips");
            if (const auto* match = app.project.trackNamedAtEndOf (trackId))
            {
                const auto mid = match->id;
                m.addItem ("Move its " + clips + " onto " + match->name + "...", [safe, trackId, mid] { if (safe != nullptr) safe->askMoveClips (trackId, mid); });
            }
            juce::PopupMenu to;
            for (auto* t : shownTracks())
                if (t->id != trackId && ! t->isLtc) { const auto tid = t->id; to.addItem (t->name + "...", [safe, trackId, tid] { if (safe != nullptr) safe->askMoveClips (trackId, tid); }); }
            m.addSubMenu ("Move its " + clips + " onto another track", to);
            if (const auto pairs = nameMatchPairs(); pairs.size() > 1)
                m.addItem ("Move the clips of all " + juce::String ((int) pairs.size()) + " tracks named like this onto the tracks named in their names...", [safe] { if (safe != nullptr) safe->moveAllByName(); });
            if (fixtools::canMoveTakesOntoWindow (app, windowId))           // 3.57.0: every track at once, onto the tracks the same mics went on in another take window
                m.addItem ("Move this window's takes onto the tracks of another take window...",
                           [safe] { if (safe != nullptr) fixtools::moveTakesOntoWindow (safe->app, safe->windowId, safe.getComponent()); });
            m.addSeparator();
        }
        if (trackSelected (trackId) && selectedTracks.size() == 2)          // 3.23.0: two mono tracks that are really a stereo pair
        {
            const auto* a = app.project.findTrack (selectedTracks[0]); const auto* b = app.project.findTrack (selectedTracks[1]);
            const bool mono = a != nullptr && b != nullptr && a->format == TrackFormat::Mono && b->format == TrackFormat::Mono && ! a->isLtc && ! b->isLtc;
            m.addItem (mono ? juce::String ("Make a stereo track from these two tracks...") : juce::String ("Make a stereo track from these two tracks (both must be mono)"),
                       mono && ! app.engine.isRecording(), false, [safe = juce::Component::SafePointer<TakeTimeline> (this)] { if (safe != nullptr) safe->askStereoFromSelected(); });
            m.addSeparator();
        }
        if (trackSelected (trackId) && selectedTracks.size() > 1)
        {
            const auto ids = selectedTracks;
            const int n = (int) ids.size();
            m.addItem ("Remove the " + juce::String (n) + " selected tracks from this take window...", [this, ids, n]
            {
                if (app.engine.isRecording()) { showError ("Recording", "Stop recording first."); return; }
                juce::StringArray names;
                for (auto& id : ids) if (auto* t = app.project.findTrack (id)) names.add (t->name);
                confirmAsync ("Remove tracks from this take window",
                              "Remove these " + juce::String (n) + " tracks from this take window?\n\n" + names.joinIntoString (", ") + "\n\nTheir clips disappear from this window only. "
                              "Other take windows, the mixers, the edits and the audio files on the disk are not touched. Recording a track again into this window brings it back.",
                              "Remove " + juce::String (n) + " tracks", [this, ids]
                              {
                                  if (auto* w = def())
                                  {
                                      for (auto& id : ids) w->removeTrackClips (id);
                                      selectedTracks.clear(); app.project.changed(); updateSize(); repaint();
                                  }
                              });
            });
            if (! app.engine.isRecording() && std::all_of (ids.begin(), ids.end(), [this] (const juce::Uuid& id) { return deletable (id); }))      // (empty everywhere)
                m.addItem ("Delete the " + juce::String (n) + " selected tracks from the project...",
                           [safe = juce::Component::SafePointer<TakeTimeline> (this), ids] { if (safe != nullptr) safe->askToDeleteTracks (ids, "Delete tracks", {}); });
            m.addItem ("Select none", [this] { selectedTracks.clear(); repaint(); });
            m.addSeparator();
        }
        m.addItem ("Remove track '" + trackName + "' from this take window...", [this, trackId, trackName]
        {
            if (app.engine.isRecording()) { showError ("Recording", "Stop recording first."); return; }
            confirmAsync ("Remove track from this take window",
                          "Remove '" + trackName + "' from this take window?\n\nIts clips disappear from this window only. Other take windows, the mixers, "
                          "the edits and the audio files on the disk are not touched. Recording the track again into this window brings it back.",
                          "Remove", [this, trackId]
                          {
                              if (auto* w = def())
                              {
                                  w->removeTrackClips (trackId);
                                  selectedTracks.erase (std::remove (selectedTracks.begin(), selectedTracks.end(), trackId), selectedTracks.end());
                                  app.project.changed(); updateSize(); repaint();
                              }
                          });
        });
        if (! app.engine.isRecording() && deletable (trackId))          // nothing on it anywhere (an import's wrongly named track, once its clips are moved)
            m.addItem ("Delete track '" + trackName + "' from the project...",
                       [safe = juce::Component::SafePointer<TakeTimeline> (this), trackId] { if (safe != nullptr) safe->askToDeleteTracks ({ trackId }, "Delete track", {}); });
        m.showMenuAsync (juce::PopupMenu::Options());
    }

    /** D: the selected takes are marked as duds (nothing good in them), or the mark is taken off again when they all already are. */
    void toggleDud()
    {
        auto* w = def();
        if (w == nullptr) return;
        auto ids = selectedTakes;
        if (ids.empty() && app.engine.isRecording() && w->findGroup (app.engine.currentTakeId()) != nullptr) ids.push_back (app.engine.currentTakeId());     // while recording: the take being recorded
        if (ids.empty()) return;
        bool allDud = true;
        for (auto& id : ids) if (auto* g = w->findGroup (id)) if (! g->dud) allDud = false;
        for (auto& id : ids) if (auto* g = w->findGroup (id)) g->dud = ! allDud;
        app.project.changed(); repaint();
    }

    /** B (3.8.0 Ctrl+B, B since 3.17.1): the bars and notes box of the take clicked last - also the one being recorded. False (and nothing happens) when no take of
        this window has been clicked, or it has gone. The box opens at the take's start (or at the left of the view when that is scrolled away). */
    bool openBarsForClicked()
    {
        auto* w = def();
        if (w == nullptr || lastClickedTake.isNull()) return false;
        auto* g = w->findGroup (lastClickedTake);
        if (g == nullptr) return false;
        const int x = juce::jmax (xOf (g->startSeconds), viewport.getViewPositionX() + kNameW) + 8;
        showBars (g->id, { x, viewport.getViewPositionY() + rulerH + 4 });
        return true;
    }

    /** 3.21.0: the take N and V are about - the one being recorded in this window, else the one recorded last (the highest number). */
    TakeGroup* currentOrLastTake()
    {
        auto* w = def();
        if (w == nullptr) return nullptr;
        if (app.engine.isRecording()) if (auto* live = w->findGroup (app.engine.currentTakeId())) return live;
        TakeGroup* last = nullptr;
        for (auto& g : w->groups) if (last == nullptr || g.number > last->number) last = &g;
        return last;
    }

    /** 3.21.0, N: the OUT Bar of the take being recorded (or of the take recorded last): one box, filled in and selected - a take stopped early gets its
        real last bar with N, the number, Enter. A take with no bars yet gets the whole IN / OUT box (an end bar means nothing without a start). */
    bool openOutBar()
    {
        auto* g = currentOrLastTake();
        if (g == nullptr) return false;
        const int x = juce::jmax (xOf (g->startSeconds), viewport.getViewPositionX() + kNameW) + 8;
        showBars (g->id, { x, viewport.getViewPositionY() + rulerH + 4 }, g->barIn > 0);
        return true;
    }

    /** 3.21.0, V while recording: the take being recorded gets the IN and OUT Bar of the take before it in this window, at once - no box and no notice (its
        waveform box shows the bars). Only when there is nothing to do is there a word in the status line. */
    void copyPreviousBars()
    {
        auto* w = def();
        if (w == nullptr) return;
        auto* live = app.engine.isRecording() ? w->findGroup (app.engine.currentTakeId()) : nullptr;
        if (live == nullptr) { app.setNotice ("V (while recording): the take being recorded gets the bars of the take before it."); return; }
        const TakeGroup* prev = nullptr;
        for (auto& g : w->groups) if (g.id != live->id && g.number < live->number && (prev == nullptr || g.number > prev->number)) prev = &g;
        if (prev == nullptr || prev->barIn <= 0)
        {
            app.setNotice (prev == nullptr ? juce::String ("V: there is no take before this one to copy bars from.") : "V: take " + pad3 (prev->number) + " has no bars to copy.");
            return;
        }
        applyBars (live->id, prev->barIn, prev->barOut > 0 ? prev->barOut : prev->barIn);
    }

    /** Right-click on a take (also one that is still being recorded): a small box with IN Bar and OUT Bar. It does not block anything, so Record / Stop still work;
        the cursor is already in the IN box. Enter in IN goes to OUT, Enter in OUT saves, Esc closes. "More..." leads to the rename / remove menu.
        outOnly (3.21.0, N): only the OUT Bar. */
    void showBars (const juce::Uuid& gid, juce::Point<int> where, bool outOnly = false)
    {
        auto* w = def();
        if (w == nullptr) return;
        auto* g = w->findGroup (gid);
        auto* host = viewport.getParentComponent();
        if (g == nullptr || host == nullptr) return;
        keepAndCloseBarsPopup();                                       // (another take's box was open: what was typed there is kept)
        barsGroup = gid;
        juce::Component::SafePointer<TakeTimeline> safe (this);
        barsPopup.reset (new BarsPopup (outOnly ? "Take " + pad3 (g->number) + " - the bar it ends in" : "Take " + pad3 (g->number) + " - bars it starts and ends in, and notes", g->barIn, g->barOut, g->notes,
            [safe, gid] (int bin, int bout, const juce::String& notes)
            {
                if (safe == nullptr) return;
                if (bin <= 0) bin = bout = 0; else if (bout <= 0) bout = bin;
                if (bout < bin) { showError ("Bars", "The OUT Bar must not be before the IN Bar."); return; }
                safe->applyBars (gid, bin, bout);
                safe->applyNotes (gid, notes);
                safe->closeBarsPopup();
            },
            [safe, gid] { if (safe == nullptr) return; safe->closeBarsPopup(); safe->showSettings (gid, true); },
            [safe] { if (safe != nullptr) safe->closeBarsPopup(); },
            outOnly));
        host->addAndMakeVisible (barsPopup.get());
        auto pt = host->getLocalPoint (this, where);
        barsPopup->setTopLeftPosition (juce::jlimit (0, juce::jmax (0, host->getWidth() - barsPopup->getWidth()), pt.x),
                                       juce::jlimit (0, juce::jmax (0, host->getHeight() - barsPopup->getHeight()), pt.y));
        barsPopup->toFront (true);
        barsPopup->focusFirst();
    }
    /** The box closes because of a click elsewhere or another take's box: the notes typed are kept, and the bars when they make sense
        (a take's notes are often typed while it is recorded; losing them to a stray click was too easy). Esc still closes it without saving. */
    void keepAndCloseBarsPopup()
    {
        if (barsPopup == nullptr) return;
        int bin = 0, bout = 0; juce::String notes;
        if (barsPopup->typed (bin, bout, notes))
        {
            if (bin <= 0) bin = bout = 0; else if (bout <= 0) bout = bin;
            if (bout >= bin) applyBars (barsGroup, bin, bout);
            applyNotes (barsGroup, notes);
        }
        closeBarsPopup();
    }
    void closeBarsPopup()
    {
        if (barsPopup == nullptr) return;
        auto* raw = barsPopup.release();
        raw->setVisible (false);
        juce::MessageManager::callAsync ([raw] { delete raw; });     // not while one of its own callbacks is still running
        grabKeyboardFocus();
    }
    void applyBars (const juce::Uuid& gid, int bin, int bout)
    {
        auto* w2 = def(); if (w2 == nullptr) return;
        auto* g2 = w2->findGroup (gid); if (g2 == nullptr) return;
        g2->barIn = bin; g2->barOut = bout;
        for (auto& e : app.project.edits)
        {
            for (auto& reg : e->regions)  if (reg.takeId == gid) { reg.barIn = bin; reg.barOut = bout; }
            for (auto& reg : e->overdubs) if (reg.takeId == gid) { reg.barIn = bin; reg.barOut = bout; }
        }
        app.project.changed(); repaint();
    }
    /** The take's notes (empty clears them). */
    void applyNotes (const juce::Uuid& gid, const juce::String& notes)
    {
        auto* w2 = def(); if (w2 == nullptr) return;
        auto* g2 = w2->findGroup (gid); if (g2 == nullptr || g2->notes == notes) return;
        g2->notes = notes;
        app.project.changed(); repaint();
    }
    std::unique_ptr<BarsPopup> barsPopup;
    juce::Uuid barsGroup;                                              // the take the box is about

    /** 3: the whole take is the room tone, 4: marks 1 - 2 of it are, 5: it is not. Only one take of a window can be the room tone. */
    void markRoomTone (const juce::Uuid& gid, int how)
    {
        auto* w = def(); if (w == nullptr) return;
        auto* g = w->findGroup (gid); if (g == nullptr) return;
        if (how == 5) { g->roomTone = false; g->roomToneIn = g->roomToneOut = -1.0; }
        else
        {
            for (auto& o : w->groups) { o.roomTone = false; o.roomToneIn = o.roomToneOut = -1.0; }
            g->roomTone = true;
            if (how == 4 && w->editTake == gid && w->editIn >= 0.0 && w->editOut > w->editIn) { g->roomToneIn = w->editIn; g->roomToneOut = w->editOut; }
            else { g->roomToneIn = g->roomToneOut = -1.0; }
        }
        app.project.changed(); repaint();
    }

    /** The take being recorded into right now: its files are open, so it is neither renamed nor removed until Stop (3.27.1). */
    bool isLiveTake (const juce::Uuid& gid) const { return app.engine.isRecording() && gid == app.engine.currentTakeId(); }

    void showSettings (const juce::Uuid& gid, bool asMenu)
    {
        juce::PopupMenu m;
        const bool live = isLiveTake (gid);
        m.addItem (1, live ? "Take settings (rename)... (stop recording first)" : "Take settings (rename)...", ! live);
        m.addItem (2, live ? "Remove take from this window (stop recording first)" : "Remove take from this window (the files stay on disk, and any edit using it keeps working)", ! live);
        auto safe = juce::Component::SafePointer<TakeTimeline> (this);
        auto choose = [safe, gid] (int r) { if (safe != nullptr && r != 0) safe->handleMenu (r, gid); };
        if (asMenu) m.showMenuAsync (juce::PopupMenu::Options(), choose);
        else choose (1);
    }

    void handleMenu (int result, const juce::Uuid& gid)
    {
        auto* w = def();
        if (w == nullptr) return;
        auto* g = w->findGroup (gid);
        if (g == nullptr) return;
        if (isLiveTake (gid)) { showError ("Take settings", "Stop recording first."); return; }     // (3.27.1: removing it left the recording with no take to belong to)
        if (result == 2)
        {
            if (w->cursorTake == gid) w->cursorTake = juce::Uuid::null();
            w->groups.erase (std::remove_if (w->groups.begin(), w->groups.end(), [&] (const TakeGroup& x) { return x.id == gid; }), w->groups.end());
            app.project.changed(); updateSize(); repaint();
            return;
        }
        auto* aw = new juce::AlertWindow ("Take settings", "Take " + pad3 (g->number) + " - leave the name empty to use the piece title \"" + w->name + "\".\n"
                                          "Every file of this take is renamed to match.", juce::MessageBoxIconType::NoIcon, place::anchor());
        aw->addTextEditor ("label", g->label, "Take name");
        aw->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton ("Close", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        auto safe = juce::Component::SafePointer<TakeTimeline> (this);
        aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw, gid] (int r)
        {
            if (r == 1 && safe != nullptr)
                if (auto* w2 = safe->def())
                {
                    if (! safe->app.project.renameTake (*w2, gid, aw->getTextEditorContents ("label")))      // (3.27.1: the edits' pieces follow the renamed files)
                        showError ("Rename", "Some files could not be renamed (a file with that name may already exist).");
                    if (auto* g2 = w2->findGroup (gid))
                        for (auto& e : safe->app.project.edits)
                            for (auto* list : { &e->regions, &e->overdubs })                       // (the overdub pieces too: 3.1.4)
                                for (auto& reg : *list)
                                    if (reg.takeId == gid) reg.takeName = w2->displayName (*g2);
                    safe->app.project.changed();
                }
            delete aw;
        }));
    }

    WaveThumb* thumbnailFor (const juce::File& f)
    {
        syncRedraw();
        const auto key = f.getFullPathName();
        auto it = thumbs.find (key);
        if (it == thumbs.end())
        {
            auto t = std::make_unique<WaveThumb> (formatManager, thumbPool);
            t->addChangeListener (this);
            ++thumbsMade;
            // 4.2.8: fetched by the window's background readers - the saved outline from the Waveforms folder, or (none there) the audio itself.
            // Until 4.2.7 both were opened here, in the middle of drawing: 6 - 8 ms a file, 0.4 s when 50 takes' files were first shown.
            wavestore::loadThumbnailInBackground (*t, wavesFolder(), f, [this, key] (bool saved) { if (saved) saver.markDone (key); else saver.markPending (key); });
            it = thumbs.emplace (key, std::move (t)).first;
        }
        return it->second.get();
    }
    juce::File wavesFolder() const { return app.project.projectFolder().getChildFile ("Waveforms"); }
    wavestore::ThumbSaver saver;
    int redrawSeen = 0;
    /** 'Re-draw waveform' was used somewhere: forget the thumbnails and audio held for those files, so they are read again. */
    void syncRedraw()
    {
        if (app.redrawStamp == redrawSeen) return;
        for (auto& e : app.redrawLog) if (e.first > redrawSeen) { thumbs.erase (e.second); saver.forget (e.second); directWave.forget (e.second); }
        redrawSeen = app.redrawStamp;
    }

    void changeListenerCallback (juce::ChangeBroadcaster* source) override
    {
        if (source != &app.project) { thumbsChanged = true; return; }      // a waveform was read a bit further: shown at the next tick (see timerCallback)
        BusyLabel busyLabel ("updating a take window after a change");
        const auto t0 = paintprof::enabled() ? juce::Time::getMillisecondCounterHiRes() : 0.0;
        paintprof::Scope prof ("take timeline change", "save thumbnails");
        saver.saveFinished (thumbs, wavesFolder());
        pruneLeft = thumbs.size();                                         // look again, a few at a time, for waveforms whose audio file has gone
        if (barsH != wantBarsH()) refreshBand (false);                     // (4.2.11: the bars lane is as high as its marks need - an undo may have changed that)
        prof.next ("update size"); updateSize();
        repaint();
        prof.finish();
        if (paintprof::enabled()) paintprof::paintDone ("take timeline change", juce::Time::getMillisecondCounterHiRes() - t0);
    }
    // Waveforms being read report every little step; before, each step redrew the whole window AND asked the disk about every audio file the
    // window had shown (thousands of questions, many times a second, after a big import). Now the window is redrawn at most about 6 times a second
    // while they come in, and the check for files that have gone is spread out, 16 files per tick, and only after the project has changed.
    bool thumbsChanged = false; juce::uint32 lastThumbRefresh = 0;
    size_t pruneLeft = 0; juce::String pruneAfter;
    void refreshThumbsAndPrune()
    { BusyLabel busyLabelHere ("a take window looking after its waveforms");
        if (thumbsChanged && juce::Time::getMillisecondCounter() - lastThumbRefresh >= (ProcessWindows::get().inUse() ? 1000u : 150u))      // (3.52.0: as in the Edit window)
        {
            thumbsChanged = false; lastThumbRefresh = juce::Time::getMillisecondCounter();
            saver.saveFinished (thumbs, wavesFolder()); repaint();
        }
        for (int n = 0; n < 16 && pruneLeft > 0; ++n, --pruneLeft)
        {
            auto it = pruneAfter.isEmpty() ? thumbs.begin() : thumbs.upper_bound (pruneAfter);
            if (it == thumbs.end()) it = thumbs.begin();
            if (it == thumbs.end()) { pruneLeft = 0; break; }
            pruneAfter = it->first;
            if (! juce::File (it->first).existsAsFile()) { thumbs.erase (it); repaint(); }
        }
    }

    static constexpr int kMaxMeterCh = 8;
    struct TrackMeter { std::array<float, kMaxMeterCh> level {}, hold {}; std::array<juce::uint32, kMaxMeterCh> holdAt {}; };
    std::map<juce::String, TrackMeter> trackMeters;
    TrackMeter& meterOf (const juce::Uuid& id) { return trackMeters[id.toString()]; }
    /** Reads the live input peaks (shared, about 30 times a second) for every track shown and lets the bars fall back smoothly. */
    void updateMeters()
    {
        const auto now = juce::Time::getMillisecondCounter();
        bool moved = false;                                      // (3.27.1: the column is repainted only when a bar or its hold mark moved - it used to be repainted 30 times a second with every input silent)
        const auto shown = shownTracks();
        for (auto* t : shown)
        {
            auto& m = meterOf (t->id);
            float playL = 0.0f, playR = 0.0f;                    // while a take plays back the bars show what the mixer strip measures (it always keeps measuring, so it is read every time)
            if (auto* st = stripOf (t->id)) { playL = st->livePkL.take(); playR = st->livePkR.take(); }
            const bool playing = app.isPlaying() && ! app.engine.isRecording();
            for (int c = 0; c < juce::jmin (kMaxMeterCh, t->channelCount()); ++c)
            {
                float pk = 0.0f;
                const int in = t->inputOf (c);
                if (playing) pk = t->channelCount() > 1 ? (c == 0 ? playL : playR) : juce::jmax (playL, playR);
                else if (juce::isPositiveAndBelow (in, (int) app.inPeaks.size())) pk = app.inPeaks[(size_t) in];
                auto& lv = m.level[(size_t) c]; auto& hv = m.hold[(size_t) c]; auto& ha = m.holdAt[(size_t) c];
                if (trackhead::stepMeter (lv, hv, ha, pk, now)) moved = true;      // (the fall ends, so a silent input stops asking for repaints)
            }
        }
        if (moved || app.engine.isRecording()) repaint (viewport.getViewPositionX(), rulerH + laneH, kNameW, juce::jmax (1, (int) shown.size()) * rowH);
    }

    /** 4.2.8: marks 1 / 2 were set, moved or taken away with the keys: only where they were and where they are now is drawn again - the two
        flags with their lines, and the part of the shading between them that changed. (Until 4.2.7 a mark was a "project changed": every open
        window drew itself again in full before the mark showed - a quarter of a second on a big project, with the take still playing.) */
    void marksChanged (const juce::Uuid& oldTake, double oldIn, double oldOut)
    {
        auto* w = def();
        if (w == nullptr) { repaint(); return; }
        const int h = getHeight();
        auto xAt = [&] (const juce::Uuid& take, double sec, int& x) { auto* g = w->findGroup (take); if (g == nullptr || sec < 0.0) return false; x = xOf (g->startSeconds + sec); return true; };
        auto strip = [&] (int a, int b) { if (b > a) repaint (a, 0, b - a, h); };
        auto flag = [&] (const juce::Uuid& take, double sec) { int x = 0; if (xAt (take, sec, x)) strip (x - 54, x + 54); };       // (the flag is 48 wide, to one side of its line)
        flag (oldTake, oldIn); flag (oldTake, oldOut); flag (w->editTake, w->editIn); flag (w->editTake, w->editOut);
        int oa = 0, ob = 0, na = 0, nb = 0;
        const bool oldShade = oldIn >= 0.0 && oldOut > oldIn && xAt (oldTake, oldIn, oa) && xAt (oldTake, oldOut, ob);
        const bool newShade = w->editIn >= 0.0 && w->editOut > w->editIn && xAt (w->editTake, w->editIn, na) && xAt (w->editTake, w->editOut, nb);
        if (oldShade && newShade && oldTake == w->editTake)
        {
            strip (juce::jmin (oa, na) - 1, juce::jmax (oa, na) + 1);
            strip (juce::jmin (ob, nb) - 1, juce::jmax (ob, nb) + 1);
        }
        else
        {
            if (oldShade) strip (oa - 1, ob + 1);
            if (newShade) strip (na - 1, nb + 1);
        }
    }

    int shownSearchGen = 0, searchTicks = 0;      // (4.2.7)
    void timerCallback() override
    {
        BusyLabel busyLabelHere ("a take window keeping up (its timer)");      // (4.2.8: named in the log's stall lines - this was "nothing labelled")
        // 4.2.7: the search for other versions is run again every 2 s while takes are still being analysed; its boxes are drawn again when it changes
        if (++searchTicks >= 60)
        {
            searchTicks = 0;
            if (auto s = takeversions::of (app, windowId); s != nullptr && s->waiting && ! app.engine.isRecording()) { s->run(); ++app.takeSearchGen; }
        }
        if (shownSearchGen != app.takeSearchGen) { shownSearchGen = app.takeSearchGen; repaint(); }
        // 3.52.0: held behind a process window that is playing (HeldPicture.h): nothing here asks for a redraw until the play is over. Never
        // while this window records - a recording is always drawn.
        held.notePlaying (app.isPlaying());
        if (app.waveColourOn (windowId) && (app.engine.isRecording() || app.engine.anyFinishing()))
            app.liveColours.watch (app.engine.liveFeeds());                   // 3.59.0: the takes recording now are coloured as they come in
        {   // 3.63.0: the tuning line - its lane shown or hidden; the take recording here measured as it comes in; drawn again when a line is new
            const int want = wantLaneH();                                       // (3.72.0: folded, one thin line)
            if (want != laneH) { laneH = want; applyHeightLevel(); }
            if (app.tuningShow)
            {
                if (app.engine.isRecording())
                    if (auto* w = def()) if (auto* rg = w->findGroup (app.engine.currentTakeId())) app.watchTuning (*rg);
                const int gs = app.tuningStore.generation.load(), gl = app.liveTuning.generation.load();
                if (gs != shownTuningGen || gl != shownLiveGen || app.tuningSet.mode != shownTuningMode || app.tuningSet.aHz != shownTuningA)
                {
                    shownTuningGen = gs; shownLiveGen = gl; shownTuningMode = app.tuningSet.mode; shownTuningA = app.tuningSet.aHz;
                    repaint (viewport.getViewArea().withHeight (rulerH + laneH));
                }
            }
        }
        if (! app.engine.isRecording())
        {
            if (held.frozen (app.isPlaying())) return;
            if (held.stale) { held.stale = false; repaint(); }
            else if (held.wanted (viewport.getViewArea(), app.isPlaying())) repaint();      // (the picture to hold, made while nothing plays)
        }
        if (const int keysHeld = modhint::heldFor (*this); keysHeld != shownMods || hintBox.isVisible())     // the box: what the keys being held do here (kept in its place
        {                                                                                                     //  while it shows: the window may be resized)
            if (! (fitHold && keysHeld == 0)) shownMods = keysHeld;
            placeHintBox();
        }
        updateMeters();
        refreshThumbsAndPrune();
        if (app.engine.isRecording() || app.isPlaying()) updateSize();
        if (app.engine.isRecording())                                        // the growing take is drawn as it comes in: only its own columns are repainted
        {
            followPlayhead();
            auto* w = def(); auto* g = w != nullptr ? w->findGroup (app.engine.currentTakeId()) : nullptr;
            if (g == nullptr) repaint();
            else
            {
                const int x0 = xOf (g->startSeconds) - 4, x1 = xOf (g->startSeconds + app.engine.recordedSeconds()) + 8;
                // 3.27.1: once the take is wide, only its growing end is repainted (the end line, the plate's edge and the notes icon live there; the picture
                // behind never changes once drawn); a narrow take is repainted whole, since the words along its bottom are fitted to its width
                const int back = 24 + (int) (0.5 * pixelsPerSecond);            // (half a second back: the bins behind the end may still have been arriving when it was last drawn)
                if (x1 - x0 < 400 || liveEndX == kNoLine || liveEndX > x1 || liveGroup != g->id) repaint (x0, 0, juce::jmax (12, x1 - x0), getHeight());
                else repaint (liveEndX - back, 0, x1 - (liveEndX - back), getHeight());
                liveEndX = x1; liveGroup = g->id;
            }
        }
        else if (app.isPlaying()) followPlayhead();                          // the playhead moves by itself with the screen (movePlayhead)
        else followActive = false;
    }

    /** Called at every refresh of the screen (VBlankAttachment): puts the moving playhead where the music is now, redrawing only the thin strip it
        leaves and the one it moves to. Redrawing every waveform 30 times a second is what made it stutter with many tracks. (While recording the
        whole window is redrawn by the timer anyway, with the end of the growing take as its playhead.) */
    static constexpr int kNoLine = std::numeric_limits<int>::min();
    int liveEndX = kNoLine; juce::Uuid liveGroup = juce::Uuid::null();     // where the growing take's end was drawn last, and which take (the recording repaint)
    void movePlayhead()
    {
        const double live = app.engine.isRecording() || ! app.isPlaying() ? -1.0 : livePosition (true);
        if (! app.engine.isRecording() && held.frozen (app.isPlaying())) { shownPhX = kNoLine; return; }      // (3.52.0: held behind a process window)
        const int x = live >= 0.0 ? xOf (live) : kNoLine;
        if (x == shownPhX) return;
        const int h = juce::jmax (1, getHeight() - rulerH);
        if (shownPhX != kNoLine) repaint (theme::playheadStrip (shownPhX, rulerH, h));      // (the whole reach of the line and its glow, or a trail of glow is left behind it)
        if (x != kNoLine) repaint (theme::playheadStrip (x, rulerH, h));
        shownPhX = x;
    }
    int shownPhX = kNoLine;

    /** The playhead (recording or playing here) moves left to right; when it reaches the right edge the view turns a whole page,
        putting the playhead at the left again, instead of scrolling continuously. */
    void followPlayhead()
    {
        double at = livePosition();
        if (at < 0.0) { followActive = false; return; }
        const int x = xOf (at), vx = viewport.getViewPositionX(), right = vx + viewport.getMaximumVisibleWidth() - 6;
        const bool outside = x > right || x < vx + kNameW;
        if (! followActive)                                     // just started: make sure it can be seen
        {
            followActive = true;
            if (outside) viewport.setViewPosition (juce::jmax (0, x - kNameW - 12), viewport.getViewPositionY());
        }
        else if (x > right && lastFollowX <= right)             // it just crossed the right edge: turn the page
            viewport.setViewPosition (juce::jmax (0, x - kNameW - 12), viewport.getViewPositionY());
        lastFollowX = x;
    }

    AppContext& app;
    juce::Uuid windowId;
    juce::Viewport& viewport;
    juce::AudioFormatManager formatManager;
    WaveThumb::Pool thumbPool;
    DirectWaveCache directWave { formatManager };
    std::map<juce::String, std::unique_ptr<WaveThumb>> thumbs;
    juce::Uuid dragId = juce::Uuid::null(); bool dragging = false; double dragOriginSeconds = 0.0;
    int flagDrag = 0;                                      // 1 = dragging the Edit IN flag, 2 = the Edit OUT flag
    /** 1 / 2: p is on the Mark 1 / Mark 2 flag at the top of the marked take - or (3.25.0, 'lines') within 5 px of its line further down, over the tracks. */
    /** 4.2.0: is the mouse on an edge of a take's music (1 its start, 2 its end; 0 no)? Over the take's tracks only, while the finder is on. */
    int musicEdgeAt (TakeWindowDef& w, juce::Point<int> p, juce::Uuid& takeId) const
    {
        if (! w.findMusic || p.y < rulerH + laneH || p.x <= viewport.getViewPositionX() + kNameW + 4) return 0;
        int best = 0, bestD = 5;
        for (auto& g : w.groups)
        {
            if (! g.hasMusic() || g.sampleRate <= 0.0) continue;
            const int gx = xOf (g.startSeconds);
            const int xa = gx + (int) ((double) g.musicIn / g.sampleRate * pixelsPerSecond), xb = gx + (int) ((double) g.musicOut / g.sampleRate * pixelsPerSecond);
            if (p.x < xa - 5 || p.x > xb + 5) continue;
            if (std::abs (p.x - xa) < bestD) { bestD = std::abs (p.x - xa); best = 1; takeId = g.id; }
            if (std::abs (p.x - xb) < bestD) { bestD = std::abs (p.x - xb); best = 2; takeId = g.id; }
        }
        return best;
    }
    int musicDrag = 0; juce::Uuid musicDragTake;         // (an edge being dragged: 1 the start, 2 the end)
    int editFlagAt (TakeWindowDef& w, juce::Point<int> p, bool lines = false) const
    {
        if (p.y < rulerH) return 0;
        auto* eg = w.findGroup (w.editTake);
        if (eg == nullptr) return 0;
        const int gx = xOf (eg->startSeconds);
        const int xIn = gx + (int) (w.editIn * pixelsPerSecond), xOut = gx + (int) (w.editOut * pixelsPerSecond);
        if (p.y < rulerH + 14)
        {
            if (w.editIn >= 0  && p.x >= xIn - 3 && p.x <= xIn + 48) return 1;
            if (w.editOut >= 0 && p.x >= xOut - 48 && p.x <= xOut + 3) return 2;
            return 0;
        }
        // the line: over the take's tracks only (the banner above them keeps its fade corners; + 4: the name column's edge is dragged to widen it)
        if (! lines || p.y < rulerH + laneH || p.x <= viewport.getViewPositionX() + kNameW + 4) return 0;
        const auto shown = shownTracks();
        int lastRow = -1;                                                  // (the line goes down to the take's last track)
        for (int r = 0; r < (int) shown.size(); ++r)
            for (auto& tf : eg->files) if (tf.trackId == shown[(size_t) r]->id) lastRow = r;
        if (p.y >= rulerH + laneH + (lastRow + 1) * rowH) return 0;
        const int dIn = w.editIn >= 0 ? std::abs (p.x - xIn) : 1 << 20, dOut = w.editOut >= 0 ? std::abs (p.x - xOut) : 1 << 20;
        if (juce::jmin (dIn, dOut) > 5) return 0;
        return dIn <= dOut ? 1 : 2;
    }
    // (3.18.2: null, and put back to null - not to "{}", which is a new random id: with a random id here, the mark-drag branch of mouseDrag claimed every drag,
    //  so dragging along the ruler never moved the playhead.)
    juce::Uuid markDragTake = juce::Uuid::null(); bool markActive = false, markAlt = false; double markAnchor = 0.0; int markStartX = 0, markRow0 = 0;     // dragging over a take's tracks sets Edit IN (mouse down) and OUT (mouse up)
    int fadeDrag = 0; juce::Uuid fadeTake; double fadeBase = 0.0;      // dragging a take's fade-in (1) or fade-out (2) from its top corner

    /** The take whose top corner (within 12 px of its start or end, in the lane) is under p. A take being recorded has no handles. */
    TakeGroup* fadeHandleAt (TakeWindowDef& w, juce::Point<int> p, bool& isIn)
    {
        if (p.y < rulerH || p.y >= rulerH + kBannerH || p.x <= kNameW) return nullptr;
        for (auto& grp : w.groups)
        {
            if (app.engine.isRecording() && grp.id == app.engine.currentTakeId()) continue;
            const int x0 = xOf (grp.startSeconds), wpx = juce::jmax (4, (int) (grp.lengthSeconds() * pixelsPerSecond)), zone = juce::jmin (12, wpx / 2);
            if (p.x >= x0 && p.x < x0 + zone)              { isIn = true;  return &grp; }
            if (p.x >= x0 + wpx - zone && p.x <= x0 + wpx) { isIn = false; return &grp; }
        }
        return nullptr;
    }
    bool followActive = false; int lastFollowX = 0; bool scrubbing = false;
    juce::VBlankAttachment vblank { this, [this] { movePlayhead(); } };     // (last, so everything it uses exists first)

    friend class TakeWindowComponent;
};

/** Viewport that redraws the sticky track names when scrolled. */
struct ScrollRepaintViewport : public juce::Viewport
{
    void visibleAreaChanged (const juce::Rectangle<int>&) override { if (auto* c = getViewedComponent()) c->repaint(); }
};

/** 3.72.0: the lanes above the tracks just now (the LANES key's menu). */
std::vector<lanefold::Lane> TakeWindowComponent::foldableLanes() const
{
    std::vector<lanefold::Lane> out { { "markers", "Markers" }, { "bars", "Bars" } };      // (bars: 4.2.11)
    if (app.tuningShow) out.push_back ({ "tuning", "Tuning" });
    return out;
}

TakeWindowComponent::TakeWindowComponent (AppContext& a, const juce::Uuid& wid) : app (a), windowId (wid), recordLamps (a), matchLamp (a, wid), barMap (a), laneFolds (a, wid)
{
    keymap::KeyMap::setSection (*this, "Take window");      // 3.69.0: its keys are the "Take window" list's (HotKeysLines.h, KeyMap.h)
    addAndMakeVisible (recordLamps);
    addAndMakeVisible (matchLamp);
    addAndMakeVisible (barMap); barMap.windowId = wid; barMap.onBarClicked = [this] (int bar) { goToBar (bar); };
    barMap.onLabelClicked = [this] { toggleTakeChart(); };              // (3.8.0: BARS drops the take chart down)
    barMap.onAskBars = [this] { askPieceBars(); };                       // (right-click: how many bars the piece has)
    auto* vp = new ScrollRepaintViewport();
    timeline.reset (new TakeTimeline (app, windowId, *vp));
    timeline->folds = &laneFolds; timeline->refreshBand (false);          // 3.72.0: the lanes above the tracks fold (LaneFold.h)
    timeline->lanesFolded = [this] { return laneFolds.countFolded (foldableLanes()); };
    timeline->onLanesKey = [this] (juce::Rectangle<int> at) { lanefold::showMenu (*this, laneFolds, foldableLanes(), at); };
    laneFolds.onChange = [this] { timeline->refreshBand(); };
    vp->setViewedComponent (timeline.get(), false);
    vp->setScrollBarsShown (true, true);
    addAndMakeVisible (vp);
    viewportOwner.reset (vp);
    setWantsKeyboardFocus (true);
    keysKeeper = std::make_unique<KeepKeysOnTimeline> (*vp, *timeline);

    auto* w = def();
    nameLabel.setText ("Piece / Take Window Name:", juce::dontSendNotification);
    addAndMakeVisible (nameBlock);
    addAndMakeVisible (takeBox);
    nameEditor.setText (w ? w->name : "", false);
    auto commitName = [this]
    {
        if (auto* d = def())
            if (d->name != nameEditor.getText() && nameEditor.getText().isNotEmpty())
            {
                d->name = nameEditor.getText();     // new takes go into a folder with the new name
                app.project.structureChanged();
            }
    };
    nameEditor.onFocusLost = commitName;
    nameEditor.onReturnKey = [this, commitName] { commitName(); timeline->grabKeyboardFocus(); };     // Enter: confirm and leave the box: the keyboard goes back to the timeline (its keys work at once)

    recordButton.setColour (juce::TextButton::buttonColourId, juce::Colour (0xffb3261e));
    recordButton.setBoxLook (true);                         // the same size and shape as the Next Take box beside it
    recordButton.onClick = [this] { app.toggleRecord (windowId); };
    armAllButton.setTooltip ("Arm every track of this window for recording (you can also click ARM on a track's name)");
    armNoneButton.setTooltip ("Disarm every track");
    armAllButton.onClick  = [this] { if (! app.engine.isRecording()) { for (auto& t : app.project.tracks) t.setArmed (true);  app.project.changed(); } };
    armNoneButton.onClick = [this] { if (! app.engine.isRecording()) { for (auto& t : app.project.tracks) t.setArmed (false); app.project.changed(); } };
    addAndMakeVisible (armAllButton); addAndMakeVisible (armNoneButton);
    addAndMakeVisible (ltcButton); ltcButton.setWantsKeyboardFocus (false);
    ltcButton.setTooltip ("Show or hide the LTC (timecode) track of this window. The LTC is recorded with every take on the track named LTC; choose its input with the LTC IN lamp in the top bar.");
    ltcButton.onClick = [this] { if (auto* w = def()) { w->showLtc = ! w->showLtc; app.project.changed(); updateLtcButton(); } };
    updateLtcButton();
    armAllButton.setWantsKeyboardFocus (false); armNoneButton.setWantsKeyboardFocus (false);
    zoomInButton.onClick = [this] { timeline->zoom (1.5); };
    zoomOutButton.onClick = [this] { timeline->zoom (1.0 / 1.5); };
    playButton.onClick = [this] { togglePlay(); };
    startButton.setTooltip ("Go to the start of the window [Home]. While playing, play carries on from there.");
    backButton.setTooltip ("Back 5 seconds");
    fwdButton.setTooltip ("Forward 5 seconds");
    endTransportButton.setTooltip ("Go to the end of the last take [End]. You can play on beyond it: the silence after the takes plays too.");
    startButton.onClick = [this] { goTo (0.0); };
    backButton.onClick = [this] { jumpBy (-5.0); };
    fwdButton.onClick = [this] { jumpBy (5.0); };
    endTransportButton.onClick = [this] { goToEnd(); };
    for (auto* b : { &startButton, &backButton, &fwdButton, &endTransportButton }) { addAndMakeVisible (b); b->setWantsKeyboardFocus (false); }
    toEditButton.onClick = [this] { toEdit(false); };
    toEditAtButton.onClick = [this] { toEdit (true, juce::ModifierKeys::getCurrentModifiersRealtime().isShiftDown()); };
    toEditAtButton.setTooltip ("Puts the marked part at the edit window's playhead and REPLACES the same length of what is there: the rest of the edit does not move. "
                               "Shift + click (or Shift + 4) INSERTS it instead: what is there is cut in two and everything after it moves later.");
    editInButton.onClick = [this] { editMarkIn(); };
    editOutButton.onClick = [this] { editMarkOut(); };
    overdubBox.setTooltip ("Pieces sent to the edit are laid OVER it and play together with what is already there");
    overdubBox.onClick = [this] { if (auto* w = def()) { w->overdub = overdubBox.getToggleState(); app.project.changed(); } };
    toEditAtButton.setColour (juce::TextButton::buttonColourId, theme::accent);
    overdubBox.setWantsKeyboardFocus (false);
    playheadMode.setTooltip ("Playhead behaviour. Lit: the playhead moves with the time, so after Stop the next Play carries on from where you stopped. "
                             "Off: it jumps back to where playback began. (The same setting in every window.)");
    playheadMode.onClick = [this] { app.setPlayheadFollows (! app.playheadFollows); };
    playheadMode.setToggleState (app.playheadFollows, juce::dontSendNotification);
    playheadMode.setWantsKeyboardFocus (false);
    addAndMakeVisible (playheadMode);
    waveColourBtn.setTooltip ("WaveColour. Lit: the waveforms are coloured by their sound. The hue is the pitch (red low, green middle, blue high); vivid colour is a clear note, pale colour is noise; BLACK is a thump below 100 Hz, such as a kicked mic stand (right-click: how readily a quieter knock is drawn black - Normal, Light, Medium, Strong). A take is coloured while it records, too, when this is lit before Record. Off: ordinary waveforms. (The same in every window.)");
    waveColourBtn.onClick = [this] { app.setWaveColourOn (windowId, ! app.waveColourOn (windowId)); };      // (4.2.23: this window's own)
    waveColourBtn.onMenu = [this] { app.showWaveColourMenu (&waveColourBtn, windowId); };      // 3.61.0: how readily a knock is drawn black
    waveColourBtn.setToggleState (app.waveColourOn (windowId), juce::dontSendNotification);
    waveColourBtn.setWantsKeyboardFocus (false);
    addAndMakeVisible (waveColourBtn);
    waveCompressBtn.setTooltip ("Compressed waveforms (the picture only, never the sound). Lit: quiet passages are drawn much bigger and loud ones a little smaller, so music that swings from fff to ppp shows both. "
                                "Click: on / off. Right-click: Light, Medium or Strong. (The take, edit and trim windows each have their own; remembered.)");
    waveCompressBtn.onClick = [this] { app.setWaveCompress (AppContext::waveTake, app.waveCompress[AppContext::waveTake] > 0 ? 0 : app.waveCompressLast[AppContext::waveTake]); };
    waveCompressBtn.onMenu = [this] { app.showWaveCompressMenu (AppContext::waveTake, &waveCompressBtn); };
    waveCompressBtn.setToggleState (app.waveCompress[AppContext::waveTake] > 0, juce::dontSendNotification);
    waveCompressBtn.setWantsKeyboardFocus (false);
    addAndMakeVisible (waveCompressBtn);
    tuningBtn.setTooltip ("Tuning line. Lit: a lane under the take banners shows the ensemble's tuning across each take - green on pitch, red going sharp, blue going flat (+-25 c across the lane), measured while a take records and kept with it. "
                            "Right-click: Relative (from where each take starts) or Absolute (from A = 440 Hz, or the A you set), the tracks it is measured from, show / hide. Hover over the line for the value. (The same in every window.)");                // 3.63.0
    tuningBtn.onClick = [this] { app.setTuningShow (! app.tuningShow); };
    tuningBtn.onMenu = [this] { app.showTuningMenu (&tuningBtn, false); };
    tuningBtn.setToggleState (app.tuningShow, juce::dontSendNotification);
    tuningBtn.setWantsKeyboardFocus (false);
    addAndMakeVisible (tuningBtn);
    loopToggle.setTooltip ("Loop: when lit, Play repeats the marked area (the marks 1 and 2) over and over until you press Stop. Key L.");
    loopToggle.onClick = [this] { loopChanged(); };
    loopToggle.setWantsKeyboardFocus (false);
    addAndMakeVisible (loopToggle);
    if (auto* w0 = def()) overdubBox.setToggleState (w0->overdub, juce::dontSendNotification);
    addAndMakeVisible (overdubBox);
    markersToggle.setTooltip ("Show or hide your own markers (the flags on the top line). Right-click that line to add one.");
    if (auto* w1 = def()) markersToggle.setToggleState (w1->showMarkers, juce::dontSendNotification);
    markersToggle.onClick = [this] { if (auto* w2 = def()) { w2->showMarkers = markersToggle.getToggleState(); app.project.markDirty(); timeline->repaint(); } };
    markersToggle.setWantsKeyboardFocus (false); addAndMakeVisible (markersToggle);
    // 4.2.9: the "already used" overlay (UsedParts.h) - green over the parts of the takes whose music is in the edit already
    usedToggle.setToggleState (app.usedOverlayOn(), juce::dontSendNotification);
    usedToggle.onClick = [this] { app.setUsedOverlay (usedToggle.getToggleState()); usedWordsFor = -1; timeline->repaint(); };
    usedToggle.setWantsKeyboardFocus (false); addAndMakeVisible (usedToggle);
    editWindowButton.onClick = [this] { openEditWindow(); };
    bounceButton.onClick = [this] { openBounce(); };
    // 3.72.0 (asked for on 27 November 2026: the PDF key in the take window too): the score of the edit this window's takes go into - the same
    // score, window and brackets as that edit window's PDF key (ScoreWindow.h)
    scoreButton.setTooltip ("The score (a PDF) of the edit this window's takes go into (\"To edit goes into\"): the same score as that edit window's PDF key, "
                            "with the takes' brackets. Click: open / close it. The first time it asks for the PDF and keeps a copy of it in the project's PDFs folder "
                            "(with no edit yet, the edit is made first, as the Edit window key makes it). Right-click: choose another PDF, or take the score off the edit.");
    scoreButton.onClick = [this] { const auto id = scoreEdit (true); if (! id.isNull()) score::toggle (app, id, getTopLevelComponent()); };
    scoreButton.onMenu = [this] { const auto id = scoreEdit (true); if (! id.isNull()) score::showMenu (app, id, &scoreButton); };
    scoreButton.setClickingTogglesState (false);
    scoreButton.setWantsKeyboardFocus (false);
    addAndMakeVisible (scoreButton);
    importButton.setTooltip ("Bring in the takes of a session recorded in another program (multichannel / polyphonic WAV, or one mono / stereo file per track). "
                             "You can also drag the files, or their folder, onto this window.");
    importButton.onClick = [this] { fixtools::showImportMenu (app, windowId, &importButton); };
    barSearchButton.setTooltip ("Search for bar: type a bar number and every take here that contains it (from its IN Bar to its OUT Bar, set by right-clicking a take) is framed in blue-green, so you can see which takes have that bar. Click again to clear. The bar-coverage map under the head shows every bar at once: click a bar there.");
    barSearchButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff19a08a));
    barSearchButton.onClick = [this] { toggleBarSearch(); };
    pitchButton.setTooltip ("Two tabs. Pitch curve: draw a line of pitch against time over the part marked with mark 1 and mark 2 (+100 cents at the top, -100 at the bottom), for a note that drifts flat or sharp; audition it, then accept or revert. Pitch process: shifts the marked part on every track of the take by semitones and / or cents.");
    // With no 1 / 2 flags set, a take that was selected whole (Ctrl + click) is loaded in full into the process window.
    auto withWholeTake = [this] (std::function<void()> run)
    {
        auto* w = def(); bool temp = false; juce::Uuid oldTake; double oldIn = -1.0, oldOut = -1.0; std::vector<juce::Uuid> oldTracks;
        if (w != nullptr && (w->findGroup (w->editTake) == nullptr || w->editIn < 0.0 || w->editOut <= w->editIn) && ! timeline->selectedTakes.empty())
            if (auto* g = w->findGroup (timeline->selectedTakes.front()))
            {
                oldTake = w->editTake; oldIn = w->editIn; oldOut = w->editOut; oldTracks = w->editTracks;
                w->editTake = g->id; w->editIn = 0.0; w->editOut = g->lengthSeconds(); w->editTracks.clear(); temp = true;
            }
        run();
        if (temp) if (auto* w2 = def()) { w2->editTake = oldTake; w2->editIn = oldIn; w2->editOut = oldOut; w2->editTracks = oldTracks; }      // (4.2.10: the marked tracks too - marks are part of undo, and this is not a change to them)
    };
    pitchButton.onClick = [this, withWholeTake] { withWholeTake ([this] { fixtools::pitchTabsTake (app, windowId, this); }); };
    repairButton.setTooltip ("Shows the marked part (Mark 1 / Mark 2) of all tracks as one spectrogram; draw a box round a noise (drag its edges to adjust it) and rebuild it from the clean sound next to it (ReTouch), take the background noise out of it with the room tone (Denoise), or use De-click to find and mend clicks");
    repairButton.onClick = [this, withWholeTake] { withWholeTake ([this] { fixtools::repairTake (app, windowId, this); }); };
    exportProcButton.setTooltip ("Export for Processing: sends the marked part (Mark 1 / Mark 2, all tracks) to the Processing Media folder to be corrected in other software (e.g. iZotope RX). Re-link it afterwards with a right-click on the 'Waiting for corrected audio' block");
    exportProcButton.onClick = [this, withWholeTake] { withWholeTake ([this] { fixtools::exportForProcessingTake (app, windowId, this); }); };
    alignButton.setTooltip ("Align spot mics: after a run-through, measure how much earlier each spot mic hears the music than the main pair, and delay it to line up "
                            "(every mixer; the files are not changed). Uses this take window's take between marks 1 and 2, or the whole take under the playhead.");
    alignButton.onClick = [this] { if (app.showAlign) app.showAlign (false, windowId); };
    takeSheetButton.setTooltip ("Take sheet: every take of this window with its time, length, bars, markers and duds, as a PDF to print or send (and a CSV for a spreadsheet)");
    takeSheetButton.onClick = [this] { exportTakeSheet (app, windowId); };
    // 4.2.0: the Complete Session Takes export (the Exports window's Full Session Export page), for this take window. It switches the music finder
    // on for the window: the part of each take that is not music is greyed, and the edges of the music can be dragged.
    sessionButton.onClick = [this] { app.setFindMusic (windowId, true); if (app.showSessionExport) app.showSessionExport (windowId); };
    sessionButton.setWantsKeyboardFocus (false); addAndMakeVisible (sessionButton);
    // 4.0.0: the tempo map - a click that follows a map of tempos, built for this take window (src/ui/TempoMapWindow.h); the 0 key starts and stops it
    tempoMapButton.setTooltip ("Tempo map: build a click that follows the piece's tempos and time signatures (with tempo changes and a count-in) for this take window. "
                               "The 0 key starts and stops it, recording or not; it is never recorded. Lit while it plays.");
    tempoMapButton.setColour (juce::TextButton::buttonOnColourId, theme::accent);
    tempoMapButton.onClick = [this] { if (app.showTempoMap) app.showTempoMap (windowId); };
    tempoMapButton.setWantsKeyboardFocus (false);
    addAndMakeVisible (tempoMapButton);
    undoFixButton.setTooltip ("Undo the last pitch correction, repair, de-click, denoise or export for processing (the original audio files were never touched)");
    undoFixButton.onClick = [this] { fixtools::undoLastFix (app); };
    bounceButton.setTooltip ("Make a master file of the marked take (or the marked part of it) through the processing mixer");
    toEditButton.setColour (juce::TextButton::buttonColourId, theme::accent);
    recordButton.setIcon (Icon::Record, "Record [R]"); playButton.setIcon (Icon::Play, "Play / Stop [Space]"); startButton.setIcon (Icon::Start, "Return to start [Home]"); backButton.setIcon (Icon::Rewind, "Rewind 5 seconds");
    fwdButton.setIcon (Icon::Forward, "Forward 5 seconds"); endTransportButton.setIcon (Icon::End, "Go to the end [End]"); bounceButton.setIcon (Icon::Bounce, "Bounce Out");
    pitchButton.setIcon (Icon::Pitch, "Pitch & Pitch curve"); repairButton.setIcon (Icon::Repair, "ReTouch, DeClick & Denoise"); undoFixButton.setIcon (Icon::Undo, "Undo fix");
    editInButton.setIcon (Icon::Mark1, "Mark 1 [1]"); editOutButton.setIcon (Icon::Mark2, "Mark 2 [2]");
    toEditButton.setIcon (Icon::ToEdit, "To edit [3]"); toEditAtButton.setIcon (Icon::ToPlayhead, "To playhead [4]"); editWindowButton.setIcon (Icon::EditWin, "Edit window");
    overdubBox.setIcon (Icon::Overdub, "Overdub"); markersToggle.setIcon (Icon::Flag, "Markers"); usedToggle.setIcon (Icon::Used, "Used");
    armAllButton.setIcon (Icon::ArmAll, "Arm all"); armNoneButton.setIcon (Icon::ArmNone, "Arm none");
    importButton.setIcon (Icon::ImportTakes, "Import takes"); exportProcButton.setIcon (Icon::ImportMulti, "Export for Processing"); barSearchButton.setIcon (Icon::Search, "Search for bar");
    alignButton.setIcon (Icon::Align, "Align spot mics"); takeSheetButton.setIcon (Icon::TakeSheet, "Take sheet"); sessionButton.setIcon (Icon::Session, "Session export");
    for (auto* t : { &overdubBox, &markersToggle, &usedToggle }) { t->setClickingTogglesState (true); t->setColour (juce::TextButton::buttonOnColourId, theme::accent); }
    for (auto* c : std::initializer_list<juce::Component*> { &recordButton, &zoomInButton, &zoomOutButton, &playButton,
                                                              &editInButton, &editOutButton, &toEditButton, &toEditAtButton, &editWindowButton, &bounceButton, &importButton, &pitchButton, &repairButton, &exportProcButton, &undoFixButton, &barSearchButton, &alignButton, &takeSheetButton, &sessionButton, &lengthClock, &statusLabel, &markLabel })
        addAndMakeVisible (c);
    for (auto* b : std::initializer_list<juce::Button*> { &recordButton, &zoomInButton, &zoomOutButton, &playButton,
                                                          &editInButton, &editOutButton, &toEditButton, &toEditAtButton, &editWindowButton, &bounceButton, &importButton, &pitchButton, &repairButton, &exportProcButton, &undoFixButton, &barSearchButton, &alignButton, &takeSheetButton, &sessionButton })
        b->setWantsKeyboardFocus (false);       // keep the keyboard shortcuts working after a button click
    // the take's length: a quieter box of the same kind as the time readout (fixed digit cells, 30 times a second, so it counts as smoothly);
    // grey with softer digits, always h:m:s.ms, dashes when nothing is recording here
    addAndMakeVisible (smartBox);
    lengthClock.setLengthStyle ("TAKE LENGTH");
    lengthClock.follow ([this] { return hereRecording() ? app.engine.recordedSeconds() : 0.0; },
                        [this] { return hereRecording() ? TimeReadout::State::recording : TimeReadout::State::stopped; });
    statusLabel.setColour (juce::Label::textColourId, theme::warn);

    // the time readout: where this window's playhead is (moving while it plays or records here); white when stopped, blue while anything plays, red while recording
    addAndMakeVisible (clock);
    clock.follow ([this] { return timeline != nullptr ? timeline->clockSeconds() : 0.0; },
                  [this] { return app.engine.isRecording() ? TimeReadout::State::recording : app.isPlaying() ? TimeReadout::State::playing : TimeReadout::State::stopped; });
    clock.onJump = [this] (double s) { goTo (s); };
    clock.onFormatChanged = [this] { resized(); };
    markLabel.setColour (juce::Label::textColourId, theme::text);
    markLabel.setMinimumHorizontalScale (1.0f);                 // (3.18.1: never squeezed sideways - it has the room right of the lamps; "..." if it really runs out)
    statusLabel.setMinimumHorizontalScale (0.9f);

    sendCaption.setText ("To edit goes into:", juce::dontSendNotification);
    nameBlock.addPair (sendCaption, sendBox);                  // "To edit goes into:" and its box under the window's name, under a line, as wide as the name box
    nameBlock.setTopAligned (true);                            // the column starts at the very top, every row as close as it can be
    for (auto* cap : { &nameLabel, &sendCaption })            // the captions' words at the very top of their row
    {
        cap->setJustificationType (juce::Justification::topLeft);
        cap->setBorderSize (juce::BorderSize<int> (0, 1, 0, 1));
    }
    sendBox.setWantsKeyboardFocus (false);                      // changed only by clicking: the arrow keys stay the window's (zoom, track heights)
    sendBox.onChange = [this]
    {
        auto* w = def();
        if (w == nullptr || updatingSendBox) return;
        const int id = sendBox.getSelectedId();
        if (id == 1000)
        {
            auto& e = app.makeEdit ("Edit " + juce::String ((int) app.project.edits.size() + 1));
            w->targetEdit = e.id;
            if (app.showEdit) app.showEdit (e.id);
        }
        else if (juce::isPositiveAndBelow (id - 1, (int) app.project.edits.size())) w->targetEdit = app.project.edits[(size_t) id - 1]->id;
        app.project.changed();
        fillSendBox();
    };
    fillSendBox();
    timeline->updateSize();
    app.project.addChangeListener (this);
    startTimerHz (10);
    // 4.1.0 (asked for on 6 December 2026): each picture button's name, to be written in the button (Project menu > Names on buttons), and its
    // tooltip cut to its name, its key and ONE short sentence. What the tooltips used to say, in full, is in docs/BUTTONS.md, for the manual.
    armAllButton.setWords ("Arm all", "Arm all: arms every track of this window.");
    armNoneButton.setWords ("Arm none", "Arm none: disarms every track.");
    playButton.setWords ("Play", "Play / Stop [Space]: plays from the playhead, or stops.");
    startButton.setWords ("Start", "Return to start [Home]: goes to the start of the window.");
    backButton.setWords ("-5 s", "Rewind: back 5 seconds.");
    fwdButton.setWords ("+5 s", "Forward: on 5 seconds.");
    endTransportButton.setWords ("End", "Go to the end [End]: goes to the end of the last take.");
    bounceButton.setWords ("Bounce", "Bounce Out: makes a master file of the marked take through the processing mixer.");
    pitchButton.setWords ("Pitch", "Pitch: corrects the pitch of the part between marks 1 and 2.");
    repairButton.setWords ("ReTouch", "ReTouch, DeClick & Denoise: repairs noises in the marked part, on a spectrogram.");
    undoFixButton.setWords ("Undo fix", "Undo fix: undoes the last pitch correction, repair or export for processing.");
    editInButton.setWords ("Mark 1", "Mark 1 [1]: marks where the part to use starts, at the playhead.");
    editOutButton.setWords ("Mark 2", "Mark 2 [2]: marks where the part to use ends, at the playhead.");
    toEditButton.setWords ("To edit", "To edit [3]: sends the marked part to the edit, at its INSERT flag.");
    toEditAtButton.setWords ("To head", "To playhead [4]: puts the marked part at the edit's playhead, over what is there (Shift: inserts it).");
    editWindowButton.setWords ("Edit win", "Edit window: opens the edit this take window sends to.");
    importButton.setWords ("Import", "Import takes: brings in takes recorded in another program.");
    exportProcButton.setWords ("Export", "Export for Processing: sends the marked part out to other software, such as RX.");
    barSearchButton.setWords ("Find bar", "Search for bar: frames every take that contains the bar you type.");
    alignButton.setWords ("Align", "Align spot mics: measures and sets each spot mic's delay against the main pair.");
    takeSheetButton.setWords ("Sheet", "Take sheet: every take of this window as a PDF and a CSV.");
    sessionButton.setWords ("Session", "Session export: the music of every take here, through a mixer, as files for someone to audition.");
    overdubBox.setWords ("Overdub", "Overdub: pieces sent to the edit are laid over what is already there.");
    markersToggle.setWords ("Markers", "Markers: shows or hides your markers.");
    usedToggle.setWords ("Used", "Used: green over the parts of the takes whose music is already in the edit."); usedWordsFor = -1;
    // 4.2.1 (asked for on 6 December 2026: "These 4 icons were not updated. They need the title, resizing to be the same size as the other icons and their
    // hover over descriptions shortening ... PDF, Video and LTC should also have some little icons and made into squares"): the small toggles and the
    // word keys get their names and one-sentence tooltips like the rest. What their tooltips said in full is in docs/BUTTONS.md.
    playheadMode.setWords ("Playhead", "Playhead: lit, Play carries on from where you stopped; off, it goes back to where it began.");
    waveColourBtn.setWords ("Colour", "WaveColour: colours the waveforms by their sound (right-click: how readily a knock shows black).");
    waveCompressBtn.setWords ("Compress", "Compressed waveforms: draws quiet passages bigger - the picture only (right-click: how much).");
    tuningBtn.setWords ("Tuning", "Tuning line: shows the ensemble's tuning across each take (right-click: its settings).");
    loopToggle.setWords ("Loop", "Loop [L]: Play repeats the part between marks 1 and 2 until you stop it.");
    scoreButton.setWords ("PDF", "Score: opens or closes the PDF of the edit these takes go into (right-click: choose another).");
    ltcButton.setWords ("LTC", "LTC: shows or hides this window's timecode track.");
    tempoMapButton.setIcon (Icon::TempoMap, {}); ltcButton.setIcon (Icon::Ltc, {});
    tempoMapButton.setWords ("Tempo map", "Tempo map: builds this window's click; the 0 key starts and stops it.");
    ltcButton.setColour (juce::TextButton::buttonOnColourId, theme::accent);
    setSize (juce::jlimit (900, 1700, juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea.getWidth() - 60), 520);
}

TakeWindowComponent::~TakeWindowComponent() { chart.reset(); app.clearTransportHandler (this); app.project.removeChangeListener (this); }

bool TakeWindowComponent::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files) { juce::File x (f); if (x.isDirectory() || fixtools::isAudioFile (x)) return true; }
    return false;
}

void TakeWindowComponent::filesDropped (const juce::StringArray& files, int, int)
{
    juce::Array<juce::File> list; for (auto& f : files) list.add (juce::File (f));
    fixtools::importTakes (app, windowId, list, this);
}

void TakeWindowComponent::fillSendBox()
{
    updatingSendBox = true;
    sendBox.clear (juce::dontSendNotification);
    int sel = 0, i = 1;
    for (auto& e : app.project.edits)
    {
        sendBox.addItem (e->name, i);
        if (def() != nullptr && e->id == def()->targetEdit) sel = i;
        ++i;
    }
    sendBox.addItem ("(new edit...)", 1000);
    sendBox.setSelectedId (sel != 0 ? sel : 1000, juce::dontSendNotification);
    if (sel == 0) sendBox.setText ("(new edit on first use)", juce::dontSendNotification);      // (3.73.0: shorter - the column can be 170 wide)
    updatingSendBox = false;
}

void TakeWindowComponent::updateLtcButton()
{
    auto* w = def();
    const bool on = w != nullptr && w->showLtc;
    ltcButton.setToggleState (on, juce::dontSendNotification);       // (4.2.1: lit while the LTC track is shown - the triangle in its words did that before)
}

void TakeWindowComponent::resized()
{
    auto r = getLocalBounds().reduced (6);
    using grid::FlowItem;
    shownNames = IconButton::showNames();                         // (4.1.0: with their names in them the picture buttons are bigger)
    // the picture buttons: 46 x 32 with their names in them (4.2.0: 32 high, was 38 - two lines of them reach less far down), 34 x 26 without
    const int clockW = clock.getIdealWidth (kClockH) + 4;
    // the picture buttons: to the right of the time readout, on as many lines as they need (two fit in the readout's height)
    auto itemsFor = [&] (const int IW, const int IH)
    {
        return std::vector<FlowItem>
        {
            { &startButton, IW, IH, 2 }, { &backButton, IW, IH, 2 }, { &playButton, IW, IH, 2 }, { &fwdButton, IW, IH, 2 }, { &endTransportButton, IW, IH, 6 }, { &playheadMode, IW, IH, 2 }, { &waveColourBtn, IW, IH, 2 }, { &waveCompressBtn, IW, IH, 2 }, { &tuningBtn, IW, IH, 2 }, { &loopToggle, IW, IH, 14 },
            { &editInButton, IW, IH, 2 }, { &editOutButton, IW, IH, 6 }, { &toEditButton, IW, IH, 2 }, { &toEditAtButton, IW, IH, 2 }, { &overdubBox, IW, IH, 6 }, { &markersToggle, IW, IH, 2 }, { &usedToggle, IW, IH, 14 },
            { &editWindowButton, IW, IH, 2 }, { &bounceButton, IW, IH, 6 }, { &scoreButton, IW, IH, 14 },
            { &ltcButton, IW, IH, 14 }, { &armAllButton, IW, IH, 2 }, { &armNoneButton, IW, IH, 14 },
            { &importButton, IW, IH, 6 }, { &pitchButton, IW, IH, 2 }, { &repairButton, IW, IH, 6 }, { &exportProcButton, IW, IH, 2 }, { &undoFixButton, IW, IH, 14 }, { &barSearchButton, IW, IH, 14 }, { &alignButton, IW, IH, 2 }, { &takeSheetButton, IW, IH, 2 }, { &sessionButton, IW, IH, 14 }, { &tempoMapButton, IW, IH, 14 }
        };
    };
    auto items = itemsFor (shownNames ? 46 : 34, shownNames ? 32 : 26);
    const std::vector<FlowItem> zoomItems { { &zoomOutButton, 34 }, { &zoomInButton, 34 } };
    // the head, left to right: the window's name and where "To edit" goes (one column, a line between them), Next Take, REC, the take's length, the time readout
    const int y0 = r.getY() + 4;                                  // (the 58-high boxes sit 4 below the top, like a line of the old flowing bar)
    const int btnRight = r.getRight() - grid::cornerReserve;      // (clear of the pin and sun / moon buttons in the corner)
    // 3.73.0: the buttons on two lines whenever squeezing can do it (HeadButtons.h) - narrower buttons and gaps, and the name column 170 wide (200),
    // then 160 when the groups may split too
    const int tlH = 44, tlW = lengthClock.getIdealWidth (tlH);     // the take's length: smaller than the readout beside it, its bottom level with it
    auto colWAt = [] (int level) { return level == 0 ? 200 : level == 1 ? 170 : 160; };
    // 4.2.0 ("the Align, sheet and tempo map buttons have spilled onto a third line. I REALLY want to avoid that"): the second line has the corner's
    // room too (the zoom keys that stood at its end are at the end of the marks' line now), and there are two tighter ways (HeadButtons.h)
    auto roomAt = [&] (int level) { return btnRight - (r.getX() + colWAt (level) + 10 + 84 + 6 + 84 + 6 + tlW + 6 + clockW + 14); };
    auto way = headbuttons::choose (items, roomAt, grid::cornerReserve);
    if (shownNames && way.lines > 2)                             // a window too narrow for two lines of NAMED buttons: two lines come first, the names go
    {
        auto plain = itemsFor (34, 26);
        auto plainWay = headbuttons::choose (plain, roomAt, grid::cornerReserve);
        if (plainWay.lines < way.lines) { items = std::move (plain); way = std::move (plainWay); }
    }
    const int colW = colWAt (way.level);
    int x = r.getX();
    nameBlock.setBounds (x, getLocalBounds().getY() + 1, colW, nameBlock.idealHeight()); x += colW + 10;     // (the column starts right at the top of the window, a row above the boxes)
    takeBox.setBounds (x, y0, 84, 58);                            x += 84 + 6;
    recordButton.setBounds (x, y0, 84, 58);                       x += 84 + 6;
    smartBox.setBounds (x, y0, tlW, kClockH - tlH - 1);           // (4.2.4: the Smart Organiser box, as wide as the take's length and just above it)
    lengthClock.setBounds (x, y0 + kClockH - tlH, tlW, tlH);      x += tlW + 6;
    clock.setBounds (x, y0, clockW, kClockH);                     x += clockW + 14;
    int headH = juce::jmax (nameBlock.getBottom(), y0 + kClockH + 4) - r.getY();
    int buttonsBottom = r.getY();                                 // how far down the buttons right of the readout reach (none there: the top)
    if (btnRight - x >= 300)                                  // the buttons to the right of the readout, a group never split between two lines
    {
        const int flowH = grid::flow (juce::Rectangle<int> (x, r.getY(), btnRight - x, headH), way.items, true, nullptr, way.keepGroups, grid::cornerReserve);
        headH = juce::jmax (headH, flowH);
        zoomKeysInFlow = false;                                       // (4.2.0: placed with the marks' line, below)
        // 3.65.0: the bottom of the buttons themselves - the flow's lines are 8 taller than their buttons, so the line under them looked taken and the
        // marks' text stopped at the readout's edge, with the room to its right empty ("EDIT 002 - Cathedral 01 - W...")
        for (auto& it : way.items) if (it.c != nullptr && it.c->isVisible()) buttonsBottom = juce::jmax (buttonsBottom, it.c->getBottom());
    }
    else                                                          // a narrow window: the buttons go under the head, across the whole width
    {
        auto all = items; all.insert (all.end(), zoomItems.begin(), zoomItems.end());
        headH += grid::flow (juce::Rectangle<int> (r.getX(), r.getY() + headH, r.getWidth(), 0), all, true, nullptr, true);
        zoomKeysInFlow = true;
    }
    // the marks (or the playhead) on the same line as the "To edit goes into" box, under Next Take, REC and the readouts: the row it had of its own
    // under the head is the timeline's now. A recording problem is shown in the same place while there is one.
    {
        const auto sb = sendBox.getBoundsInParent() + nameBlock.getPosition();
        const int h = sb.getHeight(), y = sb.getY();
        // 3.18.1: the lamps first, from under Next Take - MATCHING (3.18.0), then the recording monitor's MAIN / 2ND / DEVICE (3.2.0): always there, so the
        // state of the drives and the device is a glance away - and the marks to the right of them, where they have room to be written out
        // 4.2.0 (asked for on 6 December 2026, with a picture): MATCHING is as wide as the Next Take box above it, and MAIN | 2ND together as wide as
        // the REC box above them; DEVICE follows at its own width
        matchLamp.setBounds (takeBox.getX(), y, takeBox.getWidth(), h);
        recordLamps.setPairWidth (recordButton.getWidth());
        recordLamps.setBounds (recordButton.getX(), y, recordButton.getWidth() + RecordLamps::kGap + RecordLamps::lampWidth (h), h);
        const int lx = recordLamps.getRight() + 12;
        // the zoom keys: at the right-hand end of this line (they stood at the end of the buttons' second line, which now has that room for buttons)
        int right = r.getRight() - 6;
        const bool below = buttonsBottom > y - 2;                 // the buttons reach down past the top of this line (with their names in them they do)
        const int ly = below ? juce::jmax (y, buttonsBottom + 2) : y, lh = below ? juce::jmax (16, y + h - ly + 4) : h;
        if (! zoomKeysInFlow)
        {
            const int zw = 28, zh = juce::jmin (grid::btnH, lh);
            zoomInButton.setBounds (r.getRight() - zw, ly + (lh - zh) / 2, zw, zh);
            zoomOutButton.setBounds (zoomInButton.getX() - 2 - zw, ly + (lh - zh) / 2, zw, zh);
            right = zoomOutButton.getX() - 8;
        }
        // the marks' text: beside the lamps, to the window's edge - just under the buttons when they reach down past the top of this line (4.1.0 gave it
        // a line of its own then, which made the head a line taller: "make that section a bit smaller in the vertical plane")
        markLabel.setBounds (lx, ly, juce::jmax (80, right - lx), lh);
        headH = juce::jmax (headH, ly + lh + 2 - r.getY());
        statusLabel.setBounds (markLabel.getBounds());
    }
    r.removeFromTop (headH + 4);
    // the bar-coverage map (3.4.0): a strip under the head while any take has bars entered
    barMap.setBounds (r.removeFromTop (BarCoverageStrip::kHeight)); r.removeFromTop (3);         // (always there since 3.8.0: red until the piece's bars are entered)
    if (viewportOwner != nullptr) { viewportOwner->setBounds (r); if (timeline != nullptr) timeline->applyHeightLevel(); }
    placeTakeChart();                                              // (3.8.0: the take chart, while it is down, stays at the strip's corner)
}

// ----------------------------------------------------------------------------- editing actions
/** P: with a take selected, marks 1 and 2 go to its very start and end, sample-exact. */
void TakeWindowComponent::markWholeSelected()
{
    auto* w = def();
    if (w == nullptr) return;
    const TakeGroup* g = nullptr;
    for (auto& id : timeline->selectedTakes) { g = w->findGroup (id); if (g != nullptr) break; }
    if (g == nullptr) { showError ("Marks 1 and 2", "Click a take first (in the grey bar above its tracks), then press P to put marks 1 and 2 round all of it."); return; }
    w->editTake = g->id; w->editIn = 0.0; w->editOut = g->lengthSeconds(); w->editTracks.clear();
    app.project.changed();
}

void TakeWindowComponent::editMarkIn()
{
    auto* w = def();
    if (w == nullptr) return;
    double sec = 0.0;
    auto* g = timeline->markPoint (sec);
    if (g == nullptr) { showError ("Mark 1", "Put the playhead inside a take first (click the ruler at the top), or press 1 while a take plays."); return; }
    const auto oldTake = w->editTake; const double oldIn = w->editIn, oldOut = w->editOut;
    if (w->editTake != g->id) { w->editTake = g->id; w->editOut = -1.0; }
    w->editIn = sec;
    if (w->editOut >= 0 && w->editOut <= w->editIn) w->editOut = -1.0;
    marksSet (oldTake, oldIn, oldOut);
}

/** 4.2.8: a mark is saved and is an undo step as before, but it is this window's own business: no other window is told to draw itself again,
    and this one draws only the mark (TakeTimeline::marksChanged). The words in the head follow at the next tick of the window's timer. */
void TakeWindowComponent::marksSet (const juce::Uuid& oldTake, double oldIn, double oldOut)
{
    app.project.markDirtyForUndo();
    timeline->marksChanged (oldTake, oldIn, oldOut);
}

void TakeWindowComponent::editMarkOut()
{
    auto* w = def();
    if (w == nullptr) return;
    double sec = 0.0;
    auto* g = timeline->markPoint (sec);
    if (g == nullptr) { showError ("Mark 2", "Put the playhead inside a take first (click the ruler at the top), or press 2 while a take plays."); return; }
    const auto oldTake = w->editTake; const double oldIn = w->editIn, oldOut = w->editOut;
    if (w->editTake != g->id) { w->editTake = g->id; w->editIn = -1.0; }
    w->editOut = sec;
    if (w->editIn >= 0 && w->editIn >= w->editOut) w->editIn = -1.0;
    marksSet (oldTake, oldIn, oldOut);
}

void TakeWindowComponent::toEdit (bool atEditPlayhead, bool insert)
{
    auto* w = def();
    if (w == nullptr) return;
    const bool marksOk = w->findGroup (w->editTake) != nullptr && w->editIn >= 0.0 && w->editOut > w->editIn;
    if (marksOk && app.project.findEdit (w->targetEdit) == nullptr)        // the first piece sent from this window: the edit does not exist yet, so it gets its name now
    {
        auto* aw = new juce::AlertWindow ("Name the edit", "This is the first piece you send from \"" + w->name + "\".\nWhat should the edit be called?", juce::MessageBoxIconType::QuestionIcon, place::anchor());
        aw->addTextEditor ("name", w->name + " - EDIT", "Edit name");
        aw->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton ("Close", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        auto safe = juce::Component::SafePointer<TakeWindowComponent> (this);
        aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw, atEditPlayhead, insert] (int r)
        {
            if (r == 1 && safe != nullptr)
                if (auto* w2 = safe->def())
                    if (safe->app.project.findEdit (w2->targetEdit) == nullptr)
                    {
                        auto nm = aw->getTextEditorContents ("name").trim();
                        if (nm.isEmpty()) nm = w2->name + " - EDIT";
                        auto& e = safe->app.project.addEdit (nm, safe->windowId);
                        w2->targetEdit = e.id;
                        safe->app.project.changed();
                        safe->sendToEdit (atEditPlayhead, insert);
                    }
            delete aw;
        }), false);
        return;
    }
    sendToEdit (atEditPlayhead, insert);
}

void TakeWindowComponent::sendToEdit (bool atEditPlayhead, bool insert)
{
    juce::Uuid editId;
    auto err = app.copyMarkedToEdit (windowId, atEditPlayhead, &editId, insert);
    if (err.isNotEmpty()) { showError ("To edit", err); return; }
    // You stay in this window: send all the takes you want, then go and edit. The edit window is never opened, restored or raised by this; it just
    // picks the new material up from the project whenever it is open.
    if (app.showEditBehind) app.showEditBehind (editId, this);
}

void TakeWindowComponent::togglePlay()
{
    if (app.isPlaying()) { app.stopPlayback (true); return; }
    auto* w = def();
    if (w == nullptr) return;
    if (loopToggle.getToggleState())                                    // loop on and an area marked: go round it
    {
        juce::Uuid lt; double li = 0.0, lo = 0.0;
        if (markedRange (lt, li, lo)) { const auto err = playLoop (lt, li, lo); if (err.isNotEmpty()) showError ("Play", err); return; }
        app.setNotice ("Loop is on, but no area is marked (marks 1 and 2): playing normally.");
    }
    // the whole window plays from the playhead, wherever it is: over a take, in a gap, or after the last take (silent, it just carries on)
    auto err = app.playTakeWindow (windowId, w->playheadSeconds);
    if (err.isNotEmpty()) showError ("Play", err);
}

bool TakeWindowComponent::markedRange (juce::Uuid& take, double& in, double& out) const
{
    auto* w = app.project.findTakeWindow (windowId);
    if (w == nullptr) return false;
    const bool useEdit = w->findGroup (w->editTake) != nullptr && w->editIn >= 0;
    take = w->editTake; in = w->editIn; out = w->editOut; (void) useEdit;
    return w->findGroup (take) != nullptr && in >= 0 && out > in;
}

void TakeWindowComponent::toggleLoop()
{
    loopToggle.setToggleState (! loopToggle.getToggleState(), juce::dontSendNotification);
    loopChanged();
}

int TakeWindowComponent::deskActState (const juce::String& what) const
{
    if (what == "mark1" || what == "mark2" || what == "align") return 0;
    if (what == "search")  return searchBar > 0 ? 1 : 0;
    if (what == "markers") { auto* w = def(); return w != nullptr && w->showMarkers ? 1 : 0; }
    return -1;
}

void TakeWindowComponent::deskAct (const juce::String& what)
{
    if (what == "mark1") editMarkIn();
    else if (what == "mark2") editMarkOut();
    else if (what == "align") { if (app.showAlign) app.showAlign (false, windowId); }
    else if (what == "search") toggleBarSearch();
    else if (what == "markers") markersToggle.triggerClick();
}

void TakeWindowComponent::loopChanged()
{
    const bool on = loopToggle.getToggleState();
    const bool mine = app.isPlaying() && ! app.engine.isRecording() && app.playInfo.kind == AppContext::PlayInfo::Kind::Take && app.playInfo.windowId == windowId;
    juce::Uuid take; double in = 0.0, out = 0.0;
    if (on && ! markedRange (take, in, out)) { app.setNotice ("Loop: mark an area first (marks 1 and 2, or [P] for a whole take): the loop plays the area between them."); return; }
    if (! mine) return;
    if (on) { const auto err = playLoop (take, in, out); if (err.isNotEmpty()) showError ("Play", err); }
    else app.engine.releasePlaybackLoop();                               // switched off: plays straight on past mark 2, through the window
}

juce::String TakeWindowComponent::playLoop (const juce::Uuid& take, double in, double out)
{
    // on the window's own timeline (like Play), so that switching Loop off carries on through the window as Play would
    auto* w = def();
    auto* g = w != nullptr ? w->findGroup (take) : nullptr;
    if (g == nullptr) return "That take no longer exists";
    return app.playTakeWindow (windowId, g->startSeconds + in, g->startSeconds + out, take);
}

void TakeWindowComponent::openBounce()
{
    auto* w = def();
    if (w == nullptr || ! app.showBounce) return;
    BounceContext c;
    c.kind = BounceContext::Kind::Take; c.id = windowId;
    for (auto& g : w->groups) if (timeline->isTakeSelected (g.id)) c.selected.push_back (g.id);     // only takes that still exist
    const auto takeId = (! w->editTake.isNull()) ? w->editTake : w->cursorTake;
    if (c.selected.size() > 1) c.defaultName = w->name;                                              // each file then gets " - take NNN"
    else if (c.selected.size() == 1) { if (auto* g = w->findGroup (c.selected[0])) c.defaultName = w->name + " - take " + pad3 (g->number); }
    else if (auto* g = w->findGroup (takeId)) c.defaultName = w->name + " - take " + pad3 (g->number);
    else if (! w->groups.empty()) c.defaultName = w->name;                                           // nothing picked: still open it, 'All takes' works
    else { showError ("Bounce Out", "There are no takes in this window yet."); return; }
    app.showBounce (c);
}

juce::Uuid TakeWindowComponent::scoreEdit (bool make)
{
    auto* w = def();
    if (w == nullptr) return {};
    if (auto* e = app.project.findEdit (w->targetEdit)) return e->id;
    if (! make) return {};
    auto& e = app.project.addEdit (w->name + " - EDIT", windowId);      // (as openEditWindow makes it)
    w->targetEdit = e.id;
    app.project.changed();
    app.setNotice ("The edit \"" + e.name + "\" was made for this window's takes: the score goes with it (and with its edit window's PDF key).");
    return e.id;
}

void TakeWindowComponent::openEditWindow()
{
    auto* w = def();
    EditDef* e = w != nullptr ? app.project.findEdit (w->targetEdit) : nullptr;
    if (e == nullptr)
    {
        e = &app.project.addEdit ((w ? w->name : juce::String ("Piece")) + " - EDIT", windowId);
        if (w) w->targetEdit = e->id;
        app.project.changed();
    }
    if (app.showEdit) app.showEdit (e->id);
}

double TakeWindowComponent::transportNow() const
{
    auto* w = def();
    if (w == nullptr) return 0.0;
    if (app.isPlaying() && app.playInfo.kind == AppContext::PlayInfo::Kind::Take && app.playInfo.windowId == windowId && app.playInfo.windowTimeline)
        return juce::jmax (0.0, app.playheadSeconds());
    return w->playheadSeconds;
}

void TakeWindowComponent::goTo (double seconds)
{
    auto* w = def();
    if (w == nullptr || app.engine.isRecording()) return;
    seconds = juce::jmax (0.0, seconds);
    w->setPlayhead (seconds);
    if (app.isPlaying() && app.playInfo.kind == AppContext::PlayInfo::Kind::Take && app.playInfo.windowId == windowId)
    {
        const auto err = app.playTakeWindow (windowId, seconds);
        if (err.isNotEmpty()) showError ("Play", err);
    }
    app.project.changed();
    if (timeline != nullptr) timeline->scrollTo (seconds);
}

void TakeWindowComponent::goToEnd() { if (auto* w = def()) goTo (w->endSeconds()); }

void TakeWindowComponent::transportKey (AppContext::TransportKey k)
{
    using K = AppContext::TransportKey;
    switch (k)
    {
        case K::Start:    goTo (0.0); break;
        case K::Back:     jumpBy (-5.0); break;
        case K::PlayStop: togglePlay(); break;
        case K::Forward:  jumpBy (5.0); break;
        case K::End:      goToEnd(); break;
    }
}

void TakeWindowComponent::nudgeCursor (double seconds)
{
    auto* w = def();
    if (w == nullptr) return;
    w->setPlayhead (w->playheadSeconds + seconds);
    app.project.changed();
}

bool TakeWindowComponent::keyPressed (const juce::KeyPress& k)
{ BusyLabel busyLabelHere ("a key pressed in a take window");
    if (k == juce::KeyPress::escapeKey && takeversions::of (app, windowId) != nullptr)      // 4.2.7: Esc clears the other versions' blue boxes
    {
        takeversions::clear (app, windowId);
        return true;
    }
    {   // Ctrl + A: select every take (then Ctrl + Shift + drag moves all their clips on a track onto another track)
        const auto km = k.getModifiers();
        if ((km.isCtrlDown() || km.isCommandDown()) && ! km.isAltDown() && ! km.isShiftDown() && (k.getKeyCode() == 'A' || k.getKeyCode() == 'a')) { timeline->selectAllTakes(); return true; }
        // B: the bars and notes box of the take clicked last, also the one being recorded (3.8.0 Ctrl+B; 3.17.1 B alone - Ctrl+B is now the meter bridge);
        // Shift + B: the take chart
        if (! km.isAnyModifierKeyDown() && (k.getKeyCode() == 'B' || k.getKeyCode() == 'b')) { timeline->openBarsForClicked(); return true; }
        if (km.isShiftDown() && ! km.isCtrlDown() && ! km.isCommandDown() && ! km.isAltDown() && (k.getKeyCode() == 'B' || k.getKeyCode() == 'b')) { toggleTakeChart(); return true; }
        // 3.21.0: N - the OUT Bar of the take being recorded (or the last one); V while recording - the bars of the take before it, at once
        if (! km.isAnyModifierKeyDown() && (k.getKeyCode() == 'N' || k.getKeyCode() == 'n')) { timeline->openOutBar(); return true; }
        if (! km.isAnyModifierKeyDown() && (k.getKeyCode() == 'V' || k.getKeyCode() == 'v')) { timeline->copyPreviousBars(); return true; }
        if (k == juce::KeyPress::escapeKey && chart != nullptr) { closeTakeChart(); return true; }
    }
    const auto c = juce::CharacterFunctions::toLowerCase (k.getTextCharacter());
    if (k == juce::KeyPress::spaceKey)                                  // Space plays (or stops playing) from the playhead. A recording is stopped by AppContext,
    {                                                                   // which watches Space itself, from whichever window
        if (spaceIsForRecording()) return true;
        togglePlay(); return true;
    }
    if (c == 'r' && ! k.getModifiers().isAnyModifierKeyDown())          // R starts recording into this window (AppContext may already have done it: then nothing more happens)
    {
        if (! app.engine.isRecording()) app.toggleRecord (windowId);
        return true;
    }
    if (k == juce::KeyPress::homeKey) { goTo (0.0);  return true; }
    if (k == juce::KeyPress::endKey)  { goToEnd();   return true; }
    if (c == 'p')                       { markWholeSelected(); return true; }
    if (c == 'd' && ! k.getModifiers().isAnyModifierKeyDown()) { timeline->toggleDud(); return true; }
    if (c == 'l' && ! k.getModifiers().isAnyModifierKeyDown()) { loopToggle.setToggleState (! loopToggle.getToggleState(), juce::dontSendNotification); loopChanged(); return true; }
    if (c == 'c' && ! k.getModifiers().isAnyModifierKeyDown()) { timeline->centreOnPlayhead(); return true; }
    if (c == 'j' && ! k.getModifiers().isCtrlDown() && ! k.getModifiers().isCommandDown() && ! k.getModifiers().isAltDown()) { jumpToSamePlace (! k.getModifiers().isShiftDown()); return true; }     // J / Shift + J: the same place in the next / previous take (3.4.0)
    if (c == '.' || c == '>')           { app.changeWaveZoom (1.4f);        return true; }     // . bigger waveforms
    if (c == ',' || c == '<')           { app.changeWaveZoom (1.0f / 1.4f); return true; }     // , smaller
    if (isShiftFour (k))                { toEdit (true, true); return true; }                   // Shift + 4: the same, but an INSERT (the rest of the edit moves later)
    // 3.58.0 (it did nothing in the take window): Enter opens ReTouch, DeClick & Denoise for the part between marks 1 and 2 - or the take selected
    // whole - as it does in the edit window. (KeyPress == a key code: no modifier held.)
    if (k == juce::KeyPress::returnKey)
    {
        auto* w = def();
        const bool marked = w != nullptr && w->findGroup (w->editTake) != nullptr && w->editIn >= 0.0 && w->editOut > w->editIn;
        if (! marked && timeline->selectedTakes.empty()) return false;
        if (repairButton.onClick) repairButton.onClick();
        return true;
    }
    if (! k.getModifiers().isAnyModifierKeyDown())
    {
        if (c == '0' || k.getKeyCode() == juce::KeyPress::numberPad0)        // 4.0.0: this window's tempo map click, on / off (recording or not; it never stops a recording)
        {
            juce::String why; app.toggleTempoClick (windowId, &why);
            if (why.isNotEmpty()) app.setNotice (why);
            return true;
        }
        if (c == '1') { editMarkIn();  return true; }
        if (c == '2') { editMarkOut(); return true; }
        if (c == '9' && ! k.getModifiers().isAnyModifierKeyDown()) { timeline->addBarMarkAtPlayhead(); return true; }      // 4.2.11: a bar mark at the playhead (BarStrip.h)
        if (c == '5') { if (auto* w5 = def()) { const auto oldTake = w5->editTake; const double oldIn = w5->editIn, oldOut = w5->editOut; const bool rows = ! w5->editTracks.empty(); w5->editTake = juce::Uuid::null(); w5->editIn = w5->editOut = -1.0; w5->editTracks.clear(); marksSet (oldTake, oldIn, oldOut); if (rows) timeline->repaint(); } return true; }     // 5: take both Edit flags away
        if (c == '3') { toEdit (false); return true; }
        if (c == '4') { toEdit (true);  return true; }                  // 4: put it at the edit's playhead over the same length of what is there
    }
    // Right = zoom in, Left = zoom out (time). Shift + arrow nudges the cursor instead.
    {   // (KeyPress == a key code is false whenever a modifier is held: Shift + arrow has to be asked for by its code, or it never arrives here)
        const auto km = k.getModifiers();
        const bool onlyShift = km.isShiftDown() && ! km.isCtrlDown() && ! km.isCommandDown() && ! km.isAltDown();
        if (onlyShift && k.getKeyCode() == juce::KeyPress::leftKey)  { nudgeCursor (-0.01); return true; }
        if (onlyShift && k.getKeyCode() == juce::KeyPress::rightKey) { nudgeCursor (0.01);  return true; }
    }
    if (k == juce::KeyPress::leftKey)   { timeline->zoom (1.0 / 1.4); return true; }
    if (k == juce::KeyPress::rightKey)  { timeline->zoom (1.4);       return true; }
    // Up = all tracks smaller, Down = all tracks bigger (8 steps)
    if (k == juce::KeyPress::upKey)     { timeline->changeHeightLevel (-1); return true; }
    if (k == juce::KeyPress::downKey)   { timeline->changeHeightLevel (+1); return true; }
    return false;
}

void TakeWindowComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    const auto t0 = paintprof::enabled() ? juce::Time::getMillisecondCounterHiRes() : 0.0;
    fillSendBox(); repaint();
    barMap.repaint();
    if (paintprof::enabled()) paintprof::paintDone ("take window change", juce::Time::getMillisecondCounterHiRes() - t0);
}

void TakeWindowComponent::timerCallback()
{ BusyLabel busyLabelHere ("a take window's head keeping up (its timer)");
    if (auto* fc = juce::Component::getCurrentlyFocusedComponent(); fc != nullptr && isParentOf (fc)) app.setTransportHandler (this, [this] { togglePlay(); });   // the Stream Deck's Play uses the window you last worked in
    if (shownNames != IconButton::showNames()) resized();        // (4.1.0: Project menu > Names on buttons was switched)
    if (usedToggle.getToggleState() != app.usedOverlayOn()) usedToggle.setToggleState (app.usedOverlayOn(), juce::dontSendNotification);     // (switched in another take window)
    {   // the key's tooltip: what the overlay is doing for this window
        const auto st = app.usedParts.stateOf (windowId);
        const int sig = ! app.usedOverlayOn() ? -2 : app.recMode() ? -3 : st.pieces * 1000003 + st.waiting * 1009 + st.searching;
        if (sig != usedWordsFor)
        {
            usedWordsFor = sig;
            juce::String tip ("Used: green over the parts of the takes whose music is already in the edit.");
            if (sig == -2) tip << " Off.";
            else if (sig == -3) tip << " Held while Rec is on.";
            else if (st.pieces == 0) tip << " Nothing from this window is in its edit yet.";
            else
            {
                tip << " " << st.pieces << (st.pieces == 1 ? " stretch" : " stretches") << " of these takes in the edit";
                if (st.searching > 0) tip << "; " << st.searching << (st.searching == 1 ? " take" : " takes") << " still to compare";
                if (st.waiting > 0) tip << "; " << st.waiting << " still to be analysed first";
                if (st.searching == 0 && st.waiting == 0) tip << ": all compared";
                tip << ".";
            }
            usedToggle.setWords ("Used", tip);
        }
    }
    if (shownUsedGen != app.usedParts.gen()) { shownUsedGen = app.usedParts.gen(); if (timeline != nullptr) timeline->repaint(); }      // (4.2.9: the already-used overlay has more, or less, to show)
    if (shownMusicGen != app.musicGen) { shownMusicGen = app.musicGen; if (timeline != nullptr) timeline->repaint(); }      // (4.2.0: a take's music was found, or the finder switched)
    smartBox.update();                                           // (4.2.4: its tick and its bar)
    if (seenGoTo != app.takeGoToGen)                             // 4.2.7: "Go to this one" in the other versions' list - there, with marks 1 and 2 on it
    {
        seenGoTo = app.takeGoToGen;
        if (app.takeGoTo.windowId == windowId)
            if (auto* w = def())
                if (auto* g = w->findGroup (app.takeGoTo.takeId); g != nullptr && ! app.engine.isRecording())
                {
                    w->editTake = g->id; w->editTracks.clear();
                    w->editIn = juce::jlimit (0.0, g->lengthSeconds(), app.takeGoTo.from); w->editOut = juce::jlimit (w->editIn, g->lengthSeconds(), app.takeGoTo.to);
                    app.project.markDirtyForUndo();                               // (4.2.10: marks moved - saved, and an undo step like any other change to them)
                    goTo (g->startSeconds + w->editIn);
                }
    }
    const bool rec = app.engine.isRecording();
    if (auto* tw = dynamic_cast<juce::TopLevelWindow*> (getTopLevelComponent())) if (tw->isActiveWindow() && ! app.engine.isRecording()) app.recordTarget = windowId;
    if (const bool lit = app.tempoClickRunning (windowId); lit != tempoMapLit) { tempoMapLit = lit; tempoMapButton.setToggleState (lit, juce::dontSendNotification); }      // (4.0.0: lit while its click plays)
    { int n = 1; const bool r = app.takeBoxInfo (n); if (auto* d = def(); d != nullptr && ! r) n = d->nextNumber; takeBox.set (r, n); }
    const bool hereRec = rec && def() != nullptr && def()->findGroup (app.engine.currentTakeId()) != nullptr;
    {   // (3.69.0: the keys in use - HotKeys)
        auto& km = keymap::KeyMap::get();
        const auto stopKey = km.current ("Everywhere", keymap::parse ("Space")), recKey = km.current ("Take window", keymap::parse ("R"));
        recordButton.setButtonText (rec ? (stopKey.valid() ? "STOP [" + keymap::describe (stopKey) + "]" : juce::String ("STOP"))
                                        : (recKey.valid() ? "REC [" + keymap::describe (recKey) + "]" : juce::String ("REC")));
    }
    if (playheadMode.getToggleState() != app.playheadFollows) playheadMode.setToggleState (app.playheadFollows, juce::dontSendNotification);
    if (waveColourBtn.getToggleState() != app.waveColourOn (windowId)) { waveColourBtn.setToggleState (app.waveColourOn (windowId), juce::dontSendNotification); repaint(); }
    if (tuningBtn.getToggleState() != app.tuningShow) tuningBtn.setToggleState (app.tuningShow, juce::dontSendNotification);      // (3.63.0)
    if (shownKnock != knockweight::level().load()) { shownKnock = knockweight::level().load(); waveColourBtn.repaint(); }     // (3.61.0: its dots)
    if (waveCompressBtn.getToggleState() != (app.waveCompress[AppContext::waveTake] > 0)) { waveCompressBtn.setToggleState (app.waveCompress[AppContext::waveTake] > 0, juce::dontSendNotification); repaint(); }
    if (app.windowIsOpen)                                                   // (3.72.0: the PDF key is lit while its score is open)
    {
        const auto se = scoreEdit (false);
        const bool on = ! se.isNull() && app.windowIsOpen (score::windowKey (se));
        if (scoreButton.getToggleState() != on) scoreButton.setToggleState (on, juce::dontSendNotification);
    }
    if (hereRec) { recStart = def()->findGroup (app.engine.currentTakeId()) != nullptr ? def()->findGroup (app.engine.currentTakeId())->startSeconds : recStart; wasRecordingHere = true; }
    else if (wasRecordingHere && ! rec)                                 // a recording just ended: park the playhead at the start of that take, so Space reviews it
    {
        wasRecordingHere = false;
        if (auto* w = def()) { w->setPlayhead (recStart); app.project.changed(); }
    }
    recordButton.setEnabled (! rec || hereRec);
    clock.setSampleRate (app.engine.getSampleRate());
    {
        juce::String st;
        if (hereRec)
        {
            if (const auto problem = app.engine.recordingProblem(); problem.isNotEmpty()) st = "RECORDING HAS STOPPED REACHING THE DISK - " + problem;
            else if (! app.engine.isRunning() || app.quietSeconds >= 2) st = "AUDIO DEVICE STOPPED - no sound is reaching the take";       // (3.1.5: the main window's status line says the same)
            else if (app.engine.overruns() > 0) st = "DISK OVERRUN - " + lostText (app.engine.samplesLost(), app.engine.getSampleRate()) + " of audio lost (silence in its place)";
        }
        statusLabel.setText (st, juce::dontSendNotification);
        statusLabel.setVisible (st.isNotEmpty()); markLabel.setVisible (st.isEmpty());          // (they share the line under the boxes: a problem comes first)
    }
    playButton.setButtonText (app.isPlaying() ? "Stop [Space]" : "Play [Space]");

    juce::String m;
    juce::StringArray tip;                                        // 3.65.0: the hover box - all of it written out, and the lengths
    if (auto* w = def())
    {
        auto fmt = [] (double v) { return v >= 0 ? formatTimeShort (v, 3) : juce::String ("--"); };
        auto len = [] (const TakeGroup& g) { return formatTimeShort (g.lengthSeconds(), 3); };
        if (overdubBox.getToggleState() != w->overdub) overdubBox.setToggleState (w->overdub, juce::dontSendNotification);
        const TakeGroup* shownTake = nullptr;
        if (auto* ge = w->findGroup (w->editTake))
        {
            shownTake = ge;
            const bool both = w->editIn >= 0 && w->editOut > w->editIn;
            // 3.65.0 (asked for on 24 November 2026): the take's length after its name, and Mark 1 to Mark 2 as a time like the marks ("(37.12 s)" before)
            m = "EDIT " + w->displayName (*ge) + " (" + len (*ge) + " long):  Mark 1 " + fmt (w->editIn) + "   Mark 2 " + fmt (w->editOut)
                + (both ? "   (1 to 2: " + formatTimeShort (w->editOut - w->editIn, 3) + ")" : juce::String());
            tip.add ("EDIT " + w->displayName (*ge));
            tip.add ("Take length:  " + len (*ge));
            tip.add ("Mark 1:  " + fmt (w->editIn) + "      Mark 2:  " + fmt (w->editOut));
            tip.add ("Mark 1 to Mark 2:  " + (both ? formatTimeShort (w->editOut - w->editIn, 3) : juce::String ("(set both marks)")));
        }
        else if (auto* gc = w->findGroup (w->cursorTake))
        {
            shownTake = gc;
            m = "Playhead: " + w->displayName (*gc) + " (" + len (*gc) + " long)  " + formatTimeShort (w->cursorSeconds, 3);
            tip.add ("Playhead in " + w->displayName (*gc) + " at " + formatTimeShort (w->cursorSeconds, 3));
            tip.add ("Take length:  " + len (*gc));
        }
        else
        {
            m = "Playhead: " + formatTimeShort (w->playheadSeconds, 3) + "  (between takes)";
            tip.add (m);
        }
        if (timeline != nullptr)                                  // the selected take(s), when not the one above
        {
            int shown = 0, more = 0;
            for (auto& id : timeline->selectedTakes)
                if (auto* g = w->findGroup (id); g != nullptr && g != shownTake)
                {
                    if (shown < 6) { tip.add ("Selected: " + w->displayName (*g) + "  -  " + len (*g) + " long"); ++shown; }
                    else ++more;
                }
            if (more > 0) tip.add ("... and " + juce::String (more) + " more selected");
        }
    }
    markLabel.setText (m, juce::dontSendNotification);
    if (const auto t = tip.joinIntoString ("\n"); t != markLabel.getTooltip()) markLabel.setTooltip (t);
}
} // namespace td


namespace td
{
void TakeWindowComponent::setBarSearch (int bar)
{
    searchBar = bar;
    barMap.searchBar = bar; barMap.repaint();
    if (timeline != nullptr) { timeline->barHighlight = bar; timeline->repaint(); }
    if (bar <= 0) { barSearchButton.setIcon (Icon::Search, "Search for bar"); barSearchButton.setToggleState (false, juce::dontSendNotification); return; }
    int n = 0;
    if (auto* w = app.project.findTakeWindow (windowId))
        for (auto& g : w->groups) if (barsContain (g.barIn, g.barOut, bar)) ++n;
    barSearchButton.setIcon (Icon::Search, "Bar " + juce::String (bar) + ": " + juce::String (n) + (n == 1 ? " take" : " takes") + " (click to clear)");
    app.setNotice ("Bar " + juce::String (bar) + ": " + juce::String (n) + (n == 1 ? " take has it" : " takes have it") + " (framed in blue-green). Click the magnifying glass again to clear.");
    barSearchButton.setToggleState (true, juce::dontSendNotification);
}

void TakeWindowComponent::goToBar (int bar, const juce::Uuid& inTake)
{
    auto* w = def();
    if (w == nullptr || bar <= 0) return;
    setBarSearch (bar);
    // the take to go to: the one asked for (a take's line in the take chart), else the playhead's take if it has the bar, else the first take that has
    // it (duds last)
    const TakeGroup* target = nullptr;
    if (auto* asked = w->findGroup (inTake); asked != nullptr && barsContain (asked->barIn, asked->barOut, bar)) target = asked;
    if (target == nullptr) if (auto* cur = w->takeAt (w->playheadSeconds); cur != nullptr && barsContain (cur->barIn, cur->barOut, bar)) target = cur;
    if (target == nullptr) for (auto& g : w->groups) if (! g.dud && barsContain (g.barIn, g.barOut, bar)) { target = &g; break; }
    if (target == nullptr) for (auto& g : w->groups) if (barsContain (g.barIn, g.barOut, bar)) { target = &g; break; }
    if (target == nullptr) return;
    // where the bar is in the take: spread evenly over the take's bar range (the matching will place it exactly later)
    const int bars = juce::jmax (target->barIn, target->barOut) - target->barIn + 1;
    const double at = target->lengthSeconds() * (double) (bar - target->barIn) / (double) juce::jmax (1, bars);
    goTo (target->startSeconds + at);
}

static juce::Point<int>& takeChartSize() { static juce::Point<int> sz (900, 480); return sz; }      // (the size the take chart was last given: it comes back so)

void TakeWindowComponent::toggleTakeChart()
{
    if (chart != nullptr) { closeTakeChart(); return; }
    if (def() == nullptr) return;
    chart = std::make_unique<TakeChartComponent> (app, windowId);
    juce::Component::SafePointer<TakeWindowComponent> safe (this);
    chart->onGoTo = [safe] (int bar, const juce::Uuid& take) { if (safe != nullptr) safe->goToBar (bar, take); };
    chart->onClose = [safe] { juce::MessageManager::callAsync ([safe] { if (safe != nullptr) safe->closeTakeChart(); }); };      // (not inside its own button's click)
    chart->onDoneTyping = [safe] { if (safe != nullptr && safe->timeline != nullptr) safe->timeline->grabKeyboardFocus(); };
    chart->setSize (takeChartSize().x, takeChartSize().y);
    addAndMakeVisible (chart.get());
    placeTakeChart();
    chart->onResized = [safe]
    {
        if (safe == nullptr || safe->chart == nullptr) return;
        takeChartSize() = { safe->chart->getWidth(), safe->chart->getHeight() };   // (its corner was dragged: kept for next time)
    };
    barMap.chartOpen = true; barMap.repaint();
}

void TakeWindowComponent::checkStep (const juce::String& what)
{
    if (what == "heads") { if (timeline != nullptr) timeline->checkHeads(); return; }       // (4.2.22: the name line and the meter either side of the middle)
    if (what == "keys") { if (timeline != nullptr) timeline->checkKeys(); return; }         // (4.2.28: the box that says what Ctrl / Alt / Shift do)
    if (what == "line-cost") { if (timeline != nullptr) timeline->checkLineCost(); return; } // (4.2.39: what the playing line costs to draw)
    if (! what.startsWith ("chart")) return;
    if (chart == nullptr) toggleTakeChart();
    if (chart != nullptr && what == "chart-zoomed") chart->checkStep();
}

void TakeWindowComponent::placeTakeChart()
{
    if (chart == nullptr) return;
    const int x = barMap.getX(), y = barMap.getBottom();
    const int roomW = juce::jmax (200, getWidth() - x - 4), roomH = juce::jmax (150, getHeight() - y - 4);
    const int w = juce::jlimit (juce::jmin (520, roomW), roomW, chart->getWidth());
    const int h = juce::jlimit (juce::jmin (300, roomH), roomH, chart->getHeight());
    auto keep = std::move (chart->onResized); chart->onResized = nullptr;      // (placing it is not the user resizing it)
    chart->setBounds (x, y, w, h);
    chart->onResized = std::move (keep);
    chart->toFront (false);
}

void TakeWindowComponent::closeTakeChart()
{
    if (chart == nullptr) return;
    chart.reset();
    barMap.chartOpen = false; barMap.repaint();
    if (timeline != nullptr) timeline->grabKeyboardFocus();
}

void TakeWindowComponent::askPieceBars()
{
    auto* w = def();
    if (w == nullptr) return;
    auto* aw = new juce::AlertWindow ("Bars in the piece", "How many bars does " + w->name + " have? The bar strip and the take chart then run from bar 1 to there, "
                                      "so the bars no take has recorded show too. (0 or empty: the strip goes back to red.)", juce::MessageBoxIconType::NoIcon, place::anchor());
    aw->addTextEditor ("bars", w->pieceBars > 0 ? juce::String (w->pieceBars) : juce::String(), "Bars");
    if (auto* te = aw->getTextEditor ("bars")) { te->setInputRestrictions (5, "0123456789"); te->selectAll(); }
    aw->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<TakeWindowComponent> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw] (int r)
    {
        const int bars = juce::jlimit (0, 99999, aw->getTextEditorContents ("bars").trim().getIntValue());
        delete aw;
        if (safe == nullptr || r != 1) return;
        if (auto* d = safe->def(); d != nullptr && d->pieceBars != bars)
        {
            d->pieceBars = bars;
            safe->app.project.changed();                                 // (saved with the window; an undo step; the strip and the chart follow)
        }
        if (safe->timeline != nullptr) safe->timeline->grabKeyboardFocus();
    }));
    if (auto* te = aw->getTextEditor ("bars")) te->grabKeyboardFocus();
}

void TakeWindowComponent::jumpToSamePlace (bool forward)
{
    auto* w = def();
    if (w == nullptr) return;
    if (app.engine.isRecording()) { app.setNotice ("Stop recording first."); return; }
    const double now = transportNow();
    const TakeGroup* cur = w->takeAt (now);
    if (cur == nullptr) { app.setNotice ("Put the playhead in a take first: J finds the same place in the next take, Shift + J in the one before."); return; }
    if (app.takeMatchingUnavailable (windowId, "J (the same place in another take)")) return;             // (3.18.0: switched on per take window)
    const double inTake = now - cur->startSeconds;
    auto fpA = app.takeMatch.fingerprintFor (cur->id);
    if (fpA == nullptr)
    {
        const auto st = app.takeMatch.statusOf (cur->id);
        app.setNotice (st.state == TakeMatchService::State::Analysing ? "This take is still being analysed (" + juce::String (juce::roundToInt (st.progress * 100.0f)) + " %): try again in a moment."
                     : st.state == TakeMatchService::State::NoAudio || st.state == TakeMatchService::State::Failed ? "This take cannot be matched: " + st.why + "."
                     : app.recMode() ? juce::String ("This take is not analysed yet, and take matching is held while Rec is on: switch Rec off to let it carry on.")
                     : app.takeMatch.isPaused() ? juce::String ("This take is not analysed yet, and take matching is paused: resume it with the MATCHING box in the main window.")
                     : juce::String ("This take is waiting to be analysed: try again in a moment."));
        return;
    }
    // the other takes in timeline order, from the next (or the one before) outwards; duds are passed over
    std::vector<const TakeGroup*> order;
    for (auto& g : w->groups) order.push_back (&g);
    std::sort (order.begin(), order.end(), [] (const TakeGroup* x, const TakeGroup* y) { return x->startSeconds < y->startSeconds; });
    size_t at = 0;
    for (size_t i = 0; i < order.size(); ++i) if (order[i] == cur) at = i;
    juce::StringArray skipped; int waiting = 0;
    for (size_t step = 1; step < order.size(); ++step)
    {
        const long idx = forward ? (long) at + (long) step : (long) at - (long) step;
        if (idx < 0 || idx >= (long) order.size()) break;
        const auto* cand = order[(size_t) idx];
        if (cand->dud) continue;
        auto fpB = app.takeMatch.fingerprintFor (cand->id);
        if (fpB == nullptr) { ++waiting; continue; }
        auto al = app.takeMatch.alignmentFor (cur->id, cand->id);
        if (al == nullptr) { ++waiting; continue; }
        const auto m = takematch::locate (*al, inTake);
        if (m.found)
        {
            goTo (cand->startSeconds + m.seconds);
            app.setNotice (w->displayName (*cand) + ": the same place as in " + w->displayName (*cur) + " (match " + juce::String (juce::roundToInt (m.confidence * 100.0)) + " %)"
                           + (skipped.isEmpty() ? juce::String() : "; passed over " + skipped.joinIntoString (", ")));
            return;
        }
        skipped.add (w->displayName (*cand) + " (" + m.why + ")");
    }
    const juce::String held = app.recMode() ? " - held while Rec is on" : app.takeMatch.isPaused() ? " - take matching is paused" : "";      // (3.18.0)
    if (skipped.isEmpty() && waiting == 0) app.setNotice (forward ? "No take after this one to jump to." : "No take before this one to jump to.");
    else app.setNotice ("No " + juce::String (forward ? "later" : "earlier") + " take has this place" + (waiting > 0 ? " yet (" + juce::String (waiting) + (waiting == 1 ? " take is" : " takes are") + " still to be analysed" + held + ")" : juce::String())
                        + (skipped.isEmpty() ? juce::String (".") : ": " + skipped.joinIntoString ("; ") + "."));
}

void TakeWindowComponent::toggleBarSearch()
{
    if (searchBar > 0) { setBarSearch (0); return; }
    auto* aw = new juce::AlertWindow ("Search for bar", "Which bar do you need? Every take that contains it will be framed.", juce::MessageBoxIconType::NoIcon, place::anchor());
    aw->addTextEditor ("bar", {}, "Bar");
    if (auto* te = aw->getTextEditor ("bar")) te->setInputRestrictions (5, "0123456789");
    aw->addButton ("Search", 1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Close", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<TakeWindowComponent> safe (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([safe, aw] (int r)
    {
        const int bar = aw->getTextEditorContents ("bar").trim().getIntValue();
        delete aw;
        if (safe != nullptr && r == 1 && bar > 0) safe->setBarSearch (bar);
    }));
    if (auto* te = aw->getTextEditor ("bar")) te->grabKeyboardFocus();
}
} // namespace td
