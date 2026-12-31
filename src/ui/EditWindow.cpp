#include "WaveDraw.h"
#include "XfadeWave.h"
#include "EditWindow.h"
#include "PaintProfile.h"
#include <set>
#include <map>
#include <limits>
#include <optional>
#include "FixTools.h"
#include "RxLink.h"
#include "RetimerWindow.h"
#include "ColourPicker.h"
#include "VolumeDialog.h"
#include "MarkerStrip.h"
#include "FeedbackUi.h"
#include "HeldPicture.h"
#include "../core/EditVersions.h"
#include "../core/AudioFormats.h"
#include "../core/TextBytes.h"
#include "ClipName.h"
#include "DirtyRuns.h"
#include "BarStrip.h"
#include "TuningLine.h"
#include "Video.h"
#include "KeyMap.h"
#include "TrackHead.h"
#include "../core/Playback.h"

namespace td
{
/** 3.39.0, the Atmos pass (EditWindowComponent::playAtmosPass): how long before the edit's first sound the pass starts (the Composer must see the play
    position before its in-point; its Beams settle), and how long after its last it goes on (the reverbs ring out, and the position passes the out-point). */
static constexpr double kAtmosLeadSeconds = 3.0, kAtmosTailSeconds = 10.0;

/** How many different takes the edit is made from (a take used in several pieces counts once; so does a take that was fixed or retimed in places:
    a retimed piece has a take id of its own, 2.103, but its take's window and name). */
static int takesInEdit (const EditDef& e)
{
    std::set<juce::String> t;
    for (auto& r : e.regions) t.insert (r.windowId.toString() + "|" + r.takeName.upToFirstOccurrenceOf (" (", false, false));
    return (int) t.size();
}
static constexpr int kInsH = 14;                                           // the strip with the flag that shows where the next take goes
static constexpr int kLaneH = 38;                                          // the pieces' banners (and a version's lane in the versions strip)
// (the top band: the marker strip, then the feedback strip (14), then the insert flag, then the ruler - 3.35.1: its times on a line of their own, above
//  the edit points' numbers, which hid them. 3.72.0: the first two can be folded away, so their heights are the timeline's own: EditTimeline::refreshBand)
static int kNameW = 210;                        // width of the track-name column (drag its right edge to change it; shared by all edit windows)

/** 3.51.0: what the editor's own notes need (FeedbackUi.h): the name they are signed with, kept in the program's settings for every project. */
static feedbackui::EditorHand editorHand (AppContext& app, juce::Component* over, int versionNow)
{
    feedbackui::EditorHand h;
    h.version = versionNow;
    auto* a = &app;                                                        // (the application's: it outlives every window)
    h.name = [a] { auto* st = a->props.getUserSettings(); return st != nullptr ? st->getValue ("editorName") : juce::String(); };
    h.setName = [a] (const juce::String& n) { if (auto* st = a->props.getUserSettings()) if (st->getValue ("editorName") != n) { st->setValue ("editorName", n); a->props.saveIfNeeded(); } };
    h.over = over;
    return h;
}
/** Who wrote the comment with this key, in any version of the edit: "Sarah (Edit 1)". Empty when it is not there any more. */
static juce::String commentWriter (const EditDef& live, const juce::String& key)
{
    for (int n = 1; n <= live.versionNumber(); ++n)
        if (auto* ve = live.versionEdit (n))
            for (auto& f : ve->feedback)
                if (f.key == key) return (f.who.isNotEmpty() ? f.who : juce::String ("someone")) + " (Edit " + juce::String (n) + ")";
    return {};
}

/** 4.2.24: where a title is written in the name strip above the tracks. 'strip' is the piece's stretch of it, 'visibleLeft' where the timeline
    begins on the screen (the right-hand edge of the names column). The title starts 6 px into the strip - or, when the piece begins to the
    left of what is shown, 6 px into the VIEW, so it can always be read while any of its piece is in view (as the file names in the rows
    are: clipname::draw). It never runs past the end of its own strip. */
static juce::Rectangle<int> stripTitleBox (juce::Rectangle<int> strip, int visibleLeft)
{
    auto b = strip.reduced (6, 0);
    if (b.getX() < visibleLeft + 6) b.setLeft (juce::jmin (visibleLeft + 6, b.getRight()));
    return b;
}

class EditTimeline : public juce::Component, public juce::TooltipClient, private juce::ChangeListener, private juce::Timer
{
public:
    EditTimeline (AppContext& a, const juce::Uuid& eid, juce::Viewport& vp)
        : app (a), editId (eid), viewport (vp)
    {
        refreshBand();                                  // (3.72.0: nothing folded until the window gives the timeline its folds)
        td::registerAudioFormats (formatManager);
        setWantsKeyboardFocus (true);
        startTimerHz (30);
        app.project.addChangeListener (this);
        xfadeWaves.onReady = [this] { repaint(); };                                    // 3.45.0: a crossfade's mix has been worked out
    }
    ~EditTimeline() override { juce::Desktop::getInstance().removeGlobalMouseListener (&guideDeselect); app.project.removeChangeListener (this); }

    double pixelsPerSecond = 12.0;
    int rowH = 52;                              // height of one track row (changed with the up / down arrow keys)
    juce::Uuid selectedRegion = juce::Uuid::null();
    /** Where edit point k stands on the timeline (k = 0 start of the first piece, k = n end of the last): the middle of the crossfade, or of the gap. */
    static juce::int64 editPointSample (const EditDef& e, int k)
    {
        const int n = (int) e.regions.size();
        if (n == 0) return 0;
        if (k <= 0) return (e.regions.front().fadeInBegin() + e.regions.front().fadeInFinish()) / 2;           // the middle of the fade, wherever it has been moved to
        if (k >= n) return (e.regions.back().fadeOutBegin() + e.regions.back().fadeOutFinish()) / 2;
        return (e.regions[(size_t) k - 1].fadeOutFinish() + e.regions[(size_t) k].fadeInBegin()) / 2;
    }
    juce::Uuid moveRegion;                     // the piece that Ctrl + click selected whole: it can be dragged sideways (until another click elsewhere)
    std::vector<juce::Uuid> selectedRegions;   // the pieces selected for Bounce Out (Ctrl + click adds more)
    bool isSelected (const juce::Uuid& id) const { return std::find (selectedRegions.begin(), selectedRegions.end(), id) != selectedRegions.end() || id == selectedRegion; }
    int selectedJoin = -1;                 // the selected edit point: 0 = the start of the edit, k = the join before regions[k], n = the end of the edit; -1 = none
    bool slipLeft = false, slipRight = false, shuffleMode = false;
    // ---- 3.35.0: glue mode (the glue button, F3): a click on a snip glues its two sides back together; the snips are lit and the cursor is the glue pot
    bool glueMode = false;
    int glueHover = -1;                    // (the snip under the mouse in glue mode)
    std::function<void (int)> onGlue;      // glues the snip at join k (the window does it: EditWindowComponent::glueSnip)
    void setGlueMode (bool on)
    {
        if (on == glueMode) return;
        glueMode = on; glueHover = -1;
        setMouseCursor (on ? glueCursor() : juce::MouseCursor::NormalCursor);
        repaint();
    }
    static juce::MouseCursor glueCursor()
    {
        static const juce::MouseCursor c = []
        {
            juce::Image im (juce::Image::ARGB, 28, 28, true);
            { juce::Graphics g (im); drawIcon (g, Icon::Glue, juce::Rectangle<float> (0, 0, 28, 28)); }
            return juce::MouseCursor (im, 5, 5);                       // (the hot spot: the tip of the nozzle)
        }();
        return c;
    }
    /** The snip a click at p means: its flag or line within 10 pixels, or a point inside its crossfade. -1 = none there. */
    int snipNear (const EditDef& ed, juce::Point<int> p, double rate) const
    {
        int best = -1; double bestD = 10.5;
        for (int k = 1; k < (int) ed.regions.size(); ++k)
        {
            if (! ed.isSnipJoin (k)) continue;
            const auto& a = ed.regions[(size_t) k - 1]; const auto& b = ed.regions[(size_t) k];
            double d = std::abs ((double) xOf ((double) editPointSample (ed, k) / rate) - p.x);
            const int x0 = xOf ((double) juce::jmin (a.fadeOutBegin(), b.fadeInBegin()) / rate), x1 = xOf ((double) juce::jmax (a.fadeOutFinish(), b.fadeInFinish()) / rate);
            if (p.x >= x0 - 1 && p.x <= x1 + 1) d = juce::jmin (d, 0.5);
            if (d < bestD) { bestD = d; best = k; }
        }
        return best;
    }
    /** Right-click on a snip's flag: Remove snip (glue), or open it in the Trim window. */
    void showSnipMenu (const EditDef& ed, int k)
    {
        if (! ed.isSnipJoin (k)) return;
        const auto bid = ed.regions[(size_t) k].id;
        juce::PopupMenu m;
        m.addSectionHeader ("Snip (F1)");
        m.addItem (1, "Remove snip (glue it back together)");
        m.addItem (2, "Open it in the Trim window");
        juce::Component::SafePointer<EditTimeline> me (this);
        m.showMenuAsync (juce::PopupMenu::Options(), [me, bid] (int r)
        {
            if (me == nullptr || r == 0) return;
            auto* e2 = me->edit(); if (e2 == nullptr) return;
            const int k2 = e2->indexOf (bid);
            if (k2 < 1 || ! e2->isSnipJoin (k2)) return;
            if (r == 1 && me->onGlue) me->onGlue (k2);
            if (r == 2 && me->app.showTrim) me->app.showTrim (me->editId, bid, false);
        });
    }
    double cursorSeconds = -1.0;
    juce::String selectedFeedback;              // the key of the first comment of the flag that was clicked last

    // ---- 3.54.0: look and listen (asked for on 11 November 2026). The window can show a FROZEN version of its edit instead of the edit being
    //      worked on: 'viewing' is that version's number (0 = the working edit). Everything here draws edit() - which is then a COPY of the frozen
    //      version, made when the view begins. A copy on purpose: nothing in this window can then alter the frozen version itself, whatever
    //      code path is reached. And nothing is meant to be reached: while viewing, the mouse only moves the playhead (viewClick) and the
    //      window lets through only the keys that look and listen (EditWindowComponent::keyPressed, applyViewLock).
    //      The edit's playhead (EditDef::playheadSeconds of the LIVE edit, which is what the application moves) is the view's playhead meanwhile.
    int viewing = 0;
    std::unique_ptr<EditDef> viewCopy;
    EditDef* liveEdit() const { return app.project.findEdit (editId); }
    EditDef* edit() const { return viewing > 0 && viewCopy != nullptr ? viewCopy.get() : liveEdit(); }
    void setViewing (int version)
    {
        auto* live = liveEdit();
        const EditDef* src = live != nullptr && version > 0 ? live->versionEdit (version) : nullptr;
        if (src == nullptr) version = 0;
        if (version == viewing && (version == 0 || viewCopy != nullptr)) return;
        viewing = version;
        refreshBand();                                  // (3.72.0: a frozen version's notice line stays open)
        if (version > 0)
        {
            viewCopy = std::make_unique<EditDef> (*src);
            viewCopy->versions.clear(); viewCopy->compareWith = 0;
            viewCopy->feedback.clear();                       // (every version's comments are in the lanes above the timeline)
            viewCopy->fixIn = -1.0; viewCopy->fixOut = -1.0; viewCopy->fixTracks.clear(); viewCopy->insertAtEnd();
            viewCopy->playheadSeconds = live->playheadSeconds;
        }
        else viewCopy.reset();
        selectedRegion = juce::Uuid::null(); moveRegion = juce::Uuid(); selectedRegions.clear(); selectedJoin = -1; selectedFeedback.clear();
        if (glueMode) setGlueMode (false);
        if (live != nullptr) { cursorSeconds = live->playheadSeconds; lastHead = live->playheadSeconds; }
        updateSize(); repaint();
    }
    /** While a frozen version is shown: a click along the timeline puts the playhead there. Nothing else. */
    void viewClick (const juce::MouseEvent& e)
    {
        grabKeyboardFocus();
        if (e.mods.isPopupMenu() || e.x <= viewport.getViewPositionX() + kNameW) return;
        const double sec = juce::jmax (0.0, (double) (e.x - kNameW) / pixelsPerSecond);
        if (auto* w = findParentComponentOfClass<EditWindowComponent>()) w->goToSeconds (sec);
    }

    // ---- the visual guide (2.102): a lane of its own under the top band, above the tracks. It belongs to the band, so it stays in view however
    //      far down the tracks are scrolled. Drag anywhere along it to slide it; its S plays it on its own instead of the edit.
    // 3.72.0: the top band's heights - fixed until the markers' and the comments' strips could be folded away (LaneFold.h); refreshBand() works them out
    int markH = markerui::kStripH, fbH = 14, insY = 0, rulerTop = 0, rulerH = 0, guideTop = 0;
    /** The bars lane's height now: folded away, for the bar numbers alone, or with the line above them that the repeat marks ("2nd") stand on. */
    int wantBarsH() const
    {
        if (isFolded ("bars")) return 0;
        bool anyRepeat = false;
        if (auto* e = edit()) for (auto& m : e->barMarks) anyRepeat = anyRepeat || m.repeat > 0;
        return barui::stripHeight (anyRepeat);
    }
    int barsH = barui::stripHeight (false);     // 4.2.11: the bars lane (BarStrip.h), under the comments' strip and above the insert flag's line: y markH + fbH .. (0: folded away)
    int barsTop() const { return markH + fbH; }
    lanefold::Folds* folds = nullptr;           // the window's folded lanes (EditWindowComponent's; set when it makes the timeline)
    bool isFolded (const char* lane) const { return folds != nullptr && folds->isFolded (lane); }
    std::function<int()> lanesFolded;                               // how many of the window's lanes are folded (lights the LANES key)
    std::function<void (juce::Rectangle<int>)> onLanesKey;         // the LANES key clicked: the window shows its menu (by this area, on the screen)
    juce::Rectangle<int> lanesKeyBox (int sx) const { return lanefold::keyBox (sx, rulerTop + 7); }      // (in the names column, beside the ruler)
    /** 3.84.0 (asked for on 29 November 2026: "a show/hide fx crossfades ... That tick box will make the vertical line disappear and the fx
        box at the top be hidden from view so it looks like just one clip of audio"): the "fx joins" tick box, beside the LANES key - painted
        and clicked like it, so it takes no room from the window's keys (as a key up there it pushed them onto a third line at 1280 wide).
        Ticked (EditDef::showFxJoins): the joins offline fixes made are shown. In a narrow names column it is "fx", then the box alone. */
    juce::Rectangle<int> fxTickBox (int sx) const
    {
        const auto k = lanesKeyBox (sx);
        const int room = sx + kNameW - 4 - k.getRight();
        const int w = room >= 8 + 76 ? 76 : room >= 8 + 36 ? 36 : 14;
        return { k.getRight() + (w == 14 ? 5 : 8), k.getY(), w, k.getHeight() };
    }
    void paintFxTick (juce::Graphics& g, juce::Rectangle<int> b, bool on) const
    {
        const auto box = b.withWidth (14).withSizeKeepingCentre (13, 13).toFloat();
        g.setColour (juce::Colour (0xff2a2f36)); g.fillRoundedRectangle (box, 2.5f);
        g.setColour (on ? theme::accent.brighter (0.3f) : theme::border); g.drawRoundedRectangle (box.reduced (0.5f), 2.5f, 1.0f);
        if (on)
        {
            juce::Path tick; tick.startNewSubPath (box.getX() + 3.0f, box.getCentreY()); tick.lineTo (box.getX() + 5.6f, box.getBottom() - 3.4f); tick.lineTo (box.getRight() - 2.8f, box.getY() + 3.2f);
            g.setColour (theme::accent.brighter (0.5f)); g.strokePath (tick, juce::PathStrokeType (1.8f));
        }
        if (b.getWidth() <= 14) return;
        g.setColour (on ? theme::text : theme::dimText); g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
        g.drawText (b.getWidth() >= 76 ? "fx joins" : "fx", b.withTrimmedLeft (18), juce::Justification::centredLeft, false);
    }
    static juce::String fxTickTip()
    {
        return "Show or hide the \"fx\" joins: the little crossfades that ReTouch, Noise mode, a pitch correction or a gain box leave in the edit. "
               "Not ticked: their lines and \"fx\" tags are gone and the pieces either side look like one clip (a piece you click still shows its own orange frame). "
               "Your edits (the numbered flags) and snips (\"sn\") always show. Nothing of the sound changes. "
               "An fx join stays one only between a take and its own corrected part: put another take on one side of it and it becomes a numbered edit.";   // (4.2.32)
    }
    bool foldGesture = false;                                       // the mouse went down on a triangle, a folded lane or the LANES key
    // ---- 3.79.0: a lane's height, by dragging the line under it (LaneFold.h: onJoin) - the guide, the tuning lane, the video lane
    int laneHeight (const char* lane, int usual) const { return folds != nullptr ? folds->height (lane, usual) : usual; }
    struct LaneJoin { const char* id = nullptr; int h = 0, minH = 0; };
    /** The lane whose bottom line is under the mouse (e: in the band's own coordinates). */
    LaneJoin laneJoinAt (const juce::MouseEvent& e) const
    {
        if (folds == nullptr || edit() == nullptr || e.y < guideTop || e.y > bandH() + 2) return {};
        if (std::abs (e.x - (viewport.getViewPositionX() + kNameW)) <= 4) return {};        // (the names column's own width handle)
        struct L { const char* id; int top, h, minH; };
        for (const L l : { L { "guide", guideTop, guideH(), 40 }, L { "tuning", tuneTop(), tuneH(), 46 }, L { "video", videoTop(), videoH(), 56 } })
            if (l.h > 0 && ! isFolded (l.id) && lanefold::onJoin (e.y, l.top + l.h)) return { l.id, l.h, l.minH };
        return {};
    }
    const char* laneDragId = nullptr; int laneDragH0 = 0, laneDragY0 = 0, laneDragMin = 0;
    void setLaneHeight (const char* id, int h, bool keep)
    {
        if (folds == nullptr) return;
        if (juce::String (id) == "guide") guideOwnH = h;
        folds->setHeight (id, h, keep);
        updateSize(); repaint();
    }
    void laneDragTo (int screenY, bool done)
    {
        if (laneDragId == nullptr) return;
        const int now = juce::String (laneDragId) == "guide" ? guideH() : juce::String (laneDragId) == "tuning" ? tuneH() : videoH();
        const int room = viewport.getMaximumVisibleHeight() - 80 - (bandH() - now);           // (the tracks keep 80 pixels at least)
        setLaneHeight (laneDragId, juce::jlimit (laneDragMin, juce::jmax (laneDragMin, room), laneDragH0 + (screenY - laneDragY0)), done);
    }
    /** 3.72.0: a click on a lane's triangle, on a folded lane or on the LANES key does that (true: it was one of them). e: in the band's own
        coordinates (shifted down by 'shift' when the band is held at the top of a scrolled window). */
    bool foldClick (const juce::MouseEvent& e, int shift)
    {
        auto* ed = edit();
        if (ed != nullptr && e.y >= 0 && e.y < bandH() && ! e.mods.isPopupMenu() && masterClick (e.getPosition())) return true;      // 4.1.0: the master M / S
        if (folds == nullptr || ed == nullptr || e.y < 0 || e.y >= bandH()) return false;
        const int sx = viewport.getViewPositionX();
        const auto p = e.getPosition();
        const bool inNames = e.x >= sx && e.x < sx + kNameW - 4;           // (the column's right edge is its width handle)
        if (inNames && lanesKeyBox (sx).contains (p))
        {
            if (onLanesKey) onLanesKey (localAreaToGlobal (lanesKeyBox (sx).translated (0, shift)));
            return true;
        }
        if (inNames && ! e.mods.isPopupMenu() && fxTickBox (sx).expanded (2, 3).contains (p))       // 3.84.0: the "fx joins" tick box
        {
            ed->showFxJoins = ! ed->showFxJoins;
            if (selectedJoin >= 0 && ed->isHiddenJoin (selectedJoin)) selectedJoin = -1;              // (a selected join that is no longer shown)
            app.project.markDirty(); repaint();
            return true;
        }
        auto tri = [&] (int top, int h) { return inNames && lanefold::triangleBox (sx, kNameW, top).withHeight (juce::jmin (h, 16)).expanded (3, 0).contains (p); };
        auto in = [&] (int top, int h) { return h > 0 && e.y >= top && e.y < top + h; };
        auto fold = [&] (const char* lane, bool f) { if (e.mods.isPopupMenu()) { if (onLanesKey) onLanesKey (localAreaToGlobal (juce::Rectangle<int> (p.x, p.y + shift, 1, 1))); } else folds->set (lane, f); return true; };
        if (in (0, markH) && tri (0, markH)) return fold ("markers", true);
        if (viewing <= 0 && in (markH, fbH) && tri (markH, fbH)) return fold ("feedback", true);
        if (in (barsTop(), barsH) && tri (barsTop(), barsH)) return fold ("bars", true);      // (4.2.11)
        struct L { const char* id; int top, h; };
        for (const L l : { L { "guide", guideTop, guideH() }, L { "tuning", tuneTop(), tuneH() }, L { "video", videoTop(), videoH() } })
        {
            if (! in (l.top, l.h)) continue;
            if (isFolded (l.id)) { if (inNames) fold (l.id, false); return true; }       // (folded: its name opens it; the rest of its line does nothing)
            if (tri (l.top, l.h)) return fold (l.id, true);
        }
        return false;
    }
    void refreshBand()
    {
        markH = isFolded ("markers") ? 0 : markerui::kStripH;
        fbH = isFolded ("feedback") && viewing <= 0 ? 0 : 14;      // (a frozen version's notice is on that line: it stays while one is shown)
        barsH = wantBarsH();
        insY = markH + fbH + barsH; rulerTop = insY + kInsH; rulerH = 32 + rulerTop; guideTop = rulerH + kLaneH;
    }
    bool guideSolo = false;                     // its S (starts off in every window, so an edit never opens playing the guide)
    bool guideDrag = false, guideMoved = false;
    juce::int64 guideDragBase = 0;
    int guideH() const
    {
        auto* e = edit();
        if (e == nullptr || ! e->guide.active() || ! e->showGuide) return 0;
        if (isFolded ("guide")) return lanefold::kFoldedH;
        const int own = guideOwnH > 0 ? guideOwnH : laneHeight ("guide", 0);                   // (3.79.0: the height it was dragged to, kept with the window)
        return own > 0 ? own : juce::jlimit (40, 90, rowH);
    }
    // ---- 3.43.0: the guide's own height and waveform size. Click its name box (GUIDE, its S, the take's name) to select it: while it is selected the
    //      keys that size the tracks (Up / Down) and their waveforms (. / ,) size the guide alone - from then on it keeps its own (this window, as the
    //      tracks' heights). A click anywhere else ends it (any window: a global mouse listener while it is selected).
    bool guideSelected = false;
    int guideOwnH = 0;                          // 0: as the tracks (40 - 90 px)
    float guideWaveZoom = 0.0f;                 // 0: as every waveform (app.waveZoom)
    float guideZoomNow() const { return guideWaveZoom > 0.0f ? guideWaveZoom : app.waveZoom; }
    bool guideIsSelected() const { return guideSelected && guideH() > 0; }
    /** The guide's name box where it is on the timeline now (it stays at the left as the view scrolls across, and at the top as it scrolls down). */
    juce::Rectangle<int> guideNameBox() const { return { viewport.getViewPositionX(), guideTop + viewport.getViewPositionY(), kNameW, guideH() }; }
    void selectGuide (bool on)
    {
        if (on && guideH() <= 0) on = false;
        if (on == guideSelected) return;
        guideSelected = on;
        if (on) juce::Desktop::getInstance().addGlobalMouseListener (&guideDeselect);
        else juce::Desktop::getInstance().removeGlobalMouseListener (&guideDeselect);
        if (on) app.setNotice ("Guide selected: Up / Down make the guide alone shorter / taller, and , / . its waveform smaller / bigger. Click anywhere else to finish.");
        repaint (guideNameBox().expanded (2));
    }
    void guideHeightBy (double f)
    {
        const int now = guideH(); if (now <= 0 || isFolded ("guide")) return;
        const int maxH = juce::jmax (90, viewport.getMaximumVisibleHeight() / 2);
        guideOwnH = juce::jlimit (40, maxH, (int) std::lround ((double) now * f + (f > 1.0 ? 1.0 : -1.0)));
        updateSize(); repaint();
    }
    void guideWaveBy (float f) { guideWaveZoom = juce::jlimit (0.25f, 40.0f, guideZoomNow() * f); repaint(); }
    struct GuideDeselect : public juce::MouseListener
    {
        explicit GuideDeselect (EditTimeline* owner) : t (owner) {}
        EditTimeline* t = nullptr;
        void mouseDown (const juce::MouseEvent& e) override
        {
            if (t == nullptr) return;
            const auto box = t->guideNameBox().translated (t->getScreenX(), t->getScreenY());
            if (! t->isShowing() || ! box.contains (e.getScreenPosition())) t->selectGuide (false);
        }
    } guideDeselect { this };
    /** The top band's height: markers, comments, insert flag, ruler and the pieces' banners, then the guide's lane when there is one. The tracks start under it. */
    int bandH() const { return rulerH + kLaneH + guideH() + tuneH() + videoH(); }
    // ---- 3.63.0: the tuning line, in a lane of its own under the guide (TuningLine.h): each piece shows its take's line over the part it plays
    int tuneH() const { return app.tuningShow ? (isFolded ("tuning") ? lanefold::kFoldedH : laneHeight ("tuning", tuning::kLaneH)) : 0; }
    int tuneTop() const { return guideTop + guideH(); }
    int shownTuneH = -1, shownTuningGen = -1, shownLiveGen = -1; tuning::Mode shownTuningMode = tuning::Mode::relative; double shownTuningA = 440.0;
    struct TuneSeg { const TakeGroup* take = nullptr; std::shared_ptr<const tuning::Line> line; double from = 0, to = 0, offset = 0; int x0 = 0, x1 = 0; const EditRegion* piece = nullptr; };
    // (3.67.0) for the pieces of an edit imported from an AAF, which name no take: the take each take file of the project belongs to, by the
    // file's path. Made when first needed and forgotten when the project changes (changeListenerCallback) - it used to be made again at every
    // repaint. Ids, not pointers: a take looked up by an id that has gone is simply not found.
    std::map<juce::String, juce::Uuid> tuneTakeOfFile; bool tuneTakeOfFileKnown = false;
    /** Each piece with a take behind it: its take's line, the part of the take it plays (from .. to, seconds into the take) and where that is
        on this edit's timeline (a reading at t is drawn at t + offset). Pieces in time order.

        3.67.0: this runs at every repaint that touches the lane - the playhead's narrow one too, many times a second while the edit plays - and
        it used to find every piece's take and ask for every take's line each time: milliseconds of work on a long edit, for a strip a few
        pixels wide. With 'clip' (the part being painted), the pieces' places are worked out first (which is cheap), and a take and its line
        are looked up only for the pieces that are needed: those the clip touches, and, from the start of the edit, as far as the first piece
        that has a reading - the edit's starting pitch, which Relative measures every piece from (tuningValue). Without 'clip': all of them. */
    std::vector<TuneSeg> tuningSegs (const EditDef& e, const juce::Rectangle<int>* clip = nullptr)
    {
        std::vector<TuneSeg> out;
        const double rate = e.sampleRate > 0.0 ? e.sampleRate : 48000.0;
        out.reserve (e.regions.size());
        for (auto& r : e.regions)
        {
            const double sr = r.sampleRate > 0.0 ? r.sampleRate : rate;
            TuneSeg s; s.piece = &r;
            s.from = (double) r.srcIn / sr; s.to = (double) r.srcOut / sr; s.offset = (double) r.startSample / rate - s.from;
            s.x0 = xOf (s.from + s.offset); s.x1 = xOf (s.to + s.offset);
            out.push_back (std::move (s));
        }
        std::sort (out.begin(), out.end(), [] (const TuneSeg& a, const TuneSeg& b) { return a.from + a.offset < b.from + b.offset; });
        auto takeById = [this] (const juce::Uuid& id) -> const TakeGroup*
        {
            for (auto& w : app.project.takeWindows) if (auto* g = w->findGroup (id)) return g;
            return nullptr;
        };
        auto takeOf = [&] (const EditRegion& r) -> const TakeGroup*
        {
            if (! r.takeId.isNull()) return takeById (r.takeId);
            // a piece imported from an AAF names no take: its take is the one whose files it plays (looked up by the file's path)
            if (! tuneTakeOfFileKnown)
            {
                tuneTakeOfFileKnown = true; tuneTakeOfFile.clear();
                for (auto& w : app.project.takeWindows) for (auto& g : w->groups) for (auto& tf : g.files) tuneTakeOfFile.emplace (tf.file.getFullPathName(), g.id);
            }
            for (auto& f : r.files)
                if (auto it = tuneTakeOfFile.find (f.file.getFullPathName()); it != tuneTakeOfFile.end() && f.fileStart == 0) return takeById (it->second);
            return nullptr;
        };
        bool startKnown = false;                                         // a piece with a reading has been met: the edit's starting pitch
        for (auto& s : out)
        {
            const bool painted = clip == nullptr || ! (s.x0 > clip->getRight() || s.x1 < clip->getX());
            if (! painted && startKnown) continue;
            s.take = takeOf (*s.piece);
            if (s.take == nullptr) continue;
            s.line = app.tuningOf (*s.take);
            if (! startKnown && s.line != nullptr)
                for (auto& p : s.line->pts) if ((double) p.t >= s.from && (double) p.t < s.to) { startKnown = true; break; }
        }
        out.erase (std::remove_if (out.begin(), out.end(), [] (const TuneSeg& s) { return s.take == nullptr; }), out.end());     // (no take behind it, or not needed this time)
        return out;
    }
    /** What a reading of a piece's line shows here: Absolute as in the take window; Relative from the EDIT's starting pitch (the first reading
        of the first piece that has one), each take's line moved by whole semitones to sit nearest it (a line is only known within a semitone). */
    std::function<float (float)> tuningValue (const std::vector<TuneSeg>& segs, const TuneSeg& s) const
    {
        const auto set = app.tuningSet;
        const auto L = s.line;
        if (set.mode == tuning::Mode::absolute) return [L, set] (float c) { return tuning::shown (*L, c, set); };
        float ref = 0.0f; bool have = false;
        for (auto& q : segs)
        {
            if (q.line == nullptr) continue;
            for (auto& p : q.line->pts) if ((double) p.t >= q.from && (double) p.t < q.to) { ref = p.cents; have = true; break; }
            if (have) break;
        }
        std::vector<float> mine; for (auto& p : L->pts) if ((double) p.t >= s.from && (double) p.t < s.to) mine.push_back (p.cents);
        if (! have || mine.empty()) return [] (float) { return 0.0f; };
        std::sort (mine.begin(), mine.end());
        const float k = 100.0f * std::round ((mine[mine.size() / 2] - ref) / 100.0f);
        return [ref, k] (float c) { return c - k - ref; };
    }
    void paintTuningLane (juce::Graphics& g, const EditDef& e)
    {
        const int h = tuneH();
        if (h <= 0) return;
        const auto clip = g.getClipBounds();
        const int y0 = tuneTop();
        if (clip.getBottom() < y0 || clip.getY() >= y0 + h) return;
        const auto laneR = juce::Rectangle<int> (0, y0, getWidth(), h);
        if (isFolded ("tuning")) { lanefold::paintFoldedBand (g, laneR); return; }        // (3.72.0: folded - one thin line)
        tuning::paintLaneBack (g, laneR, app.tuningSet.scale);
        const auto plot = laneR.reduced (0, 2);
        const auto segs = tuningSegs (e, &clip);                          // (3.67.0: only what this repaint shows)
        const int visibleLeft = viewport.getViewPositionX() + kNameW;
        const juce::String arrow (juce::CharPointer_UTF8 (" \xe2\x86\x92 "));
        std::vector<int> hiddenX;                                         // (3.84.0: where pieces start at a join the "fx" key hides - no line there)
        if (! e.showFxJoins && e.sampleRate > 0.0)
            for (int k = 1; k < (int) e.regions.size(); ++k)
                if (e.isHiddenJoin (k)) hiddenX.push_back (xOf ((double) e.regions[(size_t) k].startSample / e.sampleRate));
        for (auto& s : segs)
        {
            if (s.x0 > clip.getRight() || s.x1 < clip.getX()) continue;
            g.setColour (juce::Colours::white.withAlpha (0.05f)); g.fillRect (s.x0, plot.getY(), juce::jmax (1, s.x1 - s.x0), plot.getHeight());
            if (std::none_of (hiddenX.begin(), hiddenX.end(), [&] (int hx) { return std::abs (hx - s.x0) <= 1; }))
            { g.setColour (juce::Colours::white.withAlpha (0.18f)); g.fillRect (s.x0, plot.getY(), 1, plot.getHeight()); }      // (where the piece starts)
            if (s.line == nullptr || s.line->pts.empty()) continue;
            const auto value = tuningValue (segs, s);
            const double off = s.offset;
            tuning::paintLine (g, plot, *s.line, s.from, s.to, [this, off] (double t) { return (float) xOf (t + off); }, value, app.tuningSet.scale);
            const tuning::Point* first = nullptr; const tuning::Point* last = nullptr;
            for (auto& p : s.line->pts) if ((double) p.t >= s.from && (double) p.t < s.to) { if (first == nullptr) first = &p; last = &p; }
            const int tx = juce::jmax (s.x0, visibleLeft) + 3;
            if (first != nullptr && s.x1 - tx > 90)
                tuning::paintTag (g, tx, plot.getY() + 1, tuning::centsText (value (first->cents)) + arrow + tuning::centsText (value (last->cents)), tuning::colourFor (value (last->cents)));
        }
    }
    juce::String getTooltip() override
    {
        {   // 4.1.0: the master M / S, and the INSERT flag
            auto p = getMouseXYRelative();
            if (const int sy = viewport.getViewPositionY(); sy > 0 && p.y >= sy && p.y < sy + bandH()) p.y -= sy;
            if (const auto t = masterTip (p); t.isNotEmpty()) return t;
            if (auto* ed = edit(); ed != nullptr && app.showInsertFlag && viewing == 0 && p.x >= kNameW && insertFlagBox (*ed).expanded (4, 2).contains (p))
                return "INSERT: where the next take goes. Drag the flag to move it (a join catches it when it comes near); right-click to move it to a time or to the playhead.";
        }
        if (folds != nullptr)                                                  // 3.72.0: the LANES key, the triangles and the folded lanes
        {
            auto p = getMouseXYRelative();
            const int sy = viewport.getViewPositionY();
            if (sy > 0 && p.y >= sy && p.y < sy + bandH()) p.y -= sy;
            const int sx = viewport.getViewPositionX();
            if (p.y < bandH() && p.x >= sx && p.x < sx + kNameW)
            {
                if (lanesKeyBox (sx).contains (p)) return lanefold::keyTip();
                if (fxTickBox (sx).expanded (2, 3).contains (p)) return fxTickTip();
                auto over = [&] (int top, int h) { return h > 0 && p.y >= top && p.y < top + h; };
                for (auto [id, top, h] : { std::tuple<const char*, int, int> { "guide", guideTop, guideH() }, { "tuning", tuneTop(), tuneH() }, { "video", videoTop(), videoH() } })
                    if (over (top, h) && isFolded (id)) return "Folded: click to open this lane again (the LANES key, beside the ruler, opens them all).";
                const bool onTri = (over (0, markH) && lanefold::triangleBox (sx, kNameW, 0).expanded (3, 0).contains (p))
                                || (over (markH, fbH) && viewing <= 0 && lanefold::triangleBox (sx, kNameW, markH).expanded (3, 0).contains (p))
                                || (over (barsTop(), barsH) && lanefold::triangleBox (sx, kNameW, barsTop()).expanded (3, 0).contains (p))
                                || (over (guideTop, guideH()) && lanefold::triangleBox (sx, kNameW, guideTop).expanded (3, 0).contains (p))
                                || (over (tuneTop(), tuneH()) && lanefold::triangleBox (sx, kNameW, tuneTop()).expanded (3, 0).contains (p))
                                || (over (videoTop(), videoH()) && lanefold::triangleBox (sx, kNameW, videoTop()).expanded (3, 0).contains (p));
                if (onTri) return "Fold this lane away, to give the tracks more room (right-click: the lanes' menu - fold or open them all).";
            }
        }
        if (const auto vt = videoTip(); vt.isNotEmpty()) return vt;           // 3.68.0
        if (tuneH() <= 0) return {};
        auto p = getMouseXYRelative();
        const int sy = viewport.getViewPositionY();
        const int y = (sy > 0 && p.y >= sy && p.y < sy + bandH()) ? p.y - sy : p.y;
        if (y < tuneTop() || y >= tuneTop() + tuneH() || p.x <= viewport.getViewPositionX() + kNameW) return {};
        auto* e = edit();
        if (e == nullptr) return {};
        const auto segs = tuningSegs (*e);
        const double at = (double) (p.x - kNameW) / pixelsPerSecond;
        for (auto& s : segs)
        {
            if (at < s.from + s.offset || at >= s.to + s.offset) continue;
            const juce::String name = "Take " + pad3 (s.take->number);
            if (s.line == nullptr) return name + ": its tuning line is being measured.";
            const tuning::Point* best = nullptr;
            for (auto& q : s.line->pts)
                if ((double) q.t >= s.from && (double) q.t < s.to && (best == nullptr || std::abs ((double) q.t + s.offset - at) < std::abs ((double) best->t + s.offset - at))) best = &q;
            if (best == nullptr || std::abs ((double) best->t + s.offset - at) > 3.0) return name + ": no reading here (nothing steady enough to measure).";
            auto abs = app.tuningSet; abs.mode = tuning::Mode::absolute;
            auto relSet = app.tuningSet; relSet.mode = tuning::Mode::relative;
            juce::String t = name + ":  " + tuning::centsText (tuning::shown (*s.line, best->cents, abs)) + " from A = "
                             + juce::String (app.tuningSet.aHz, app.tuningSet.aHz == std::floor (app.tuningSet.aHz) ? 0 : 1) + " Hz;  "
                             + tuning::centsText (tuning::shown (*s.line, best->cents, relSet)) + " from where the take started";
            if (app.tuningSet.mode == tuning::Mode::relative) t << ";  " << tuning::centsText (tuningValue (segs, s) (best->cents)) << " from where the edit starts";
            return t + ".";
        }
        return {};
    }
    // ---- 3.68.0: the video lane, under the tuning line (Video.h): the edit's video clips with small pictures along them and the camera's sound
    //      under the pictures. A clip is locked to where it was lined up; unlocked, it is dragged sideways. A click puts the playhead there.
    int videoH() const { auto* e = edit(); return e != nullptr && e->showVideo && ! e->videos.empty() ? (isFolded ("video") ? lanefold::kFoldedH : laneHeight ("video", video::kLaneH)) : 0; }
    int videoTop() const { return tuneTop() + tuneH(); }
    int shownVideoH = -1, shownStillsGen = -1, missingTicks = 0;
    std::map<juce::Uuid, bool> videoMissing;                   // (each clip's file there or not: looked at every 2 s, not at every repaint)
    juce::Uuid videoDragId = juce::Uuid::null();
    double videoDragBase = 0.0, videoDownT = 0.0;
    bool videoMoved = false, videoLockSaid = false;
    juce::Rectangle<int> videoPictureRect (int sx) const { return { sx + 10, videoTop() + 23, 66, 18 }; }
    juce::Rectangle<int> videoSoundRect (int sx) const   { return { sx + 82, videoTop() + 23, 58, 18 }; }
    /** The part of a clip on screen (it is not drawn before 0:00). */
    juce::Rectangle<int> videoClipRect (const EditVideo& v) const
    {
        const int xs = xOf (juce::jmax (0.0, v.start)), xe = juce::jmax (xs + 2, xOf (v.end()));
        return { xs, videoTop() + 2, xe - xs, (isFolded ("video") ? video::kLaneH : videoH()) - 6 };       // (3.79.0: the lane's own height)
    }
    juce::Rectangle<int> videoLockRect (const EditVideo& v) const
    {
        const auto r = videoClipRect (v);
        return { juce::jmax (r.getX(), viewport.getViewPositionX() + kNameW) + 4, r.getY() + 3, 14, 16 };
    }
    /** The clip under x (the one drawn on top: the later in the list), or nullptr. */
    EditVideo* videoClipAt (EditDef& e, int x)
    {
        for (auto it = e.videos.rbegin(); it != e.videos.rend(); ++it)
            if (const auto r = videoClipRect (*it); x >= r.getX() && x < r.getRight()) return &*it;
        return nullptr;
    }
    static void drawPadlock (juce::Graphics& g, juce::Rectangle<int> r, bool locked)
    {
        const auto b = r.toFloat();
        const auto c = locked ? juce::Colour (0xff9fc4ff) : juce::Colour (0xffffc83d);
        const auto body = juce::Rectangle<float> (b.getX() + 1.0f, b.getCentreY() - 1.0f, b.getWidth() - 2.0f, b.getHeight() * 0.5f + 1.0f);
        juce::Path shackle;
        const float sw = body.getWidth() * 0.62f, cx = locked ? body.getCentreX() : body.getCentreX() + sw * 0.45f;
        shackle.addCentredArc (cx, body.getY(), sw * 0.5f, b.getHeight() * 0.32f, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, true);
        g.setColour (c); g.strokePath (shackle, juce::PathStrokeType (1.8f));
        g.fillRoundedRectangle (body, 2.0f);
        g.setColour (juce::Colours::black.withAlpha (0.6f)); g.fillRect (body.getCentreX() - 0.8f, body.getCentreY() - 1.5f, 1.6f, 3.5f);
    }
    void paintVideoLane (juce::Graphics& g, const EditDef& e)
    {
        const int h = videoH();
        if (h <= 0) return;
        const auto clip = g.getClipBounds();
        const int y0 = videoTop();
        if (clip.getBottom() < y0 || clip.getY() >= y0 + h) return;
        if (isFolded ("video")) { lanefold::paintFoldedBand (g, { 0, y0, getWidth(), h }); return; }       // (3.72.0)
        g.setColour (juce::Colours::black.withAlpha (0.22f)); g.fillRect (0, y0, getWidth(), h);
        g.setColour (juce::Colours::black.withAlpha (0.45f)); g.fillRect (0, y0 + h - 2, getWidth(), 2);
        auto& st = video::stills (app);
        const int visibleLeft = viewport.getViewPositionX() + kNameW;
        for (auto& v : e.videos)
        {
            if (! v.active()) continue;
            const auto rr = videoClipRect (v);
            if (rr.getRight() < clip.getX() || rr.getX() > clip.getRight()) continue;
            const bool missing = videoMissing.count (v.id) != 0 && videoMissing.at (v.id);
            const bool dragging = videoDragId == v.id && videoMoved;
            g.setColour (missing ? juce::Colour (0xff3a2224) : juce::Colour (0xff1b2027)); theme::fillBox (g, rr);       // (3.73.0: rounded)
            // the small pictures, side by side from the clip's own start (a picture covers its slot's middle moment)
            const auto strip = missing ? nullptr : st.get (v.file, v.length);
            const double aspect = strip != nullptr ? strip->aspect : (v.width > 0 && v.height > 0 ? (double) v.width / v.height : 16.0 / 9.0);
            const int picH = juce::jmax (8, rr.getHeight() - video::kWaveH - 2);          // (3.79.0: the pictures take what the lane's height leaves - 48 at the usual 72)
            const int pw = juce::jmax (12, (int) std::lround (picH * aspect));
            const int xc0 = xOf (v.start), picY = rr.getY() + 1;
            if (strip != nullptr && ! strip->pics.empty())
            {
                juce::Graphics::ScopedSaveState ss (g);
                g.reduceClipRegion (rr.withHeight (picH + 2));
                const int iFrom = juce::jmax (0, (juce::jmax (clip.getX(), rr.getX()) - xc0) / pw), iTo = (juce::jmin (clip.getRight(), rr.getRight()) - xc0) / pw;
                for (int i = iFrom; i <= iTo; ++i)
                {
                    const double t = ((double) i + 0.5) * pw / pixelsPerSecond;
                    if (t >= v.length) break;
                    const int k = juce::jlimit (0, (int) strip->pics.size() - 1, (int) std::lround (t / strip->step));
                    if (t > (double) strip->pics.size() * strip->step + strip->step) break;      // (not read that far yet)
                    const auto& pic = strip->pics[(size_t) k];
                    const auto slot = juce::Rectangle<int> (xc0 + i * pw, picY, pw - 1, picH);
                    if (pic.isValid()) g.drawImage (pic, slot.toFloat(), juce::RectanglePlacement::centred | juce::RectanglePlacement::fillDestination);
                    else { g.setColour (juce::Colour (0xff2a3038)); g.fillRect (slot); }
                }
            }
            else
            {
                g.setColour (theme::dimText.withAlpha (0.8f)); g.setFont (juce::FontOptions (11.0f));
                const auto why = strip != nullptr && strip->done ? "no pictures: " + strip->why : juce::String (missing ? "" : "making the small pictures...");
                g.drawText (why, juce::jmax (rr.getX(), visibleLeft) + 22, picY + 20, juce::jmax (0, rr.getRight() - juce::jmax (rr.getX(), visibleLeft) - 26), 14, juce::Justification::centredLeft, true);
            }
            // the camera's sound, faint, under the pictures
            const auto wr = juce::Rectangle<int> (rr.getX(), rr.getBottom() - video::kWaveH - 1, rr.getWidth(), video::kWaveH);
            if (v.hasSound() && ! missing)
            {
                juce::Graphics::ScopedSaveState ss (g); g.reduceClipRegion (wr);
                setWaveColour (g, juce::Colour (v.soundOn ? 0xffcfe0ff : 0xff7f8a99));
                const double f0 = juce::jmax (0.0, -v.start), f1 = v.length;     // (seconds in the sound file, from the part on screen)
                if (! directWave.draw (g, wr, v.sound, f0, f1, 1.0f, nullptr, v.soundRate, app.waveShape (AppContext::waveEdit)))
                    if (auto* th = thumbnailFor (v.sound)) drawThumbnailEnvelope (g, wr, *th, f0, f1, 1.0f, nullptr, app.waveShape (AppContext::waveEdit));
            }
            // its edge, the padlock and its name
            const auto edge = missing ? juce::Colour (0xffe0605a) : v.locked ? juce::Colour (0xff6d8fc2) : juce::Colour (0xffffc83d);
            g.setColour (edge); theme::drawBox (g, rr, dragging || ! v.locked ? 2.0f : 1.0f);
            if (v.start < 0.0) for (int y = rr.getY(); y < rr.getBottom(); y += 6) g.fillRect (rr.getX(), y, 2, 3);       // (it began before 0:00)
            const auto lk = videoLockRect (v);
            g.setColour (juce::Colour (0xd0101418)); g.fillRoundedRectangle (lk.expanded (3, 2).toFloat(), 3.0f);
            drawPadlock (g, lk, v.locked);
            const juce::String name = missing ? "MISSING: " + v.file.getFileName() + "  (right-click: Find the video file)" : v.file.getFileName();
            const juce::Font nf (juce::FontOptions (10.5f, juce::Font::bold));
            const int nw = juce::jmin (juce::GlyphArrangement::getStringWidthInt (nf, name) + 10, juce::jmax (0, rr.getRight() - lk.getRight() - 8));
            if (nw > 20)
            {
                g.setColour (juce::Colour (0xc0000000)); g.fillRoundedRectangle ((float) lk.getRight() + 5.0f, (float) lk.getY() + 1.0f, (float) nw, 14.0f, 3.0f);
                g.setColour (missing ? juce::Colour (0xffffb0a8) : juce::Colours::white); g.setFont (nf);
                g.drawText (name, lk.getRight() + 9, lk.getY() + 1, nw - 6, 14, juce::Justification::centredLeft, true);
            }
            if (dragging)                                                        // while it is dragged: where it starts now
            {
                const juce::String txt = "starts at " + (v.start < 0.0 ? "-" + formatTimeShort (-v.start, 3) + "  (before 0:00)" : formatTimeShort (v.start, 3));
                const auto box = juce::Rectangle<int> (juce::jmax (rr.getX(), visibleLeft) + 6, rr.getY() + 24, 200, 18);
                g.setColour (juce::Colour (0xf0101418)); g.fillRoundedRectangle (box.toFloat(), 4.0f);
                g.setColour (juce::Colours::white); g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
                g.drawText (txt, box.reduced (6, 0), juce::Justification::centredLeft, false);
            }
        }
    }
    void paintVideoName (juce::Graphics& g, const EditDef& e, int sx)
    {
        const int h = videoH();
        if (h <= 0) return;
        const int y0 = videoTop();
        const auto r = juce::Rectangle<int> (sx, y0, kNameW, h);
        const auto tint = juce::Colour (0xff8f7ad6);
        if (isFolded ("video")) { lanefold::paintFoldedName (g, r, "VIDEO  (" + juce::String ((int) e.videos.size()) + (e.videos.size() == 1 ? " clip)" : " clips)"), tint.brighter (0.4f)); return; }
        g.setColour (theme::panel); g.fillRect (r);
        g.setColour (tint.withAlpha (0.14f)); g.fillRect (r);
        g.setColour (tint); g.fillRect (r.withWidth (6));
        g.setColour (juce::Colours::black.withAlpha (0.45f)); g.fillRect (sx, y0 + h - 2, kNameW, 2);
        g.setColour (theme::text); g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
        g.drawText ("VIDEO", sx + 12, y0 + 3, kNameW - 18, 16, juce::Justification::centredLeft, true);
        auto key = [&] (juce::Rectangle<int> b, const juce::String& t, bool on, bool enabled)
        {
            const auto c = juce::Colour (0xffb9a8ff);
            g.setColour (on ? c : juce::Colour (0xff2a2f36)); g.fillRoundedRectangle (b.toFloat(), 3.0f);
            g.setColour (on ? c.brighter (0.3f) : theme::border); g.drawRoundedRectangle (b.toFloat(), 3.0f, 1.0f);
            g.setColour (on ? juce::Colours::black : theme::text.withAlpha (enabled ? 1.0f : 0.35f)); g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText (t, b, juce::Justification::centred, false);
        };
        bool anySound = false; for (auto& v : e.videos) anySound = anySound || v.hasSound();
        key (videoPictureRect (sx), "Picture", video::pictureOpen (app, editId), true);
        key (videoSoundRect (sx), "Sound", video::soundOn (e), anySound);
        g.setColour (theme::dimText); g.setFont (juce::FontOptions (11.0f));
        const int n = (int) e.videos.size();
        g.drawText (juce::String (n) + (n == 1 ? " clip" : " clips") + "   (right-click: menu)", sx + 12, y0 + 46, kNameW - 18, 14, juce::Justification::centredLeft, true);
        lanefold::paintTriangle (g, lanefold::triangleBox (sx, kNameW, y0), true, tint.brighter (0.4f));          // (3.72.0: fold it)
    }
    juce::String videoTip()
    {
        if (videoH() <= 0) return {};
        auto p = getMouseXYRelative();
        const int sy = viewport.getViewPositionY();
        const int y = (sy > 0 && p.y >= sy && p.y < sy + bandH()) ? p.y - sy : p.y;
        if (y < videoTop() || y >= videoTop() + videoH()) return {};
        auto* e = edit();
        if (e == nullptr) return {};
        const int sx = viewport.getViewPositionX();
        if (p.x < sx + kNameW)
        {
            const juce::Point<int> q (p.x, y);
            if (videoPictureRect (sx).contains (q)) return "The video's picture in a window of its own (click: open / close). It follows the edit's playhead. "
                                                           "Double-click the picture for full screen; it remembers which screen you put it on.";
            if (videoSoundRect (sx).contains (q)) return "The camera's own sound, heard with the edit while it plays (click: on / off). It is never in a bounce or an export.";
            return "The edit's video: its clips, lined up with the music. Right-click for the menu: add a video file, the picture, the camera's sound, hide the lane.";
        }
        auto* c = videoClipAt (*e, p.x);
        if (c == nullptr) return "Right-click: add a video file.";
        if (videoLockRect (*c).expanded (3).contains (juce::Point<int> (p.x, y)))
            return c->locked ? "Locked to where it was lined up. Click to unlock it, then drag it sideways." : "Unlocked: drag it sideways to move it. Click to lock it again.";
        return c->file.getFileName() + "  -  " + video::syncedText (*c) + (c->locked ? ", locked" : ", unlocked")
               + ".  Starts at " + (c->start < 0.0 ? "-" + formatTimeShort (-c->start, 3) : formatTimeShort (c->start, 3)) + ", " + formatTimeShort (c->length, 0) + " long."
               + "  Click: the playhead here. Right-click: its menu.";
    }
    void videoMouseDown (const juce::MouseEvent& e, EditDef& ed)
    {
        const int sx = viewport.getViewPositionX();
        videoDragId = juce::Uuid::null(); videoMoved = false; videoLockSaid = false;
        if (e.x >= sx && e.x < sx + kNameW)                                  // the name column: Picture, Sound, and the menu
        {
            if (e.mods.isPopupMenu()) { showVideoLaneMenu (nullptr); return; }
            if (videoPictureRect (sx).contains (e.getPosition())) { video::togglePicture (app, editId); repaint (sx, videoTop(), kNameW, videoH()); return; }
            if (videoSoundRect (sx).contains (e.getPosition()))
            {
                bool anySound = false; for (auto& v : ed.videos) anySound = anySound || v.hasSound();
                if (! anySound) { app.setNotice ("These video clips have no sound of their own."); return; }
                video::setSound (app, ed, ! video::soundOn (ed));
                repaint();
            }
            return;
        }
        auto* c = videoClipAt (ed, e.x);
        if (e.mods.isPopupMenu()) { if (c != nullptr) showVideoClipMenu (c->id); else showVideoLaneMenu (nullptr); return; }
        videoDownT = juce::jmax (0.0, (double) (e.x - kNameW) / pixelsPerSecond);
        if (c == nullptr) { if (auto* w = findParentComponentOfClass<EditWindowComponent>()) w->goToSeconds (videoDownT); return; }
        if (videoLockRect (*c).expanded (3).contains (e.getPosition()))
        {
            c->locked = ! c->locked;
            app.project.changed();
            app.setNotice (c->locked ? "The video is locked where it is." : "The video is unlocked: drag it sideways to move it (the padlock locks it again).");
            repaint (); return;
        }
        videoDragId = c->id; videoDragBase = c->start;
    }
    void videoMouseDrag (const juce::MouseEvent& e, EditDef& ed)
    {
        if (! videoMoved && std::abs (e.getDistanceFromDragStartX()) < 3) return;
        auto* c = ed.findVideo (videoDragId);
        if (c == nullptr) return;
        if (c->locked)
        {
            if (! videoLockSaid) { videoLockSaid = true; app.setNotice ("The video's sync is locked. Click its padlock (or right-click it: Unlock the sync) to move it."); }
            return;
        }
        if (! videoMoved) setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        videoMoved = true;
        c->start = juce::jmax (-c->length + 0.5, videoDragBase + (double) e.getDistanceFromDragStartX() / pixelsPerSecond);
        app.project.markDirty();
        repaint (viewport.getViewArea().withHeight (bandH()));
    }
    void videoMouseUp()
    {
        auto* ed = edit();
        if (ed != nullptr && videoMoved)
        {
            if (auto* c = ed->findVideo (videoDragId)) c->synced = EditVideo::byHand;
            app.project.changed();                                            // (one undo step for the whole drag)
            setMouseCursor (juce::MouseCursor::NormalCursor);
        }
        else if (! videoDragId.isNull()) { if (auto* w = findParentComponentOfClass<EditWindowComponent>()) w->goToSeconds (videoDownT); }      // (a click on a clip: the playhead there)
        videoDragId = juce::Uuid::null(); videoMoved = false;
        repaint();
    }
    /** The video lane's menu (also the edit window's Video key's right-click: 'target' is the key). */
    void showVideoLaneMenu (juce::Component* target)
    {
        auto* e = edit();
        if (e == nullptr) return;
        bool anySound = false; for (auto& v : e->videos) anySound = anySound || v.hasSound();
        const bool open = video::pictureOpen (app, editId);
        juce::PopupMenu m;
        m.addSectionHeader ("Video");
        m.addItem (1, "Add video file(s)...  (each is lined up by itself: timecode, then sound)");
        m.addSeparator();
        m.addItem (2, open ? "Close the picture" : "Open the picture", ! e->videos.empty());
        m.addItem (3, "Bring the picture here  (from another screen)", open);
        m.addItem (4, "Hear the camera's sound with the edit", anySound, video::soundOn (*e));
        m.addSeparator();
        m.addItem (5, "Show the video lane", ! e->videos.empty(), e->showVideo);
        juce::Component::SafePointer<EditTimeline> safe (this);
        juce::Component::SafePointer<juce::Component> tgt (target);
        m.showMenuAsync (target != nullptr ? juce::PopupMenu::Options().withTargetComponent (target) : juce::PopupMenu::Options(), [safe, tgt] (int r)
        {
            if (safe == nullptr || r == 0) return;
            auto* ed = safe->edit(); if (ed == nullptr) return;
            auto& a = safe->app;
            if (r == 1) video::addVideos (a, safe->editId, safe->getTopLevelComponent());
            else if (r == 2) video::togglePicture (a, safe->editId);
            else if (r == 3) { if (a.bringWindowOver) a.bringWindowOver (video::windowKey (safe->editId), safe->getTopLevelComponent()); }
            else if (r == 4) video::setSound (a, *ed, ! video::soundOn (*ed));
            else if (r == 5) { ed->showVideo = ! ed->showVideo; a.project.markDirty(); }
            safe->updateSize(); safe->repaint();
        });
    }
    void showVideoClipMenu (const juce::Uuid& clipId)
    {
        auto* e = edit();
        auto* c = e != nullptr ? e->findVideo (clipId) : nullptr;
        if (c == nullptr) return;
        const bool missing = ! c->file.existsAsFile();
        const double head = juce::jmax (0.0, cursorSeconds >= 0.0 ? cursorSeconds : e->playheadSeconds);
        const double fr = c->frameSeconds();
        juce::PopupMenu m;
        m.addSectionHeader (c->file.getFileName());
        m.addItem (1, c->locked ? "Unlock the sync  (then drag it sideways)" : "Lock the sync");
        m.addItem (2, "Line it up again  (timecode, then the camera's sound)", ! missing);
        m.addSeparator();
        m.addItem (3, "One frame earlier", ! c->locked);
        m.addItem (4, "One frame later", ! c->locked);
        m.addItem (5, "Its start at the playhead  (" + formatTimeShort (head, 2) + ")", ! c->locked);
        m.addItem (6, "Type where it starts...", ! c->locked);
        m.addSeparator();
        m.addItem (90, juce::String ("It was ") + video::syncedText (*c) + ".", false);
        m.addItem (91, "Starts at " + (c->start < 0.0 ? "-" + formatTimeShort (-c->start, 3) : formatTimeShort (c->start, 3)) + ", " + formatTimeShort (c->length, 0) + " long"
                       + (c->fps > 0.0 ? ", " + juce::String (c->fps, 3).trimCharactersAtEnd ("0").trimCharactersAtEnd (".") + " fps" : juce::String())
                       + (c->width > 0 ? ", " + juce::String (c->width) + " x " + juce::String (c->height) : juce::String()), false);
        m.addItem (7, "Show the file in its folder", ! missing);
        m.addItem (8, "Find the video file...", true);
        m.addSeparator();
        m.addItem (9, "Take this clip out of the edit  (Ctrl + Z puts it back)");
        juce::Component::SafePointer<EditTimeline> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options(), [safe, clipId, head, fr] (int r)
        {
            if (safe == nullptr || r == 0) return;
            auto* ed = safe->edit(); if (ed == nullptr) return;
            auto* v = ed->findVideo (clipId); if (v == nullptr) return;
            auto& a = safe->app;
            auto* top = safe->getTopLevelComponent();
            switch (r)
            {
                case 1: v->locked = ! v->locked; a.project.changed(); break;
                case 2: video::lineUpAgain (a, safe->editId, clipId, top); return;
                case 3: v->start = juce::jmax (-v->length + 0.5, v->start - fr); v->synced = EditVideo::byHand; a.project.changed(); break;
                case 4: v->start += fr; v->synced = EditVideo::byHand; a.project.changed(); break;
                case 5: v->start = head; v->synced = EditVideo::byHand; a.project.changed(); break;
                case 6: video::typeStart (a, safe->editId, clipId, top); return;
                case 7: v->file.revealToUser(); return;
                case 8: video::findFile (a, safe->editId, clipId, top); return;
                case 9:
                    ed->videos.erase (std::remove_if (ed->videos.begin(), ed->videos.end(), [&clipId] (const EditVideo& x) { return x.id == clipId; }), ed->videos.end());
                    a.project.changed(); a.project.structureChanged();
                    a.setNotice ("The video clip was taken out of the edit. Ctrl + Z puts it back.");
                    break;
                default: return;
            }
            safe->updateSize(); safe->repaint();
        });
    }

    bool inGuideLane (int y) const { const int h = guideH(); return h > 0 && y >= guideTop && y < guideTop + h; }
    juce::Rectangle<int> guideSoloRect (int sx) const { return { sx + 30, guideTop + 3, 18, 16 }; }       // (where the tracks' S is)

    /** One row of the window: the track / bus / VCA it belongs to, and which of that node's rows it is (0 = its own row, 1.. = the extra lane rows under it). */
    struct RowInfo { juce::Uuid node = juce::Uuid::null(); int lane = 0; NodeKind kind = NodeKind::None; int block = 0; };
    mutable std::vector<RowInfo> rowInfo;                              // (one for each of rowTracks(), in the same order)
    /** The rows of this edit, top to bottom. Without the Automation button: one row for every audio track (the edit's own list and order). With it: each audio track followed by
        its extra lane rows, then - under all the audio tracks - every Int Bus, Ext Bus and VCA, each followed by its extra lane rows. An extra lane row has no id (nothing but
        its lane lives there): rowInfo says which node it belongs to. Refreshed on every call, so it is never stale. */
    const std::vector<TrackDef>& rowTracks() const
    {
        rowsCache.clear(); rowInfo.clear();
        auto* e = edit();
        if (e == nullptr) return rowsCache;
        int block = 0;
        auto addNode = [&] (const TrackDef& t, NodeKind kind, bool withLanes)
        {
            const int n = withLanes ? e->laneRowCount (t.id) : 1;
            for (int k = 0; k < n; ++k)
            {
                TrackDef r = t; if (k > 0) r.id = juce::Uuid::null();
                rowsCache.push_back (r); rowInfo.push_back ({ t.id, k, kind, block });
            }
            ++block;
        };
        for (auto* t : app.project.editTracks (*e)) addNode (*t, NodeKind::Track, e->automationOn);
        if (e->automationOn)
        {
            for (int pass = 0; pass < 2; ++pass)                       // the Int Buses, then the Ext Buses
                for (auto& b : app.project.buses)
                    if (b.external == (pass == 1))
                    {
                        TrackDef t; t.id = b.id; t.name = b.name; t.format = b.external ? TrackFormat::Stereo : TrackFormat::Mono;      // (Mono: an Int Bus's pan is a single position, like a mono track's)
                        addNode (t, b.external ? NodeKind::ExtBus : NodeKind::IntBus, true);
                    }
            for (auto& v : app.project.vcas) { TrackDef t; t.id = v.id; t.name = "VCA " + v.label(); t.format = TrackFormat::Stereo; addNode (t, NodeKind::Vca, false); }
        }
        return rowsCache;
    }
    RowInfo infoOf (int row) const { rowTracks(); return juce::isPositiveAndBelow (row, (int) rowInfo.size()) ? rowInfo[(size_t) row] : RowInfo(); }
    /** An audio track's own row (the one with its audio): the only kind of row where pieces are selected, marked and moved and the track's name is picked up. */
    bool isTrackRow (int row) const { const auto i = infoOf (row); return i.kind == NodeKind::Track && i.lane == 0 && ! i.node.isNull(); }
    /** The row (of the audio tracks) at y: an extra lane row, a bus or a VCA row gives the audio track row it is not - this is the row of the track the mouse is nearest to above. */
    int trackRowAtY (int y) const
    {
        rowTracks();
        int row = juce::jlimit (0, juce::jmax (0, (int) rowInfo.size() - 1), (y - bandH()) / juce::jmax (1, rowH));
        while (row > 0 && ! (rowInfo[(size_t) row].kind == NodeKind::Track && rowInfo[(size_t) row].lane == 0)) --row;
        return row;
    }
    /** The first row after the rows of the audio track whose own row is 'row' (its extra lane rows included). */
    int rowAfterBlock (int row) const { rowTracks(); int r = row + 1; while (r < (int) rowInfo.size() && rowInfo[(size_t) r].node == rowInfo[(size_t) row].node) ++r; return r; }
    bool lanesOn (const EditDef& e) const { return e.automationOn; }
    mutable std::vector<TrackDef> rowsCache;
    // (3.18.2: these start as null. A juce::Uuid made without a value is a NEW RANDOM id, never null - so a fresh window believed a shuffle and then a clip move
    //  were under way, and its first two drags went to those instead of to the piece, mark or fade being dragged.)
    juce::Uuid clipMoveRegion = juce::Uuid::null(), clipMoveTrack = juce::Uuid::null(); int clipMoveToRow = -1;   // Shift + drag: one track's clip of a piece moves to another track, staying at the same time
    int rowDragFrom = -1, rowDragTo = -1;       // dragging a track's name up or down to move the track (the edit's order only)
    std::vector<juce::Uuid> selectedTracks;     // track names picked (click; Shift + click: every track in between; Ctrl + click: one more / less) - right-click: remove them
    juce::Uuid trackAnchor = juce::Uuid::null();
    bool trackSelected (const juce::Uuid& id) const { return std::find (selectedTracks.begin(), selectedTracks.end(), id) != selectedTracks.end(); }
    /** A click on a track's name: on its own = only this track (or none, if it was the only one); Shift = every track from the last one clicked to
        this one; Ctrl = this one in or out. */
    void clickTrackName (juce::Uuid id, const juce::ModifierKeys& mods)       // (by value: callers pass an id from rowTracks(), which is rebuilt on every call)
    {
        const auto rows = rowTracks();
        const auto info = rowInfo;
        auto rowOfId = [&] (const juce::Uuid& t) { for (size_t i = 0; i < rows.size(); ++i) if (rows[i].id == t) return (int) i; return -1; };
        const bool ctrl = mods.isCtrlDown() || mods.isCommandDown();
        const int a = rowOfId (trackAnchor), b = rowOfId (id);
        if (mods.isShiftDown() && a >= 0 && b >= 0)
        {
            if (! ctrl) selectedTracks.clear();
            std::vector<juce::Uuid> add;
            for (int i = juce::jmin (a, b); i <= juce::jmax (a, b); ++i)          // only the audio tracks' own rows (not their extra lane rows, buses or VCAs)
                if ((size_t) i < info.size() && info[(size_t) i].kind == NodeKind::Track && info[(size_t) i].lane == 0 && ! info[(size_t) i].node.isNull()) add.push_back (rows[(size_t) i].id);
            for (auto& t : add) if (! trackSelected (t)) selectedTracks.push_back (t);
        }
        else if (ctrl)
        {
            if (trackSelected (id)) selectedTracks.erase (std::remove (selectedTracks.begin(), selectedTracks.end(), id), selectedTracks.end());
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

    /** The viewport would use the arrow keys to scroll: hand every key straight to the edit window instead (it zooms with them). */
    bool keyPressed (const juce::KeyPress& k) override
    {
        if (auto* w = findParentComponentOfClass<EditWindowComponent>()) return w->keyPressed (k);
        return false;
    }

    /** Zooms in / out around the playhead (where it is playing, otherwise the cursor) and puts that point in the MIDDLE of the screen (as far as the start
        of the timeline allows: near the start the playhead stays toward the left, and drifts back there as you zoom out). If the playhead is off screen, the
        middle of what is shown is the centre instead. */
    void zoom (double f)
    {
        const int visW = viewport.getMaximumVisibleWidth();
        const int keep = kNameW + (visW - kNameW) / 2;
        double centre = app.playheadSeconds();
        if (! (centre >= 0 && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == editId)) centre = cursorSeconds;
        const int off = xOf (centre) - viewport.getViewPositionX();
        if (centre < 0 || off < kNameW || off > visW) centre = (double) (viewport.getViewPositionX() + keep - kNameW) / pixelsPerSecond;
        pixelsPerSecond = juce::jlimit (juce::jmin (1.0, juce::jmax (0.01, (double) (visW - kNameW) / timelineSeconds())), 800.0, pixelsPerSecond * f);   // out as far as the whole timeline fits
        updateSize();
        viewport.setViewPosition (juce::jmax (0, xOf (centre) - keep), viewport.getViewPositionY());
        repaint();
    }
    /** Scrolls sideways (if needed) so that this time can be seen. */
    void scrollTo (double seconds)
    {
        const int x = xOf (seconds), vx = viewport.getViewPositionX(), right = vx + viewport.getMaximumVisibleWidth() - 6;
        if (x < vx + kNameW || x > right) viewport.setViewPosition (juce::jmax (0, x - kNameW - 40), viewport.getViewPositionY());
    }
    /** C: scrolls so that the playhead (where it is playing, otherwise the cursor) is in the middle of the window; the zoom stays the same. */
    void centreOnPlayhead()
    {
        double t = app.playheadSeconds();
        if (! (t >= 0 && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == editId)) t = cursorSeconds;
        if (t < 0) return;
        const int visW = viewport.getMaximumVisibleWidth();
        viewport.setViewPosition (juce::jmax (0, xOf (t) - (kNameW + (visW - kNameW) / 2)), viewport.getViewPositionY());
    }
    /** Vertical zoom: taller or shorter track rows (factor > 1 = taller). */
    void zoomVertical (double f)
    {
        const int maxH = juce::jmax (60, viewport.getMaximumVisibleHeight() - bandH());
        const double keep = rowToKeepInTheMiddle();
        rowH = juce::jlimit (12, maxH, (int) std::lround ((double) rowH * f + (f > 1.0 ? 1.0 : -1.0)));
        updateSize();
        // 3.48.0 (asked for on 10 November 2026): the rows grow or shrink round the track that was clicked - it is put in the middle of the window.
        // (The window used to keep its place in pixels, so with taller rows it showed the tracks nearer the top: the one being looked at was gone.)
        const int visH = viewport.getMaximumVisibleHeight(), rowsH = visH - bandH();
        viewport.setViewPosition (viewport.getViewPositionX(), juce::jlimit (0, juce::jmax (0, getHeight() - visH), (int) std::lround (keep * (double) rowH - (double) rowsH * 0.5)));
        repaint();
    }
    /** 3.48.0: the row the up / down arrows keep in the middle of the window, in rows from the first one's top (2.5 = the middle of the third): the
        row last clicked (its name, or anywhere along it) while any of it can be seen; otherwise - none clicked yet, or scrolled away from - whatever
        is in the middle now. */
    int clickedRow = -1;
    double rowToKeepInTheMiddle() const
    {
        const int sy = viewport.getViewPositionY(), rowsH = viewport.getMaximumVisibleHeight() - bandH(), h = juce::jmax (1, rowH);
        if (juce::isPositiveAndBelow (clickedRow, (int) rowTracks().size()) && (clickedRow + 1) * h > sy && clickedRow * h < sy + rowsH) return (double) clickedRow + 0.5;
        return ((double) sy + (double) rowsH * 0.5) / (double) h;
    }
    void noteClickedRow (const juce::MouseEvent& e)                // (the event as it came: the band at the top is pinned over the rows under it)
    {
        if (e.y - viewport.getViewPositionY() < bandH()) return;
        const int row = (e.y - bandH()) / juce::jmax (1, rowH);
        if (juce::isPositiveAndBelow (row, (int) rowTracks().size())) clickedRow = row;
    }

    /** How long the timeline is: the material (or the playhead / cursor, if that is further) and then as much empty room again (at least 10 minutes), so
        there is always space after the end to drag more audio onto. At most 24 hours. */
    double timelineSeconds()
    {
        auto* e = edit();
        double content = juce::jmax (juce::jmax (0.0, e ? e->lengthSeconds() : 0.0, app.playheadSeconds()), juce::jmax (e ? e->playheadSeconds : 0.0, cursorSeconds));
        if (e != nullptr && e->guide.active()) content = juce::jmax (content, (double) e->guide.end() / e->guide.sampleRate);     // (the guide can be scrolled to: it does not make the edit longer)
        return juce::jmin (86400.0, content + juce::jmax (600.0, content));
    }
    void updateSize()
    {
        const double end = timelineSeconds();
        // always at least as big as the visible area, so the ruler, grid and empty rows fill the whole window
        const int contentW = (int) (end * pixelsPerSecond) + kNameW;
        const int contentH = bandH() + juce::jmax (1, (int) rowTracks().size()) * rowH + 8;
        setSize (juce::jmax (contentW, viewport.getMaximumVisibleWidth()), juce::jmax (contentH, viewport.getMaximumVisibleHeight()));
    }

    /** The top band (markers, feedback flags, insert flag, ruler, piece names and edit points) stays at the top of the window however far you scroll down:
        the whole picture is painted once where it is, then the band is painted again over the top of the visible part. */
    void paint (juce::Graphics& g) override
    {
        BusyLabel busyLabel ("drawing the edit window");
        // 3.52.0: while a process window (noise mode, ReTouch ...) plays, this window holds the picture it has: see HeldPicture.h
        const auto visible = viewport.getViewArea();
        const auto tPaint0 = juce::Time::getMillisecondCounterHiRes();
        if (held.show (g, visible, app.isPlaying()))
        {
            if (paintprof::enabled()) paintprof::paintDone ("edit window (held picture)", juce::Time::getMillisecondCounterHiRes() - tPaint0, g.getClipBounds().getWidth(), g.getClipBounds().getHeight());
            return;
        }
        paintDirtyRuns (g, [this] (juce::Graphics& gg) { paintNow (gg); });       // (4.2.8: each separate part of what is to be drawn by itself - DirtyRuns.h)
        const double paintMs = juce::Time::getMillisecondCounterHiRes() - tPaint0;
        if (paintprof::enabled()) paintprof::paintDone ("edit window", paintMs, g.getClipBounds().getWidth(), g.getClipBounds().getHeight());
        held.keep (g, visible, [this] (juce::Graphics& ig) { paintNow (ig); });       // (only while a process window is in use)
    }
    HeldPicture held;
    clipname::Cache nameCache;               // (4.2.8: the files' names, laid out once)
    void paintNow (juce::Graphics& g)
    {
        headerPass = false;
        paintAll (g);
        const int sy = viewport.getViewPositionY();
        if (sy > 0)
        {
            juce::Graphics::ScopedSaveState ss (g);
            g.reduceClipRegion (juce::Rectangle<int> (0, sy, getWidth(), bandH()));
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
        if (shuffleMode && shuffleMoved && ! shuffleId.isNull())     // 3.88.1, Shuffle: the outline of the piece being dragged (the piece itself stays until it swaps)
            if (auto* ed = edit())
                if (const int i = ed->indexOf (shuffleId); i >= 0)
                {
                    const double rt = juce::jmax (1.0, ed->sampleRate);
                    const int x0 = kNameW + (int) std::lround ((double) shuffleGhost / rt * pixelsPerSecond), wd = juce::jmax (2, (int) std::lround ((double) ed->regions[(size_t) i].length() / rt * pixelsPerSecond));
                    const auto area = viewport.getViewArea();
                    const auto box = juce::Rectangle<int> (x0, area.getY() + rulerH, wd, juce::jmax (kLaneH, area.getHeight() - rulerH)).getIntersection (area.withLeft (area.getX() + kNameW));
                    if (! box.isEmpty())
                    {
                        g.setColour (theme::accent.withAlpha (0.10f)); theme::fillBox (g, box);
                        g.setColour (theme::accent.withAlpha (0.9f));  theme::drawBox (g, box);
                    }
                }
    }
    // ---- Alt + drag: a lasso; every piece it touches is selected (whole pieces, overdubs too)
    bool lassoActive = false, lassoMoved = false; juce::Point<int> lassoFrom, lassoTo;
    juce::Rectangle<int> lassoRect() const
    {
        return juce::Rectangle<int>::leftTopRightBottom (juce::jmin (lassoFrom.x, lassoTo.x), juce::jmin (lassoFrom.y, lassoTo.y),
                                                         juce::jmax (lassoFrom.x, lassoTo.x) + 1, juce::jmax (lassoFrom.y, lassoTo.y) + 1);
    }
    /** The pieces (and overdubs) that 'box' touches: the rows of the tracks each one has audio on, over the time it covers. */
    std::vector<juce::Uuid> piecesIn (const EditDef& ed, juce::Rectangle<int> box) const
    {
        std::vector<juce::Uuid> out;
        const double rate = juce::jmax (1.0, ed.sampleRate);
        const auto& rt = rowTracks();
        std::map<juce::Uuid, int> rowOf;
        for (size_t i = 0; i < rt.size(); ++i) if (! rt[i].id.isNull()) rowOf[rt[i].id] = (int) i;
        const int top = bandH();
        auto touches = [&] (const EditRegion& r)
        {
            const int x0 = xOf ((double) r.startSample / rate), x1 = juce::jmax (x0 + 2, xOf ((double) r.endSample() / rate));
            if (x1 < box.getX() || x0 > box.getRight()) return false;
            for (auto& f : r.files)
                if (auto it = rowOf.find (f.trackId); it != rowOf.end() && juce::Rectangle<int> (x0, top + it->second * rowH, x1 - x0, rowH).intersects (box)) return true;
            return false;
        };
        for (auto& r : ed.regions)  if (touches (r)) out.push_back (r.id);
        for (auto& r : ed.overdubs) if (touches (r)) out.push_back (r.id);
        return out;
    }
    void applyLasso (const EditDef& ed)
    {
        selectedRegions = piecesIn (ed, lassoRect());
        selectedRegion = selectedRegions.size() == 1 ? selectedRegions.front() : juce::Uuid::null();      // (one piece: as if it had been clicked)
        moveRegion = juce::Uuid::null(); selectedJoin = -1;
    }
    // ---- what Ctrl / Alt / Shift do here, while they are held: an opaque box over the top right of the tracks, below the band that stays in
    // sight at the top (4.2.28: it was drawn see-through into the corner above the first track's name, too small to read - modhint::Box)
    int shownMods = 0;
    modhint::Box hintBox;
    void placeHintBox()
    {
        if (hintBox.getParentComponent() != &viewport) viewport.addChildComponent (hintBox);
        const int visW = viewport.getMaximumVisibleWidth(), visH = viewport.getMaximumVisibleHeight();
        hintBox.place (shownMods, shownMods != 0 ? modifierHints (shownMods) : juce::StringArray(),
                       { visW - 12, juce::jmin (bandH(), juce::jmax (0, visH - 60)) + 8 }, visW - kNameW - 24, visH - 4);
    }
public:
    /** For tools/fit-check: the box as the keys 'bits' would show it (0: hidden), and what it says. */
    void showHintsFor (int bits) { shownMods = bits; fitHold = bits != 0; placeHintBox(); }
    juce::Rectangle<int> hintBounds() const { return hintBox.isVisible() ? hintBox.getBounds() : juce::Rectangle<int>(); }
    bool fitHold = false;                                // (for tools/fit-check: the box stays as asked for, though no key is held)
    juce::StringArray modifierHints (int bits) const
    {
        using namespace modhint;
        auto* e = edit();
        // (4.2.28: each line checked against what the mouse code does with those keys - the volume change's points (4.2.25) were missing, and
        //  Ctrl + Shift said only "redo")
        if (e != nullptr && lanesOn (*e))                      // automation showing: a click in a row works on the automation
            switch (bits)
            {
                case ctrl:         return { "Click an automation point: delete it", "Drag the line between two points: that stretch up or down, both points together", "Ctrl + Z / Ctrl + Y: undo / redo" };
                case shift:        return { "Click an automation point: delete it" };
                case alt:  case alt | shift:
                                   return { "Drag an automation point: fine steps (and snap does not catch it)" };
                case ctrl | shift: return { "Click an automation point: delete it", "Ctrl + Shift + Z: redo" };
                default:           return {};
            }
        switch (bits)
        {
            case ctrl:         return { "Click a piece: select it whole (then drag it to move it); Ctrl + click more pieces to add them", "Click a track's name: add it to the selection or take it out",
                                        "Drag a volume change's line between two points: that stretch up or down, both points together", "Ctrl + Z / Ctrl + Y: undo / redo" };
            case alt:          return { "Drag: lasso - selects every piece it touches (a fade's corner is still dragged as a fade)",
                                        "Drag a point of a volume change: move that point on every track of the change", "Click a volume change's line: a new point there on every track" };
            case alt | shift:  return { "Drag: lasso - selects every piece it touches", "Drag a point of a volume change: on every track of the change, in fine steps" };
            case ctrl | alt:   return { "Drag over audio: mark 1 - 2 on only the tracks you drag over", "Click a track inside marks 1 - 2: mark only that track, or add one / take one out",
                                        "Drag a volume change's line between two points: that stretch up or down on every track of the change" };
            case shift:        return { "Drag a track's clip: move it to another track (same time)", "Drag a point of a volume change: fine steps",
                                        "Click a track's name: select every track from the last one clicked", "4: insert the part marked in a take window at the playhead (the rest moves later; 4 alone replaces)" };
            case ctrl | alt | shift:
                               return { "Drag a track's clip: move it to another track (same time)", "Click a track's name: add every track from the last one clicked to the selection" };
            case ctrl | shift: return { "Drag a track's clip: move it to another track (same time)", "Click a track's name: add every track from the last one clicked to the selection", "Ctrl + Shift + Z: redo" };
            default:           return {};
        }
    }
    bool headerPass = false;
    int hdrShift = 0;                          // while the mouse works in the sticky band: how far down it has been moved
    int stickyShift (const juce::MouseEvent& e) const
    {
        const int sy = viewport.getViewPositionY();
        return (sy > 0 && e.y >= sy && e.y < sy + bandH()) ? sy : 0;
    }
    juce::MouseEvent shifted (const juce::MouseEvent& e, int by) const { return by == 0 ? e : e.withNewPosition (e.position - juce::Point<float> (0.0f, (float) by)); }

    /** The guide's lane: the clip's waveform where it stands on the timeline (grey: it is a reference, not one of the edit's tracks). The part
        before 0:00 is not drawn; a dashed edge says it carries on there. */
    void paintGuideLane (juce::Graphics& g, const EditDef& e)
    {
        const int h = guideH();
        if (h <= 0) return;
        const auto clip = g.getClipBounds();
        if (clip.getBottom() < guideTop || clip.getY() >= guideTop + h) return;
        if (isFolded ("guide")) { lanefold::paintFoldedBand (g, { 0, guideTop, getWidth(), h }); return; }     // (3.72.0)
        const auto& gd = e.guide;
        g.setColour (juce::Colours::black.withAlpha (0.14f)); g.fillRect (0, guideTop, getWidth(), h);
        g.setColour (juce::Colours::black.withAlpha (0.45f)); g.fillRect (0, guideTop + h - 2, getWidth(), 2);     // (a firm line under it: the tracks begin there)
        const double gr = gd.sampleRate;
        const double startSec = (double) gd.start / gr, endSec = (double) gd.end() / gr;
        const double visStart = juce::jmax (0.0, startSec);
        if (endSec <= visStart) return;
        const int x0 = xOf (visStart), x1 = juce::jmax (x0 + 2, xOf (endSec));
        const auto rr = juce::Rectangle<int> (x0, guideTop + 3, x1 - x0, h - 7);
        if (rr.getRight() < clip.getX() || rr.getX() > clip.getRight()) return;
        const auto grey = juce::Colour (0xffa9afb8);
        g.setColour (grey.withAlpha (guideDrag ? 0.32f : 0.20f)); theme::fillBox (g, rr);          // (3.73.0: rounded)
        {
            setWaveColour (g, juce::Colour (0xffdfe3e8));
            juce::Graphics::ScopedSaveState ss (g); g.reduceClipRegion (rr.reduced (1));
            const double f0 = (double) gd.srcIn / gr + (visStart - startSec), f1 = (double) gd.srcOut / gr;       // (seconds in the file)
            if (! directWave.draw (g, rr.reduced (1), gd.file, f0, f1, guideZoomNow(), nullptr, gr, app.waveShape (AppContext::waveEdit)))          // (3.43.0: its own size, once it has one)
                if (auto* th = thumbnailFor (gd.file)) drawThumbnailEnvelope (g, rr.reduced (1), *th, f0, f1, guideZoomNow(), nullptr, app.waveShape (AppContext::waveEdit));
        }
        g.setColour (grey.withAlpha (0.95f));
        theme::drawBox (g, rr.withTrimmedLeft (startSec < 0.0 ? 2 : 0));
        if (startSec < 0.0) for (int y = rr.getY(); y < rr.getBottom(); y += 6) g.fillRect (rr.getX(), y, 2, 3);       // cut off at 0:00
        if (guideDrag)                                                       // while it is dragged: where it starts now
        {
            const juce::String txt = "starts at " + (startSec < 0.0 ? "-" + formatTimeShort (-startSec, 2) + "  (before 0:00)" : formatTimeShort (startSec, 2));
            const auto box = juce::Rectangle<int> (juce::jmax (x0, viewport.getViewPositionX() + kNameW) + 6, guideTop + 5, 190, 18);
            g.setColour (juce::Colour (0xf0101418)); g.fillRoundedRectangle (box.toFloat(), 4.0f);
            g.setColour (juce::Colours::white); g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            g.drawText (txt, box.reduced (6, 0), juce::Justification::centredLeft, false);
        }
    }
    /** The guide's place in the name column: GUIDE, the take and track it is, and its S. */
    void paintGuideName (juce::Graphics& g, const EditDef& e, int sx)
    {
        const int h = guideH();
        if (h <= 0) return;
        const auto r = juce::Rectangle<int> (sx, guideTop, kNameW, h);
        const auto grey = juce::Colour (0xffa9afb8);
        if (isFolded ("guide")) { lanefold::paintFoldedName (g, r, "GUIDE  -  " + e.guide.takeName, grey); return; }      // (3.72.0)
        g.setColour (theme::panel); g.fillRect (r);
        g.setColour (grey.withAlpha (0.16f)); g.fillRect (r);
        g.setColour (grey); g.fillRect (r.withWidth (6));
        g.setColour (juce::Colours::black.withAlpha (0.45f)); g.fillRect (sx, guideTop + h - 2, kNameW, 2);
        auto drawS = [&] (juce::Rectangle<int> b, bool on)
        {
            const auto c = juce::Colour (0xfff2c200);
            g.setColour (on ? c : juce::Colour (0xff2a2f36)); g.fillRoundedRectangle (b.toFloat(), 3.0f);
            g.setColour (on ? c.brighter (0.3f) : theme::border); g.drawRoundedRectangle (b.toFloat(), 3.0f, 1.0f);
            g.setColour (on ? juce::Colours::black : theme::text); g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText ("S", b, juce::Justification::centred, false);
        };
        drawS (guideSoloRect (sx), guideSolo);
        g.setColour (theme::text); g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
        g.drawText ("GUIDE", sx + 54, guideTop + 3, kNameW - 60, 16, juce::Justification::centredLeft, true);
        g.setColour (theme::dimText); g.setFont (juce::FontOptions (11.5f));
        g.drawText (e.guide.takeName + "  -  " + e.guide.trackName, sx + 10, guideTop + 21, kNameW - 16, 16, juce::Justification::centredLeft, true);
        if (h >= 58)
            g.drawText (guideSelected ? "Up / Down, , / . size the guide" : guideSolo ? "S on: Space plays the guide only" : "drag it sideways to line it up", sx + 10, guideTop + 37, kNameW - 16, 16, juce::Justification::centredLeft, true);
        if (guideSelected)                                                     // 3.43.0: selected - the keys size the guide alone
        {
            g.setColour (theme::accent.withAlpha (0.16f)); theme::fillBox (g, r.withTrimmedLeft (6).withTrimmedBottom (2));
            g.setColour (theme::accent); theme::drawBox (g, r.withTrimmedBottom (2), 2.0f);
        }
        lanefold::paintTriangle (g, lanefold::triangleBox (sx, kNameW, guideTop), true, grey);                // (3.72.0: fold it)
    }
    /** Right-click on the guide: take it away, put its start at 0:00 or at the playhead, hide it. */
    void showGuideMenu()
    {
        auto* e = edit();
        if (e == nullptr || ! e->guide.active()) return;
        const double head = juce::jmax (0.0, cursorSeconds >= 0.0 ? cursorSeconds : e->playheadSeconds);
        juce::PopupMenu m;
        m.addSectionHeader ("Visual guide: " + e->guide.takeName + " - " + e->guide.trackName);
        m.addItem (1, "Move its start to 0:00");
        m.addItem (2, "Move its start to the playhead  (" + formatTimeShort (head, 2) + ")");
        m.addSeparator();
        m.addItem (3, "Hide the guide  (the Guide button shows it again)");
        m.addItem (4, "Remove the guide from this edit  (Undo brings it back)");
        juce::Component::SafePointer<EditTimeline> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options(), [safe, head] (int r)
        {
            if (safe == nullptr || r == 0) return;
            auto* ed = safe->edit();
            if (ed == nullptr || ! ed->guide.active()) return;
            if (r == 1) ed->guide.start = 0;
            else if (r == 2) ed->guide.start = (juce::int64) std::llround (head * ed->guide.sampleRate);
            else if (r == 3) { if (safe->guideSolo) safe->setGuideSolo (false); ed->showGuide = false; safe->app.project.markDirty(); safe->updateSize(); safe->repaint(); safe->guideButtonsChanged(); return; }
            else if (r == 4) { if (safe->guideSolo) safe->setGuideSolo (false); ed->guide = EditGuide(); }
            safe->app.project.changed();
            safe->updateSize(); safe->repaint(); safe->guideButtonsChanged();
        });
    }
    /** The guide's S: on = Space (and the play buttons) play the guide on its own, off = the edit as usual. Playing this edit now: it carries on
        from where it is, the other way. */
    void setGuideSolo (bool on)
    {
        guideSolo = on;
        repaint();
        if (app.isPlaying() && ! app.engine.isRecording() && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == editId)
            if (auto* w = findParentComponentOfClass<EditWindowComponent>()) w->replayFromPlayhead();
    }
    /** The window's Guide button follows the edit (set by the window). */
    std::function<void()> onGuideChanged;
    void guideButtonsChanged() { if (onGuideChanged) onGuideChanged(); }
    void guideMouseDown (const juce::MouseEvent& e, EditDef& ed)
    {
        const int sx = viewport.getViewPositionX();
        if (e.mods.isPopupMenu()) { showGuideMenu(); return; }
        if (e.x >= sx && e.x < sx + kNameW)                                  // the name column: the S, and (3.43.0) a click anywhere in it selects the guide for sizing
        {
            if (guideSoloRect (sx).expanded (2).contains (e.getPosition())) setGuideSolo (! guideSolo);
            selectGuide (true);
            return;
        }
        if (guideSolo && app.isPlaying() && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == editId) app.stopPlayback();   // (what plays would no longer be where it is drawn)
        guideDrag = true; guideMoved = false; guideDragBase = ed.guide.start;
        setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        repaint();
    }
    void guideMouseDrag (const juce::MouseEvent& e, EditDef& ed)
    {
        if (! guideMoved && std::abs (e.getDistanceFromDragStartX()) < 3) return;
        guideMoved = true;
        const double gr = ed.guide.sampleRate;
        const auto keep = juce::jmin (ed.guide.length() / 2, (juce::int64) std::llround (0.5 * gr));     // (it can go before 0:00, but never all of it)
        ed.guide.start = juce::jmax (-(ed.guide.length() - keep), guideDragBase + (juce::int64) std::llround ((double) e.getDistanceFromDragStartX() / pixelsPerSecond * gr));
        app.project.markDirty();
        repaint();
    }

    void paintAll (juce::Graphics& g)
    {
        g.fillAll (theme::wave);
        auto* e = edit();
        if (e == nullptr) return;
        const auto tracks = headerPass ? std::vector<TrackDef>() : rowTracks();
        const auto info = headerPass ? std::vector<RowInfo>() : rowInfo;               // (what each row is: see rowTracks)
        const int top = bandH();
        const int rowsEnd = top + juce::jmax (1, (int) tracks.size()) * rowH;

        for (size_t i = 0; i < tracks.size(); ++i)
        {
            g.setColour ((info[i].block & 1) ? theme::waveAlt : theme::wave);          // (a track and its extra lane rows share a shade)
            g.fillRect (0, top + (int) i * rowH, getWidth(), rowH);
            theme::paintStaff (g, { 0, top + (int) i * rowH, getWidth(), rowH });                                         // (the Manuscript UI: staves)
        }
        for (int i = (int) tracks.size(), y = top + (int) tracks.size() * rowH, blk = info.empty() ? 0 : info.back().block + 1; y < getHeight(); ++i, ++blk, y += rowH)       // empty rows carry on to the bottom of the window
        {
            g.setColour (((blk & 1) ? theme::waveAlt : theme::wave).withMultipliedBrightness (0.97f));
            g.fillRect (0, y, getWidth(), rowH);
        }
        g.setColour (theme::ruler); g.fillRect (0, 0, getWidth(), rulerH);
        g.setColour (juce::Colours::black.withAlpha (0.22f)); g.fillRect (0, 0, getWidth(), markH);          // the marker strip
        g.setColour (theme::manuscript() ? theme::accent.withAlpha (0.10f) : juce::Colour (0x2635b7c9)); g.fillRect (0, markH, getWidth(), fbH);   // the feedback strip (its own line, tinted)
        if (barsH > 0) { g.setColour (juce::Colours::black.withAlpha (0.12f)); g.fillRect (0, barsTop(), getWidth(), barsH); g.setColour (theme::border.withAlpha (0.6f)); g.fillRect (0, barsTop(), getWidth(), 1); }   // the bars lane (4.2.11)
        // the labelled lines, and fainter unlabelled ones between them: 5 s -> every 1 s, 1 s -> every 0.5 s, then 0.25 s (two zoom steps), then 0.1 s however far in.
        // 3.23.0: far out the labels step on past 5 minutes (10, 15, 30 min, 1 h ...) so the times never run into each other (timefmt::rulerSteps)
        const auto ruler = timefmt::rulerSteps (pixelsPerSecond);
        const double step = ruler.step, minor = ruler.minor;
        const int minorPer = juce::jmax (1, (int) std::lround (step / minor));
        for (int n = 0; (double) n * minor * pixelsPerSecond < getWidth(); ++n)
        {
            if (n % minorPer == 0) continue;
            g.setColour (theme::grid.withAlpha (0.45f)); g.drawVerticalLine (xOf ((double) n * minor), (float) rulerH - 6, (float) getHeight());
        }
        g.setFont (11.0f);
        for (double s = 0; s * pixelsPerSecond < getWidth(); s += step)
        {
            const int x = xOf (s);
            g.setColour (theme::grid); g.drawVerticalLine (x, (float) rulerH - 8, (float) getHeight());
            g.setColour (theme::dimText); g.drawText (formatTimeShort (s, 0), x + 3, rulerTop, 64, 14, juce::Justification::left);
        }

        paintGuideLane (g, *e);
        paintTuningLane (g, *e);                                   // 3.63.0
        paintVideoLane (g, *e);                                    // 3.68.0
        if (e->isEmpty())
        {
            g.setColour (theme::dimText); g.setFont (16.0f);
            g.drawText ("Empty. In a take window: press 1 and 2 to mark the part you want, then 3 (or the 'To edit' button).",
                        kNameW + 20, top + 10, 900, 24, juce::Justification::left);
        }

        const double rate = juce::jmax (1.0, e->sampleRate);
        // Only what is inside the clip is drawn: a piece wholly left or right of it is skipped, and so are the rows above and below it (the meters'
        // repaint, several times a second, is a narrow column: it must not cost as much as the whole picture).
        const auto clip = g.getClipBounds();
        const bool lanesVisible = clip.getY() < top;
        std::vector<juce::Colour> rowColour; for (auto& t : tracks) rowColour.push_back (chan::of (app.project, t.id));
        paintprof::Scope profPieces ("edit window", "pieces");
        // 3.84.0, the "fx" key off (EditDef::showFxJoins): the joins an offline fix made are not shown, and the pieces either side of one are
        // drawn as one clip - one banner over the run of them, no frame ends or rounded corners where they meet, no fade tints, hatching,
        // line or "fx" tag (below). Each piece still draws its own file's wave, so what is seen is what plays. A SELECTED piece keeps its own
        // orange frame and its own stretch of the banner: what a click took hold of is the real piece, and it shows.
        const bool hidingFx = ! e->showFxJoins;
        // 4.2.24 (asked for on 18 December 2026, with a picture of an edit zoomed in: the take coming in after the edit has its name in the strip,
        // the take before it - which begins far to the left of what is shown - has an empty strip, though each of its rows shows its file's name
        // at the left edge): a title in the name strip is written from the left edge of the view when its piece begins before it, so it is
        // always there to read while any of the piece is in view.
        const int stripLeft = viewport.getViewPositionX() + kNameW;
        auto titleBox = [stripLeft] (juce::Rectangle<int> strip) { return stripTitleBox (strip, stripLeft); };
        if (hidingFx && lanesVisible)
            for (size_t k = 0; k < e->regions.size();)
            {
                size_t j = k;
                while (j + 1 < e->regions.size() && e->isHiddenJoin ((int) j + 1)) ++j;          // the run k..j is one clip to the eye
                const auto& first = e->regions[k]; const auto& last = e->regions[j];
                const int x0 = xOf ((double) first.startSample / rate);
                const int x1 = xOf ((double) last.startSample / rate) + juce::jmax (3, (int) ((double) last.length() / rate * pixelsPerSecond));
                const auto lane = juce::Rectangle<int> (x0, rulerH + 11, juce::jmax (3, x1 - x0), kLaneH - 13);
                if (lane.getX() - 60 <= clip.getRight() && lane.getRight() + 60 >= clip.getX())
                {
                    const bool one = j == k, selOne = one && isSelected (first.id);
                    const auto plate = selOne ? juce::Colour (0xffc26500) : theme::accent;
                    g.setColour (plate); theme::fillBox (g, lane);
                    const EditRegion* longest = &first;
                    for (size_t i = k; i <= j; ++i)
                    {
                        const auto& ri = e->regions[i];
                        if (ri.length() > longest->length()) longest = &ri;
                        if (one || ! isSelected (ri.id)) continue;
                        juce::Graphics::ScopedSaveState ss (g);                                    // the selected piece's own stretch of the banner
                        const int sx = xOf ((double) ri.startSample / rate);
                        const int sr = i < j ? xOf ((double) e->regions[i + 1].startSample / rate) : lane.getRight();
                        g.reduceClipRegion (juce::Rectangle<int>::leftTopRightBottom (sx, lane.getY(), juce::jmax (sx + 2, sr), lane.getBottom()));
                        g.setColour (juce::Colour (0xffc26500)); theme::fillBox (g, lane);
                    }
                    g.setColour (theme::manuscript() ? theme::inkOn (plate) : juce::Colours::white); g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
                    // the name: of the longest piece of the run (the take the fixes were made in). The times in the take only when the run
                    // begins and ends in the same take - otherwise they would be of two different files
                    const auto title = one ? first.takeName + "   " + formatTimeShort ((double) first.srcIn / rate, 2) + " - " + formatTimeShort ((double) first.srcOut / rate, 2)
                                           : longest->takeName + (first.takeName == last.takeName ? "   " + formatTimeShort ((double) first.srcIn / rate, 2) + " - " + formatTimeShort ((double) last.srcOut / rate, 2) : juce::String());
                    g.drawText (title, titleBox (lane), juce::Justification::centredLeft, true);
                    drawFadeHandles (g, lane, first, rate, k == 0, false);
                    drawFadeHandles (g, lane, last, rate, false, j + 1 == e->regions.size());
                }
                k = j + 1;
            }
        for (size_t k = 0; k < e->regions.size(); ++k)
        {
            const auto& r = e->regions[k];
            const bool hidL = e->isHiddenJoin ((int) k), hidR = e->isHiddenJoin ((int) k + 1);    // (3.84.0: this piece's start / end is a join that is not shown)
            const int x0 = xOf ((double) r.startSample / rate);
            const int wpx = hidR ? juce::jmax (1, xOf ((double) e->regions[k + 1].startSample / rate) - x0)       // (it meets the next piece to the pixel)
                                 : juce::jmax (3, (int) ((double) r.length() / rate * pixelsPerSecond));
            const int fadeReach = (int) (juce::jmax (r.inEnd - r.inStart, r.outEnd - r.outStart) * pixelsPerSecond) + 60;      // (the fades and handles reach outside the piece)
            if (x0 - fadeReach > clip.getRight() || x0 + wpx + fadeReach < clip.getX()) continue;
            const bool selected = isSelected (r.id);
            // a box of this piece, open at the ends that are not shown: drawn wider there and cut off at the piece's own edge
            auto openBox = [&] (juce::Rectangle<int> rr, bool frame, float thickness)
            {
                if (! hidL && ! hidR) { if (frame) theme::drawBox (g, rr, thickness); else theme::fillBox (g, rr); return; }
                juce::Graphics::ScopedSaveState ss (g); g.reduceClipRegion (rr);
                const auto wide = rr.withLeft (rr.getX() - (hidL ? 14 : 0)).withRight (rr.getRight() + (hidR ? 14 : 0));
                if (frame) theme::drawBox (g, wide, thickness); else theme::fillBox (g, wide);
            };

            auto lane = juce::Rectangle<int> (x0, rulerH + 11, wpx, kLaneH - 13);   // below the flags, so the title has a line to itself
            if (lanesVisible && ! hidingFx)
            {
                const auto plate = selected ? juce::Colour (0xffc26500) : theme::accent;
                g.setColour (plate);
                theme::fillBox (g, lane);                                                   // (3.73.0: rounded)
                g.setColour (theme::manuscript() ? theme::inkOn (plate) : juce::Colours::white); g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
                g.drawText (r.takeName + "   " + formatTimeShort ((double) r.srcIn / rate, 2) + " - " + formatTimeShort ((double) r.srcOut / rate, 2),
                            titleBox (lane), juce::Justification::centredLeft, true);
                drawFadeHandles (g, lane, r, rate, k == 0, k + 1 == e->regions.size());
            }

            for (size_t ti = 0; ti < tracks.size(); ++ti)
            {
                if (tracks[ti].id.isNull()) continue;                                              // (an extra lane row: no audio)
                auto rr = juce::Rectangle<int> (x0, top + (int) ti * rowH + 3, wpx, rowH - 6);
                if (rr.getBottom() < clip.getY() || rr.getY() > clip.getBottom()) continue;       // the row is off the screen
                const RegionFile* rf = nullptr;
                for (auto& f : r.files) if (f.trackId == tracks[ti].id) rf = &f;
                if (rf == nullptr) continue;
                juce::int64 srcA = r.srcIn, srcB = r.srcOut;
                if (tracks[ti].isLtc)                                   // LTC is cut hard: from the first sample of the piece's fade-in, to one sample before the next piece's fade-in
                {
                    const auto lb = r.fadeInBegin(), le = ltcEndOf (r, k + 1 < e->regions.size() ? &e->regions[k + 1] : nullptr);
                    if (le <= lb) continue;
                    const int lx0 = xOf ((double) lb / rate);
                    rr = juce::Rectangle<int> (lx0, rr.getY(), juce::jmax (1, xOf ((double) le / rate) - lx0), rr.getHeight());
                    srcA = r.srcIn + (lb - r.startSample); srcB = r.srcIn + (le - r.startSample);
                }
                const auto tc = rowColour[ti];
                g.setColour (selected ? chan::clipFill (tc, true) : chan::clipFill (tc));
                openBox (rr, false, 0.0f);                                                   // (3.73.0: rounded)
                // the wave's room: a pixel inside the box - but right up to an end that is not shown (3.84.0), or the wave would have a gap there
                const auto wr = rr.reduced (0, 1).withLeft (rr.getX() + (hidL ? 0 : 1)).withRight (rr.getRight() - (hidR ? 0 : 1));
                if (r.waiting.active() && (r.waiting.tracks.empty() || std::find (r.waiting.tracks.begin(), r.waiting.tracks.end(), rf->trackId) != r.waiting.tracks.end()))
                    drawWaitingBlock (g, rr.reduced (1), r.waiting.name, theme::text, r.waiting.rx);
                else
                {
                    setWaveColour (g, chan::waveColour (tc));
                    juce::Graphics::ScopedSaveState ss (g); g.reduceClipRegion (wr);
                    const auto wcd = app.waveColourOf (editId, rf->file);
                    if (! directWave.draw (g, wr, rf->file, (double) (srcA - rf->fileStart) / rate, (double) (srcB - rf->fileStart) / rate, app.waveZoom, wcd.get(), rate, app.waveShape (AppContext::waveEdit)))
                        if (auto* th = thumbnailFor (rf->file)) drawThumbnailEnvelope (g, wr, *th, (double) (srcA - rf->fileStart) / rate, (double) (srcB - rf->fileStart) / rate, app.waveZoom, wcd.get(), app.waveShape (AppContext::waveEdit));
                }
                g.setColour (selected ? juce::Colour (0xffc26500) : tc.withAlpha (0.9f));         // the selected piece gets an orange frame
                if (selected) theme::drawBox (g, rr, 2.0f);                                       // (all round it, whatever is hidden: the real piece)
                else openBox (rr, true, 1.0f);
            }

            // this piece's fades: fade-in (yellow) and fade-out (orange)
            auto shade = [&] (juce::int64 a, juce::int64 b, juce::Colour c)
            {
                if (b <= a) return;
                g.setColour (c);
                g.fillRect (juce::Rectangle<int> (xOf ((double) a / rate), top, juce::jmax (2, xOf ((double) b / rate) - xOf ((double) a / rate)), rowsEnd - top));
            };
            if (! hidL) shade (r.fadeInBegin(), r.fadeInFinish(), selectedJoin == (int) k ? juce::Colour (0x77ffd24a) : juce::Colour (0x44ffd24a));
            if (! hidR) shade (r.fadeOutBegin(), r.fadeOutFinish(), selectedJoin == (int) k + 1 ? juce::Colour (0x77ff9d2e) : juce::Colour (0x44ff9d2e));
        }

        // 3.45.0: through every crossfade, the sound it makes on each track - both pieces' audio through their fades, added (XfadeWaveCache) - instead of
        // one file up to the join and the other after it; hatched, with the fades' tint over it. Until the mix is worked out (a moment, on its own thread)
        // the old picture stays. Not where the crossfade is under 4 pixels wide (nothing to see), on the LTC track (cut hard), or on a part out for processing.
        profPieces.next ("crossfades");
        for (size_t k = 1; k < e->regions.size(); ++k)
        {
            const auto& a = e->regions[k - 1]; const auto& b = e->regions[k];
            const juce::int64 z0 = juce::jmax (a.startSample, juce::jmin (a.fadeOutBegin(), b.fadeInBegin()));
            const juce::int64 z1 = juce::jmin (b.endSample(), juce::jmax (a.fadeOutFinish(), b.fadeInFinish()));
            if (z1 <= z0) continue;
            const int xa = xOf ((double) z0 / rate), xb = xOf ((double) z1 / rate);
            if (xb - xa < 4 || xb < clip.getX() || xa > clip.getRight()) continue;
            const int xj = juce::jlimit (xa, xb, xOf ((double) b.startSample / rate));
            const bool selA = isSelected (a.id), selB = isSelected (b.id);
            auto waitingOn = [] (const EditRegion& r, const RegionFile* f)
            {
                return f != nullptr && r.waiting.active() && (r.waiting.tracks.empty() || std::find (r.waiting.tracks.begin(), r.waiting.tracks.end(), f->trackId) != r.waiting.tracks.end());
            };
            for (size_t ti = 0; ti < tracks.size(); ++ti)
            {
                if (tracks[ti].id.isNull() || tracks[ti].isLtc) continue;
                const auto row = juce::Rectangle<int> (xa, top + (int) ti * rowH + 3, xb - xa, rowH - 6);
                if (row.getBottom() < clip.getY() || row.getY() > clip.getBottom() || row.getHeight() < 4) continue;
                const RegionFile* fa = nullptr; const RegionFile* fb = nullptr;
                for (auto& f : a.files) if (f.trackId == tracks[ti].id) fa = &f;
                for (auto& f : b.files) if (f.trackId == tracks[ti].id) fb = &f;
                if ((fa == nullptr && fb == nullptr) || waitingOn (a, fa) || waitingOn (b, fb)) continue;
                XfadeWaveCache::Side sa, sb;
                sa.fades = XfadeWaveCache::Fades::of (a); sb.fades = XfadeWaveCache::Fades::of (b);
                if (fa != nullptr) { sa.file = fa->file; sa.offset = a.srcIn - a.startSample - fa->fileStart; }
                if (fb != nullptr) { sb.file = fb->file; sb.offset = b.srcIn - b.startSample - fb->fileStart; }
                const auto mix = xfadeWaves.get (sa, sb, z0, z1);
                if (mix == nullptr) continue;
                const auto tc = rowColour[ti];
                const auto inner = row.reduced (0, 1);                                   // (the frame's top and bottom lines stay)
                g.setColour (chan::clipFill (tc, selA)); g.fillRect (inner.withRight (xj));
                g.setColour (chan::clipFill (tc, selB)); g.fillRect (inner.withLeft (xj));
                {
                    juce::Graphics::ScopedSaveState ss (g); g.reduceClipRegion (inner);
                    setWaveColour (g, chan::waveColour (tc));
                    const auto wcA = fa != nullptr ? app.waveColourOf (editId, fa->file) : nullptr, wcB = fb != nullptr ? app.waveColourOf (editId, fb->file) : nullptr;
                    drawXfadeMix (g, inner, *mix, rate, wcA.get(), wcB.get(), sa, sb);
                    const bool hid = e->isHiddenJoin ((int) k);                          // (3.84.0: the sound through it still, but not marked as a crossfade)
                    g.setColour (theme::text.withAlpha (0.14f));                         // the hatching: a crossfade, not one take
                    for (int hx = inner.getX() - inner.getHeight(); hx < inner.getRight() && ! hid; hx += 7)
                        g.drawLine ((float) hx, (float) inner.getBottom(), (float) (hx + inner.getHeight()), (float) inner.getY(), 1.0f);
                    auto tint = [&] (juce::int64 s0, juce::int64 s1, juce::Colour col)
                    {
                        if (s1 <= s0 || hid) return;
                        g.setColour (col); g.fillRect (juce::Rectangle<int>::leftTopRightBottom (xOf ((double) s0 / rate), inner.getY(), juce::jmax (xOf ((double) s0 / rate) + 2, xOf ((double) s1 / rate)), inner.getBottom()));
                    };
                    tint (a.fadeOutBegin(), a.fadeOutFinish(), selectedJoin == (int) k ? juce::Colour (0x77ff9d2e) : juce::Colour (0x44ff9d2e));
                    tint (b.fadeInBegin(), b.fadeInFinish(), selectedJoin == (int) k ? juce::Colour (0x77ffd24a) : juce::Colour (0x44ffd24a));
                }
                if (selA) { g.setColour (juce::Colour (0xffc26500)); g.fillRect (xa, row.getY() + 1, xj - xa, 1); g.fillRect (xa, row.getBottom() - 2, xj - xa, 1); }     // (a selected piece's frame is 2 px)
                if (selB) { g.setColour (juce::Colour (0xffc26500)); g.fillRect (xj, row.getY() + 1, xb - xj, 1); g.fillRect (xj, row.getBottom() - 2, xb - xj, 1); }
            }
        }

        // 3.62.0: the name of the file each piece plays, small, at its top-left on every track (after the crossfades, which are drawn over the pieces' starts)
        profPieces.next ("file names");
        {
            const int visibleLeft = viewport.getViewPositionX() + kNameW;
            for (size_t k = 0; k < e->regions.size(); ++k)
            {
                const auto& r = e->regions[k];
                if (e->isHiddenJoin ((int) k)) continue;                                           // (3.84.0: one name for what looks like one clip - its first piece's)
                const int x0 = xOf ((double) r.startSample / rate);
                const int wpx = juce::jmax (3, (int) ((double) r.length() / rate * pixelsPerSecond));
                if (x0 > clip.getRight() || x0 + wpx < clip.getX()) continue;
                for (size_t ti = 0; ti < tracks.size(); ++ti)
                {
                    if (tracks[ti].id.isNull() || tracks[ti].isLtc) continue;
                    const auto rr = juce::Rectangle<int> (x0, top + (int) ti * rowH + 3, wpx, rowH - 6);
                    if (rr.getY() + 16 < clip.getY() || rr.getY() > clip.getBottom()) continue;
                    for (auto& f : r.files)
                        if (f.trackId == tracks[ti].id) { clipname::draw (g, rr.reduced (1), f.file, visibleLeft, &nameCache); break; }
                }
            }
        }

        profPieces.next ("edit points");   // (4.2.39: "edit points and the rest" is now this and the five parts after it - a slow drawing's line in the log says which)
        // The edit points: every fade of the edit, numbered in order along the timeline. Edit 1 is where the first piece starts, the last one is where
        // the final piece fades out, and each join between two pieces is one edit. (Overdubs do not count.) The flag stands in the middle of the crossfade
        // (or of the gap, when the fades do not overlap). Click one to select it; double-click or T opens the Trim window on it.
        int editNumber = 0;                                                                     // joins made by an offline fix (pitch, repair, de-click, export for processing) are not edits: no number
        for (int k = 0; k <= (int) e->regions.size() && ! e->regions.empty(); ++k)
        {
            if (e->isHiddenJoin (k)) continue;                                                  // (3.84.0: the "fx" key is off - no line, no tag; it never had a number)
            const int x = xOf ((double) editPointSample (*e, k) / rate);
            const bool js = selectedJoin == k;
            if (x + 12 < clip.getX() || x - 12 > clip.getRight())                                // (3.27.1: a flag off the clip is not drawn - every one used to be, at every playhead frame; the numbers still count)
            {
                if (! e->isUnnumberedJoin (k)) ++editNumber;
                continue;
            }
            if (glueMode && e->isSnipJoin (k))                                                  // 3.35.0: glue mode - every snip lit, the one under the glue pot most
            {
                const bool hot = glueHover == k;
                const auto glue = juce::Colour (0xffe8b923);
                const auto& a = e->regions[(size_t) k - 1]; const auto& b = e->regions[(size_t) k];
                const int x0 = xOf ((double) juce::jmin (a.fadeOutBegin(), b.fadeInBegin()) / rate), x1 = xOf ((double) juce::jmax (a.fadeOutFinish(), b.fadeInFinish()) / rate);
                g.setColour (glue.withAlpha (hot ? 0.30f : 0.12f)); g.fillRect (x0, rulerH, juce::jmax (2, x1 - x0), rowsEnd - rulerH);
                g.setColour (glue.withAlpha (hot ? 1.0f : 0.8f)); g.fillRect (x - (hot ? 1 : 0), rulerH, hot ? 3 : 1, rowsEnd - rulerH);
                juce::Path tri; tri.addTriangle ((float) x - 5, (float) rulerH, (float) x + 5, (float) rulerH, (float) x, (float) rulerH + 8);
                g.fillPath (tri);
                const auto badge = juce::Rectangle<int> (x - 9, rulerH - 14, 18, 13);
                g.setColour (glue); g.fillRoundedRectangle (badge.toFloat(), 3.0f);
                if (hot) { g.setColour (juce::Colours::white); g.drawRoundedRectangle (badge.toFloat().expanded (1.0f), 3.5f, 1.2f); }
                g.setColour (juce::Colour (0xff20242c)); g.setFont (juce::FontOptions (9.0f, juce::Font::bold));
                g.drawText ("sn", badge, juce::Justification::centred);
                continue;
            }
            if (e->isUnnumberedJoin (k))                                                         // an offline fix's join ("fx") or a snip ("sn"): no number
            {
                g.setColour (js ? juce::Colour (0xffc26500) : theme::dimText.withAlpha (0.7f));
                g.fillRect (x, rulerH, 1, rowsEnd - rulerH);
                juce::Path tri; tri.addTriangle ((float) x - 4, (float) rulerH, (float) x + 4, (float) rulerH, (float) x, (float) rulerH + 6);
                g.fillPath (tri);
                const auto badge = juce::Rectangle<int> (x - 8, rulerH - 13, 16, 11);          // a small grey "fx" tag instead of a number
                g.setColour (js ? juce::Colour (0xffc26500) : theme::dimText.withAlpha (0.55f)); g.fillRoundedRectangle (badge.toFloat(), 3.0f);
                g.setColour (juce::Colours::white); g.setFont (juce::FontOptions (8.5f, juce::Font::bold));
                g.drawText (e->isSnipJoin (k) ? "sn" : "fx", badge, juce::Justification::centred);
                continue;
            }
            ++editNumber;
            g.setColour (js ? juce::Colour (0xffc26500) : theme::text);
            g.fillRect (x - 1, rulerH, 2, rowsEnd - rulerH);
            juce::Path tri; tri.addTriangle ((float) x - 6, (float) rulerH, (float) x + 6, (float) rulerH, (float) x, (float) rulerH + 9);
            g.fillPath (tri);
            const auto badge = juce::Rectangle<int> (x - 11, rulerH - 16, 22, 15);              // the number, above the flag
            g.setColour (js ? juce::Colour (0xffc26500) : theme::accent); g.fillRoundedRectangle (badge.toFloat(), 3.0f);
            g.setColour (juce::Colours::white); g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText (juce::String (editNumber), badge, juce::Justification::centred);
        }

        // 4.2.17: the edit's long fades (VolumeArea::fade) - the fade at its end or its start made longer than its piece. Tinted down the rows like a
        // piece's fade (orange out, yellow in) and drawn as the same white slope, here across every piece's banner it lies over.
        for (auto& a : e->areas)
        {
            juce::int64 f = 0, t = 0;
            if (a.fade == 0 || ! e->longFadeSpan (a, f, t)) continue;
            const bool out = a.fade == VolumeArea::kFadeOut;
            const int xa = xOf ((double) f / rate), xb = xOf ((double) t / rate);
            if (xb < clip.getX() - 2 || xa > clip.getRight() + 2) continue;
            g.setColour (out ? juce::Colour (0x44ff9d2e) : juce::Colour (0x44ffd24a));
            g.fillRect (juce::Rectangle<int> (xa, top, juce::jmax (2, xb - xa), rowsEnd - top));
            if (lanesVisible)
            {
                const float y0 = (float) rulerH + 12.0f, y1 = (float) (rulerH + kLaneH) - 3.0f;      // (the banners' lane: full level at the top)
                g.setColour (juce::Colours::black.withAlpha (0.35f)); g.drawLine ((float) xa, out ? y0 + 1.0f : y1 + 1.0f, (float) xb, out ? y1 + 1.0f : y0 + 1.0f, 1.0f);
                g.setColour (juce::Colours::white.withAlpha (0.9f));  g.drawLine ((float) xa, out ? y0 : y1, (float) xb, out ? y1 : y0, 1.4f);
            }
        }

        // overdubs: narrower pieces in the middle of each track row, laid over the edit
        for (auto& r : e->overdubs)
        {
            const int x0 = xOf ((double) r.startSample / rate);
            const int wpx = juce::jmax (3, (int) ((double) r.length() / rate * pixelsPerSecond));
            const bool selected = isSelected (r.id);
            auto lane = juce::Rectangle<int> (x0, rulerH + 14, wpx, kLaneH - 18);
            g.setColour (selected ? juce::Colour (0xffc26500) : juce::Colour (0xff6a4cc2)); theme::fillBox (g, lane);       // (3.73.0: rounded)
            g.setColour (juce::Colours::white); g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
            g.drawText ("OVERDUB  " + r.takeName, lane.reduced (4, 0), juce::Justification::centredLeft, true);
            drawFadeHandles (g, lane, r, rate, true, true);
            for (size_t ti = 0; ti < tracks.size(); ++ti)
            {
                if (tracks[ti].id.isNull()) continue;                                              // (an extra lane row: no audio)
                const RegionFile* rf = nullptr;
                for (auto& f : r.files) if (f.trackId == tracks[ti].id) rf = &f;
                if (rf == nullptr) continue;
                auto rr = overdubBand (top + (int) ti * rowH, x0, wpx);
                const auto tc = chan::of (app.project, tracks[ti].id);
                g.setColour (selected ? chan::clipFill (tc, true) : chan::clipFill (tc)); theme::fillBox (g, rr);
                {
                    setWaveColour (g, chan::waveColour (tc));
                    juce::Graphics::ScopedSaveState ss (g); g.reduceClipRegion (rr.reduced (1));
                    const auto wcd = app.waveColourOf (editId, rf->file);
                    if (! directWave.draw (g, rr.reduced (1), rf->file, (double) (r.srcIn - rf->fileStart) / rate, (double) (r.srcOut - rf->fileStart) / rate, app.waveZoom, wcd.get(), rate, app.waveShape (AppContext::waveEdit)))
                        if (auto* th = thumbnailFor (rf->file)) drawThumbnailEnvelope (g, rr.reduced (1), *th, (double) (r.srcIn - rf->fileStart) / rate, (double) (r.srcOut - rf->fileStart) / rate, app.waveZoom, wcd.get(), app.waveShape (AppContext::waveEdit));
                }
                g.setColour (selected ? juce::Colour (0xffc26500) : juce::Colour (0xff6a4cc2)); theme::drawBox (g, rr, selected ? 2.0f : 1.0f);
                clipname::draw (g, rr.reduced (1), rf->file, viewport.getViewPositionX() + kNameW, &nameCache);          // (3.62.0)
            }
        }
        profPieces.next ("volume changes");
        // volume changes (3.45.0): a teal box round only the tracks the change moves - from where it starts to where it ends (a change between the 1/2
        // marks: to the end of its glide back), its glides shaded inside the box - and a triangle at the top of the rows where it starts and ends
        // (double-click either, or the box's edge, to change it or remove it). The level a piece starts with keeps its small mark on the lane.
        {
            const auto teal = juce::Colour (0xff1aa39a);
            auto smallMarks = [&] (const EditRegion& r)
            {
                for (auto& gc : r.gains)
                    if (gc.group.isEmpty() && gc.at == 0 && gc.ramp == 0.0) { g.setColour (teal); g.fillRect (xOf ((double) r.startSample / rate), rulerH + kLaneH - 4, 7, 3); }
            };
            for (auto& r : e->regions)  smallMarks (r);
            for (auto& r : e->overdubs) smallMarks (r);
            for (auto& u : gainUnits (*e, tracks, rate))
            {
                if (u.x1 + 8 < clip.getX() || u.x0 - 8 > clip.getRight()) continue;
                for (auto& run : u.boxes)
                {
                    g.setColour (teal.withAlpha (0.07f)); theme::fillBox (g, run);
                    for (auto& pt : u.points) if (pt.glide > 1) { g.setColour (teal.withAlpha (0.20f)); g.fillRect (juce::Rectangle<int> (pt.x, run.getY(), pt.glide, run.getHeight()).getIntersection (run)); }
                    for (auto& pt : u.points) if (pt.x > u.x0 + 1 && pt.x < u.x1 - 1 && pt.triangle) { g.setColour (teal.withAlpha (0.8f)); g.fillRect (pt.x, run.getY(), 1, run.getHeight()); }
                    g.setColour (teal); theme::drawBox (g, run, 2.0f);
                }
                if (u.boxes.empty()) { g.setColour (teal.withAlpha (0.6f)); g.fillRect (u.x0, top, 1, rowsEnd - top); }          // (a change that moves nothing: a thin line, so it can still be found)
                g.setColour (teal);
                for (auto& pt : u.points)
                    if (pt.triangle)
                    {
                        juce::Path tri; tri.addTriangle ((float) pt.x - 7.0f, (float) top, (float) pt.x + 8.0f, (float) top, (float) pt.x + 0.5f, (float) top + 11.0f);
                        g.fillPath (tri);
                        g.setColour (juce::Colours::black.withAlpha (0.45f)); g.strokePath (tri, juce::PathStrokeType (1.0f)); g.setColour (teal);
                    }
            }
        }
        profPieces.next ("level lines");
        paintLevelLines (g, *e, tracks, rate, clip);                 // 3.49.0: the level each track really plays at (3.50.0: drawn over the boxes, so no edge runs through a figure)
        paintAreaPoints (g, *e, tracks, rate, clip);                 // 4.2.25: the points of the volume changes, on those lines

        profPieces.next ("marks");
        // where the next take will be placed: a flag in its own strip under the markers (drag it; it snaps to the starts and ends of the pieces)
        if (app.showInsertFlag && viewing == 0)                      // (3.54.0: nothing is placed into a frozen version)
        {
            const juce::int64 at = e->insertPoint();                  // (4.1.0: a join, or a free place)
            int x = xOf ((double) at / rate);
            bool snapped = true;
            if (insertDrag) { x = insertShownX; snapped = true; }     // (4.1.0: anywhere is a good place - it is no longer drawn faint between the joins)
            const int sy = insY;
            g.setColour (juce::Colours::black.withAlpha (0.12f)); g.fillRect (0, sy, getWidth(), kInsH);
            const auto orange = juce::Colour (0xffc26500);
            g.setColour (snapped ? orange : orange.withAlpha (0.55f));
            for (int y = sy + kInsH; y < rowsEnd; y += 8) g.fillRect (x - 1, y, 2, 4);
            g.fillRect (x - 1, sy, 2, kInsH);
            if (insertDrag && insertSnapped) g.fillRect (x - 2, sy + kInsH, 4, juce::jmax (0, rowsEnd - sy - kInsH));      // (4.1.0: caught by a join - a solid line while it is held)
            auto flag = juce::Rectangle<int> (x + 1, sy + 1, 52, kInsH - 3);
            theme::fillBox (g, flag, 3.0f);                                                  // (3.73.0: rounded)
            g.setColour (juce::Colours::white); g.setFont (juce::FontOptions (9.5f, juce::Font::bold));
            g.drawText ("INSERT", flag, juce::Justification::centred, false);
            g.setColour (snapped ? orange : orange.withAlpha (0.55f));
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText ("next take goes here", x + 4, rowsEnd - 16, 130, 14, juce::Justification::left);
        }
        if (shownPhX != kNoLine)                                     // the moving playhead, where movePlayhead last put it
            theme::paintPlayhead (g, shownPhX, rulerH, rowsEnd - rulerH);
        if (cursorSeconds >= 0)
        {
            g.setColour (theme::text); g.fillRect (xOf (cursorSeconds), rulerH, 1, rowsEnd - rulerH);
        }
        if (e->playheadSeconds > 0)                                  // where key 4 / an overdub in the take window will be placed
        {
            const int x = xOf (e->playheadSeconds);
            g.setColour (juce::Colour (0xff6a4cc2)); g.fillRect (x, rulerTop, 1, rulerH - rulerTop);
            juce::Path tri; tri.addTriangle ((float) x - 5, (float) rulerTop, (float) x + 6, (float) rulerTop, (float) x, (float) rulerTop + 9.0f); g.fillPath (tri);
        }
        if (e->fixIn >= 0 || e->fixOut >= 0)                         // keys 1 / 2: the part to correct or repair
        {
            if (e->fixIn >= 0 && e->fixOut > e->fixIn)
            {
                g.setColour (juce::Colour (0x22ffa21f));
                if (e->fixTracks.empty()) g.fillRect (xOf (e->fixIn), rulerH, xOf (e->fixOut) - xOf (e->fixIn), rowsEnd - rulerH);
                else                                                                          // Ctrl + Alt + drag: only the rows of the chosen tracks
                {
                    g.fillRect (xOf (e->fixIn), rulerH, xOf (e->fixOut) - xOf (e->fixIn), kLaneH);
                    for (size_t i = 0; i < tracks.size(); ++i)
                        if (e->fixUses (tracks[i].id)) { g.setColour (juce::Colour (0x44ffa21f)); g.fillRect (xOf (e->fixIn), top + (int) i * rowH, xOf (e->fixOut) - xOf (e->fixIn), rowH); }
                }
            }
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            if (e->fixIn >= 0)  { g.setColour (juce::Colour (0xff1e6fd9)); g.fillRect (xOf (e->fixIn), 0, 2, rowsEnd);  g.drawText ("1",  xOf (e->fixIn) + 4, 16, 30, 14, juce::Justification::left); }
            if (e->fixOut >= 0) { g.setColour (juce::Colour (0xffe08a00)); g.fillRect (xOf (e->fixOut) - 1, 0, 2, rowsEnd); g.drawText ("2", xOf (e->fixOut) - 34, 16, 30, 14, juce::Justification::right); }
        }

        profPieces.next ("automation lanes");
        if (lanesOn (*e))
            for (size_t i = 0; i < tracks.size(); ++i)
            {
                const int laneTop = top + (int) i * rowH;
                if (laneTop > clip.getBottom() || laneTop + rowH < clip.getY()) continue;              // (off the part being drawn: the lit lane redraws only its own row)
                const bool lastOfTrack = i + 1 == tracks.size() || info[i + 1].block != info[i].block;
                paintLane (g, *e, info[i], laneTop, tracks[i].name, lastOfTrack, (int) i == hoverRow);
            }
        if (lanesOn (*e) && autoDragIndex >= 0)                                    // the value of the point being set or moved, in a little box beside it
            if (auto* L = e->findLane (autoDragLane); L != nullptr && juce::isPositiveAndBelow (autoDragIndex, (int) L->pts.size()))
              for (int which = 0; which < (autoStretch ? 2 : 1); ++which)             // (4.6.0, a stretch: a box at each of its two points, the level alone)
            {
                if (! juce::isPositiveAndBelow (autoDragIndex + which, (int) L->pts.size())) break;
                const auto& pt = L->pts[(size_t) (autoDragIndex + which)];
                const double rt = juce::jmax (1.0, e->sampleRate);
                const int rowTop = top + autoDragRow * rowH;
                const juce::String txt = autoStretch ? autoValueText (*L, pt.value) : autoValueText (*L, pt.value) + "   " + juce::String ((double) pt.time / rt, 2) + " s";
                const juce::Font boxFont (juce::FontOptions (12.5f, juce::Font::bold));
                const int bw = juce::jlimit (autoStretch ? 60 : 120, 300, juce::GlyphArrangement::getStringWidthInt (boxFont, txt) + 16), bh = 20;      // (4.5.0: as wide as a plug-in's own words need)
                const float cx = (float) xOf ((double) pt.time / rt), cy = yOfValue (*L, pt.value, rowTop);
                if (autoCaught)                                                     // 3.60.0: caught on another point's value - a line right across the lane at it
                {
                    const float yc = std::round (yOfValue (*L, autoCaughtValue, rowTop)) + 0.5f;
                    const float dash[] = { 6.0f, 3.0f };
                    g.setColour (juce::Colours::white.withAlpha (0.75f));
                    g.drawDashedLine (juce::Line<float> ((float) kNameW, yc, (float) getWidth(), yc), dash, 2, 1.0f);
                }
                auto box = juce::Rectangle<float> ((float) bw, (float) bh).withCentre ({ cx + 14.0f + (float) bw * 0.5f, cy - 18.0f });
                if (autoStretch && which == 0) box.setX (cx - 14.0f - (float) bw);     // (the first point's on its left, the second's on its right: clear of the stretch)
                if (box.getRight() > (float) getWidth() - 2.0f) box.setX (cx - 14.0f - (float) bw);
                if (box.getY() < (float) rowTop) box.setY ((float) rowTop + 2.0f);
                g.setColour (juce::Colour (0xf0101418)); g.fillRoundedRectangle (box, 4.0f);
                g.setColour (autoCaught ? juce::Colours::white : juce::Colour (0xffffc83d)); g.drawRoundedRectangle (box, 4.0f, autoCaught ? 1.8f : 1.2f);
                g.setFont (boxFont); g.setColour (juce::Colours::white);
                g.drawText (txt, box.toNearestInt(), juce::Justification::centred, true);
            }

        profPieces.next ("names and flags");
        const int sx = viewport.getViewPositionX();
        const auto headSample = (juce::int64) std::llround (headSeconds (*e) * juce::jmax (1.0, e->sampleRate));      // (3.60.0: each lane's value there)
        for (size_t i = 0; i < tracks.size(); ++i)
        {
            const auto& inf = info[i];
            const int rowTop = top + (int) i * rowH;
            const bool extra = inf.lane > 0;                                             // one of the lane rows under a track / bus: no audio, no name picking
            const bool trackRow = inf.kind == NodeKind::Track && ! extra;
            auto r = juce::Rectangle<int> (sx, rowTop, kNameW, rowH);
            const auto tc = chan::of (app.project, inf.node);
            g.setColour (theme::panel); g.fillRect (r);
            g.setColour (tc.withAlpha (extra ? 0.12f : 0.20f)); g.fillRect (r);
            g.setColour (tc); g.fillRect (r.removeFromLeft (extra ? 3 : 6));
            const bool lastOfNode = i + 1 >= tracks.size() || info[i + 1].lane == 0;         // (4.2.22: the next row is another track's - a solid line there, drawn last; between one track's own lane rows the faint one stays)
            if (! lastOfNode) { g.setColour (tc.darker (0.3f).withAlpha (0.8f)); g.fillRect (sx, rowTop + rowH - 1, kNameW, 1); }
            if (trackRow && trackSelected (inf.node))                                       // a selected name (right-click: remove the selected tracks)
            {
                const auto sel = juce::Rectangle<int> (sx, rowTop, kNameW, rowH);
                g.setColour (juce::Colour (0xff29b6ff).withAlpha (0.22f)); theme::fillBox (g, sel.reduced (1));
                g.setColour (juce::Colour (0xff29b6ff)); theme::drawBox (g, sel.reduced (1), 2.0f);
            }
            if (lanesOn (*e) && (int) i == hoverRow)                                        // 3.32.0: the lane under the mouse - its name is lit too
            {
                g.setColour (juce::Colours::white.withAlpha (0.08f)); theme::fillBox (g, juce::Rectangle<int> (sx, rowTop, kNameW, rowH).reduced (1));
                g.setColour (juce::Colour (0xffffc83d)); theme::drawBox (g, juce::Rectangle<int> (sx, rowTop, kNameW, rowH).reduced (1), 2.0f);
            }
            // 3.48.0: the weight is named. g.setFont (14.0f) only changes the height of whatever font was last used, so the first track's name was drawn bold
            // or not by what had been drawn just before it - which differs from one redraw to the next while the edit plays (the name flickered); the
            // other rows always followed the bold M / S of the row above. Bold is what every row but the first has always shown.
            g.setColour (theme::text); g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
            if (lanesOn (*e))
            {
                const bool boxes = inf.kind != NodeKind::Vca || extra;                      // + and - boxes: not for a VCA (its fader is all it has)
                auto nameArea = r.reduced (8, 0);
                const auto H = headRow (sx, rowTop);                                         // (4.2.22: the name line just above the middle of the box, the lane's label just under it)
                if (extra)                                                                  // an extra lane row: the owner's name, small and dim, so it is clear whose lane it is
                {
                    g.setColour (theme::dimText); g.setFont (juce::FontOptions (11.5f));
                    g.drawText (tracks[i].name, nameArea.withTrimmedRight (60).withY (H.name.getY()).withHeight (juce::jmin (18, juce::jmax (H.name.getHeight(), nameArea.getHeight() / 2 - 2))), juce::Justification::centredLeft, true);
                    g.setColour (theme::text);
                }
                else                                                                        // (4.1.0: on the one line with M and S, in front of the + and - boxes)
                    trackhead::paintName (g, H.name.withRight (boxes ? plusRect (sx, rowTop).getX() - 4 : sx + kNameW - 6), tracks[i].name);
                const auto shown = e->laneShown (inf.node, inf.lane);
                const auto* lane = e->findLane (inf.node, shown.param, shown.mixer);
                const bool locked = lane != nullptr && lane->locked;
                auto lockR = lockRect (sx, rowTop);
                auto labelR = paramRect (sx, rowTop);
                g.setColour (theme::border); g.drawRoundedRectangle (labelR.toFloat(), 3.0f, 1.0f);
                auto inside = labelR.reduced (4, 0);
                {   // 3.60.0 (asked for on 23 November 2026): the lane's value where the playhead is, at the right-hand end of its label (it follows
                    // the playhead while the edit plays - the name column is drawn again on every tick then)
                    AutoLane probe; probe.trackId = inf.node; probe.param = shown.param; probe.mixerId = shown.mixer;
                    const AutoLane& L = lane != nullptr ? *lane : probe;
                    if (float now = 0.0f; laneValueAt (L, headSample, now))
                    {
                        const auto vt = shortValueText (L, now, stepsOfLane (L), true);
                        const juce::Font vf (juce::FontOptions (12.0f, juce::Font::bold));
                        const int vw = juce::jmin (inside.getWidth() / 2, juce::GlyphArrangement::getStringWidthInt (vf, vt) + 2);
                        g.setColour (locked ? juce::Colour (0xffb8bec6) : juce::Colour (0xffffc83d)); g.setFont (vf);
                        g.drawText (vt, inside.removeFromRight (vw), juce::Justification::centredRight, true);
                        inside.removeFromRight (5);
                    }
                }
                g.setColour (theme::text); g.setFont (juce::FontOptions (12.0f));
                g.drawText (paramLabel (*e, inf.node, inf.lane) + "  v", inside, juce::Justification::centredLeft, true);
                drawSnapButton (g, snapRect (sx, rowTop), lane == nullptr || lane->snap);
                drawPadlock (g, lockR.toFloat(), locked, locked ? juce::Colour (0xffe0b800) : theme::dimText);
                if (boxes)
                {
                    const bool canTake = extra || e->laneRowCount (inf.node) > 1;           // - : takes this row away (on the node's own row: the last extra row)
                    if (! extra) drawLaneBox (g, plusRect (sx, rowTop), true, true);
                    drawLaneBox (g, minusRect (sx, rowTop), false, canTake);
                }
            }
            else
            {
                trackhead::paintName (g, headRow (sx, rowTop).name, tracks[i].name);      // (4.1.0: one line - M, S, the name - and the meter under it)
                paintStripBits (g, tracks[i].id, sx, rowTop, true);
            }
            if (lanesOn (*e)) paintStripBits (g, tracks[i].id, sx, rowTop, false);
            if (lastOfNode) trackhead::paintDivider (g, sx, rowTop + rowH, kNameW, rowH);
        }
        // 4.2.11: the bar marks - their flags in the bars lane, a faint line down from each (the lines stay when the lane is folded away, as the markers' do)
        if (! e->barMarks.empty())
        {
            if (barsH > 0) barui::paintFlags (g, barsShown(), [this] (double s) { return xOf (s); }, sx + kNameW, barsTop(), barsH, getHeight(), bars.draggedId(), barDigits());
            else for (auto& m : e->barMarks) if (const int x = xOf (m.seconds); x >= sx + kNameW) { g.setColour (barui::flagColour().withAlpha (0.32f)); g.fillRect (x, bandH(), 1, juce::jmax (0, getHeight() - bandH())); }
        }
        if (e->showMarkers && markH > 0) markerui::paintFlags (g, e->markers, [this] (double s) { return xOf (s); }, sx + kNameW, getHeight(), markers.draggedId());
        else if (e->showMarkers)                                                       // (3.72.0: its strip folded away - the markers' faint lines stay)
            for (auto& m : e->markers)
                if (const int x = xOf (m.seconds); x >= sx + kNameW) { g.setColour (markerui::flagColour().withAlpha (0.4f)); g.fillRect (x, bandH(), 1, juce::jmax (0, getHeight() - bandH())); }
        if (e->showFeedback && fbH > 0 && ! e->feedback.empty()) feedbackui::paintFlags (g, e->feedback, [this] (double s) { return xOf (s); }, markH, sx + kNameW, getHeight(), selectedFeedback);
        g.setColour (juce::Colour (0x55ffffff)); g.fillRect (sx + kNameW - 2, bandH(), 2, juce::jmax (0, getHeight() - bandH()));
        if (! clipMoveRegion.isNull() && clipMoveToRow >= 0)                           // Shift + drag: the row the clip will go to
        {
            g.setColour (juce::Colour (0xffffc83d)); theme::drawBox (g, juce::Rectangle<int> (sx + kNameW, top + clipMoveToRow * rowH, getWidth() - sx - kNameW, rowH), 3.0f);
        }
        if (rowDragFrom >= 0 && rowDragTo >= 0)                                        // where the dragged track will land
        {
            const int y = top + (rowDragTo > rowDragFrom ? rowAfterBlock (rowDragTo) : rowDragTo) * rowH;      // (below the track's lane rows when it moves down)
            g.setColour (juce::Colour (0xffffc83d)); g.fillRect (sx, y - 2, getWidth() - sx, 4);
        }
        g.setColour (theme::panel.withAlpha (0.96f)); g.fillRect (sx, rowsEnd, kNameW, juce::jmax (0, getHeight() - rowsEnd));
        g.setColour (theme::panel.withAlpha (0.96f)); g.fillRect (sx, 0, kNameW, top);
        paintMasters (g, sx);                                                                                           // 4.1.0: the master M / S
        paintGuideName (g, *e, sx);
        if (tuneH() > 0)                                                                                                // 3.63.0 (a click: its menu)
        {
            const juce::Rectangle<int> tb (sx, tuneTop(), kNameW, tuneH());
            if (isFolded ("tuning")) lanefold::paintFoldedName (g, tb, "TUNING", theme::text);                          // (3.72.0: folded)
            else { tuning::paintNameBox (g, tb, app.tuningSet, true); lanefold::paintTriangle (g, lanefold::triangleBox (sx, kNameW, tb.getY()), true, theme::text); }
        }
        paintVideoName (g, *e, sx);                                                                                     // 3.68.0
        g.setFont (juce::FontOptions (10.5f, juce::Font::bold));                                                       // what each line of the band is
        if (markH > 0)                                                                                                 // (3.72.0: each with its triangle - a click folds it away)
        {
            const auto c = e->showMarkers ? markerui::flagColour() : theme::dimText.withAlpha (0.6f);
            g.setColour (c);
            g.drawText (e->showMarkers ? "Markers" : "Markers (hidden)", sx + 6, 0, kNameW - 30, markH, juce::Justification::centredLeft, true);
            lanefold::paintTriangle (g, lanefold::triangleBox (sx, kNameW, 0).withHeight (markH), true, c);
        }
        if (viewing > 0)                                                                                               // 3.54.0: a frozen version is shown
        {
            g.setColour (theme::accent);
            g.drawText ("Edit " + juce::String (viewing) + " (frozen): look and listen", sx + 6, markH, kNameW - 12, fbH, juce::Justification::centredLeft, true);
        }
        else if (fbH > 0)
        {
            const auto c = e->showFeedback ? juce::Colour (0xff35b7c9) : theme::dimText.withAlpha (0.6f);
            g.setColour (c);
            g.drawText (e->showFeedback ? "Feedback" : "Feedback (hidden)", sx + 6, markH, kNameW - 30, fbH, juce::Justification::centredLeft, true);
            lanefold::paintTriangle (g, lanefold::triangleBox (sx, kNameW, markH).withHeight (fbH), true, c);
        }
        if (barsH > 0)                                                                                                 // 4.2.11: the bars lane's name and triangle
        {
            g.setColour (barui::flagColour()); g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
            g.drawText ("Bars  (key 9)", sx + 6, barsTop(), kNameW - 30, barsH, juce::Justification::centredLeft, true);
            lanefold::paintTriangle (g, lanefold::triangleBox (sx, kNameW, barsTop()).withHeight (barsH), true, barui::flagColour());
        }
        if (folds != nullptr) lanefold::paintKey (g, lanesKeyBox (sx), lanesFolded ? lanesFolded() : 0);          // 3.72.0: the LANES key
        if (folds != nullptr) paintFxTick (g, fxTickBox (sx), e->showFxJoins);                                    // 3.84.0: the "fx joins" tick box
        // (the keys being held and what they do here: modhint::Box, over the top right of the tracks since 4.2.28 - placeHintBox)
    }

    // (3.54.0: a frozen version is shown - the mouse moves the playhead and does nothing else)
    void mouseDown (const juce::MouseEvent& e0) override
    {
        if (const int sh = stickyShift (e0); foldClick (shifted (e0, sh), sh)) { foldGesture = true; grabKeyboardFocus(); return; }       // 3.72.0 (in a frozen version too)
        foldGesture = false;
        if (const auto j = laneJoinAt (shifted (e0, stickyShift (e0))); j.id != nullptr && ! e0.mods.isPopupMenu())      // 3.79.0: the line under a lane - its height
        {
            if (e0.getNumberOfClicks() >= 2)                                  // (a double-click: back to its usual height)
            {
                laneDragId = nullptr;
                if (juce::String (j.id) == "guide") guideOwnH = 0;
                folds->clearHeight (j.id); updateSize(); repaint();
                return;
            }
            laneDragId = j.id; laneDragH0 = j.h; laneDragMin = j.minH; laneDragY0 = e0.getScreenY();
            return;
        }
        laneDragId = nullptr;
        if (viewing > 0) { viewClick (e0); return; } noteClickedRow (e0); hdrShift = stickyShift (e0); mouseDownImpl (shifted (e0, hdrShift));
    }
    void mouseDrag (const juce::MouseEvent& e0) override { if (laneDragId != nullptr) { laneDragTo (e0.getScreenY(), false); return; } if (viewing > 0 || foldGesture) return; mouseDragImpl (shifted (e0, hdrShift)); }
    void mouseUp (const juce::MouseEvent& e0) override
    {
        if (laneDragId != nullptr) { laneDragTo (e0.getScreenY(), true); laneDragId = nullptr; return; }
        if (foldGesture) { foldGesture = false; return; }
        if (viewing > 0) return;
        const int by = hdrShift; hdrShift = 0; mouseUpImpl (shifted (e0, by));
    }
    void mouseMove (const juce::MouseEvent& e0) override
    {
        const auto e = shifted (e0, stickyShift (e0));
        if (laneJoinAt (e).id != nullptr) { setMouseCursor (juce::MouseCursor::UpDownResizeCursor); return; }      // 3.79.0
        if (viewing > 0) { setMouseCursor (juce::MouseCursor::NormalCursor); return; }
        updateHoverRow (e.y); mouseMoveImpl (e);
    }
    void mouseExit (const juce::MouseEvent&) override { setHoverRow (-1); }

    // ---- 3.32.0: the automation lane under the mouse is lit (the row and its name), so on a wide screen it is clear which lane a click will draw in
    int hoverRow = -1;
    void updateHoverRow (int y)
    {
        auto* ed = edit();
        int row = -1;
        if (ed != nullptr && lanesOn (*ed) && y >= bandH())
            if (const int r = (y - bandH()) / juce::jmax (1, rowH); r < (int) rowInfo.size()) row = r;
        setHoverRow (row);
    }
    void setHoverRow (int row)
    {
        if (row == hoverRow) return;
        auto rowArea = [this] (int r) { const auto v = viewport.getViewArea(); return juce::Rectangle<int> (v.getX(), bandH() + r * rowH, v.getWidth(), rowH); };
        if (hoverRow >= 0) repaint (rowArea (hoverRow));
        hoverRow = row;
        if (hoverRow >= 0) repaint (rowArea (hoverRow));
    }

    void mouseDownImpl (const juce::MouseEvent& e)
    { BusyLabel busyLabelHere ("the mouse in the edit window");
        grabKeyboardFocus();
        dragging = false; markDrag = false; markActive = false; markLineDrag = 0; lassoActive = lassoMoved = false;
        overdubGrab = 0; overdubMoved = false; pointDrag = {};
        auto* ed = this->edit();
        if (ed == nullptr) return;
        markers.setNameWidth (viewport.getViewPositionX() + kNameW);
        if (fbH > 0 && e.y >= markH && e.y < markH + fbH && e.x > viewport.getViewPositionX() + kNameW && ed->showFeedback && ! ed->feedback.empty())          // a comment's flag: click to read the thread
        {
            auto xo = [this] (double s) { return xOf (s); };
            const auto th = feedbackui::threadAt (ed->feedback, e.x, xo);
            if (! th.empty())
            {
                selectedFeedback = ed->feedback[(size_t) th.front()].key; repaint();
                const int fx = xOf (ed->feedback[(size_t) th.front()].seconds);
                const auto area = localAreaToGlobal (juce::Rectangle<int> (fx, markH + hdrShift, feedbackui::flagWidth (feedbackui::flagText (ed->feedback, th)), fbH));
                juce::Component::SafePointer<EditTimeline> safe (this);
                feedbackui::showThread ([safe] () -> EditDef* { return safe != nullptr ? safe->edit() : nullptr; }, th, area,      // (the box can outlive the window)
                                        [this, safe] { if (safe == nullptr) return; if (auto* le = edit()) app.project.refreshCommentsCopy (*le); app.project.markDirty(); repaint(); },
                                        [this, safe] (double s) { if (safe == nullptr) return; if (auto* w = findParentComponentOfClass<EditWindowComponent>()) w->goToSeconds (s); },
                                        editorHand (app, getTopLevelComponent(), ed->versionNumber()),
                                        [safe] (const juce::String& key) { auto* le = safe != nullptr ? safe->edit() : nullptr; return le != nullptr ? commentWriter (*le, key) : juce::String(); });
                return;
            }
        }
        markers.yOffset = hdrShift;
        bars.nameW = viewport.getViewPositionX() + kNameW; bars.top = barsTop(); bars.stripH = barsH; bars.yOffset = hdrShift;
        if (barsH > 0 && viewing == 0 && bars.mouseDown (e)) return;         // 4.2.11: the bars lane: right-click, double-click or drag a bar mark (not on a frozen version)
        if (ed->showMarkers && markH > 0 && markers.mouseDown (e)) return;   // (3.72.0: not while its strip is folded away)              // the marker strip along the top: right-click for Add Marker / Clear All; drag a marker
        // 4.1.0 (asked for on 6 December 2026: "it can ONLY be moved around by clicking on the flag and dragging it. REMOVE the ability to click on a
        // place and it move to that place"): the insert flag is taken hold of by the flag itself - a click anywhere else in its strip does nothing.
        // Right-click the flag: Move to time / Move to playhead.
        if (app.showInsertFlag && viewing == 0 && e.x >= kNameW && e.y >= insY && e.y < insY + kInsH)
        {
            if (insertFlagBox (*ed).expanded (4, 2).contains (e.getPosition()))
            {
                if (e.mods.isPopupMenu()) showInsertFlagMenu();
                else { insertDrag = true; insertGrab = e.x - insertFlagX (*ed); insertDragMove (e.x - insertGrab); }
            }
            return;
        }
        if (inGuideLane (e.y) && std::abs (e.x - (viewport.getViewPositionX() + kNameW)) > 4) { guideMouseDown (e, *ed); return; }     // the visual guide
        if (tuneH() > 0 && e.y >= tuneTop() && e.y < tuneTop() + tuneH())                  // 3.63.0: the tuning lane - its name box is the menu; the rest is to look at
        {
            if (e.x >= viewport.getViewPositionX() && e.x < viewport.getViewPositionX() + kNameW) app.showTuningMenu (nullptr, true);
            return;
        }
        if (videoH() > 0 && e.y >= videoTop() && e.y < videoTop() + videoH()) { videoMouseDown (e, *ed); return; }     // 3.68.0: the video lane
        const double rate = juce::jmax (1.0, ed->sampleRate);
        if (glueMode && ! e.mods.isPopupMenu() && e.x >= viewport.getViewPositionX() + kNameW && e.y >= rulerH - 16)      // 3.35.0: glue mode - a click on a snip glues it
        {
            if (const int k = snipNear (*ed, e.getPosition(), rate); k > 0) { if (onGlue) onGlue (k); }
            else app.setNotice ("Glue: click on a snip - its \"sn\" flag, or its crossfade - to glue it back together. The glue button (or F3, or Esc) leaves glue mode.");
            return;
        }
        if (! e.mods.isCommandDown() && ! e.mods.isCtrlDown() && ! e.mods.isPopupMenu() && ! (e.x > kNameW && e.y >= bandH()))   // a click anywhere but on the audio lets go of the selected pieces
        { selectedRegion = juce::Uuid::null(); selectedRegions.clear(); moveRegion = juce::Uuid::null(); repaint(); }
        {
            const int sxv = viewport.getViewPositionX();
            if (std::abs (e.x - (sxv + kNameW)) <= 4 && e.y >= rulerH && ! e.mods.isPopupMenu()) { widthDrag = true; return; }
            if (e.y >= bandH() && ! e.mods.isPopupMenu() && e.x >= sxv && e.x < sxv + kNameW)
            {
                const int row = (e.y - bandH()) / juce::jmax (1, rowH);
                if (juce::isPositiveAndBelow (row, (int) rowTracks().size()))
                {
                    const int rowTop = bandH() + row * rowH;
                    if (const auto ms = msOf (rowTracks()[(size_t) row].id); ms.mute != nullptr)
                    {
                        if (muteRect (sxv, rowTop).expanded (2, 1).contains (e.getPosition())) { ms.mute->set (! ms.mute->get()); app.project.markDirty(); repaint(); return; }
                        if (soloRect (sxv, rowTop).expanded (1, 1).contains (e.getPosition())) { ms.solo->set (! ms.solo->get()); app.project.markDirty(); repaint(); return; }
                    }
                }
            }
        }
        if (lanesOn (*ed) && automationMouseDown (e, *ed)) return;
        if (e.mods.isPopupMenu() && e.x >= viewport.getViewPositionX() && e.x < viewport.getViewPositionX() + kNameW && e.y >= bandH())   // right-click on a track name: colour, remove
        {
            const int row = (e.y - bandH()) / juce::jmax (1, rowH);
            if (juce::isPositiveAndBelow (row, (int) rowTracks().size()))
            {
                const auto id = rowTracks()[(size_t) row].id;
                const auto name = rowTracks()[(size_t) row].name;
                const auto pos = juce::Desktop::getMousePosition();
                const auto where = juce::Rectangle<int> (pos, pos).expanded (4);
                if (! isTrackRow (row)) { if (! id.isNull()) showColourPickerAt (app, id, where); return; }      // (a bus / VCA row: only its colour; an extra lane row: nothing)
                juce::PopupMenu m;
                m.addItem ("Colour...", [&a = app, id, where] { showColourPickerAt (a, id, where); });
                m.addSeparator();
                juce::Component::SafePointer<EditTimeline> safe (this);
                auto removeIds = [safe] (std::vector<juce::Uuid> ids)
                {
                    if (safe == nullptr) return;
                    if (auto* w = safe->findParentComponentOfClass<EditWindowComponent>())
                    {
                        w->removeTracks (ids);
                        safe->selectedTracks.clear(); safe->updateSize(); safe->repaint();
                    }
                };
                if (trackSelected (id) && selectedTracks.size() > 1)
                {
                    const auto ids = selectedTracks;
                    m.addItem ("Remove the " + juce::String ((int) ids.size()) + " selected tracks from this edit (their audio leaves it; Undo brings it back)", [removeIds, ids] { removeIds (ids); });
                    m.addItem ("Select none", [safe] { if (safe != nullptr) { safe->selectedTracks.clear(); safe->repaint(); } });
                    m.addSeparator();
                }
                m.addItem ("Remove track '" + name + "' from this edit (its audio leaves it; Undo brings it back)", [removeIds, id] { removeIds ({ id }); });
                m.showMenuAsync (juce::PopupMenu::Options());
            }
            return;
        }
        if (e.y >= bandH())                                       // an extra lane row, a bus or a VCA has no audio to select or move and no name to pick up
            if (const int rr = (e.y - bandH()) / juce::jmax (1, rowH); juce::isPositiveAndBelow (rr, (int) rowTracks().size()) && ! isTrackRow (rr)) return;
        if (! e.mods.isPopupMenu() && e.x >= viewport.getViewPositionX() && e.x < viewport.getViewPositionX() + kNameW && e.y >= bandH())   // a track's name: drag it to another row, or click it to select it
        {
            const int row = (e.y - bandH()) / juce::jmax (1, rowH);
            if (juce::isPositiveAndBelow (row, (int) rowTracks().size()))
            {
                if (e.mods.isShiftDown() || e.mods.isCtrlDown() || e.mods.isCommandDown()) { clickTrackName (rowTracks()[(size_t) row].id, e.mods); return; }
                rowDragFrom = row; rowDragTo = row; return;
            }
        }
        // 4.6.0 (asked for on 29 December 2026: "a little tool that helps the user raise the level of the automation ... everything between the two
        // automation points that the mouse is between"): Ctrl + drag on a volume change's line - the stretch between the two points either side of
        // the mouse goes up or down as one, so it can be heard without moving each point in turn. With Alt: on every track of the change.
        if ((e.mods.isCommandDown() || e.mods.isCtrlDown()) && ! e.mods.isPopupMenu() && e.getNumberOfClicks() == 1)
            if (const auto ph = areaPointAt (*ed, e.getPosition(), rate); ph && ph->index < 0)
                if (beginStretchDrag (*ed, *ph, e, rate)) return;
        // 4.2.25: a point of a volume change, or its line between two points - before the lasso, so that Alt + drag on one moves it on every track
        if (! (e.mods.isCommandDown() || e.mods.isCtrlDown()))
            if (const auto ph = areaPointAt (*ed, e.getPosition(), rate))
            {
                if (e.mods.isPopupMenu()) { if (ph->index >= 0) { showPointMenu (*ph); return; } }      // (right-click on the line itself: the piece's menu, as before)
                else if (e.getNumberOfClicks() > 1) { if (ph->index >= 0) { askPointLevel (*ph); return; } }
                else if (beginPointDrag (*ed, *ph, e, rate)) return;
            }
        EditRegion* fadeHit = nullptr; bool fadeIn = true;
        if (! e.mods.isPopupMenu() && e.mods.isAltDown() && ! (e.mods.isCommandDown() || e.mods.isCtrlDown())
            && e.y >= bandH() && e.x >= viewport.getViewPositionX() + kNameW
            && ! fadeHandleAt (*ed, e.getPosition(), rate, fadeHit, fadeIn))                 // Alt + drag: a lasso (the playhead stays where it is; a fade corner is still a fade)
        {
            lassoActive = true; lassoMoved = false; lassoFrom = lassoTo = e.getPosition();
            return;
        }
        if (! e.mods.isPopupMenu() && ! e.mods.isAnyModifierKeyDown())                       // 3.49.0: one click on a volume change's triangle opens it (it took a double-click)
            if (const auto hit = gainTriangleAt (*ed, e.getPosition(), rate)) { openGainChange (*hit); return; }
        if (! e.mods.isPopupMenu() && ! e.mods.isAnyModifierKeyDown())                       // 3.25.0: the line of mark 1 or 2: drag it (the marked tracks stay as they are)
        {
            EditRegion* fh = nullptr; bool fhIn = true;
            const bool gainLine = e.getNumberOfClicks() > 1 && gainMarkAt (*ed, e.getPosition(), rate);      // (a double-click on a volume change still opens it)
            if (const int m = markLineAt (*ed, e.getPosition()); m != 0 && ! gainLine && ! fadeHandleAt (*ed, e.getPosition(), rate, fh, fhIn))
            {
                markLineDrag = m;
                setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
                return;
            }
        }
        const double t = (e.x - kNameW) / pixelsPerSecond;
        cursorSeconds = juce::jmax (0.0, t);
        if (e.x > kNameW && e.y >= rulerH && ! e.mods.isPopupMenu()) ed->playheadSeconds = cursorSeconds;     // the edit's own playhead: key 4 in a take window places a piece here
        if (e.x > kNameW && e.y < rulerH && ! e.mods.isPopupMenu() && app.isPlaying() && ! app.engine.isRecording()       // clicking the ruler while this edit plays: carry on from there
            && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == editId)
        {
            auto* w = findParentComponentOfClass<EditWindowComponent>();
            const auto err = w != nullptr ? w->play (cursorSeconds) : app.playEdit (editId, cursorSeconds);
            if (err.isNotEmpty()) showError ("Play", err);
            repaint(); return;
        }
        if (e.mods.isPopupMenu() && e.x > kNameW && e.y >= bandH()) { showPieceMenu (e, *ed, t, rate); return; }
        if (e.getNumberOfClicks() > 1 && ! e.mods.isAnyModifierKeyDown())                // 3.18.5: double-click a volume change's line: change it again
            if (const auto hit = gainMarkAt (*ed, e.getPosition(), rate)) { openGainChange (*hit); return; }

        // the top corners at the two ends of a piece: drag the left one right for a longer fade-in, the right one left for a longer fade-out
        {
            EditRegion* fr = nullptr; bool isIn = true;
            if (e.x > kNameW && fadeHandleAt (*ed, e.getPosition(), rate, fr, isIn))
            {
                if (app.isPlaying()) app.stopPlayback();
                fadeDrag = isIn ? 1 : 2; fadeId = fr->id;
                fadeBase = isIn ? juce::jmax (0.0, fr->inEnd) : juce::jmax (0.0, -fr->outStart);
                if (ed->indexOf (fr->id) >= 0) fadeBase = ed->edgeFadeLength (! isIn);          // (4.2.17: the start / the end of the edit - its long fade, if it has one)
                selectedRegion = fr->id; selectedRegions = { fr->id }; selectedJoin = -1;
                repaint(); return;
            }
        }

        // a click on a join marker selects the join (double-click, or the T key, opens the trim window)
        int bestJoin = -1; double bestDist = 8.0;
        if (e.y < rulerH + 14)                                     // the flags are at the top (and their numbers just above)
            for (int k = 0; k <= (int) ed->regions.size() && ! ed->regions.empty(); ++k)
            {
                if (ed->isHiddenJoin (k)) continue;                // (3.84.0: a join that is not shown cannot be taken hold of)
                const double d = std::abs (xOf ((double) editPointSample (*ed, k) / rate) - e.x);
                if (d < bestDist) { bestDist = d; bestJoin = k; }
            }
        if (bestJoin >= 0 && e.x > kNameW && e.y >= rulerH - 16)
        {
            if (e.mods.isPopupMenu() && ed->isSnipJoin (bestJoin)) { selectedJoin = bestJoin; repaint(); showSnipMenu (*ed, bestJoin); return; }     // 3.35.0
            const bool atEnd = bestJoin >= (int) ed->regions.size();
            selectedJoin = bestJoin; selectedRegion = ed->regions[(size_t) (atEnd ? bestJoin - 1 : bestJoin)].id;
            if (e.getNumberOfClicks() > 1 && app.showTrim) app.showTrim (editId, selectedRegion, atEnd);
            repaint(); return;
        }
        selectedJoin = -1;

        // (until 4.1.0 a click in the ruler set where the next take goes - the nearest join. It moved the INSERT flag by accident, and takes went
        // to the wrong place: the flag is now moved by dragging the flag, or from its right-click menu, and by nothing else)
        if (e.y < rulerH) { repaint(); return; }

        // the banner at the top of a piece: drag it along to shuffle it past its neighbours, like swapping cards in a deck
        if (! e.mods.isPopupMenu() && e.getNumberOfClicks() < 2 && e.x > kNameW && e.y >= rulerH + 14 && e.y < rulerH + kLaneH - 2 && ed->regions.size() > 1 && overdubAt (*ed, e.getPosition(), rate) == nullptr)
        {
            const juce::int64 sm = (juce::int64) (juce::jmax (0.0, t) * rate);
            for (auto& r : ed->regions)
                if (sm >= r.startSample && sm < r.endSample())
                {
                    shuffleId = r.id; shuffleGrab = sm - r.startSample; shuffleSample = sm; shuffleMoved = false; shuffleStartX = e.x;
                    selectedRegion = r.id; selectedRegions = { r.id }; selectedJoin = -1;
                    repaint(); return;
                }
        }

        // Shift + drag on a clip of one track: move that clip to another track (it keeps its place on the timeline)
        if (e.mods.isShiftDown() && ! e.mods.isPopupMenu() && e.x > kNameW && e.y >= bandH())
        {
            const int row = (e.y - bandH()) / juce::jmax (1, rowH);
            const auto rt = rowTracks();                                     // (a copy: overdubAt below rebuilds the list)
            if (juce::isPositiveAndBelow (row, (int) rt.size()))
            {
                const juce::int64 sm = (juce::int64) (juce::jmax (0.0, t) * rate);
                EditRegion* hit = overdubAt (*ed, e.getPosition(), rate);
                if (hit == nullptr) for (auto& r : ed->regions) if (sm >= r.startSample && sm < r.endSample()) hit = &r;
                if (hit != nullptr)
                {
                    bool has = false; for (auto& f : hit->files) if (f.trackId == rt[(size_t) row].id) has = true;
                    if (has)
                    {
                        if (app.isPlaying()) app.stopPlayback();
                        clipMoveRegion = hit->id; clipMoveTrack = rt[(size_t) row].id; clipMoveToRow = row;
                        selectedRegion = hit->id; selectedRegions = { hit->id }; selectedJoin = -1;
                        setMouseCursor (juce::MouseCursor::DraggingHandCursor); repaint(); return;
                    }
                }
            }
        }

        // otherwise select the piece under the mouse and start sliding it
        const bool trackMark = (e.mods.isCommandDown() || e.mods.isCtrlDown()) && e.mods.isAltDown();     // Ctrl + Alt + drag: marks on chosen tracks only
        const bool additive = (e.mods.isCommandDown() || e.mods.isCtrlDown()) && ! trackMark;
        const auto previous = selectedRegion;
        selectedRegion = juce::Uuid::null();
        const juce::int64 sample = (juce::int64) (juce::jmax (0.0, t) * rate);
        for (auto& r : ed->regions) if (sample >= r.startSample && sample < r.endSample()) selectedRegion = r.id;
        if (auto* od = overdubAt (*ed, e.getPosition(), rate)) selectedRegion = od->id;          // an overdub sits on top
        // A plain drag over audio always marks a part of it: mark 1 where the mouse went down, mark 2 where it is let go.
        // To MOVE a piece, Ctrl + click it (that selects the whole piece); once it is selected the Ctrl key can be let go and the piece dragged sideways.
        const bool hitArmed = ! selectedRegion.isNull() && selectedRegion == moveRegion;
        const bool canMove = (additive || hitArmed) && ! trackMark;
        // 4.2.19 (asked for on 15 December 2026: "bits of audio that have been overdubbed should float freely. So I should be able to click on it's
        // audio clip or header area and drag it freely left & right" ... "change the length of the overdub bit by dragging from the right and left
        // sides"): an overdub is taken hold of with a plain click - its clip in a track's row or its header at the top - and dragged; taken by the
        // start or the end of its clip, that end is trimmed (the corners of its header are its fades, as they were). It used to want Ctrl + click
        // first, like a piece of the edit, and a plain drag over it marked a part instead (that is still what a drag above or below its clip in
        // the row does, and Ctrl + Alt + drag on it).
        EditRegion* const overHit = overdubAt (*ed, e.getPosition(), rate);
        const bool grabOverdub = overHit != nullptr && ! additive && ! trackMark && ! e.mods.isPopupMenu() && ! e.mods.isShiftDown() && ! e.mods.isAltDown()
                                 && e.getNumberOfClicks() < 2 && e.x > kNameW;
        const bool wantMarkDrag = ! canMove && ! grabOverdub && e.x > kNameW && e.y >= bandH() && ! e.mods.isPopupMenu() && e.getNumberOfClicks() < 2;
        if (! additive && ! hitArmed) moveRegion = juce::Uuid::null();
        if (additive)                                        // Ctrl + click: select the whole piece (more than one for 'Selected' in Bounce Out) and arm it for moving
        {
            if ((! previous.isNull()) && std::find (selectedRegions.begin(), selectedRegions.end(), previous) == selectedRegions.end()) selectedRegions.push_back (previous);
            if ((! selectedRegion.isNull()))
            {
                auto it = std::find (selectedRegions.begin(), selectedRegions.end(), selectedRegion);
                if (it != selectedRegions.end()) { selectedRegions.erase (it); selectedRegion = juce::Uuid::null(); }
                else selectedRegions.push_back (selectedRegion);
            }
            moveRegion = selectedRegion;
            if (selectedRegion.isNull()) { repaint(); return; }
        }
        else
        {
            selectedRegions.clear();
            if ((! selectedRegion.isNull())) selectedRegions.push_back (selectedRegion);
        }
        if (! selectedRegion.isNull())                                   // show where this piece's file is in the Media window
            if (auto* sr = ed->findAny (selectedRegion))
            {
                const int row = e.y >= bandH() ? (e.y - bandH()) / juce::jmax (1, rowH) : -1;
                const juce::Uuid tid = juce::isPositiveAndBelow (row, (int) rowTracks().size()) ? rowTracks()[(size_t) row].id : juce::Uuid::null();
                const RegionFile* hit = nullptr;
                for (auto& f : sr->files) if (f.trackId == tid) hit = &f;
                if (hit == nullptr && ! sr->files.empty()) hit = &sr->files.front();
                if (hit != nullptr) app.revealInMedia (hit->file);
            }
        const int idx = ed->indexOf (selectedRegion);
        if (wantMarkDrag)
        {
            markDrag = true; markAnchor = juce::jmax (0.0, t); markStartX = e.x;
            markAlt = trackMark;                                           // Ctrl + Alt + drag: only the track(s) the mouse covers are marked
            markRow0 = (e.y - bandH()) / juce::jmax (1, rowH);
        }
        else if (grabOverdub)                                              // (4.2.19; nothing moves, and the playback goes on, until the mouse has gone 3 pixels: a click only selects it)
        {
            EditRegion* edgeHit = nullptr;
            const int edge = overdubEdgeAt (*ed, e.getPosition(), rate, edgeHit);
            overdubGrab = edge != 0 && edgeHit == overHit ? edge : 1;
            overdubMoved = false; overdubBase = overHit->startSample; overdubOld = *overHit;
            overdubFloor = overHit->waiting.active() ? overHit->waiting.filesFrom() : 0;          // (while it waits for corrected audio: no further than the files that will come back)
            overdubCeil = overdubGrab == 3 ? overdubCeiling (*overHit) : 0;
            setMouseCursor (overdubGrab == 1 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::LeftRightResizeCursor);
        }
        else if (auto* od = canMove && ed->isOverdub (selectedRegion) ? ed->findAny (selectedRegion) : nullptr)
        {
            if (app.isPlaying()) app.stopPlayback();
            dragOverdub = true; overdubBase = od->startSample;
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        }
        else if (canMove && idx >= 0 && e.x > kNameW)
        {
            if (app.isPlaying()) app.stopPlayback();
            dragging = true; dragIndex = idx; baseRegions = ed->regions; dragRiders.emplace (*ed);
            setMouseCursor (juce::MouseCursor::DraggingHandCursor);
        }
        if (e.getNumberOfClicks() > 1 && e.x > kNameW && ! additive && ! selectedRegion.isNull())     // double-click on a piece: trim its fades
        {
            dragging = false; dragOverdub = false; overdubGrab = 0; baseRegions.clear(); dragRiders.reset();
            if (ed->isOverdub (selectedRegion))
                showError ("Trim", "An overdub lies on top of other audio, so it has no crossfade to trim. Pieces of the edit itself can be trimmed.");
            else
            {
                const int j = idx > 0 ? idx : (idx == 0 && ed->regions.size() > 1 ? 1 : -1);      // the join before the piece (its in-fade); the first piece: the join after it
                if (j > 0 && app.showTrim) app.showTrim (editId, ed->regions[(size_t) j].id, false);
                else if (idx == 0 && app.showTrim) app.showTrim (editId, ed->regions[0].id, false);     // a lone piece: its fade-in at the start of the edit
            }
        }
        repaint();
    }

    void mouseDragImpl (const juce::MouseEvent& e)
    { BusyLabel busyLabelHere ("the mouse in the edit window");
        auto* ed = edit();
        if (ed == nullptr) return;
        if (pointDrag.on) { dragPointTo (*ed, e, juce::jmax (1.0, ed->sampleRate)); return; }      // 4.2.25
        if (markLineDrag != 0)                                                          // 3.25.0: moving mark 1 or 2 (never past the other; the marked tracks stay)
        {
            double t = juce::jmax (0.0, (e.x - kNameW) / pixelsPerSecond);
            const double rate = juce::jmax (1.0, ed->sampleRate);
            for (auto& r : ed->regions)                                                 // a piece's start or end within 4 px: the mark goes exactly there
                for (const auto edge : { r.startSample, r.endSample() })
                    if (std::abs (xOf ((double) edge / rate) - e.x) <= 4) t = (double) edge / rate;
            moveMark (ed->fixIn, ed->fixOut, markLineDrag == 1, t);
            app.project.markDirty(); repaint();
            return;
        }
        if (lassoActive)
        {
            const auto before = lassoMoved ? lassoRect() : juce::Rectangle<int>();
            lassoTo = e.getPosition();
            if (! lassoMoved && lassoTo.getDistanceFrom (lassoFrom) < 4) return;
            lassoMoved = true;
            const auto had = selectedRegions;
            applyLasso (*ed);
            if (had != selectedRegions) repaint();                              // (the pieces change colour: all of it)
            else repaint (before.getUnion (lassoRect()).expanded (2));
            return;
        }
        if (guideDrag) { guideMouseDrag (e, *ed); return; }
        if (! videoDragId.isNull()) { videoMouseDrag (e, *ed); return; }       // 3.68.0
        if (markers.mouseDrag (e)) return;
        if (bars.mouseDrag (e)) return;
        if (insertDrag) { insertDragMove (e.x - insertGrab); return; }
        if (! shuffleId.isNull())
        {
            if (! shuffleMoved && std::abs (e.x - shuffleStartX) < 5) return;
            if (! shuffleMoved) { shuffleMoved = true; if (app.isPlaying()) app.stopPlayback(); setMouseCursor (juce::MouseCursor::DraggingHandCursor); dragRiders.emplace (*ed); }
            const double rt = juce::jmax (1.0, ed->sampleRate);
            shuffleSample = (juce::int64) (juce::jmax (0.0, (e.x - kNameW) / pixelsPerSecond) * rt);
            if (shuffleMode)
            {
                // 3.88.1 (the user, 2 December 2026: "In shuffle mode, the audio region should stay where it is until it's moved enough over for fermata to
                // read that it needs to be swapped with the audio region next to it. Then the two regions essentially swap"). The piece is not slid at all:
                // only its outline follows the mouse (shuffleGhost), and once the outline's front edge has passed the middle of the neighbour on that side
                // the two trade places (EditDef::shuffleRegion: the pair keeps its room, the joins round them get the standard crossfade, nothing else
                // moves). The Slip buttons play no part. A few pixels more are asked for than the middle, so a hand that trembles there does not swap
                // the two to and fro.
                shuffleGhost = (juce::int64) (((e.x - kNameW) / pixelsPerSecond) * rt) - shuffleGrab;
                const juce::int64 margin = (juce::int64) (4.0 / juce::jmax (1.0e-6, pixelsPerSecond) * rt);
                for (int guard = 0; guard < 256; ++guard)
                {
                    const int i = ed->indexOf (shuffleId);
                    if (i < 0) break;
                    const juce::int64 off = shuffleGhost - ed->regions[(size_t) i].startSample;
                    int dir = 0;
                    if (i + 1 < (int) ed->regions.size() && off > ed->regions[(size_t) i + 1].length() / 2 + margin) dir = 1;
                    else if (i > 0 && off < -(ed->regions[(size_t) i - 1].length() / 2 + margin)) dir = -1;
                    if (dir == 0 || ed->shuffleRegion (i, dir) < 0) break;
                }
            }
            // Shuffle off: the piece goes where the mouse takes it: it can leave a stretch of silence next to its neighbours (with Slip Left / Slip Right on, the pieces on that side go with it)
            else if (const int i = ed->indexOf (shuffleId); i >= 0)
            {
                const juce::int64 want = juce::jmax ((juce::int64) 0, shuffleSample - shuffleGrab);
                ed->slideRegion (i, want - ed->regions[(size_t) i].startSample, slipLeft, slipRight);
            }
            ed->settleGapFades();
            if (dragRiders) dragRiders->carry (*ed);          // 3.47.0: the overdubs, markers, comment flags and marks go with their music (from where they were when the drag began)
            app.project.markDirty(); updateSize(); repaint();
            return;
        }
        if (widthDrag) { kNameW = juce::jlimit (110, 700, e.x - viewport.getViewPositionX()); updateSize(); repaint(); return; }
        if (autoDragIndex >= 0) { automationDrag (e, *ed); return; }
        if (! clipMoveRegion.isNull())
        {
            clipMoveToRow = trackRowAtY (e.y);                                       // (only an audio track's own row can be the target)
            repaint(); return;
        }
        if (rowDragFrom >= 0)
        {
            rowDragTo = trackRowAtY (e.y);                                           // (the track the mouse is on, or the last one above it: the buses and VCAs under the tracks keep their place)
            setMouseCursor (juce::MouseCursor::UpDownResizeCursor); repaint(); return;
        }
        if (fadeDrag != 0)
        {
            if (auto* r = ed->findAny (fadeId))
            {
                const double rt = juce::jmax (1.0, ed->sampleRate);
                const double dx = e.getDistanceFromDragStartX() / pixelsPerSecond;
                const int idx = ed->indexOf (fadeId);
                if (idx >= 0)
                    // 4.2.17 (asked for on 14 December 2026: "if I want to make the fade out start at 04:27 I can just drag it to that position"):
                    // the fade at the start / the end of the edit is as long as it is dragged - past the piece's other end it goes on across the
                    // joins, as a long fade of the edit (EditDef::setEdgeFadeLength). It used to stop at the length of its piece.
                    ed->setEdgeFadeLength (fadeDrag == 2, juce::jmax (0.0, fadeBase + (fadeDrag == 1 ? dx : -dx)));
                else
                {
                    const double len = juce::jlimit (0.0, (double) r->length() / rt, fadeBase + (fadeDrag == 1 ? dx : -dx));
                    if (fadeDrag == 1) { r->inStart = 0.0; r->inEnd = len; } else { r->outStart = -len; r->outEnd = 0.0; }
                }
                app.project.markDirty(); repaint();
            }
            return;
        }
        if (markDrag)
        {
            if (! markActive && std::abs (e.x - markStartX) < 4) return;
            if (! markActive) { markActive = true; selectedRegion = juce::Uuid::null(); selectedRegions.clear(); }     // marking, not selecting: the next drag marks again too
            const double now = juce::jmax (0.0, (e.x - kNameW) / pixelsPerSecond);
            ed->fixIn = juce::jmin (markAnchor, now); ed->fixOut = juce::jmax (markAnchor, now);
            ed->fixTracks.clear();
            if (markAlt)
            {
                const auto& rt = rowTracks();
                const int n = (int) rt.size();
                const int r1 = (e.y - bandH()) / juce::jmax (1, rowH);
                const int lo = juce::jlimit (0, juce::jmax (0, n - 1), juce::jmin (markRow0, r1)), hi = juce::jlimit (0, juce::jmax (0, n - 1), juce::jmax (markRow0, r1));
                if (n > 0) for (int r = lo; r <= hi; ++r) if (rowInfo[(size_t) r].kind == NodeKind::Track && rowInfo[(size_t) r].lane == 0) ed->fixTracks.push_back (rt[(size_t) r].id);
            }
            app.project.markDirty(); repaint();
            return;
        }
        if (overdubGrab != 0)                                             // 4.2.19: an overdub taken hold of with a plain click
        {
            if (! overdubMoved)
            {
                if (std::abs (e.getDistanceFromDragStartX()) < 3) return;   // (a hand that trembles on a click moves nothing)
                overdubMoved = true;
                if (app.isPlaying()) app.stopPlayback();
                if (overdubGrab == 1) dragOverdub = true;                   // by its middle or its header: it moves, below
            }
            if (overdubGrab >= 2)                                           // by the start / the end of its clip: that end is trimmed, its audio stays where it is
            {
                if (auto* od = ed->isOverdub (selectedRegion) ? ed->findAny (selectedRegion) : nullptr)
                {
                    const double rt = juce::jmax (1.0, ed->sampleRate);
                    *od = overdubOld;                                       // (always from how it was when it was taken hold of: its levels and fades are worked out once, not step upon step)
                    ed->trimOverdub (od->id, overdubGrab == 2, (juce::int64) std::llround (e.getDistanceFromDragStartX() / pixelsPerSecond * rt), overdubFloor, overdubCeil);
                    app.project.markDirty(); updateSize(); repaint();
                }
                return;
            }
        }
        if (dragOverdub)                                                  // an overdub moves freely: nothing else in the edit moves
        {
            if (auto* od = ed->findAny (selectedRegion))
            {
                const double rt = juce::jmax (1.0, ed->sampleRate);
                od->startSample = juce::jmax ((juce::int64) 0, overdubBase + (juce::int64) std::llround (e.getDistanceFromDragStartX() / pixelsPerSecond * rt));
                app.project.markDirty(); updateSize(); repaint();
            }
            return;
        }
        if (! dragging) return;
        const double rate = juce::jmax (1.0, ed->sampleRate);
        EditDef tmp; tmp.sampleRate = ed->sampleRate; tmp.regions = baseRegions;
        tmp.slideRegion (dragIndex, (juce::int64) std::llround (e.getDistanceFromDragStartX() / pixelsPerSecond * rate), slipLeft, slipRight);
        for (size_t i = 0; i < ed->regions.size() && i < tmp.regions.size(); ++i) ed->regions[i].startSample = tmp.regions[i].startSample;
        // 3.47.0 (decided 10 November 2026): what lies over the pieces that move goes with them - the overdubs, markers, comment flags, marks 1 / 2,
        // the playhead, automation points fixed in time. Always from where they were when the drag began, so nothing is picked up on the way.
        if (dragRiders) dragRiders->carry (*ed);
        app.project.markDirty();
        updateSize();
        repaint();
    }

    void mouseMoveImpl (const juce::MouseEvent& e)
    {
        auto* ed = edit(); EditRegion* fr = nullptr; bool isIn = true;
        if (glueMode)                                                         // 3.35.0: the glue pot, and the snip it would glue lit
        {
            setMouseCursor (glueCursor());
            const int k = ed != nullptr && e.x >= viewport.getViewPositionX() + kNameW && e.y >= rulerH - 16 ? snipNear (*ed, e.getPosition(), juce::jmax (1.0, ed->sampleRate)) : -1;
            if (k != glueHover) { glueHover = k; repaint(); }
            return;
        }
        if (std::abs (e.x - (viewport.getViewPositionX() + kNameW)) <= 4 && e.y >= rulerH) { setMouseCursor (juce::MouseCursor::LeftRightResizeCursor); return; }
        if (inGuideLane (e.y) && e.x >= viewport.getViewPositionX() + kNameW) { setMouseCursor (juce::MouseCursor::DraggingHandCursor); return; }     // the guide: drag it sideways
        const bool overMark = ed != nullptr && ! e.mods.isAnyModifierKeyDown() && markLineAt (*ed, e.getPosition()) != 0;      // 3.25.0: a mark's line can be dragged
        if (! overMark && ed != nullptr && ! (e.mods.isCommandDown() || e.mods.isCtrlDown()))        // 4.2.25: a point of a volume change (move it), or its line (a click makes one)
            if (const auto ph = areaPointAt (*ed, e.getPosition(), juce::jmax (1.0, ed->sampleRate)))
                { setMouseCursor (ph->index >= 0 ? juce::MouseCursor::UpDownLeftRightResizeCursor : juce::MouseCursor::CrosshairCursor); return; }
        if (! overMark && ed != nullptr && (e.mods.isCommandDown() || e.mods.isCtrlDown()))          // 4.6.0: with Ctrl, its line between two points: that stretch up or down
            if (const auto ph = areaPointAt (*ed, e.getPosition(), juce::jmax (1.0, ed->sampleRate)); ph && ph->index < 0)
                { setMouseCursor (juce::MouseCursor::UpDownResizeCursor); return; }
        const bool over = overMark || (ed != nullptr && e.x > kNameW && fadeHandleAt (*ed, e.getPosition(), juce::jmax (1.0, ed->sampleRate), fr, isIn));
        if (! over && ed != nullptr && e.x > kNameW && ! e.mods.isAnyModifierKeyDown() && ! ed->overdubs.empty())      // 4.2.19: an overdub says how it can be taken hold of
        {
            const double rt = juce::jmax (1.0, ed->sampleRate); EditRegion* oh = nullptr;
            if (overdubEdgeAt (*ed, e.getPosition(), rt, oh) != 0) { setMouseCursor (juce::MouseCursor::LeftRightResizeCursor); return; }      // the start / the end of its clip: trim
            if (overdubAt (*ed, e.getPosition(), rt) != nullptr)    { setMouseCursor (juce::MouseCursor::DraggingHandCursor); return; }       // its clip or its header: move
        }
        setMouseCursor (over ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        (void) isIn;
    }

    void mouseUpImpl (const juce::MouseEvent& e)
    { BusyLabel busyLabelHere ("the mouse in the edit window");
        if (pointDrag.on) { endPointDrag(); return; }                                    // 4.2.25
        if (lassoActive)
        {
            if (auto* ed = edit(); ed != nullptr && ! lassoMoved) applyLasso (*ed);       // Alt + click (no drag): the piece under the mouse, or none
            lassoActive = lassoMoved = false;
            repaint(); return;
        }
        if (! videoDragId.isNull()) { videoMouseUp(); return; }                // 3.68.0
        if (guideDrag)
        {
            guideDrag = false;
            if (guideMoved) app.project.changed();                         // (one undo step for the whole drag)
            guideMoved = false;
            setMouseCursor (juce::MouseCursor::NormalCursor); repaint(); return;
        }
        if (markers.mouseUp (e)) return;
        if (bars.mouseUp (e)) return;
        if (insertDrag)
        {
            insertDrag = false;
            if (auto* ed = edit())                               // 4.1.0: on a join when one caught it, else exactly where it was let go (inside a piece: the next take cuts it in two there)
            {
                if (insertSnapped || insertDragSample >= ed->lengthSamples()) { ed->insertIndex = insertDragIndex >= (int) ed->regions.size() ? -1 : insertDragIndex; ed->insertSample = -1; }
                else { ed->insertIndex = -1; ed->insertSample = juce::jmax ((juce::int64) 0, insertDragSample); }
                app.project.changed();
            }
            repaint(); return;
        }
        if (! shuffleId.isNull())
        {
            const bool moved = shuffleMoved;
            shuffleId = juce::Uuid::null(); shuffleMoved = false; dragRiders.reset();
            if (moved) if (auto* ed = edit()) ed->settleGapFades();
            setMouseCursor (juce::MouseCursor::NormalCursor);
            if (moved) app.project.changed();
            repaint(); return;
        }
        if (widthDrag) { widthDrag = false; setMouseCursor (juce::MouseCursor::NormalCursor); repaint(); return; }
        if (! clipMoveRegion.isNull())
        {
            finishClipMove();
            clipMoveRegion = juce::Uuid::null(); clipMoveToRow = -1;
            setMouseCursor (juce::MouseCursor::NormalCursor); repaint(); return;
        }
        if (rowDragFrom >= 0)
        {
            const int from = rowDragFrom, to = rowDragTo; rowDragFrom = rowDragTo = -1;
            if (from == to && ! e.mouseWasDraggedSinceMouseDown() && juce::isPositiveAndBelow (from, (int) rowTracks().size()))   // a click (no drag): select the track
            {
                clickTrackName (rowTracks()[(size_t) from].id, e.mods);
                setMouseCursor (juce::MouseCursor::NormalCursor); return;
            }
            if (auto* ed = edit(); ed != nullptr && from != to && from >= 0 && to >= 0)
            {
                const auto fromNode = infoOf (from).node, toNode = infoOf (to).node;
                app.project.materialiseEditTracks (*ed);
                // the list may hold ids that no longer exist: move by what is shown
                std::vector<juce::Uuid> shown; for (auto* t : app.project.editTracks (*ed)) shown.push_back (t->id);
                const auto fromIt = std::find (shown.begin(), shown.end(), fromNode), toIt = std::find (shown.begin(), shown.end(), toNode);      // (rows and tracks are not the same count when lane rows are shown)
                if (fromIt != shown.end() && toIt != shown.end())
                {
                    const int fi = (int) (fromIt - shown.begin()), ti = (int) (toIt - shown.begin());
                    const auto id = shown[(size_t) fi]; shown.erase (shown.begin() + fi); shown.insert (shown.begin() + ti, id);
                    ed->trackIds = shown; app.project.changed();
                }
            }
            setMouseCursor (juce::MouseCursor::NormalCursor); repaint(); return;
        }
        if (markLineDrag != 0) { markLineDrag = 0; app.project.changed(); setMouseCursor (juce::MouseCursor::NormalCursor); return; }
        if (markDrag && ! markActive && markAlt)                                         // 3.25.0: Ctrl + Alt + click (no drag) on a track inside the marks: that track in or out
            if (auto* ed = edit(); ed != nullptr && ed->fixIn >= 0.0 && ed->fixOut > ed->fixIn && markAnchor >= ed->fixIn && markAnchor <= ed->fixOut)
            {
                if (isTrackRow (markRow0))                                              // (an audio track's own row: not a bus, a VCA or an extra lane row)
                {
                    toggleMarkedTrack (ed->fixTracks, rowTracks()[(size_t) markRow0].id);
                    app.setNotice (ed->fixTracks.empty() ? juce::String ("Marks 1 - 2 are on every track again.")
                                                         : "Marks 1 - 2 are on " + juce::String ((int) ed->fixTracks.size()) + (ed->fixTracks.size() == 1 ? " track" : " tracks") + " (Ctrl + Alt + click a track to add it or take it out).");
                    app.project.changed();
                }
            }
        if (markActive) { markActive = false; app.project.changed(); }
        markDrag = false;
        if (autoDragIndex >= 0) { autoDragIndex = -1; autoDragLane = juce::Uuid::null(); autoCaught = false; autoStretch = false; app.project.changed(); }
        if (fadeDrag != 0)
        {
            // 4.2.36: a fade at the start or the end of the edit dragged to nothing goes back to the usual 25 ms (EditDef::commitAllJoins): said, so
            // that it is not a surprise
            const bool out = fadeDrag == 2;
            bool cut = false;
            if (auto* ed = edit(); ed != nullptr && ed->indexOf (fadeId) >= 0 && ed->edgeLongFade (out) < 0) cut = ed->edgeFadeLength (out) < 0.0011;
            fadeDrag = 0; app.project.changed();
            if (cut) app.setNotice (juce::String ("The ") + (out ? "end" : "start") + " of an edit always has a fade (a hard cut there can click): it is at 25 ms again.");
        }
        if (overdubGrab != 0)                                           // 4.2.19: moved or trimmed with a plain drag - one undo step; a click alone changed nothing
        {
            const bool changed = overdubMoved;
            overdubGrab = 0; overdubMoved = false; dragOverdub = false;
            if (changed) app.project.changed();
        }
        if (dragOverdub) { dragOverdub = false; app.project.changed(); }
        if (dragging) { dragging = false; baseRegions.clear(); dragRiders.reset(); if (auto* ed = edit()) ed->settleGapFades(); app.project.changed(); }
        setMouseCursor (juce::MouseCursor::NormalCursor);
    }

    /** Dragging the insert flag: it follows the mouse, sticking to the start / end of a piece when it comes close; let go and it settles on the nearest one. */
    /** Where the INSERT flag's line is, and the flag itself (as paint draws them). */
    int insertFlagX (const EditDef& ed) const { return xOf ((double) ed.insertPoint() / juce::jmax (1.0, ed.sampleRate)); }
    juce::Rectangle<int> insertFlagBox (const EditDef& ed) const { return { insertFlagX (ed) - 1, insY, 54, kInsH }; }
    /** How near a join (in pixels) catches the flag: the same on the screen at every zoom, so the further in, the less time it is. */
    static constexpr int kInsertSnapPx = 12;
    /** The join nearest 'sample' (0 .. the number of pieces; that number = the end) and how far away it is, in samples. */
    int nearestJoin (const EditDef& ed, juce::int64 sample, juce::int64& distance) const
    {
        const int n = (int) ed.regions.size();
        int best = n; distance = std::numeric_limits<juce::int64>::max();
        for (int k = 0; k <= n; ++k)
        {
            const juce::int64 at = k >= n ? (n == 0 ? 0 : ed.regions.back().endSample()) : ed.regions[(size_t) k].startSample;
            const juce::int64 d = at > sample ? at - sample : sample - at;
            if (d < distance) { distance = d; best = k; }
        }
        return best;
    }
    /** 4.1.0: the insert point goes to this time - exactly (inside a piece, the next take cuts it in two there), or onto a join that is within
        'snapSeconds' of it. */
    void insertToTime (double seconds, double snapSeconds)
    {
        auto* ed = edit();
        if (ed == nullptr) return;
        const double rate = juce::jmax (1.0, ed->sampleRate);
        const int n = (int) ed->regions.size();
        const auto sample = (juce::int64) std::llround (juce::jmax (0.0, seconds) * rate);
        juce::int64 dist = 0; const int join = nearestJoin (*ed, sample, dist);
        const bool onJoin = (double) dist <= snapSeconds * rate || sample >= ed->lengthSamples();
        if (onJoin) { ed->insertIndex = join >= n ? -1 : join; ed->insertSample = -1; }
        else { ed->insertIndex = -1; ed->insertSample = sample; }
        app.project.changed();
        const double at = (double) ed->insertPoint() / rate;
        app.setNotice ("INSERT is at " + timefmt::minSecText (at) + (! onJoin ? " (inside a piece: the next take cuts it in two there)" : join >= n ? " (the end of the edit)" : " (the start of piece " + juce::String (join + 1) + ")") + ".");
        repaint();
    }
    void showInsertFlagMenu()
    {
        juce::PopupMenu m;
        m.addSectionHeader ("INSERT: where the next take goes");
        m.addItem (1, "Move to time...");
        m.addItem (2, "Move to playhead");
        m.addItem (3, "Move to the end");
        juce::Component::SafePointer<EditTimeline> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options(), [safe] (int r)
        {
            if (safe == nullptr) return;
            auto* ed = safe->edit();
            if (ed == nullptr) return;
            if (r == 2) safe->insertToTime (ed->playheadSeconds, (double) kInsertSnapPx / juce::jmax (1.0e-6, safe->pixelsPerSecond));      // (a join the playhead is as good as on catches it, as when dragging)
            else if (r == 3) { ed->insertAtEnd(); safe->app.project.changed(); safe->repaint(); }
            else if (r == 1)
            {
                auto& sh = timereadout::shared();
                timefmt::Format f; f.mode = sh.mode; f.ltcCode = sh.ltcCode; f.offsetSeconds = sh.offsetSeconds; f.sampleRate = juce::jmax (1.0, ed->sampleRate);
                const double now = (double) ed->insertPoint() / f.sampleRate;
                valueentry::ask (*safe, "Move INSERT to (1:30, 1:02:03.5, 2m10s)", timefmt::format (f, now).text, [safe, f] (const juce::String& text)
                {
                    if (safe == nullptr) return;
                    if (const auto s = timefmt::parse (f, text); s.has_value()) safe->insertToTime (juce::jmax (0.0, *s), 0.0005);
                    else safe->app.setNotice ("That time could not be read: INSERT stays where it is.");
                });
            }
        });
    }
    void insertDragMove (int x)
    {
        auto* ed = edit();
        if (ed == nullptr) return;
        const double rate = juce::jmax (1.0, ed->sampleRate);
        const int n = (int) ed->regions.size();
        x = juce::jmax (kNameW, x);
        // 4.1.0: it goes wherever it is taken, and a join within kInsertSnapPx of it catches it
        insertDragSample = juce::jlimit ((juce::int64) 0, ed->lengthSamples(), (juce::int64) std::llround ((double) (x - kNameW) / juce::jmax (1.0e-6, pixelsPerSecond) * rate));
        juce::int64 dist = 0;
        insertDragIndex = nearestJoin (*ed, insertDragSample, dist);
        const juce::int64 joinAt = insertDragIndex >= n ? (n == 0 ? 0 : ed->regions.back().endSample()) : ed->regions[(size_t) insertDragIndex].startSample;
        insertSnapped = std::abs (xOf ((double) joinAt / rate) - x) <= kInsertSnapPx || n == 0;
        insertShownX = xOf ((double) (insertSnapped ? joinAt : insertDragSample) / rate);
        repaint();
    }

    /** Shift + drag released: the clip goes to the track under the mouse (if that track already has a clip in the same piece, the two swap tracks). */
    void finishClipMove()
    {
        auto* ed = edit();
        if (ed == nullptr) return;
        auto* r = ed->findAny (clipMoveRegion);
        const auto rt = rowTracks();
        if (r == nullptr || ! juce::isPositiveAndBelow (clipMoveToRow, (int) rt.size())) return;
        const auto& target = rt[(size_t) clipMoveToRow];
        if (target.id == clipMoveTrack || target.id.isNull() || app.project.kindOf (target.id) != NodeKind::Track) return;
        int fi = -1, fj = -1;
        for (int i = 0; i < (int) r->files.size(); ++i) { if (r->files[(size_t) i].trackId == clipMoveTrack) fi = i; if (r->files[(size_t) i].trackId == target.id) fj = i; }
        const auto* srcTrack = app.project.findTrack (clipMoveTrack);
        if (fi < 0 || srcTrack == nullptr) return;
        if (r->files[(size_t) fi].numChannels != target.channelCount() || (fj >= 0 && r->files[(size_t) fj].numChannels != srcTrack->channelCount()))
        {
            app.setNotice ("That clip cannot go there: a mono clip goes on a mono track and a stereo clip on a stereo track (the tracks must have the same number of channels).");
            return;
        }
        r->files[(size_t) fi].trackId = target.id; r->files[(size_t) fi].trackName = target.name;
        if (fj >= 0) { r->files[(size_t) fj].trackId = srcTrack->id; r->files[(size_t) fj].trackName = srcTrack->name; }
        app.project.changed();
    }

private:
    // ------------------------------------------------------------------ automation
    // What each row shows (which lane) is kept by the edit (EditDef::laneRows) and saved with the project; the lanes themselves are the edit's (EditDef::lanes) and play whatever the rows show.
    juce::Uuid autoDragLane = juce::Uuid::null(); int autoDragIndex = -1; int autoDragRow = 0; float autoPrevY = 0.0f;
    bool autoDragHold = false;        // 3.48.0: the point being dragged is its lane's first, just made: its height stays where the control stood for as long as the click is held
    /** 4.2.22: a row's box as it is NOW - with the meter, or (the lanes shown) with the lane's label line: everything in the box is placed, drawn
        and clicked through this, so the name line and the line under it move together (either side of the middle - TrackHead.h). */
    trackhead::Row headRow (int sx, int rowTop) const
    {
        const auto* e = edit();
        const bool lanes = e != nullptr && lanesOn (*e);
        return trackhead::row (sx, rowTop, kNameW, rowH, 0, ! lanes, 6, lanes ? 18 : 0);
    }
    juce::Rectangle<int> plusRect (int sx, int rowTop) const  { return { sx + kNameW - 52, headRow (sx, rowTop).name.getY(), 20, 16 }; }      // (on the name line)
    juce::Rectangle<int> minusRect (int sx, int rowTop) const { return { sx + kNameW - 28, headRow (sx, rowTop).name.getY(), 20, 16 }; }
    /** The small box with a + or a - in it (a - that has nothing to take away is dim). */
    static void drawLaneBox (juce::Graphics& g, juce::Rectangle<int> r, bool plus, bool enabled)
    {
        const float a = enabled ? 1.0f : 0.35f;
        g.setColour (juce::Colour (0xff2a2f36).withMultipliedAlpha (a)); g.fillRoundedRectangle (r.toFloat(), 3.0f);
        g.setColour (theme::border.withMultipliedAlpha (a)); g.drawRoundedRectangle (r.toFloat(), 3.0f, 1.0f);
        g.setColour (theme::text.withMultipliedAlpha (a));
        const auto c = r.toFloat().getCentre();
        g.drawLine (c.x - 4.5f, c.y, c.x + 4.5f, c.y, 1.8f);
        if (plus) g.drawLine (c.x, c.y - 4.5f, c.x, c.y + 4.5f, 1.8f);
    }
    juce::Rectangle<int> muteRect (int sx, int rowTop) const { return headRow (sx, rowTop).mute; }      // (4.1.0: TrackHead.h; 4.2.22: where the name line is now)
    juce::Rectangle<int> soloRect (int sx, int rowTop) const { return headRow (sx, rowTop).solo; }
    /** The mute / solo flags and meter values of a row: an audio track's strip, an Int Bus's strip, or a VCA (which has no meter). */
    struct MsRef { Flag* mute = nullptr; Flag* solo = nullptr; Param* pkL = nullptr; Param* pkR = nullptr; bool pkTake = false; };
    MsRef msOf (const juce::Uuid& id) const
    {
        MsRef r;
        auto* m = mixerFor (juce::Uuid::null());
        if (m == nullptr) return r;
        switch (app.project.kindOf (id))
        {
            case NodeKind::Track:  { auto* s = m->stripFor (id); r = { &s->mute, &s->solo, &s->livePkL, &s->livePkR, true }; break; }
            case NodeKind::IntBus: { auto* b = m->busFor (id); r = { &b->mute, &b->solo, &b->meterL, &b->meterR, false }; break; }      // (the mixer's own meter value is only read here, never reset)
            case NodeKind::Vca:    if (auto* v = app.project.findVca (id)) { auto& s = m->vcas[juce::jlimit (0, kMaxVcas - 1, v->number - 1)]; r = { &s.mute, &s.solo, nullptr, nullptr, false }; } break;
            default: break;
        }
        return r;
    }
    /** Mute / Solo buttons (the same flags as on the linked mixer) and the meter under them. 4.1.0: laid out and drawn by TrackHead.h, as the take
        window's are - dark red / dark yellow when off, bright when on, lamps when the names column is narrow; the meter as wide as the box. */
    void paintStripBits (juce::Graphics& g, const juce::Uuid& trackId, int sx, int rowTop, bool withMeter)
    {
        const auto st = msOf (trackId);
        if (st.mute == nullptr) return;
        const auto H = headRow (sx, rowTop);                                      // (4.2.22: withMeter is what headRow goes by too - the lanes are not shown)
        trackhead::paintMute (g, H.mute, st.mute->get(), H.letters);
        trackhead::paintSolo (g, H.solo, st.solo->get(), H.letters);
        if (! withMeter) return;
        // 4.2.13: the take window's meter (TrackHead.h) - a bar for each channel, green / amber / red on its scale, the white hold line
        const auto shown = shownLevel.find (trackId.toString());
        const RowMeter none;
        const RowMeter& m = shown != shownLevel.end() ? shown->second : none;                       // (the levels the timer keeps: they fall back when nothing plays)
        const int nch = juce::jlimit (1, 2, m.channels);
        for (int c = 0; c < nch; ++c) trackhead::paintMeterBar (g, trackhead::meterBar (H.meter, c, nch), m.level[(size_t) c], m.hold[(size_t) c]);
    }
    /** 4.1.0: the master M and S - at the foot of the pieces' banner band in the names column, above the first row's own. */
    void masterRects (int sx, juce::Rectangle<int>& mute, juce::Rectangle<int>& solo, bool& letters) const { trackhead::masters (sx, rulerH + kLaneH - 20, kNameW, mute, solo, letters); }
    void paintMasters (juce::Graphics& g, int sx)
    {
        juce::Rectangle<int> mm, ms; bool letters = true; masterRects (sx, mm, ms, letters);
        bool anyM = false, anyS = false;
        for (auto& t : rowTracks()) if (const auto st = msOf (t.id); st.mute != nullptr) { anyM = anyM || st.mute->get(); anyS = anyS || st.solo->get(); }
        trackhead::paintMute (g, mm, anyM, letters); trackhead::paintSolo (g, ms, anyS, letters);      // (4.2.13: "ALL OFF" is no longer written beside them - the tooltip says it)
    }
    /** A click on one of them: every mute (or solo) of this window's rows is let go of. True: it was one of them. */
    bool masterClick (juce::Point<int> p)
    {
        const int sx = viewport.getViewPositionX();
        juce::Rectangle<int> mm, ms; bool letters = true; masterRects (sx, mm, ms, letters);
        const bool onM = mm.expanded (2, 2).contains (p), onS = ! onM && ms.expanded (1, 2).contains (p);
        if (! onM && ! onS) return false;
        std::set<juce::String> seen; int n = 0;
        for (auto& t : rowTracks())
        {
            if (! seen.insert (t.id.toString()).second) continue;                  // (a track's extra lane rows are the same track)
            if (const auto st = msOf (t.id); st.mute != nullptr)
            {
                if (onM && st.mute->get()) { st.mute->set (false); ++n; }
                if (onS && st.solo->get()) { st.solo->set (false); ++n; }
            }
        }
        if (n > 0) { app.project.markDirty(); app.setNotice (juce::String (onM ? "Mute" : "Solo") + " let go of on " + juce::String (n) + (n == 1 ? " channel." : " channels.")); }
        repaint();
        return true;
    }
    juce::String masterTip (juce::Point<int> p) const
    {
        const int sx = viewport.getViewPositionX();
        juce::Rectangle<int> mm, ms; bool letters = true; masterRects (sx, mm, ms, letters);
        if (mm.expanded (2, 2).contains (p)) return "Lit when a channel here is muted. Click: every mute off.";
        if (ms.expanded (1, 2).contains (p)) return "Lit when a channel here is soloed. Click: every solo off.";
        return {};
    }
    /** The meters show what the mixer strip measures while it runs; when nothing plays (stopped or paused) the strip's last value stays in it, so the bar falls back to zero smoothly instead, as a live meter does when the signal stops. Returns true while any bar is still moving. */
    struct RowMeter { int channels = 1; std::array<float, 2> level {}, hold {}; std::array<juce::uint32, 2> holdAt {}; };      // (4.2.13: a bar for each channel and a hold line, as the take window)
    std::map<juce::String, RowMeter> shownLevel;
    bool updateMeterFall()
    {
        const bool running = app.isPlaying() || app.engine.isRecording();
        const auto now = juce::Time::getMillisecondCounter();
        bool moving = false;
        for (auto& t : rowTracks())
        {
            auto& m = shownLevel[t.id.toString()];
            float l = 0.0f, r = 0.0f;
            if (const auto st = msOf (t.id); st.pkL != nullptr)                                    // the peak since the last look: as quick as the mixer's meters
            {
                l = st.pkTake ? st.pkL->take() : st.pkL->get(); r = st.pkTake ? st.pkR->take() : st.pkR->get();
                if (! running) l = r = 0.0f;
            }
            m.channels = app.project.kindOf (t.id) == NodeKind::Track ? juce::jlimit (1, 2, t.channelCount()) : 2;      // (a bus is stereo; a mono track has one bar)
            if (m.channels == 1) l = juce::jmax (l, r);
            for (int c = 0; c < m.channels; ++c)
                if (trackhead::stepMeter (m.level[(size_t) c], m.hold[(size_t) c], m.holdAt[(size_t) c], c == 0 ? l : r, now)) moving = true;
        }
        return moving;
    }
    // (4.2.22: the lane's label line - just under the middle of the box, or at its old place at the bottom of a low one: TrackHead.h)
    int labelY (int sx, int rowTop) const { return trackhead::row (sx, rowTop, kNameW, rowH, 0, false, 6, 18).under.getY(); }
    juce::Rectangle<int> lockRect (int sx, int rowTop) const { return { sx + kNameW - 24, labelY (sx, rowTop), 18, 18 }; }
    juce::Rectangle<int> snapRect (int sx, int rowTop) const { return { sx + kNameW - 47, labelY (sx, rowTop), 20, 18 }; }     // 3.60.0: the magnet
    juce::Rectangle<int> paramRect (int sx, int rowTop) const { return { sx + 12, labelY (sx, rowTop), kNameW - 63, 18 }; }

    // ---- 3.60.0 (asked for on 23 November 2026): snap. With a lane's magnet on (it is on unless switched off), a click anywhere in the lane puts
    // the point ON the line - at the value already there at that moment, however high or low the click was - so a level can be held and then
    // changed without lining a point up by eye. Held and dragged (or clicked again and dragged) the point moves up or down by as much as the
    // mouse moves, from where it is - it does not jump to the mouse - and it catches the values of the lane's other points (and the value it
    // started with) on the way. Alt + drag: ten times finer, nothing caught. Magnet off: as before - a point goes where the click is.
    bool autoSnapDrag = false;                   // the point being dragged follows the snap rules (its lane's magnet is on)
    // 4.6.0: a stretch of a lane in the hand (Ctrl + drag on its line between two points): autoDragIndex is its first point, the next one its
    // second; where the mouse went down, and the two values they had then
    bool autoStretch = false; float autoStretchY0 = 0.0f, autoStretchV0 = 0.0f, autoStretchV1 = 0.0f;
    float autoStartValue = 0.0f;                 // its value when the click came (a new point: the line's value where it was clicked)
    float autoVirtY = 0.0f;                      // the height it has been moved to - it starts at the point, not at the mouse
    bool autoCaught = false; float autoCaughtValue = 0.0f;   // caught on another point's value (or its own first one): a line across the lane shows it
    /** The magnet: a horseshoe, open end down - lit while snap is on. */
    static void drawSnapButton (juce::Graphics& g, juce::Rectangle<int> ri, bool on)
    {
        const auto r = ri.toFloat();
        const auto gold = juce::Colour (0xffffc83d);
        g.setColour (on ? gold.withAlpha (0.20f) : juce::Colour (0xff2a2f36)); g.fillRoundedRectangle (r, 3.0f);
        g.setColour (on ? gold.withAlpha (0.85f) : theme::border); g.drawRoundedRectangle (r.reduced (0.5f), 3.0f, 1.0f);
        const float rad = 4.0f, cx = r.getCentreX(), cy = r.getY() + 7.5f, bottom = r.getBottom() - 3.5f;
        juce::Path p;
        p.startNewSubPath (cx - rad, bottom);
        p.lineTo (cx - rad, cy);
        p.addCentredArc (cx, cy, rad, rad, 0.0f, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, false);
        p.lineTo (cx + rad, bottom);
        g.setColour (on ? gold : theme::dimText);
        g.strokePath (p, juce::PathStrokeType (2.6f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));
        g.setColour (on ? juce::Colours::white : theme::dimText.darker (0.3f));
        g.fillRect (cx - rad - 1.3f, bottom - 2.4f, 2.6f, 2.4f);
        g.fillRect (cx + rad - 1.3f, bottom - 2.4f, 2.6f, 2.4f);
    }
    /** Where the playhead is, in seconds: the moving one while this edit plays, otherwise the cursor (where Play starts). */
    double headSeconds (const EditDef& e) const
    {
        if (app.isPlaying() && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == editId) return app.playheadSecondsSmooth();
        return cursorSeconds >= 0.0 ? cursorSeconds : e.playheadSeconds;
    }
    /** What a lane plays at timeline sample t: its line, or - no points yet - where its control stands in the mixer. False: it drives nothing. */
    bool laneValueAt (const AutoLane& lane, juce::int64 t, float& v) const
    {
        const int steps = stepsOfLane (lane);
        if (! lane.pts.empty()) { v = lane.valueAt (t, lane.defaultValue(), steps); return true; }
        if (! controlNow (lane, v)) return false;
        v = AutoLane::snapToSteps (lane.clampValue (v), steps);
        return true;
    }
    /** A value as the small boxes write it: "-3.0" / "+2.5" / "0.0" / "-inf" for a fader, gain or send (with " dB" when 'withDb'), "L30" / "C" / "R100",
        a plug-in's control in the plug-in's own words ("350 Hz", "Bypassed") - or 0.000 when it has none. */
    juce::String shortValueText (const AutoLane& lane, float v, int steps, bool withDb) const
    {
        if (lane.isPlugin())
        {
            const float q = steps >= 2 ? AutoLane::snapToSteps (v, steps) : v;
            int idx = 0;
            if (auto* pr = processorOfLane (lane, idx); pr != nullptr && idx < pr->numParams())
                if (const auto w = pr->paramText (idx, q).trim(); w.isNotEmpty()) return w;
            return steps >= 2 ? juce::String ((int) std::lround (q * (float) (steps - 1)) + 1) + " of " + juce::String (steps) : juce::String (q, 3);
        }
        if (lane.param == autoparam::pan || lane.isPosition()) return autoValueTextPlain (lane, v);
        if (v <= AutoLane::kFaderOff + 0.5f) return withDb ? "-inf dB" : "-inf";
        const float r = std::round (v * 10.0f) / 10.0f;
        const juce::String n = r == 0.0f ? juce::String ("0.0") : (r > 0.0f ? "+" : "") + juce::String (r, 1);
        return withDb ? n + " dB" : n;
    }
    /** A drag with snap on (see above). */
    float snapDraggedValue (const AutoLane& lane, const juce::MouseEvent& e, int rowTop)
    {
        const float y = (float) e.y, dy = y - autoPrevY;
        autoPrevY = y;
        const bool fine = e.mods.isAltDown();
        const float m = 5.0f;
        autoVirtY = juce::jlimit ((float) rowTop + m, (float) (rowTop + rowH) - m, autoVirtY + (fine ? dy * 0.1f : dy));
        autoCaught = false;
        const int steps = stepsOfLane (lane);
        float v = valueOfY (lane, autoVirtY, rowTop);
        if (steps >= 2) return AutoLane::snapToSteps (v, steps);                     // a switch or a selector: its own positions only
        if (twoSided (lane)) v = juce::jlimit (-1.0f, 1.0f, std::round (v * 100.0f) / 100.0f);
        else if (lane.isPosition()) v = juce::jlimit (0.0f, 1.0f, std::round (v * 100.0f) / 100.0f);
        else if (lane.isPlugin()) v = juce::jlimit (0.0f, 1.0f, std::round (v * 1000.0f) / 1000.0f);
        else if (v > AutoLane::kFaderOff + 0.5f) v = std::round (v * 10.0f) / 10.0f;
        if (fine) return v;
        // caught within about a pixel - at most ~1.5 dB, 5 % of a pan, 0.02 of a plug-in's control, so a value just beside another can still be set
        // (a taller row catches over a few more pixels, never more than 3)
        const bool pan = twoSided (lane), plug = zeroToOne (lane);
        const float pxPerUnit = ((float) rowH - 2.0f * m) / (pan ? 2.0f : plug ? 1.0f : 72.0f);
        const float zone = juce::jlimit (1.0f, 3.0f, (pan ? 0.05f : plug ? 0.02f : 1.5f) * pxPerUnit);
        float best = zone + 1.0f;
        auto consider = [&] (float target)
        {
            const float d = std::abs (yOfValue (lane, target, rowTop) - autoVirtY);
            if (d <= zone && d < best) { best = d; autoCaught = true; autoCaughtValue = target; }
        };
        consider (autoStartValue);
        for (int k = 0; k < (int) lane.pts.size(); ++k) if (k != autoDragIndex) consider (lane.pts[(size_t) k].value);
        return autoCaught ? autoCaughtValue : v;
    }

    MixerState* mixerFor (const juce::Uuid& id) const
    {
        if (id.isNull())                                             // no mixer named: this Edit's own mixer (the processing mixer if it has none)
        {
            if (auto* own = app.project.mixerOfEdit (editId)) return own;
            return app.project.mixers.empty() ? nullptr : app.project.mixers.front().get();
        }
        for (auto& m : app.project.mixers) if (m->id == id) return m.get();
        return nullptr;
    }
    /** The plug-in a plug-in lane controls (null when the slot is empty or it is not a plug-in lane) and the number of the parameter. */
    InsertProcessor* processorOfLane (const AutoLane& lane, int& idx) const
    {
        int slot = 0; idx = 0;
        if (! autoparam::parsePlugin (lane.param, slot, idx) || slot >= kChanSlots) return nullptr;      // (3.40.0: the post-fader slot is kPostSlot)
        auto* m = mixerFor (lane.mixerId); if (m == nullptr) return nullptr;
        auto* sls = slotsOf (m, lane.trackId);
        return sls != nullptr ? sls[slot].getProcessorUnsafe() : nullptr;
    }
    /** 3.48.0: where the control a lane drives stands now in the mixer - a fader, gain or send in dB, the pan (-1 .. +1), a plug-in's parameter
        (0 .. 1). The control is found exactly as the player finds it (automationPlanFor, Playback.cpp: the same mixer, and the same rules for a VCA,
        a bus, an Ext Bus, a send that is not there, an empty slot) - keep the two alike. False when the lane drives nothing. A lane's first point
        goes there, and the dashed line of a lane with no points lies there. */
    bool controlNow (const AutoLane& lane, float& value) const
    {
        auto* m = mixerFor (lane.mixerId);
        if (m == nullptr) return false;
        if (const auto* vd = app.project.findVca (lane.trackId))                    // a VCA: its fader is all it has
        {
            if (lane.param != autoparam::fader) return false;
            value = m->vcas[juce::jlimit (0, kMaxVcas - 1, vd->number - 1)].gainDb.get(); return true;
        }
        if (lane.isPlugin())
        {
            int idx = 0;
            auto* pr = processorOfLane (lane, idx);
            if (pr == nullptr || idx >= pr->numParams() || ! pr->paramAutomatable (idx)) return false;
            value = pr->getParamNorm (idx); return true;
        }
        if (const auto* bd = app.project.findBus (lane.trackId))
        {
            auto* bs = m->busFor (lane.trackId);
            if (bs == nullptr) return false;
            if (lane.param == autoparam::fader) { value = bs->gainDb.get(); return true; }
            if (bd->external) return false;                                          // (an Ext Bus: its fader and its plug-ins only)
            if (lane.param == autoparam::gain) { value = bs->inGainDb.get(); return true; }
            if (lane.param == autoparam::pan)  { value = bs->pan.get(); return true; }
            if (lane.isPosition()) { value = positionNow (bs->outSend, lane.param); return true; }           // 4.3.0: its output's 3D panner
            if (autoparam::isSend (lane.param)) if (auto* sd = bs->sends.find (autoparam::sendDest (lane.param))) { value = sd->gainDb.get(); return true; }
            return false;
        }
        const auto* t = app.project.findTrack (lane.trackId);
        if (t == nullptr) return false;
        auto* strip = m->stripFor (lane.trackId);
        if (lane.param == autoparam::fader) { value = strip->gainDb.get(); return true; }
        if (lane.param == autoparam::gain)  { value = strip->inGainDb.get(); return true; }
        if (lane.param == autoparam::pan)   { if (t->channelCount() != 1) return false; value = strip->pan.get(); return true; }
        if (lane.isPosition()) { value = positionNow (strip->outSend, lane.param); return true; }            // 4.3.0: its output's 3D panner
        if (autoparam::isSend (lane.param)) if (auto* sd = strip->sends.find (autoparam::sendDest (lane.param))) { value = sd->gainDb.get(); return true; }
        return false;
    }
    static float positionNow (const SendState& out, const juce::String& param) noexcept
    {
        return param == autoparam::posX ? out.panX.get() : param == autoparam::posY ? out.panY.get() : param == autoparam::posZ ? out.panZ.get() : out.panSpread.get();
    }
    /** 3.48.0: the dashed lines of the lanes with no points follow their controls - a fader moved in the mixer moves its line. Asked a few times a
        second by the window (its timer); the lanes are drawn again only when one of those controls has moved. */
    double restLinesSeen = 0.0;
public:
    void followRestLines()
    {
        auto* e = edit();
        if (e == nullptr || ! lanesOn (*e)) return;
        rowTracks();                                                                 // (fills rowInfo)
        double seen = 0.0;
        for (size_t i = 0; i < rowInfo.size(); ++i)
        {
            const auto s = e->laneShown (rowInfo[i].node, rowInfo[i].lane);
            if (const auto* l = e->findLane (rowInfo[i].node, s.param, s.mixer); l != nullptr && ! l->pts.empty()) continue;
            AutoLane probe; probe.trackId = rowInfo[i].node; probe.param = s.param; probe.mixerId = s.mixer;
            if (float v = 0.0f; controlNow (probe, v)) seen += (double) (i + 1) * (1000.0 + (double) v);
        }
        if (seen != restLinesSeen) { restLinesSeen = seen; repaint(); }
    }
private:
    /** The insert slots of a track, an Int Bus or an Ext Bus in a mixer (null for anything else: a VCA has none). */
    InsertSlot* slotsOf (MixerState* m, const juce::Uuid& node) const
    {
        if (m == nullptr) return nullptr;
        switch (app.project.kindOf (node))
        {
            case NodeKind::Track:  return m->stripFor (node)->slots;
            case NodeKind::IntBus:
            case NodeKind::ExtBus: return m->busFor (node)->slots;
            default: return nullptr;
        }
    }
    /** How many positions the lane's plug-in parameter has when it is a switch or a selector (a bypass: 2); 0 for a smooth control and for every other lane. Such a lane
        only takes its own positions (a point snaps to the nearest, there is no slope between two points) - it is what a Bypass lane must do. */
    int stepsOfLane (const AutoLane& lane) const
    {
        if (! lane.isPlugin()) return 0;
        int idx = 0;
        auto* pr = processorOfLane (lane, idx);
        return pr != nullptr && idx < pr->numParams() ? pr->paramSteps (idx) : 0;
    }
    juce::String nodeName (const juce::Uuid& id) const
    {
        for (auto& b : app.project.buses) if (b.id == id) return b.name;
        for (auto& t : app.project.tracks) if (t.id == id) return t.name;
        return "?";
    }
    /** "Fader", "Pan", "Send: Reverb", "Plug-in: <name> / <parameter>". */
    juce::String describeParam (const juce::String& param, const juce::Uuid& trackId, const juce::Uuid& mixerId) const
    {
        if (param == autoparam::pan) return "Pan";
        if (param == autoparam::gain) return "Gain";
        if (param == autoparam::posX) return "3D position: left - right";         // 4.3.0
        if (param == autoparam::posY) return "3D position: back - front";
        if (param == autoparam::posZ) return "3D position: height";
        if (param == autoparam::posSize) return "3D size";
        if (autoparam::isSend (param)) return "Send: " + nodeName (autoparam::sendDest (param));
        int slot = 0, idx = 0;
        if (autoparam::parsePlugin (param, slot, idx))
        {
            if (auto* m = mixerFor (mixerId))
            {
                InsertSlot* sls = slotsOf (m, trackId);
                if (sls != nullptr && slot < kChanSlots)
                    if (auto* pr = sls[slot].getProcessorUnsafe())
                        return pr->getName() + ": " + pr->paramName (idx);
            }
            return slot == kPostSlot ? juce::String ("Post-fader plug-in (empty)") : "Plug-in " + juce::String (slot + 1) + " (empty)";
        }
        return "Fader";
    }

    /** What the row shows, as the label in its name cell. */
    juce::String paramLabel (const EditDef& ed, const juce::Uuid& node, int laneIdx)
    {
        const auto s = ed.laneShown (node, laneIdx);
        juce::String n = describeParam (s.param, node, s.mixer);
        if (! s.mixer.isNull()) for (auto& m : app.project.mixers) if (m->id == s.mixer) n += " (" + m->name + ")";
        return n;
    }
    static void drawPadlock (juce::Graphics& g, juce::Rectangle<float> r, bool locked, juce::Colour c)
    {
        g.setColour (c);
        auto body = r.withTrimmedTop (r.getHeight() * 0.42f).reduced (r.getWidth() * 0.12f, 0.0f);
        g.fillRoundedRectangle (body, 2.0f);
        const float w = body.getWidth() * 0.56f, cx = body.getCentreX() + (locked ? 0.0f : w * 0.55f);
        juce::Path sh;
        const float top = r.getY() + 1.0f, bot = body.getY() + 0.5f;
        sh.startNewSubPath (cx - w / 2, bot);
        sh.lineTo (cx - w / 2, top + w / 2);
        sh.addCentredArc (cx, top + w / 2, w / 2, w / 2, 0.0f, -juce::MathConstants<float>::pi, 0.0f, false);
        if (locked) sh.lineTo (cx + w / 2, bot);
        else sh.lineTo (cx + w / 2, top + w / 2 + 1.0f);
        g.strokePath (sh, juce::PathStrokeType (1.8f));
    }

    /** 4.3.0 (the 3D panner's position as lanes): a lane whose values run from -1 to +1 like a pan's (left-right, back-front), and one whose
        values run from 0 to 1 like a plug-in's control (height, size). */
    static bool twoSided (const AutoLane& lane) noexcept { return lane.param == autoparam::pan || lane.param == autoparam::posX || lane.param == autoparam::posY; }
    static bool zeroToOne (const AutoLane& lane) noexcept { return lane.isPlugin() || lane.param == autoparam::posZ || lane.param == autoparam::posSize; }
    float yOfValue (const AutoLane& lane, float v, int rowTop) const
    {
        const float m = 5.0f, h = (float) rowH - 2 * m;
        float f;
        if (twoSided (lane)) f = (v + 1.0f) * 0.5f;
        else if (zeroToOne (lane)) f = juce::jlimit (0.0f, 1.0f, v);
        else f = (juce::jlimit (-60.0f, 12.0f, v) + 60.0f) / 72.0f;
        return (float) rowTop + m + (1.0f - f) * h;
    }
    /** The value as text for the box that follows a point while it is dragged: dB for faders / gains / sends, L / C / R for pan, a number for plug-in parameters. */
    juce::String autoValueText (const AutoLane& lane, float v) const
    {
        if (const int steps = stepsOfLane (lane); steps >= 2)           // a switch or selector: its position and the plug-in's word for it ("Off", "Bypassed")
        {
            int idx = 0;
            const float q = AutoLane::snapToSteps (v, steps);
            const juce::String word = processorOfLane (lane, idx) != nullptr ? processorOfLane (lane, idx)->paramText (idx, q) : juce::String();
            const int pos = (int) std::lround (q * (float) (steps - 1)) + 1;
            return word.isNotEmpty() ? word + "  (" + juce::String (pos) + " of " + juce::String (steps) + ")" : juce::String (pos) + " of " + juce::String (steps);
        }
        if (lane.isPlugin())                                            // 4.5.0: the plug-in's own words for the value ("+3.0 dB"), as the small boxes beside the
        {                                                               // points have it - the box of the point in the hand said 0.501 for it
            int idx = 0;
            if (auto* pr = processorOfLane (lane, idx); pr != nullptr && idx < pr->numParams())
                if (const auto w = pr->paramText (idx, v).trim(); w.isNotEmpty()) return w;
        }
        return autoValueTextPlain (lane, v);
    }
    static juce::String autoValueTextPlain (const AutoLane& lane, float v)
    {
        if (lane.param == autoparam::posY)                                  // 4.3.0: back-front
        {
            const int pct = (int) std::lround (std::abs (v) * 100.0f);
            return pct == 0 ? juce::String ("mid") : (v < 0 ? "back " : "front ") + juce::String (pct);
        }
        if (lane.param == autoparam::posZ || lane.param == autoparam::posSize) return juce::String ((int) std::lround (juce::jlimit (0.0f, 1.0f, v) * 100.0f)) + " %";
        if (lane.param == autoparam::pan || lane.param == autoparam::posX)
        {
            const int pct = (int) std::lround (std::abs (v) * 100.0f);
            return pct == 0 ? juce::String ("C") : (v < 0 ? "L" : "R") + juce::String (pct);
        }
        if (lane.isPlugin()) return juce::String (v, 3);
        if (v <= AutoLane::kFaderOff + 0.5f) return "-inf dB";
        return juce::String (v, 1) + " dB";
    }
    /** Where the mouse is, as a value; rounded to 0.1 dB (pan 0.01, plug-in 0.001) so a figure like -4.5 dB can be hit exactly. Alt = ten times finer movement. */
    float draggedValue (const AutoLane& lane, float y, int rowTop, bool fine, float current)
    {
        float v = valueOfY (lane, y, rowTop);
        const int steps = stepsOfLane (lane);
        if (steps >= 2) { autoPrevY = y; return AutoLane::snapToSteps (v, steps); }       // a switch or selector (a bypass): only its own positions; no fine mode, the nearest one under the mouse
        if (fine) v = current + (valueOfY (lane, y, rowTop) - valueOfY (lane, autoPrevY, rowTop)) * 0.1f;
        autoPrevY = y;
        if (twoSided (lane)) return juce::jlimit (-1.0f, 1.0f, std::round (v * 100.0f) / 100.0f);
        if (lane.isPosition()) return juce::jlimit (0.0f, 1.0f, std::round (v * 100.0f) / 100.0f);
        if (lane.isPlugin()) return juce::jlimit (0.0f, 1.0f, std::round (v * 1000.0f) / 1000.0f);
        if (v <= AutoLane::kFaderOff + 0.5f) return AutoLane::kFaderOff;
        return std::round (v * 10.0f) / 10.0f;
    }
    float valueOfY (const AutoLane& lane, float y, int rowTop) const
    {
        const float m = 5.0f, h = (float) rowH - 2 * m;
        const float f = juce::jlimit (0.0f, 1.0f, 1.0f - (y - (float) rowTop - m) / juce::jmax (1.0f, h));
        if (twoSided (lane)) return f * 2.0f - 1.0f;
        if (zeroToOne (lane)) return f;
        const float db = f * 72.0f - 60.0f;
        return db <= -59.5f ? AutoLane::kFaderOff : db;                       // the very bottom is 'off'
    }

    /** One automation row across the timeline. 3.32.0: so each lane can be followed across a wide screen - the lane is washed in its track's colour, a line runs under
        it (a stronger one under a track's last lane, where the next track starts), the lane under the mouse is lit ('lit'), the lane's name is written again at the
        right-hand edge of the screen, and the dashed line of a lane with nothing written yet is brighter. */
    static constexpr int kLaneNameMaxW = 360;      // the widest the lane's name at the right-hand edge gets
    void paintLane (juce::Graphics& g, EditDef& ed, const RowInfo& inf, int rowTop, const juce::String& name, bool lastOfTrack, bool lit)
    {
        const double rate = juce::jmax (1.0, ed.sampleRate);
        const auto s = ed.laneShown (inf.node, inf.lane);
        const auto* lane = ed.findLane (inf.node, s.param, s.mixer);
        const bool locked = lane != nullptr && lane->locked;
        const float x0 = (float) kNameW, x1 = (float) getWidth();
        const auto rowArea = juce::Rectangle<float> (x0, (float) rowTop, x1 - x0, (float) rowH);
        const auto tc = chan::of (app.project, inf.node);
        g.setColour (juce::Colours::black.withAlpha (0.18f)); g.fillRect (rowArea);
        g.setColour (tc.withAlpha (0.11f)); g.fillRect (rowArea);                                  // the track's colour, right across
        if (lit) { g.setColour (juce::Colours::white.withAlpha (0.09f)); g.fillRect (rowArea); }   // the lane under the mouse
        if (lastOfTrack)                                                                             // under the track's last lane: its colour, then a dark edge before the next track
        {
            g.setColour (tc.withAlpha (0.80f)); g.fillRect (x0, (float) (rowTop + rowH - 2), x1 - x0, 1.0f);
            g.setColour (juce::Colours::black.withAlpha (0.55f)); g.fillRect (x0, (float) (rowTop + rowH - 1), x1 - x0, 1.0f);
        }
        else { g.setColour (tc.withAlpha (0.40f)); g.fillRect (x0, (float) (rowTop + rowH - 1), x1 - x0, 1.0f); }     // between one track's own lanes
        if (const auto view = viewport.getViewArea(); rowH >= 22 && g.getClipBounds().getRight() >= view.getRight() - 8 - kLaneNameMaxW)   // the lane's name again, at the right-hand edge
        {                                                                                            // of what is on the screen (not worked out for a strip drawn further left: the playhead's)
            const juce::String label = name + "  " + juce::String::charToString (0x00b7) + "  " + paramLabel (ed, inf.node, inf.lane);
            const juce::Font f (juce::FontOptions (11.5f));
            const int w = juce::jmin (kLaneNameMaxW, juce::GlyphArrangement::getStringWidthInt (f, label) + 12);     // (a long plug-in name is cut short, with "...")
            const auto box = juce::Rectangle<int> (view.getRight() - 8 - w, rowTop + rowH - 18, w, 15);
            if (box.getX() > view.getX() + kNameW + 40)                                                // (not when the window is so narrow it would sit on the names)
            {
                g.setColour (juce::Colours::black.withAlpha (0.45f)); g.fillRoundedRectangle (box.toFloat(), 3.0f);
                g.setColour (lit ? juce::Colours::white : tc.interpolatedWith (juce::Colours::white, 0.5f).withAlpha (0.9f));
                g.setFont (f); g.drawText (label, box.reduced (6, 0), juce::Justification::centredRight, true);
            }
        }
        const AutoLane dummy = [&] { AutoLane d; d.param = s.param; return d; }();
        const AutoLane& L = lane != nullptr ? *lane : dummy;
        const juce::Colour line = locked ? juce::Colour (0xff9aa0a6) : juce::Colour (0xffffc83d);
        auto px = [&] (juce::int64 time) { return (float) xOf ((double) time / rate); };
        if (L.pts.empty())
        {
            // 3.48.0: the dashed line of a lane with no points lies where its control stands in the mixer (it lay at 0 dB / centre whatever the mixer
            // said): the lane's first point goes there (automationMouseDown), so it is drawn where it will land.
            AutoLane probe; probe.trackId = inf.node; probe.param = s.param; probe.mixerId = s.mixer;
            float now = L.defaultValue();
            if (controlNow (probe, now)) now = AutoLane::snapToSteps (probe.clampValue (now), stepsOfLane (probe));
            const float restY = yOfValue (L, now, rowTop);
            const float dash[] = { 4.0f, 4.0f };
            g.setColour (line.withAlpha (0.62f)); g.drawDashedLine (juce::Line<float> (x0, restY, x1, restY), dash, 2, 1.0f);
            return;
        }
        const int steps = stepsOfLane (L);                                  // a switch or selector: drawn as the steps it really has (the value holds until the next point)
        auto shown = [&] (float v) { return steps >= 2 ? AutoLane::snapToSteps (v, steps) : v; };
        if (steps >= 2 && steps <= 16)                                      // a faint guide at every position it can take
        {
            g.setColour (line.withAlpha (0.16f));
            for (int k = 0; k < steps; ++k) g.fillRect (x0, std::round (yOfValue (L, (float) k / (float) (steps - 1), rowTop)), x1 - x0, 1.0f);
        }
        juce::Path p;
        p.startNewSubPath (x0, yOfValue (L, shown (L.pts.front().value), rowTop));
        for (size_t k = 0; k < L.pts.size(); ++k)
        {
            const auto& pt = L.pts[k];
            if (steps >= 2 && k > 0) p.lineTo (px (pt.time), yOfValue (L, shown (L.pts[k - 1].value), rowTop));      // along at the old value, then straight up or down at the point
            p.lineTo (px (pt.time), yOfValue (L, shown (pt.value), rowTop));
        }
        p.lineTo (x1, yOfValue (L, shown (L.pts.back().value), rowTop));
        g.setColour (line); g.strokePath (p, juce::PathStrokeType (1.6f));
        for (size_t k = 0; k < L.pts.size(); ++k)
        {
            const auto& pt = L.pts[k];
            const juce::Point<float> c (px (pt.time), yOfValue (L, shown (pt.value), rowTop));
            const auto r = juce::Rectangle<float> (10, 10).withCentre (c);
            if (pt.floating) { g.setColour (juce::Colour (0xffff7a2f)); g.drawEllipse (r, 2.0f); }       // its audio went: check it
            else { g.setColour (line); g.fillEllipse (r); g.setColour (juce::Colours::black.withAlpha (0.6f)); g.drawEllipse (r, 1.0f); }
        }
        paintPointValues (g, L, rowTop, steps, line, locked, rate);
    }
    /** 3.60.0 (asked for on 23 November 2026): every point's value, all the time, in a small box beside it - above and to the right (under the line
        near the top of the lane, on the left at the right-hand end). A box that would lie over another box, or over another point, is left out -
        only those: the rest stay - so zooming out takes the boxes away where the points crowd together, and zooming in brings them back. The
        point being dragged has its own bigger box instead. Not on rows too short to hold one. */
    void paintPointValues (juce::Graphics& g, const AutoLane& L, int rowTop, int steps, juce::Colour line, bool locked, double rate)
    {
        if (rowH < 26 || L.pts.empty()) return;
        const auto clip = g.getClipBounds();
        const juce::Font lf (juce::FontOptions (10.5f));
        constexpr float kH = 13.0f, kMaxW = 110.0f, kReach = 2.0f * kMaxW + 30.0f;     // (a box decides with the points this near: the same however the window is drawn)
        struct Box { juce::Rectangle<float> box, dot; juce::String text; bool has = true, show = true; };
        std::vector<Box> boxes;
        const bool dragHere = autoDragIndex >= 0 && L.id == autoDragLane;
        const float right = (float) getWidth();
        for (size_t k = 0; k < L.pts.size(); ++k)
        {
            const auto& pt = L.pts[k];
            const float cx = (float) xOf ((double) pt.time / rate);
            if (cx < (float) clip.getX() - kReach) continue;
            if (cx > (float) clip.getRight() + kReach) break;
            const float cy = yOfValue (L, steps >= 2 ? AutoLane::snapToSteps (pt.value, steps) : pt.value, rowTop);
            Box b;
            b.dot = juce::Rectangle<float> (10.0f, 10.0f).withCentre ({ cx, cy });
            b.has = ! (dragHere && ((int) k == autoDragIndex || (autoStretch && (int) k == autoDragIndex + 1)));
            if (b.has)
            {
                b.text = shortValueText (L, pt.value, steps, false);
                const float w = juce::jmin (kMaxW, (float) juce::GlyphArrangement::getStringWidthInt (lf, b.text) + 8.0f);
                float bx = cx + 6.0f, by = cy - 5.0f - kH;
                if (by < (float) rowTop + 1.0f) by = cy + 5.0f;
                by = juce::jmin (by, (float) (rowTop + rowH) - 2.0f - kH);
                if (bx + w > right - 2.0f) bx = cx - 6.0f - w;
                b.box = { bx, by, w, kH };
            }
            b.show = b.has;
            boxes.push_back (std::move (b));
        }
        for (size_t i = 0; i < boxes.size(); ++i)
            for (size_t j = i + 1; j < boxes.size() && boxes[j].dot.getX() < boxes[i].dot.getRight() + kReach; ++j)
            {
                auto& a = boxes[i]; auto& b = boxes[j];
                if (a.has && b.has && a.box.intersects (b.box)) a.show = b.show = false;
                if (a.has && a.box.intersects (b.dot)) a.show = false;
                if (b.has && b.box.intersects (a.dot)) b.show = false;
            }
        g.setFont (lf);
        for (auto& b : boxes)
        {
            if (! b.show || ! b.box.toNearestInt().intersects (clip)) continue;
            g.setColour (juce::Colour (0xd8101418)); g.fillRoundedRectangle (b.box, 3.0f);
            g.setColour (line.withAlpha (0.55f)); g.drawRoundedRectangle (b.box, 3.0f, 1.0f);
            g.setColour (locked ? juce::Colour (0xffc8ccd2) : juce::Colour (0xffffe7a0));
            g.drawText (b.text, b.box.toNearestInt().reduced (3, 0), juce::Justification::centred, true);
        }
    }

    /** Returns true when the click was for the automation (the lanes, their parameter label and padlock). */
    bool automationMouseDown (const juce::MouseEvent& e, EditDef& ed)
    {
        const int top = bandH();
        if (e.y < top) return false;
        const int row = (e.y - top) / juce::jmax (1, rowH);
        if (! juce::isPositiveAndBelow (row, (int) rowTracks().size())) return false;
        const TrackDef t = rowTracks()[(size_t) row];                                    // (copies: rowTracks() is rebuilt on every call)
        const RowInfo inf = rowInfo[(size_t) row];
        const int rowTop = top + row * rowH;
        const int sx = viewport.getViewPositionX();
        const auto s = ed.laneShown (inf.node, inf.lane);
        if (e.x < sx + kNameW)
        {
            if (lockRect (sx, rowTop).expanded (3).contains (e.getPosition()))
            {
                auto& l = ed.addLane (inf.node, s.param, s.mixer);
                l.locked = ! l.locked; app.project.changed(); repaint(); return true;
            }
            if (snapRect (sx, rowTop).expanded (1).contains (e.getPosition()))           // 3.60.0: the magnet - snap on / off for this lane
            {
                auto& l = ed.addLane (inf.node, s.param, s.mixer);
                l.snap = ! l.snap; app.project.changed(); repaint();
                const juce::String what = "\"" + describeParam (s.param, inf.node, s.mixer) + "\" of " + nodeName (inf.node);
                app.setNotice (l.snap ? "Snap on for " + what + ": a click puts the point on the line, at the level already there; hold and drag (or click it again) to move it up or down - it catches the levels of the lane's other points. Alt + drag: fine, nothing caught."
                                      : "Snap off for " + what + ": a point goes where you click.");
                return true;
            }
            if (paramRect (sx, rowTop).contains (e.getPosition())) { showLaneMenu (ed, t, inf); return true; }
            if (inf.kind != NodeKind::Vca || inf.lane > 0)                               // + : one more lane row under this one's rows; - : takes this row away (on the node's own row, the last extra row)
            {
                const bool pan = inf.kind == NodeKind::IntBus || (inf.kind == NodeKind::Track && t.channelCount() == 1);
                const bool gain = inf.kind == NodeKind::Track || inf.kind == NodeKind::IntBus;
                if (inf.lane == 0 && plusRect (sx, rowTop).expanded (2).contains (e.getPosition()))
                {
                    if (! ed.addLaneRow (inf.node, pan, gain)) app.setNotice ("That is as many lane rows as one track or bus can have (" + juce::String (EditDef::kMaxLaneRows) + ").");
                    app.project.changed(); updateSize(); repaint(); return true;
                }
                if (minusRect (sx, rowTop).expanded (2).contains (e.getPosition()))
                {
                    const int rowToTake = inf.lane > 0 ? inf.lane : ed.laneRowCount (inf.node) - 1;
                    if (rowToTake >= 1)
                    {
                        const auto gone = ed.laneShown (inf.node, rowToTake);
                        const auto* l = ed.findLane (inf.node, gone.param, gone.mixer);
                        const bool stillPlays = l != nullptr && ! l->pts.empty();
                        ed.removeLaneRow (inf.node, rowToTake);
                        if (stillPlays) app.setNotice ("The row is gone but its automation is not: \"" + describeParam (gone.param, inf.node, gone.mixer) + "\" still plays. Show it in a row again (the label on the left of a row) to see or change it.");
                        app.project.changed(); updateSize(); repaint();
                    }
                    return true;
                }
            }
            return false;
        }
        auto* lane = ed.findLane (inf.node, s.param, s.mixer);
        const double rate = juce::jmax (1.0, ed.sampleRate);
        if (lane != nullptr)
        {
            for (int k = 0; k < (int) lane->pts.size(); ++k)
            {
                const auto& pt = lane->pts[(size_t) k];
                const float dx = (float) xOf ((double) pt.time / rate) - (float) e.x, dy = yOfValue (*lane, AutoLane::snapToSteps (pt.value, stepsOfLane (*lane)), rowTop) - (float) e.y;     // (a switch's point sits on its nearest position)
                if (dx * dx + dy * dy > 8.0f * 8.0f) continue;
                if (lane->locked) return true;                                          // locked: nothing can be changed
                if (e.mods.isPopupMenu() || e.mods.isShiftDown() || e.mods.isCtrlDown())
                {
                    lane->pts.erase (lane->pts.begin() + k); app.project.changed(); repaint(); return true;
                }
                if (e.getNumberOfClicks() > 1) { askPointValue (ed, *lane, pt.id); return true; }     // 3.48.0: double-click: its value typed, or chosen
                autoDragLane = lane->id; autoDragIndex = k; autoDragRow = row; autoPrevY = (float) e.y; autoDragHold = false;
                autoSnapDrag = lane->snap; autoCaught = false;                                           // 3.60.0: with snap, it moves from where it is
                autoStartValue = AutoLane::snapToSteps (pt.value, stepsOfLane (*lane)); autoVirtY = yOfValue (*lane, autoStartValue, rowTop);
                repaint(); return true;
            }
            if (lane->locked) return true;
            // 4.6.0 (asked for on 29 December 2026): Ctrl + drag on the line between two points - that stretch goes up or down as one. Not a
            // switch or selector (its points have positions, not levels), and not where the line runs before the first or after the last point.
            if ((e.mods.isCtrlDown() || e.mods.isCommandDown()) && ! e.mods.isPopupMenu())
            {
                if (e.getNumberOfClicks() == 1 && stepsOfLane (*lane) < 2)
                {
                    const auto at = (juce::int64) std::llround (juce::jmax (0.0, (double) (e.x - kNameW) / pixelsPerSecond) * rate);
                    for (int k = 0; k + 1 < (int) lane->pts.size(); ++k)
                        if (at >= lane->pts[(size_t) k].time && at <= lane->pts[(size_t) k + 1].time)
                        {
                            autoDragLane = lane->id; autoDragIndex = k; autoDragRow = row; autoDragHold = false; autoSnapDrag = false; autoCaught = false;
                            autoStretch = true; autoStretchY0 = (float) e.y;
                            autoStretchV0 = lane->pts[(size_t) k].value; autoStretchV1 = lane->pts[(size_t) k + 1].value;
                            repaint();
                            break;
                        }
                }
                return true;                                                         // (Ctrl never makes a point: off the line it does nothing here)
            }
        }
        if (e.mods.isPopupMenu()) return true;
        if (e.getNumberOfClicks() > 1) return true;                                  // (the second click of a double-click that was not on a point: no second point)
        auto& l = ed.addLane (inf.node, s.param, s.mixer);
        if (s.param == autoparam::pan && t.channelCount() != 1) return true;         // pan is for mono tracks
        const auto time = (juce::int64) std::llround (juce::jmax (0.0, (double) (e.x - kNameW) / pixelsPerSecond) * rate);
        autoPrevY = (float) e.y;
        float value = draggedValue (l, (float) e.y, rowTop, false, 0.0f);
        autoDragHold = false;
        autoSnapDrag = l.snap; autoCaught = false;
        if (l.snap && ! l.pts.empty())
        {
            // 3.60.0: snap on - the point goes on the line, at the value already there at that moment (between two points: on the slope between
            // them), however high or low the click was. Nothing the lane plays changes until the point is moved.
            value = l.valueAt (time, l.defaultValue(), stepsOfLane (l));
            autoStartValue = value; autoVirtY = yOfValue (l, value, rowTop);
            autoDragIndex = ed.addPoint (l, time, value);
            autoDragLane = l.id; autoDragRow = row;
            app.project.markDirty(); repaint();
            return true;
        }
        // 3.48.0 (asked for on 10 November 2026): the FIRST point of a lane goes where its control stands in the mixer - a bus at -6 dB gets its
        // first point at -6 dB, a pan at L100 at L100 - however high or low the click was: until now it went under the mouse, so the control jumped
        // to wherever that happened to be, and the level it had had to be looked up in the mixer and typed in. Its height stays put for as long as
        // this click is held (a hand that moves a little must not nudge it); dragged sideways it still moves in time. Afterwards it is a point like
        // any other: drag it, or double-click it and type.
        if (l.pts.empty())
            if (float now = 0.0f; controlNow (l, now))
            {
                value = AutoLane::snapToSteps (l.clampValue (now), stepsOfLane (l));
                autoDragHold = ! l.snap;                        // (3.60.0: with snap the drag moves it from there, as any snapped point; without, it holds as before)
                app.setNotice ("First point of this lane: put where the control stands now (" + autoValueText (l, value) + "). Drag it, or double-click it and type, to change it.");
            }
        autoStartValue = value; autoVirtY = yOfValue (l, value, rowTop);
        autoDragIndex = ed.addPoint (l, time, value);
        autoDragLane = l.id; autoDragRow = row;
        app.project.markDirty(); repaint();
        return true;
    }

    /** 3.48.0 (asked for on 10 November 2026): a point double-clicked - its value typed, in the lane's own terms: dB for a fader, a gain or a send
        ("-4.5", "off"), L / C / R for a pan ("L30", "C", "R100"), and a plug-in's control in the plug-in's own words ("-3.0 dB", "350 Hz" - the
        plug-in reads them). A switch or a selector (a bypass: On / Off) takes no number: its positions are offered in a menu, by the plug-in's
        names for them. The point is found again by its id when the answer comes (the box and the menu do not block). */
    void askPointValue (EditDef& ed, const AutoLane& lane, const juce::Uuid& pointId)
    {
        const auto* pt = [&] () -> const AutoPoint* { for (auto& q : lane.pts) if (q.id == pointId) return &q; return nullptr; }();
        if (pt == nullptr) return;
        const auto laneId = lane.id; const auto eid = editId;
        juce::Component::SafePointer<EditTimeline> me (this);
        auto setValue = [me, laneId, pointId, eid] (float v)
        {
            if (me == nullptr || me->editId != eid) return;
            auto* e2 = me->edit(); auto* l2 = e2 != nullptr ? e2->findLane (laneId) : nullptr;
            if (l2 == nullptr || l2->locked) return;
            for (auto& q : l2->pts) if (q.id == pointId) { q.value = l2->clampValue (v); me->app.project.changed(); me->repaint(); return; }
        };
        const juce::String what = nodeName (lane.trackId) + "  -  " + describeParam (lane.param, lane.trackId, lane.mixerId);
        if (const int steps = stepsOfLane (lane); steps >= 2)                        // a switch or a selector: its positions, nothing between
        {
            int idx = 0; auto* pr = processorOfLane (lane, idx);
            const int cur = (int) std::lround (AutoLane::snapToSteps (pt->value, steps) * (float) (steps - 1));
            juce::PopupMenu m;
            m.addSectionHeader (what);
            for (int k = 0; k < steps; ++k)
            {
                const float v = (float) k / (float) (steps - 1);
                const juce::String word = pr != nullptr ? pr->paramText (idx, v) : juce::String();
                m.addItem (1 + k, word.isNotEmpty() ? word : juce::String (k + 1) + " of " + juce::String (steps), true, k == cur);
            }
            m.showMenuAsync (juce::PopupMenu::Options(), [setValue, steps] (int r) { if (r >= 1 && r <= steps) setValue ((float) (r - 1) / (float) (steps - 1)); });
            return;
        }
        const bool pan = lane.param == autoparam::pan || lane.isPosition(), plug = lane.isPlugin();
        int idx = 0; auto* pr = plug ? processorOfLane (lane, idx) : nullptr;
        const juce::String shown = plug ? (pr != nullptr && pr->paramText (idx, pt->value).isNotEmpty() ? pr->paramText (idx, pt->value) : juce::String (pt->value, 3))
                                 : pan  ? autoValueTextPlain (lane, pt->value)
                                        : (pt->value <= AutoLane::kFaderOff + 0.5f ? juce::String ("off") : juce::String (pt->value, 1));
        const juce::String how = plug ? "As the plug-in shows it (or a number from 0 to 1)"
                               : pan  ? "Pan: L30, C, R100"
                                      : "Level in dB. For silence: off";
        auto* aw = new juce::AlertWindow ("Automation point", what + "\n\n" + how, juce::MessageBoxIconType::NoIcon, place::anchor());
        aw->addTextEditor ("v", shown, pan ? "Pan" : plug ? "Value" : "dB");
        aw->addButton ("Set", 1, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        aw->enterModalState (true, juce::ModalCallbackFunction::create ([me, aw, setValue, laneId, pan, plug, eid] (int res)
        {
            if (res != 1 || me == nullptr || me->editId != eid) return;
            const auto text = aw->getTextEditorContents ("v").trim();
            float v = 0.0f;
            if (plug)
            {
                auto* e2 = me->edit(); auto* l2 = e2 != nullptr ? e2->findLane (laneId) : nullptr;
                int i2 = 0; auto* p2 = l2 != nullptr ? me->processorOfLane (*l2, i2) : nullptr;
                v = p2 != nullptr ? me->app.plugins.valueOfText (p2, i2, text) : -1.0f;
                if (v < 0.0f || text.isEmpty()) { me->app.setNotice ("That value could not be read: the point is as it was."); return; }
            }
            else if (! (pan ? parsePanText (text, v) : parseDbText (text, v))) { me->app.setNotice (pan ? "That is not a pan position. Type it like L30, C or R100." : "That is not a level. Type it like -4.5, or off."); return; }
            setValue (v);
        }), true);
    }
    /** "-4.5", "+3", "-4,5 dB", "off" / "-inf" (silence): a level for a fader, gain or send lane - what the lane can hold (-60 dB and below is 'off', as it is under the mouse; +12 at most). */
    static bool parseDbText (juce::String t, float& v)
    {
        t = t.trim().toLowerCase().replaceCharacter (',', '.').upToFirstOccurrenceOf ("db", false, false).trim();
        if (t == "off" || t == "-inf" || t == "inf" || t == "-oo" || t == "mute") { v = AutoLane::kFaderOff; return true; }
        if (! t.containsAnyOf ("0123456789") || t.containsAnyOf ("abcdefghijklmnopqrstuvwxyz")) return false;
        const float db = std::round (t.getFloatValue() * 10.0f) / 10.0f;
        v = db <= -59.5f ? AutoLane::kFaderOff : juce::jmin (AutoLane::kFaderMax, db);
        return true;
    }
    /** "L30", "l 30", "C", "R100", or a plain number from -100 (left) to 100 (right): a pan position, -1 .. +1. */
    static bool parsePanText (juce::String t, float& v)
    {
        t = t.trim().toUpperCase().replaceCharacter (',', '.').removeCharacters (" %");
        if (t == "C" || t == "CENTRE" || t == "CENTER") { v = 0.0f; return true; }
        float sign = 0.0f;
        if (t.startsWithChar ('L')) { sign = -1.0f; t = t.substring (1); }
        else if (t.startsWithChar ('R')) { sign = 1.0f; t = t.substring (1); }
        if (t.isEmpty() || ! t.containsOnly ("0123456789.-+")) return false;
        const float n = t.getFloatValue();
        if (sign != 0.0f && n < 0.0f) return false;
        v = juce::jlimit (-1.0f, 1.0f, (sign != 0.0f ? sign * n : n) / 100.0f);
        v = std::round (v * 100.0f) / 100.0f;
        return true;
    }

    void automationDrag (const juce::MouseEvent& e, EditDef& ed)
    {
        auto* lane = ed.findLane (autoDragLane);
        if (lane == nullptr || lane->locked) return;
        const double rate = juce::jmax (1.0, ed.sampleRate);
        const int rowTop = bandH() + autoDragRow * rowH;
        if (autoStretch)                                                                // 4.6.0: both points of the stretch, by what the mouse has moved up or down
        {
            if (! juce::isPositiveAndBelow (autoDragIndex + 1, (int) lane->pts.size())) return;
            // (as far as the mouse is from where it went down, on the lane's own scale; Alt: a tenth of the way, as for one point)
            float d = valueOfY (*lane, (float) e.y, rowTop) - valueOfY (*lane, autoStretchY0, rowTop);
            if (e.mods.isAltDown()) d *= 0.1f;
            const float step = lane->isPlugin() ? 0.001f : (lane->param == autoparam::pan || lane->isPosition()) ? 0.01f : 0.1f;
            d = std::round (d / step) * step;
            const bool fader = ! lane->isPlugin() && lane->param != autoparam::pan && ! lane->isPosition();
            auto moved = [&] (float v0) { return fader && v0 <= AutoLane::kFaderOff + 0.5f ? v0 : lane->clampValue (v0 + d); };      // (a point that is "off" stays off)
            const auto t0 = lane->pts[(size_t) autoDragIndex].time, t1 = lane->pts[(size_t) autoDragIndex + 1].time;
            ed.movePoint (*lane, autoDragIndex, t0, moved (autoStretchV0));
            ed.movePoint (*lane, autoDragIndex + 1, t1, moved (autoStretchV1));
            app.project.markDirty(); repaint();
            return;
        }
        const auto time = (juce::int64) std::llround (juce::jmax (0.0, (double) (e.x - kNameW) / pixelsPerSecond) * rate);
        const float cur = juce::isPositiveAndBelow (autoDragIndex, (int) lane->pts.size()) ? lane->pts[(size_t) autoDragIndex].value : 0.0f;
        const float v = autoDragHold ? cur                                                                     // (a lane's first point, snap off: see automationMouseDown)
                      : autoSnapDrag ? snapDraggedValue (*lane, e, rowTop)                                     // 3.60.0: snap on
                                     : draggedValue (*lane, (float) e.y, rowTop, e.mods.isAltDown(), cur);
        autoDragIndex = ed.movePoint (*lane, autoDragIndex, time, v);
        app.project.markDirty(); repaint();
    }

    /** 4.2.28: the send a row's lane is to show - made in the mixer the lane drives, at Off, if the strip has none to that bus yet (only where the
        mixer would let it be turned up: never to itself, never one that would loop). Nothing is heard until points are drawn on it, and a send at
        Off with points on it is saved (Project::mixerToVar) and played (automationPlanFor). */
    void ensureSendLane (const juce::Uuid& node, const EditDef::LaneShown& sel)
    {
        if (! autoparam::isSend (sel.param)) return;
        auto* mx = mixerFor (sel.mixer);
        if (mx == nullptr) return;
        auto* l = app.project.sendsOf (*mx, node);
        const auto dest = autoparam::sendDest (sel.param);
        if (l == nullptr || l->find (dest) != nullptr || ! app.project.sendAllowed (*mx, node, dest)) return;
        l->get (dest);
        app.project.markDirty();
        app.project.structure.sendChangeMessage();                       // (the mixer window's dials: the strip has one more send)
    }
public:
    /** For tools/fit-check (4.2.28): what the lane menu of 'node's first row would offer as its bus sends, as "name (state)" lines, and what picking
        the first of them that is at Off does (ensureSendLane). */
    juce::StringArray sendLaneChoices (const juce::Uuid& node)
    {
        juce::StringArray out;
        auto* ed = edit(); if (ed == nullptr) return out;
        const auto s = ed->laneShown (node, 0);
        auto* mx = mixerFor (s.mixer); if (mx == nullptr) return out;
        auto* sendList = app.project.sendsOf (*mx, node); if (sendList == nullptr) return out;
        std::vector<juce::Uuid> dests = app.project.sendDialBuses (*mx, node);
        for (auto& sd : sendList->pool) if (std::find (dests.begin(), dests.end(), sd->dest) == dests.end()) dests.push_back (sd->dest);
        for (auto& d : dests)
        {
            const auto* sd = sendList->find (d);
            const auto* l = ed->findLane (node, autoparam::send (d), s.mixer);
            const bool drawn = l != nullptr && ! l->pts.empty(), on = sd != nullptr && sd->active();
            const bool loops = ! drawn && ! on && ! app.project.sendAllowed (*mx, node, d);
            out.add (nodeName (d) + (drawn ? " (automated)" : on ? "" : loops ? " (would loop)" : " (off)"));
        }
        return out;
    }
    void pickSendLane (const juce::Uuid& node, const juce::Uuid& dest)
    {
        auto* ed = edit(); if (ed == nullptr) return;
        auto sel = ed->laneShown (node, 0); sel.param = autoparam::send (dest);
        ensureSendLane (node, sel);
        ed->setLaneShown (node, 0, sel);
        app.project.changed();
    }
private:
    void showLaneMenu (EditDef& ed, const TrackDef& t, const RowInfo& inf)
    {
        const auto node = inf.node; const int laneIdx = inf.lane;
        const auto s = ed.laneShown (node, laneIdx);
        juce::PopupMenu m, mixers;
        m.addSectionHeader ("Automate (this row shows)");
        const auto kind = inf.kind;
        const bool isVca = kind == NodeKind::Vca, isExt = kind == NodeKind::ExtBus;
        auto marked = [&] (const juce::String& text, const juce::String& param)           // a lane that already has points says so: the row can show it again whatever else was shown
        {
            const auto* l = ed.findLane (node, param, s.mixer);
            return l != nullptr && ! l->pts.empty() ? text + "   (automated)" : text;
        };
        if (! isVca && ! isExt) m.addItem (3, marked ("Gain (into the mixer, before the inserts and fader)", autoparam::gain), true, s.param == autoparam::gain);
        m.addItem (1, marked (isVca ? "Fader (adds to the faders of everything it controls)" : "Fader (through the mixer, after the inserts)", autoparam::fader), true, s.param == autoparam::fader);
        if (! isVca && ! isExt) m.addItem (2, marked (kind == NodeKind::IntBus ? juce::String ("Pan") : "Pan" + juce::String (t.channelCount() == 1 ? "" : " (mono tracks only)"), autoparam::pan), t.channelCount() == 1, s.param == autoparam::pan);
        // 4.3.0 (the immersive mix; asked for on 29 December 2026: "3D panners, all automatable like their stereo/mono counterparts"): where the
        // 3D panner of the strip's OUTPUT puts it in the surround bus it goes to - offered while the mixer this row drives holds an immersive
        // mix (or a lane of the kind has points already)
        if (! isVca && ! isExt)
        {
            auto* mx = mixerFor (s.mixer);
            const bool wide = kind == NodeKind::Track ? t.channelCount() > 2 : (mx != nullptr && surround::isSurround (app.project.busFormat (*mx, node)));
            bool any = false;
            for (auto* p : { &autoparam::posX, &autoparam::posY, &autoparam::posZ, &autoparam::posSize }) if (const auto* l = ed.findLane (node, *p, s.mixer); l != nullptr && ! l->pts.empty()) any = true;
            if (! wide && ((mx != nullptr && mx->immersive) || any))
            {
                juce::PopupMenu pos;
                pos.addItem (6, marked ("Left - right", autoparam::posX), true, s.param == autoparam::posX);
                pos.addItem (7, marked ("Back - front", autoparam::posY), true, s.param == autoparam::posY);
                pos.addItem (8, marked ("Height", autoparam::posZ), true, s.param == autoparam::posZ);
                pos.addItem (9, marked ("Size", autoparam::posSize), true, s.param == autoparam::posSize);
                m.addSubMenu (any ? "3D position (the output's panner)   (automated)" : "3D position (the output's panner)", pos);
            }
        }
        // the bus / track sends of the strip (in the mixer chosen below), and the automatable parameters of its plug-ins.
        // 4.2.28 (asked for on 20 December 2026: "even if a bus send is technically 'off' I still need it to show up in the list ... Can we make it so
        // that all busses are able to be automated to, even if they are technically 'off'?"): every bus the strip has a send dial for in the mixer
        // (Project::sendDialBuses - the same ones, in the same order), at Off or not, and then any other send it has (to a track). It used to list only
        // the sends the strip already had - and a bus never sent to has none, and one turned down to Off was not saved, so was gone after reopening.
        // Picking one that is not there yet makes it, at Off (ensureSendLane): nothing is heard until points are drawn on it.
        std::vector<juce::String> keys;
        juce::PopupMenu sends, plugins;
        if (auto* mx = mixerFor (s.mixer); mx != nullptr && ! isVca)
        {
            SendList* sendList = kind == NodeKind::IntBus ? &mx->busFor (node)->sends : kind == NodeKind::Track ? &mx->stripFor (node)->sends : nullptr;       // (an Ext Bus has no sends)
            InsertSlot* slotArr = slotsOf (mx, node);
            if (sendList != nullptr)
            {
                std::vector<juce::Uuid> dests = app.project.sendDialBuses (*mx, node);
                for (auto& sd : sendList->pool) if (std::find (dests.begin(), dests.end(), sd->dest) == dests.end()) dests.push_back (sd->dest);
                for (auto& d : dests)
                {
                    keys.push_back (autoparam::send (d));
                    const auto* sd = sendList->find (d);
                    const auto* l = ed.findLane (node, keys.back(), s.mixer);
                    const bool drawn = l != nullptr && ! l->pts.empty(), on = sd != nullptr && sd->active();
                    const bool loops = ! drawn && ! on && ! app.project.sendAllowed (*mx, node, d);       // (turned up, it would feed back into this strip)
                    sends.addItem (1000 + (int) keys.size() - 1, nodeName (d) + (drawn ? "   (automated)" : on ? "" : loops ? "   (would loop)" : "   (off)"), ! loops, s.param == keys.back());
                }
            }
            for (int sl = 0; slotArr != nullptr && sl < kChanSlots; ++sl)          // (3.40.0: and the post-fader slot)
            {
                auto* pr = slotArr[sl].getProcessorUnsafe();
                if (pr == nullptr) continue;
                juce::PopupMenu one, page; int inPage = 0, pageStart = 0;
                auto flush = [&]
                {
                    if (inPage > 0) one.addSubMenu (inPage == 1 ? juce::String (pageStart + 1) : juce::String (pageStart + 1) + " - " + juce::String (pageStart + inPage), page);
                    page = juce::PopupMenu(); inPage = 0;
                };
                int total = 0;
                for (int i = 0; i < pr->numParams() && keys.size() < 5000; ++i)
                {
                    if (! pr->paramAutomatable (i)) continue;
                    if (inPage == 0) pageStart = total;
                    keys.push_back (autoparam::plugin (sl, i)); ++total;
                    page.addItem (1000 + (int) keys.size() - 1, marked (pr->paramName (i), keys.back()), true, s.param == keys.back());
                    if (++inPage == 25) flush();
                }
                flush();
                if (total > 0) plugins.addSubMenu ((sl == kPostSlot ? juce::String ("Post-fader: ") : "Insert " + juce::String (sl + 1) + ": ") + pr->getName(), one);
            }
        }
        if (! isExt) m.addSubMenu ("Bus sends", sends, sends.getNumItems() > 0);
        m.addSubMenu ("Plug-in parameters", plugins, plugins.getNumItems() > 0);
        m.addSeparator();
        {
            auto* own = app.project.mixerOfEdit (ed.id);
            mixers.addItem (99, (own != nullptr ? own->name : juce::String ("Processing mixer")) + "  (this edit's mixer, default)", true, s.mixer.isNull());
            for (int i = 0; i < app.project.cueEnd(); ++i)           // the processing mixer and the cue mixers (the other Edits' mixers are not offered)
            {
                const auto& mx = *app.project.mixers[(size_t) i];
                mixers.addItem (100 + i, mx.name + (i == 0 ? "  (processing mixer)" : "  (cue mixer)"), true, s.mixer == mx.id);
            }
        }
        m.addSubMenu ("Drives mixer", mixers);
        m.addSeparator();
        auto* lane = ed.findLane (node, s.param, s.mixer);
        m.addItem (5, "Clear this lane's points", lane != nullptr && ! lane->pts.empty() && ! lane->locked);
        const auto editId = ed.id;
        juce::Component::SafePointer<EditTimeline> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options(), [this, safe, node, laneIdx, editId, keys] (int r)
        {
            if (safe == nullptr || r == 0) return;                       // (the window may have been closed while the menu was up)
            auto* e2 = app.project.findEdit (editId);
            if (e2 == nullptr) return;
            auto sel = e2->laneShown (node, laneIdx);
            if (r == 1) sel.param = autoparam::fader;
            else if (r == 2) sel.param = autoparam::pan;
            else if (r == 3) sel.param = autoparam::gain;
            else if (r >= 6 && r <= 9) sel.param = r == 6 ? autoparam::posX : r == 7 ? autoparam::posY : r == 8 ? autoparam::posZ : autoparam::posSize;      // 4.3.0
            else if (r >= 1000) { const auto i = (size_t) (r - 1000); if (i < keys.size()) sel.param = keys[i]; }
            else if (r == 99) sel.mixer = juce::Uuid::null();
            else if (r >= 100) { const auto i = (size_t) (r - 100); if (i < app.project.mixers.size()) sel.mixer = app.project.mixers[i]->id; }
            else if (r == 5) { if (auto* l = e2->findLane (node, sel.param, sel.mixer)) { l->pts.clear(); app.project.changed(); } repaint(); return; }
            ensureSendLane (node, sel);                                  // (4.2.28: a send at Off that is not there yet - made, at Off, so the lane shows and drives it)
            e2->setLaneShown (node, laneIdx, sel);                       // (only what the row shows changes: the lanes behind keep their points and keep playing)
            app.project.changed();
            repaint();
        });
    }

public:
    int xOf (double seconds) const { return kNameW + (int) (seconds * pixelsPerSecond); }       // (3.42.0: public - the versions strip above shares the timeline's scale)
private:
    markerui::Controller markers { *this, kNameW,
        [this] () -> std::vector<Marker>* { auto* d = edit(); return d != nullptr ? &d->markers : nullptr; },
        [this] (int x) { return juce::jmax (0.0, (double) (x - kNameW) / pixelsPerSecond); },
        [this] (double s) { return xOf (s); },
        [this] { app.project.markDirty(); } };

    // ---- 4.2.11: the bars lane (BarStrip.h). An edit's bar marks lie on its timeline (EditDef::barMarks) and stay over their music (rippleAfter).
    std::vector<barui::Shown> barsShown() const
    {
        std::vector<barui::Shown> out;
        if (auto* e = edit()) for (auto& m : e->barMarks) out.push_back ({ m.id, m.seconds, m.bar, m.repeat });
        return out;
    }
    /** How many digits this edit's bar numbers are written with: those of the highest bar it knows of - its bar marks, the bars its pieces'
        takes are said to cover, and the bars in the piece of the take windows they came from. With hundreds of bars, bar 1 is "001". */
    int barDigits() const
    {
        int top = 0;
        if (auto* e = edit())
        {
            for (auto& m : e->barMarks) top = juce::jmax (top, m.bar);
            juce::Uuid seen = juce::Uuid::null();
            for (auto& r : e->regions)
            {
                top = juce::jmax (top, r.barIn, r.barOut);
                if (! r.windowId.isNull() && r.windowId != seen) { seen = r.windowId; if (auto* w = app.project.findTakeWindow (r.windowId)) top = juce::jmax (top, w->pieceBars); }
            }
        }
        return barui::digitsFor (top);
    }
    barui::Host barsHost()
    {
        barui::Host h;
        h.shown = [this] { return barsShown(); };
        h.digits = [this] { return barDigits(); };
        h.whyNot = [this] (double) { return viewing > 0 ? juce::String ("A frozen version is shown: its bar marks cannot be changed.") : juce::String(); };
        h.add = [this] (double s, int bar) { auto* e = liveEdit(); if (e == nullptr || viewing > 0) return false; addBarMark (e->barMarks, s, bar); return true; };
        h.moveTo = [this] (const juce::Uuid& id, double s) { if (auto* e = liveEdit()) if (auto* m = findBarMark (e->barMarks, id)) { m->seconds = juce::jmax (0.0, s); return true; } return false; };
        h.set = [this] (const juce::Uuid& id, int bar, int repeat)
        {
            if (auto* e = liveEdit()) if (auto* m = findBarMark (e->barMarks, id)) { m->bar = juce::jlimit (0, kBarMarkMaxBar, bar); m->repeat = juce::jlimit (0, kBarMarkMaxRepeat, repeat); }
        };
        h.remove = [this] (const juce::Uuid& id) { if (auto* e = liveEdit()) removeBarMark (e->barMarks, id); };
        h.changed = [this]                                                                       // (saved, and an undo step; the lane as high as its marks need)
        {
            if (auto* e = liveEdit()) sortBarMarks (e->barMarks);
            if (barsH != wantBarsH()) { refreshBand(); updateSize(); }
            app.project.changed();
        };
        h.say = [this] (const juce::String& t) { app.setNotice (t); };
        return h;
    }
    barui::Controller bars { *this, barsHost(),
        [this] (int x) { return juce::jmax (0.0, (double) (x - kNameW) / pixelsPerSecond); },
        [this] (double s) { return xOf (s); } };
public:
    /** Key 9: the bar number is asked for at 'seconds' of the timeline, and the mark made there. */
    void askBarMark (double seconds)
    {
        if (isFolded ("bars") && folds != nullptr) folds->set ("bars", false);                   // (the lane comes back: the mark is wanted in sight)
        const int sy = viewport.getViewPositionY();
        bars.nameW = viewport.getViewPositionX() + kNameW; bars.top = barsTop(); bars.stripH = barsH; bars.yOffset = sy > 0 ? sy : 0;
        bars.askNew (juce::jmax (0.0, seconds));
    }
private:

    /** Every piece starts and ends with a short fade (25 ms unless changed). Its two outer corners are handles; the fade is drawn as a white slope. */
    void drawFadeHandles (juce::Graphics& g, juce::Rectangle<int> lane, const EditRegion& r, double rate, bool showIn, bool showOut)
    {
        g.setColour (juce::Colours::white.withAlpha (0.85f));
        auto corner = [&] (bool left, double fadeSec, bool show)
        {
            if (! show) return;
            const float px = juce::jmax (0.0f, (float) (fadeSec * pixelsPerSecond));
            const float xe = left ? (float) lane.getX() : (float) lane.getRight();
            const float dir = left ? 1.0f : -1.0f;
            juce::Path tri; tri.addTriangle (xe, (float) lane.getY(), xe + dir * 8.0f, (float) lane.getY(), xe, (float) lane.getY() + 8.0f);
            g.fillPath (tri);
            if (px >= 2.0f) g.drawLine (xe, (float) lane.getBottom() - 1.0f, xe + dir * px, (float) lane.getY() + 1.0f, 1.0f);
        };
        (void) rate;
        corner (true,  r.inEnd - r.inStart, showIn);
        corner (false, r.outEnd - r.outStart, showOut);
    }

    /** The fade handle under p: top lane, within 12 px of the outer ends (start of the first piece, end of the last piece, both ends of an overdub). */
    bool fadeHandleAt (EditDef& ed, juce::Point<int> p, double rate, EditRegion*& hit, bool& isIn)
    {
        if (p.y < rulerH || p.y >= rulerH + kLaneH) return false;
        auto test = [&] (EditRegion& r, bool in, bool out) -> bool
        {
            const int x0 = xOf ((double) r.startSample / rate), wpx = juce::jmax (3, (int) ((double) r.length() / rate * pixelsPerSecond));
            const int zone = juce::jmin (12, wpx / 2);
            if (in  && p.x >= x0 && p.x < x0 + zone)               { hit = &r; isIn = true;  return true; }
            if (out && p.x >= x0 + wpx - zone && p.x <= x0 + wpx)  { hit = &r; isIn = false; return true; }
            return false;
        };
        for (auto it = ed.overdubs.rbegin(); it != ed.overdubs.rend(); ++it) if (test (*it, true, true)) return true;
        const size_t n = ed.regions.size();
        for (size_t k = 0; k < n; ++k) if (test (ed.regions[k], k == 0, k + 1 == n)) return true;
        return false;
    }

    /** The narrow band an overdub occupies in the middle of a track's row. */
    juce::Rectangle<int> overdubBand (int rowTop, int x0, int wpx) const { return { x0, rowTop + rowH / 4, wpx, juce::jmax (4, rowH / 2) }; }

    /** The overdub whose band is under 'p' (its own tracks' rows only), or null. */
    EditRegion* overdubAt (EditDef& ed, juce::Point<int> p, double rate)
    {
        const int top = bandH();
        const int row = (p.y - top) / juce::jmax (1, rowH);
        for (auto it = ed.overdubs.rbegin(); it != ed.overdubs.rend(); ++it)
        {
            const int x0 = xOf ((double) it->startSample / rate), wpx = juce::jmax (3, (int) ((double) it->length() / rate * pixelsPerSecond));
            if (p.y >= rulerH + 14 && p.y < rulerH + kLaneH - 4) { if (p.x >= x0 && p.x < x0 + wpx) return &*it; continue; }     // its little lane at the top
            if (! juce::isPositiveAndBelow (row, (int) rowTracks().size())) continue;
            bool has = false; for (auto& f : it->files) if (f.trackId == rowTracks()[(size_t) row].id) has = true;
            if (has && overdubBand (top + row * rowH, x0, wpx).contains (p)) return &*it;
        }
        return nullptr;
    }

public:
    /** For the small-screen check (4.2.22): tall rows, then where the first row's name line and the line under it stand, and a click on its M -
        where it is drawn (it must take) and where it used to be (it must not). With 'lanes': the lanes shown - the lane's label under the middle. */
    void checkHeads (bool lanes)
    {
        auto* ed = edit();
        const auto rows = rowTracks();
        if (ed == nullptr || rows.empty()) { juce::Logger::writeToLog ("check: heads (edit window) - WRONG: no rows"); return; }
        ed->automationOn = lanes;
        rowH = 150; updateSize();
        const int sx = viewport.getViewPositionX(), rowTop = bandH(), mid = rowTop + rowH / 2;
        const auto H = headRow (sx, rowTop);
        const bool placed = H.name.getBottom() == mid - 2 && H.under.getY() == mid + 2 && H.mute.getY() == H.name.getY() && H.solo.getY() == H.name.getY()
                         && (lanes ? paramRect (sx, rowTop).getY() == mid + 2 && lockRect (sx, rowTop).getY() == mid + 2 && plusRect (sx, rowTop).getY() == H.name.getY() && H.meter.isEmpty()
                                   : H.meter.getY() == mid + 2 && H.meter.getHeight() == 24);
        juce::String clicks = "no M here";
        bool clicked = true;
        if (const auto ms = msOf (rows[0].id); ms.mute != nullptr)
        {
            auto click = [this] (juce::Point<int> at)
            {
                const auto now = juce::Time::getCurrentTime();
                const juce::MouseEvent e (juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(), juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier),
                                          juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                                          juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY, this, this, now, at.toFloat(), now, 1, false);
                mouseDown (e); mouseUp (e);
            };
            const bool was = ms.mute->get();
            click ({ H.mute.getCentreX(), rowTop + 3 + 8 });                                 // where the M used to be, at the top of the box
            const bool oldPlace = ms.mute->get() != was;
            ms.mute->set (was);
            click (H.mute.getCentre());
            const bool newPlace = ms.mute->get() != was;
            ms.mute->set (was);
            clicked = newPlace && ! oldPlace;
            clicks = juce::String ("a click on the M where it is drawn ") + (newPlace ? "takes" : "does NOT take") + ", one where it used to be " + (oldPlace ? "STILL takes" : "does not");
        }
        juce::Logger::writeToLog (juce::String ("check: heads (edit window") + (lanes ? ", lanes shown" : "") + ") - rows " + juce::String (rowH) + " high: the name line ends " + juce::String (mid - H.name.getBottom())
                                  + " px above the middle, the " + (lanes ? "lane's label" : "meter") + " begins " + juce::String (H.under.getY() - mid) + " px below it; " + clicks
                                  + (placed && clicked ? ": as it should be" : ": WRONG"));
        repaint();
    }
    /** For the small-screen check (4.2.24): zoomed in until the longest piece is three views long, and scrolled to its middle - so it begins a
        whole view to the left of what is shown. Its title in the name strip must still be there to read, written from the left edge of the
        view: where it should be is worked out, and the strip as it is DRAWN is looked at for letters there. */
    void checkTitle()
    {
        auto* ed = edit();
        if (ed == nullptr || ed->regions.empty() || ed->sampleRate <= 0.0) { juce::Logger::writeToLog ("check: strip title - WRONG: no pieces"); return; }
        const double rate = ed->sampleRate;
        ed->showFxJoins = true;                                                  // (each piece its own title)
        size_t longest = 0;
        for (size_t i = 1; i < ed->regions.size(); ++i) if (ed->regions[i].length() > ed->regions[longest].length()) longest = i;
        const auto& r = ed->regions[longest];
        const int visW = juce::jmax (100, viewport.getMaximumVisibleWidth() - kNameW);
        pixelsPerSecond = juce::jlimit (1.0, 800.0, 3.0 * visW / juce::jmax (0.5, (double) r.length() / rate));
        updateSize();
        const int x0 = xOf ((double) r.startSample / rate);
        viewport.setViewPosition (x0 - kNameW + visW, viewport.getViewPositionY());
        const int stripLeft = viewport.getViewPositionX() + kNameW;
        const int wpx = juce::jmax (3, (int) ((double) r.length() / rate * pixelsPerSecond));
        const auto strip = juce::Rectangle<int> (x0, rulerH + 11, wpx, kLaneH - 13);
        const auto box = stripTitleBox (strip, stripLeft);
        const int before = stripLeft - strip.getX();
        const bool placed = before > 100 && box.getX() == stripLeft + 6 && box.getRight() == strip.getRight() - 6
                         && stripTitleBox ({ stripLeft + 40, 0, 300, 20 }, stripLeft).getX() == stripLeft + 46            // a piece that begins in view: 6 px into its own strip, as ever
                         && stripTitleBox ({ stripLeft - 500, 0, 503, 20 }, stripLeft).getWidth() == 0;                    // one all but gone: no room, nothing past its end
        // the strip as it is drawn: letters where the title should be (before 4.2.24 there was only the plate's own colour there)
        const auto area = juce::Rectangle<int> (stripLeft + 6, strip.getY(), juce::jmin (170, juce::jmax (1, box.getWidth())), strip.getHeight());
        const auto img = createComponentSnapshot (area, false, 1.0f);
        int letters = 0;
        if (img.isValid())
        {
            const auto plate = img.getPixelAt (img.getWidth() - 2, 1);
            for (int y = 2; y < img.getHeight() - 2; ++y)
                for (int x = 0; x < img.getWidth(); ++x)
                {
                    const auto c = img.getPixelAt (x, y);
                    if (std::abs ((int) c.getRed() - (int) plate.getRed()) + std::abs ((int) c.getGreen() - (int) plate.getGreen()) + std::abs ((int) c.getBlue() - (int) plate.getBlue()) > 120) ++letters;
                }
        }
        juce::Logger::writeToLog ("check: strip title - the longest piece begins " + juce::String (before) + " px to the left of what is shown; its title is to be written "
                                  + juce::String (box.getX() - stripLeft) + " px into the view, and the strip as drawn has " + juce::String (letters) + " pixels of lettering there"
                                  + (placed && letters >= 40 ? ": as it should be" : ": WRONG"));
        repaint();
    }
    /** For the small-screen check (EditWindowComponent::checkStep, 4.2.19): the mouse worked on the last overdub with the events a hand would
        send - through mouseDown / mouseDrag / mouseUp themselves - and what came of each written to the log. */
    juce::StringArray* labelLog = nullptr;                                     // (for tools/fit-check: the level figures written by the last paint)
    /** For tools/fit-check (4.2.29): a change of +8 dB on every track whose 0.3 s fade-in a piece's start falls in the middle of - the figures
        written are "+8.0 dB" (where it holds) and never a value partway up the fade; then the change is taken away again. */
    void checkLevelLabels()
    {
        auto note = [] (const juce::String& what, bool ok, const juce::String& detail)
        { juce::Logger::writeToLog ("check: level figures - " + what + ": " + detail + (ok ? " - as it should be" : " - WRONG")); };
        auto* ed = edit();
        if (ed == nullptr || ed->regions.size() < 2 || app.project.tracks.empty()) { note ("an edit with two pieces", false, "there is none"); return; }
        const double rate = ed->sampleRate > 0 ? ed->sampleRate : 48000.0;
        const auto s1 = ed->regions[1].startSample;
        VolumeArea a; a.id = juce::Uuid(); a.from = s1 - (juce::int64) (0.15 * rate); a.to = juce::jmin (ed->lengthSamples(), s1 + (juce::int64) (2.5 * rate));
        a.fadeIn = 0.30; a.fadeOut = 0.30;
        for (auto& t : app.project.tracks) a.db.push_back ({ t.id, 8.0f });
        ed->areas.push_back (a);
        juce::StringArray written;
        labelLog = &written;
        {
            auto img = createComponentSnapshot (getLocalBounds(), true, 1.0f);
            if (const auto out = juce::SystemStats::getEnvironmentVariable ("FIT_CHECK_OUT", {}); out.isNotEmpty())      // (a picture of it, to look at)
            {
                juce::FileOutputStream os (juce::File (out).getChildFile ("level-figures.png"));
                if (os.openedOk()) { os.setPosition (0); os.truncate(); juce::PNGImageFormat().writeImageToStream (img, os); }
            }
        }
        labelLog = nullptr;
        bool held = false, passing = false; int points = 0;
        for (auto t : written)
        {
            if (t.startsWith ("point ")) { ++points; t = t.fromFirstOccurrenceOf ("point ", false, false); }
            const float v = t.upToFirstOccurrenceOf (" dB", false, false).getFloatValue();
            if (t.startsWith ("+8.0 dB")) held = true;
            else if (t.startsWith ("+") && v > 0.05f && v < 7.95f) passing = true;
        }
        note ("a piece starting partway up a +8 dB change's fade-in", held && ! passing, "[" + written.joinIntoString (" | ") + "]");
        // every point of the change says its amount (4 a track; one may be left out where it would lie over another's)
        const int want = 4 * (int) juce::jmin ((int) app.project.tracks.size(), (int) rowTracks().size());
        note ("the points' amounts", points >= want / 2 && points <= want, juce::String (points) + " of " + juce::String (want) + " points labelled");
        // a right-click inside it is offered "Change clip gain amount..." (that change), and one outside it is not
        const int y = bandH() + rowH / 2;
        const bool inside = volumeChangeAt (*ed, y, a.from + (a.to - a.from) / 2) == a.id, before = volumeChangeAt (*ed, y, a.from - 1).isNull(), after = volumeChangeAt (*ed, y, a.to).isNull();
        note ("a right-click inside the change finds it, one just outside it does not", inside && before && after,
              juce::String ("inside ") + (inside ? "found" : "not found") + ", before " + (before ? "none" : "one") + ", after " + (after ? "none" : "one"));
        for (size_t i = 0; i < ed->areas.size(); ++i) if (ed->areas[i].id == a.id) { ed->areas.erase (ed->areas.begin() + (long) i); break; }
        repaint();
    }
    /** For tools/fit-check (4.2.28): a bus the first track has never sent to is offered in the lane menu's bus sends, marked "(off)"; picked, the
        send is made at Off and the row shows it; with points drawn the player drives it and the mixer is saved with it, still at Off. Then the
        points are taken off and the row shows the fader again (the send stays, at Off, as the mixer's dial would leave it). */
    void checkSendLanes()
    {
        auto note = [] (const juce::String& what, bool ok, const juce::String& detail)
        { juce::Logger::writeToLog ("check: send lanes - " + what + ": " + detail + (ok ? " - as it should be" : " - WRONG")); };
        auto* ed = edit();
        if (ed == nullptr || app.project.tracks.empty()) { note ("an edit with a track", false, "there is none"); return; }
        const auto track = app.project.tracks.front().id;
        juce::Uuid bus = juce::Uuid::null();                                                  // (a juce::Uuid made with no value is a NEW random one, not null)
        for (auto& b : app.project.buses) if (! b.external) bus = b.id;
        if (bus.isNull()) { bus = app.project.addBus ("Check bus").id; app.project.structure.sendChangeMessage(); }
        auto* mx = mixerFor (ed->laneShown (track, 0).mixer);
        auto* sends = mx != nullptr ? app.project.sendsOf (*mx, track) : nullptr;
        if (sends == nullptr) { note ("the track's sends", false, "no mixer"); return; }
        if (auto* sd = sends->find (bus)) sd->gainDb.set (-100.0f);                       // (at Off, as the person had it)
        const auto choices = sendLaneChoices (track);
        note ("a bus at Off, in the list", choices.contains (nodeName (bus) + " (off)"), "[" + choices.joinIntoString (", ") + "]");
        pickSendLane (track, bus);
        const auto* sd = sends->find (bus);
        const bool shown = ed->laneShown (track, 0).param == autoparam::send (bus);
        note ("picked", sd != nullptr && ! sd->active() && shown, sd == nullptr ? juce::String ("no send was made") : juce::String (sd->active() ? "the send is on" : "the send is there, at Off") + (shown ? ", the row shows it" : ", the row does not show it"));
        auto* lane = ed->findLane (track, autoparam::send (bus), ed->laneShown (track, 0).mixer);
        if (lane == nullptr) lane = &ed->addLane (track, autoparam::send (bus), ed->laneShown (track, 0).mixer);
        const double rate = ed->sampleRate > 0 ? ed->sampleRate : 48000.0;
        AutoPoint a; a.time = 0; a.value = -100.0f; AutoPoint b; b.time = (juce::int64) (2.0 * rate); b.value = -6.0f;
        lane->pts = { a, b };
        bool drives = false;
        if (auto plan = automationPlanFor (app.project, *ed)) for (auto& it : plan->items) drives = drives || (it.send != nullptr && it.send == sd);
        bool saved = false;
        const auto mv = app.project.mixerToVar (*mx);
        if (auto* st = mv["strips"].getArray())
            for (auto& so : *st)
                if (so["track"].toString() == track.toString())
                    if (auto* sl = so["sendList"].getArray()) for (auto& x : *sl) saved = saved || x["dest"].toString() == bus.toString();
        note ("points drawn on it", drives && saved && sd != nullptr && ! sd->active(), juce::String (drives ? "played" : "not played") + ", " + (saved ? "saved with the mixer" : "not saved") + (sd != nullptr && ! sd->active() ? ", still at Off" : ""));
        lane->pts.clear();
        auto sel = ed->laneShown (track, 0); sel.param = autoparam::fader; ed->setLaneShown (track, 0, sel);
        app.project.changed(); repaint();
    }
    /** For tools/fit-check (4.2.28): the box for every mix of the keys, one after another - shown, saying what modifierHints says, inside the view,
        clear of the names and below the band at the top (where there is room) - then left showing Shift's, the longest, for the picture. */
    void checkKeys()
    {
        using namespace modhint;
        auto note = [] (const juce::String& what, bool ok, const juce::String& detail)
        { juce::Logger::writeToLog ("check: keys box - " + what + ": " + detail + (ok ? " - as it should be" : " - WRONG")); };
        const int band = bandH();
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
    /** For tools/fit-check (4.2.39, the whole-program check: snappiness): what the playing line costs. While the edit plays, the thin strip the
        line leaves and the one it moves to are drawn again at every refresh of the screen (movePlayhead) - so whatever a drawing of the timeline
        works out for the WHOLE edit before it looks at what is to be drawn is paid sixty times a second. Here the two strips are asked for 120
        times, 25 ms apart, as the line would; the log says how long a drawing took (from this window's own timing of its drawings). */
    void checkLineCost()
    {
        struct LineCost : juce::Timer
        {
            juce::Component::SafePointer<EditTimeline> tl; int n = 0, x = 0; juce::int64 paints0 = 0; double ms0 = 0.0;
            void timerCallback() override
            {
                auto& t = paintprof::totals ("edit window");
                if (tl == nullptr || n >= 120)
                {
                    stopTimer();
                    const int paints = (int) (t.everPaints - paints0);
                    if (tl != nullptr)
                        juce::Logger::writeToLog ("check: line cost - the edit window drew the playing line's two strips " + juce::String (paints) + " times, in "
                                                  + juce::String (paints > 0 ? (t.everMs - ms0) / (double) paints : 0.0, 2) + " ms each on average"
                                                  + (paints >= 60 ? "" : " - WRONG: too few drawings to say"));
                    delete this; return;
                }
                const int h = juce::jmax (1, tl->getHeight() - tl->rulerH);
                tl->repaint (theme::playheadStrip (x, tl->rulerH, h)); x += 6; tl->repaint (theme::playheadStrip (x, tl->rulerH, h));
                ++n;
            }
        };
        auto* lc = new LineCost(); lc->tl = this; lc->x = viewport.getViewPositionX() + kNameW + 60;
        auto& t = paintprof::totals ("edit window"); lc->paints0 = t.everPaints; lc->ms0 = t.everMs;
        lc->startTimer (25);
    }
    /** For tools/fit-check (4.2.39): a part of the timeline drawn again must look exactly as it does in a drawing of the whole - the playing
        line's strip, a meter's column, a row lit under the mouse are all drawn that way, on top of the picture already there. What is shown
        is drawn once whole and once in strips 23 px wide, each into a picture of its own, and the two compared dot for dot. (It is what
        tells whether something worked out only for the part being drawn - the level a piece's rows start from, since 4.2.39 - comes out as
        it does for the whole.) */
    void checkStripsMatch()
    {
        const auto view = viewport.getViewArea();
        if (view.getWidth() < 100 || view.getHeight() < 50) { juce::Logger::writeToLog ("check: strips - WRONG: no timeline to draw"); return; }
        auto draw = [this, view] (juce::Image& im, juce::Rectangle<int> part)
        {
            juce::Graphics ig (im); ig.setOrigin (-view.getX(), -view.getY()); ig.reduceClipRegion (part); paintNow (ig);
        };
        juce::Image whole (juce::Image::RGB, view.getWidth(), view.getHeight(), true), parts (juce::Image::RGB, view.getWidth(), view.getHeight(), true);
        draw (whole, view); draw (whole, view);                                    // (twice: the first may still be fetching names and waveforms)
        int strips = 0;
        for (int x = view.getX(); x < view.getRight(); x += 23) { draw (parts, { x, view.getY(), juce::jmin (23, view.getRight() - x), view.getHeight() }); ++strips; }
        // (a waveform's outline is smoothed against its neighbours, and a strip's own first and last column have no neighbour beyond the strip's
        // edge: those two columns may differ by a shade - they always have. Anything else must not differ at all.)
        int inside = 0, onEdges = 0, x0 = view.getWidth(), x1 = -1, y0 = view.getHeight(), y1 = -1;
        {
            const juce::Image::BitmapData a (whole, juce::Image::BitmapData::readOnly), b (parts, juce::Image::BitmapData::readOnly);
            for (int y = 0; y < view.getHeight(); ++y)
                for (int x = 0; x < view.getWidth(); ++x)
                    if (a.getPixelColour (x, y) != b.getPixelColour (x, y))
                    {
                        if (x % 23 == 0 || x % 23 == 22) { ++onEdges; continue; }
                        ++inside; x0 = juce::jmin (x0, x); x1 = juce::jmax (x1, x); y0 = juce::jmin (y0, y); y1 = juce::jmax (y1, y);
                    }
        }
        if (const auto out = juce::SystemStats::getEnvironmentVariable ("FIT_CHECK_OUT", {}); out.isNotEmpty())      // (the two pictures, to look at)
            for (auto* im : { &whole, &parts })
            {
                const auto f = juce::File (out).getChildFile (im == &whole ? "strips-whole.png" : "strips-parts.png"); f.deleteFile();
                juce::FileOutputStream os (f); if (os.openedOk()) juce::PNGImageFormat().writeImageToStream (*im, os);
            }
        juce::Logger::writeToLog ("check: strips - the timeline (" + juce::String (view.getWidth()) + " x " + juce::String (view.getHeight()) + ") drawn in " + juce::String (strips)
                                  + " strips against one drawing of the whole: " + juce::String (inside) + " dots differ inside the strips ("
                                  + juce::String (onEdges) + " in a strip's first or last column, where a waveform's outline is cut)"
                                  + (inside == 0 ? " - as it should be" : " - between " + juce::String (x0) + ", " + juce::String (y0) + " and " + juce::String (x1) + ", " + juce::String (y1) + " - WRONG"));
    }
    void checkStep (const juce::String& what)
    {
        auto* ed = edit();
        if (what == "strips-match") { checkStripsMatch(); return; }                         // (4.2.39: a part drawn again looks as the whole does)
        if (what == "keys") { checkKeys(); return; }                                         // (4.2.28: the box that says what Ctrl / Alt / Shift do)
        if (what == "send-lanes") { checkSendLanes(); return; }                              // (4.2.28: a bus send at Off, offered for automation)
        if (what == "level-labels") { checkLevelLabels(); return; }                          // (4.2.29: figures only where the level holds)
        if (what == "line-cost") { checkLineCost(); return; }                                // (4.2.39: what the playing line costs to draw)
        if (what.startsWith ("heads")) { checkHeads (what == "heads-lanes"); return; }       // (4.2.22: the name line and the meter either side of the middle)
        if (what == "title") { checkTitle(); return; }                                       // (4.2.24: a title in the name strip stays in view)
        if (what == "points") { checkPoints(); return; }                                     // (4.2.25: the points of a volume change)
        if (what != "overdub" || ed == nullptr || ed->overdubs.empty() || ed->sampleRate <= 0.0) return;
        const double rate = ed->sampleRate;
        const auto id = ed->overdubs.back().id;
        auto od = [&] () -> EditRegion& { return *ed->findAny (id); };
        int row = -1;
        { const auto rt = rowTracks(); for (int i = 0; i < (int) rt.size() && row < 0; ++i) for (auto& f : od().files) if (f.trackId == rt[(size_t) i].id) row = i; }
        if (row < 0) { juce::Logger::writeToLog ("check: overdub - WRONG: none of its tracks has a row"); return; }
        auto ev = [this] (juce::Point<int> at, juce::Point<int> down)
        {
            const auto now = juce::Time::getCurrentTime();
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(), juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier),
                                     juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                                     juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY, this, this, now, down.toFloat(), now, 1, at != down);
        };
        auto drag = [&] (juce::Point<int> from, int dx)
        {
            mouseDown (ev (from, from));
            if (dx != 0) { mouseDrag (ev (from.translated (dx / 2, 0), from)); mouseDrag (ev (from.translated (dx, 0), from)); }
            mouseUp (ev (from.translated (dx, 0), from));
        };
        auto x0 = [&] { return xOf ((double) od().startSample / rate); };
        auto wpx = [&] { return juce::jmax (3, (int) ((double) od().length() / rate * pixelsPerSecond)); };
        auto px = [&] (juce::int64 samples) { return juce::roundToInt ((double) samples / rate * pixelsPerSecond); };
        const int headerY = rulerH + 20, clipY = bandH() + row * rowH + rowH / 2;
        const auto pieces = ed->regions;
        auto others = [&] { bool same = pieces.size() == ed->regions.size(); for (size_t i = 0; same && i < pieces.size(); ++i) same = pieces[i].startSample == ed->regions[i].startSample && pieces[i].srcIn == ed->regions[i].srcIn && pieces[i].srcOut == ed->regions[i].srcOut; return same; };
        auto say = [&] (const juce::String& did, bool ok) { juce::Logger::writeToLog ("check: overdub - " + did + (ok ? ": as it should be" : ": WRONG") + (others() ? "" : "  (and a piece of the edit MOVED)")); };
        slipLeft = slipRight = true;                                           // (Slip L and Slip R on: they must make no difference to an overdub)
        const int W = wpx();                                                   // (the distances are parts of its width on screen, whatever the zoom is)
        if (W < 24) { juce::Logger::writeToLog ("check: overdub - WRONG: it is only " + juce::String (W) + " px wide here, too narrow to work on"); return; }
        auto a = od();
        drag ({ x0() + W / 2, headerY }, 0);                                   // a click on its header
        say ("a click on its header: selected, not moved", selectedRegion == id && od().startSample == a.startSample && od().srcIn == a.srcIn && od().srcOut == a.srcOut);
        drag ({ x0() + W / 2, headerY }, 2);                                   // a hand that trembles
        say ("a 2-pixel drag: not moved", od().startSample == a.startSample);
        drag ({ x0() + W / 2, headerY }, W);                                   // dragged by its header
        say ("dragged " + juce::String (W) + " px by its header: moved " + juce::String (px (od().startSample - a.startSample)) + " px", std::abs (px (od().startSample - a.startSample) - W) <= 1 && od().srcIn == a.srcIn && od().srcOut == a.srcOut);
        a = od();
        drag ({ x0() + W / 2, clipY }, -W / 2);                                // ... and by its clip in the row
        say ("dragged " + juce::String (-W / 2) + " px by its clip: moved " + juce::String (px (od().startSample - a.startSample)) + " px", std::abs (px (od().startSample - a.startSample) + W / 2) <= 1 && od().length() == a.length());
        a = od();
        drag ({ x0() + wpx() - 2, clipY }, -W / 3);                            // the end of its clip drawn in
        say ("the end of its clip drawn in " + juce::String (W / 3) + " px: " + juce::String (px (a.length() - od().length())) + " px shorter, its start where it was",
             std::abs (px (a.length() - od().length()) - W / 3) <= 1 && od().startSample == a.startSample && od().srcIn == a.srcIn);
        a = od();
        drag ({ x0() + 2, clipY }, W / 4);                                     // the start of its clip drawn in
        say ("the start of its clip drawn in " + juce::String (W / 4) + " px: starts " + juce::String (px (od().startSample - a.startSample)) + " px later, its end and its audio where they were",
             std::abs (px (od().startSample - a.startSample) - W / 4) <= 1 && od().endSample() == a.endSample() && od().startSample - od().srcIn == a.startSample - a.srcIn);
        a = od();
        drag ({ x0() + 2, clipY }, -W / 4);                                    // ... and out again
        say ("the start of its clip drawn out " + juce::String (W / 4) + " px: starts " + juce::String (px (a.startSample - od().startSample)) + " px earlier, its end where it was",
             std::abs (px (a.startSample - od().startSample) - W / 4) <= 1 && od().endSample() == a.endSample());
        a = od();
        drag ({ x0() + wpx() - 2, clipY }, -W * 10);                           // the end drawn in far past its start: it stops at 10 ms
        say ("the end of its clip drawn in past its start: " + juce::String ((double) od().length() / rate * 1000.0, 1) + " ms left, its start where it was",
             od().length() == (juce::int64) (0.01 * rate) && od().startSample == a.startSample);
        repaint();
    }
private:

    /** 4.2.19: the start (2) or the end (3) of an overdub's clip under 'p' - the first / last few pixels of its band in one of its tracks' rows
        (never its header at the top: the corners there are its fades) - or 0. 'hit' is the overdub. */
    int overdubEdgeAt (EditDef& ed, juce::Point<int> p, double rate, EditRegion*& hit)
    {
        if (p.y < bandH()) return 0;
        auto* od = overdubAt (ed, p, rate);
        if (od == nullptr) return 0;
        const int x0 = xOf ((double) od->startSample / rate), wpx = juce::jmax (3, (int) ((double) od->length() / rate * pixelsPerSecond));
        const int zone = juce::jlimit (1, 7, wpx / 3);
        hit = od;
        return p.x < x0 + zone ? 2 : p.x >= x0 + wpx - zone ? 3 : 0;
    }
    /** 4.2.19: how far the end of an overdub can be drawn out - the last sample of its take (exclusive) that every one of its files holds: the
        take's length where it is known, a short file (a repaired or pitch-corrected piece) where it ends, and, while the piece waits for corrected
        audio, the end of the files that will come back. A file that cannot be read: no further than the piece plays now. */
    juce::int64 overdubCeiling (const EditRegion& r)
    {
        juce::int64 c = r.sourceLength > 0 ? r.sourceLength : std::numeric_limits<juce::int64>::max() / 4;
        for (auto& f : r.files)
        {
            std::unique_ptr<juce::AudioFormatReader> rd (formatManager.createReaderFor (f.file));
            c = juce::jmin (c, rd != nullptr ? f.fileStart + (juce::int64) rd->lengthInSamples : r.srcOut);
        }
        if (r.waiting.active()) c = juce::jmin (c, r.waiting.filesFrom() + r.waiting.filesLength());
        return c;
    }

    /** 3.45.0: a crossfade's mix (XfadeWaveCache::Mix) drawn in 'area' as the other waveforms are (one band per channel, the window's waveform size and
        shape, WaveColour from whichever piece is louder at that moment): a min / max bar for every pixel column, or, zoomed in past a pixel per sample,
        the sample curve itself. */
    void drawXfadeMix (juce::Graphics& g, juce::Rectangle<int> area, const XfadeWaveCache::Mix& m, double rate, const WaveColorData* wcA, const WaveColorData* wcB,
                       const XfadeWaveCache::Side& a, const XfadeWaveCache::Side& b)
    {
        const auto clipR = g.getClipBounds().getIntersection (area);
        if (clipR.getWidth() < 1 || area.getHeight() < 3) return;
        const int nCh = juce::jmax (1, m.channels);
        const int band = juce::jmax (1, area.getHeight() / nCh);
        const float vz = app.waveZoom, shape = app.waveShape (AppContext::waveEdit);
        auto tOf = [&] (int x) { return (double) (x - kNameW) / pixelsPerSecond * rate; };          // timeline samples at pixel x
        std::vector<juce::Colour> cols;
        if (wcA != nullptr || wcB != nullptr)
            for (int x = clipR.getX(); x < clipR.getRight(); ++x)
            {
                const double t0 = tOf (x), t1 = tOf (x + 1);
                const auto tm = (juce::int64) ((t0 + t1) * 0.5);
                const bool useA = a.fades.gainAt (tm) >= b.fades.gainAt (tm);
                const auto* wc = useA ? wcA : wcB; const auto off = (double) (useA ? a.offset : b.offset);
                cols.push_back (wc != nullptr ? wc->colourFor ((t0 + off) / rate, (t1 + off) / rate) : currentWaveColour());
            }
        const bool curve = m.spp == 1 && pixelsPerSecond > rate;                        // more than a pixel per sample
        for (int c = 0; c < nCh; ++c)
        {
            const float centre = (float) area.getY() + (float) band * ((float) c + 0.5f), half = (float) band * 0.5f * vz;
            const float lo = (float) area.getY() + (float) band * (float) c, hi = lo + (float) band;
            auto yOf = [&] (float v) { return juce::jlimit (lo, hi, centre - waveshape::apply (v, shape) * half); };
            if (! curve)
            {
                std::vector<float> tops, bots;
                for (int x = clipR.getX(); x < clipR.getRight(); ++x)
                {
                    float mn = 0.0f, mx = 0.0f;
                    if (! m.minMax (c, tOf (x), tOf (x + 1), mn, mx)) mn = mx = 0.0f;
                    tops.push_back (yOf (mx)); bots.push_back (yOf (mn));
                }
                fillEnvelope (g, (float) clipR.getX(), tops, bots, cols.size() == tops.size() ? &cols : nullptr, (float) band);
            }
            else
            {
                const juce::int64 s0 = juce::jmax (m.z0, (juce::int64) std::floor (tOf (clipR.getX())) - 1), s1 = juce::jmin (m.z1 - 1, (juce::int64) std::ceil (tOf (clipR.getRight())) + 1);
                juce::Path p; bool started = false;
                for (juce::int64 sIdx = s0; sIdx <= s1; ++sIdx)
                {
                    const float x = (float) kNameW + (float) ((double) sIdx / rate * pixelsPerSecond), y = yOf ((float) m.mn[(size_t) c][(size_t) (sIdx - m.z0)] / 32767.0f);
                    if (! started) { p.startNewSubPath (x, y); started = true; } else p.lineTo (x, y);
                }
                g.strokePath (p, juce::PathStrokeType (1.2f));
            }
        }
    }
    /** 3.49.0 (asked for on 10 November 2026: "it is unclear what I have done"): the level every track really plays at, as a line through its row,
        in every piece that has a level of its own - whatever made it: a volume change, the level the Trim window gave the piece, the glide back of
        "normalise volume over next take", a level carried into a piece when it was split or replaced. The middle of the row is 0 dB; 12 dB reaches
        the row's edge (more than that stays at the edge: the figure says how much). Where the level settles on a new value the figure is written
        ("+4.0 dB", "0 dB"): at the start of a piece only when it is not the level the piece before ended at - so a level carried over a join is
        one unbroken line with no new figure, and one that is not carried says so. A level every track of the piece has alike (the Trim window's)
        is written once, on the top row, "all tracks". The boxes and triangles of the changes themselves are drawn over this, as before.
        4.2.29 (asked for on 20 December 2026, "+6.8 dB" written over a change of +8 dB on three tracks - "WHy when I try to add 8dB of gain to these
        three clips does fermata only at 6.8dB?" ... "Yes, please fix the labelling"): a figure is written only where the level HOLDS. A piece that
        starts partway up a fade (an edit point inside a change's fade-in) used to have the level of its first sample written - a passing value -
        and the held one, a few pixels on, was left out (no figure is written over another). The sloping line shows a fade; the figures say what
        it arrives at. */
    /** 4.2.29: a point of a volume change on 'track' within reach of 'x' whose own amount is 'db' - its label says it, so the level line need not. */
    bool pointSays (const EditDef& ed, const juce::Uuid& track, int x, float db, double rate) const
    {
        if (rowH < 18) return false;
        for (auto& a : ed.areas)
        {
            if (a.fade != 0 || x < xOf ((double) a.from / rate) - 40 || x > xOf ((double) a.to / rate) + 40) continue;
            for (auto& p : a.pointsOf (track, rate))
                if (std::abs (xOf ((double) p.at / rate) - x) <= 30 && std::abs ((p.db <= VolumeArea::kOff ? -100.0f : p.db) - db) < 0.05f) return true;
        }
        return false;
    }
    void paintLevelLines (juce::Graphics& g, const EditDef& ed, const std::vector<TrackDef>& tracks, double rate, juce::Rectangle<int> clip) const
    {
        if (rowH < 18 || tracks.empty()) return;
        const int top = bandH();
        const auto bright = juce::Colour (0xff5fe8dc);
        const juce::Font font (juce::FontOptions (10.5f, juce::Font::bold));
        auto rowOf = [&] (const juce::Uuid& id) { for (size_t i = 0; i < tracks.size(); ++i) if (tracks[i].id == id) return (int) i; return -1; };
        auto yOf = [&] (int row, float db) { return levelY (row, db); };                    // (4.2.25: levelFrac - what is past 12 dB no longer lies on the edge)
        std::vector<int> labelRight (tracks.size(), std::numeric_limits<int>::min());      // where the last figure of each row ends (no figure is written over another)
        struct Label { int row = 0, x = 0; float y = 0.0f, db = 0.0f; };
        // 3.50.0: what plays is the piece's own level times the edit's volume areas over it (segmentsForEdit): that is what is drawn
        auto played = [&] (const EditRegion& r, size_t f, juce::int64 rel)
        {
            const float lin = r.levelAt (f, rel) * (ed.areas.empty() ? 1.0f : ed.areaGainAt (r.files[f].trackId, r.startSample + rel));
            return juce::jmax (-100.0f, juce::Decibels::gainToDecibels (lin, -100.0f));
        };
        // (4.2.29) the volume changes' own level a moment after 't' is what it is at 't': at the last sample of a piece the piece cannot tell whether
        // a level it arrives at holds or is passing (a change's fade going on into the next piece)
        auto areaDbAt = [&] (const juce::Uuid& tr, juce::int64 t) { return juce::Decibels::gainToDecibels (ed.areas.empty() ? 1.0f : ed.areaGainAt (tr, t), -100.0f); };
        auto areaHoldsAfter = [&] (const juce::Uuid& tr, juce::int64 t) { return std::abs (areaDbAt (tr, t) - areaDbAt (tr, t + juce::jmax ((juce::int64) 2, (juce::int64) (0.05 * rate)))) < 0.05f; };
        auto pieces = [&] (const std::vector<EditRegion>& list, bool inARow)
        {
            std::vector<float> endOfLast (tracks.size(), 0.0f);                              // the level each row had at the end of the piece before (pieces in a row only)
            // 4.2.39: a piece that is not in the part being drawn leaves nothing behind but the level each of its rows ends at - and that is asked
            // for only by the next piece that IS drawn. Until now every piece of the edit was worked through at every drawing (its changes, the
            // areas over it, the row of each of its files, its level at its start and end): 400 pieces for the thin strip the playing line
            // leaves and moves to, at every refresh of the screen - half of what drawing the line cost. Now the pieces that are not drawn are
            // passed over, and when one that is drawn comes, the levels the rows ended at are fetched from the pieces before it, the last
            // first, until every row has its level (as a rule: from the one piece before). The same levels as working through them all gave.
            size_t caughtUp = 0;                                                             // the pieces before this one have left their levels in endOfLast
            std::vector<char> rowHas (tracks.size(), 0);
            auto catchUp = [&] (size_t upTo)
            {
                if (inARow && upTo > caughtUp)
                {
                    std::fill (rowHas.begin(), rowHas.end(), (char) 0);
                    size_t left = rowHas.size();
                    for (size_t j = upTo; j-- > caughtUp && left > 0;)
                    {
                        const auto& q = list[j];
                        bool flat = q.gains.empty();                                         // (nothing of its own and nothing over it: 0 dB all the way)
                        if (flat) for (auto& a : ed.areas) if (a.fade == 0 && a.to > q.startSample && a.from < q.endSample()) { flat = false; break; }
                        for (size_t f = q.files.size(); f-- > 0;)                           // (the last file of a row is the one whose level stood, as below)
                        {
                            const int row = rowOf (q.files[f].trackId);
                            if (row < 0 || rowHas[(size_t) row] != 0) continue;
                            rowHas[(size_t) row] = 1; --left;
                            endOfLast[(size_t) row] = flat ? 0.0f : played (q, f, q.length());
                        }
                    }
                }
                caughtUp = upTo;
            };
            for (size_t ri = 0; ri < list.size(); ++ri)
            {
                const auto& r = list[ri];
                const int x0 = xOf ((double) r.startSample / rate), x1 = xOf ((double) r.endSample() / rate);
                const bool seen = x1 >= clip.getX() - 160 && x0 <= clip.getRight() + 8;
                if (! seen) continue;                                                        // (4.2.39: see catchUp)
                catchUp (ri); caughtUp = ri + 1;                                             // (this piece leaves its own levels, below)
                const juce::int64 len = r.length();
                std::vector<juce::int64> at { 0, len };                                      // where the level can turn: each change's start and the end of its glide,
                for (auto& gc : r.gains)                                                     // and where an area's fades begin and end
                {
                    const auto rl = (juce::int64) std::llround (gc.ramp * rate);
                    if (gc.at > 0 && rl == 0) at.push_back (gc.at - 1);                     // (a change with no glide is a step)
                    at.push_back (gc.at); at.push_back (gc.at + rl);
                }
                bool underArea = false;
                for (auto& a : ed.areas)
                    if (a.fade == 0 && a.to > r.startSample && a.from < r.endSample())           // (4.2.17: not a long fade - it has no level to write there)
                    {
                        if (a.drawn())                                                           // (4.2.25: drawn by hand - every point of every track's own shape)
                        {
                            for (auto& sh : a.shapes) for (auto& p : sh.second) { at.push_back (p.at - 1 - r.startSample); at.push_back (p.at - r.startSample); }
                        }
                        else
                        {
                            juce::int64 fin = 0, fout = 0; a.fades (rate, fin, fout);
                            for (juce::int64 t : { a.from - 1, a.from, a.from + fin, a.to - fout, a.to - 1, a.to }) at.push_back (t - r.startSample);
                        }
                        underArea = true;
                    }
                for (auto& a : at) a = juce::jlimit ((juce::int64) 0, len, a);
                std::sort (at.begin(), at.end()); at.erase (std::unique (at.begin(), at.end()), at.end());
                std::vector<Label> labels; int rowsHere = 0;
                for (size_t f = 0; f < r.files.size(); ++f)
                {
                    const int row = rowOf (r.files[f].trackId);
                    if (row < 0) continue;
                    ++rowsHere;
                    if (r.gains.empty() && ! underArea)                                      // (nothing of its own and nothing over it: 0 dB all the way)
                    {
                        if (seen && inARow && std::abs (endOfLast[(size_t) row]) >= 0.05f) labels.push_back ({ row, x0, yOf (row, 0.0f), 0.0f });
                        if (inARow) endOfLast[(size_t) row] = 0.0f;
                        continue;
                    }
                    const float startDb = played (r, f, 0), endDb = played (r, f, len);
                    if (seen)
                    {
                        // (4.2.29: only if the level holds at the start - the same at the next place it can turn, a step's other half aside)
                        bool holds = true;
                        for (size_t k = 1; k < at.size(); ++k) if (at[k] > 2) { holds = std::abs (played (r, f, at[k]) - startDb) < 0.05f; break; }
                        if (holds && std::abs (startDb - (inARow ? endOfLast[(size_t) row] : 0.0f)) >= 0.05f) labels.push_back ({ row, x0, yOf (row, startDb), startDb });
                        std::vector<float> db (at.size()); bool any = false;
                        for (size_t i = 0; i < at.size(); ++i) { db[i] = played (r, f, at[i]); any = any || std::abs (db[i]) >= 0.05f; }
                        if (any)
                        {
                            juce::Path line;
                            for (size_t i = 0; i < at.size(); ++i)
                            {
                                const float x = (float) xOf ((double) (r.startSample + at[i]) / rate), y = yOf (row, db[i]);
                                if (i == 0) line.startNewSubPath (x, y); else line.lineTo (x, y);
                            }
                            g.setColour (juce::Colours::black.withAlpha (0.55f)); g.strokePath (line, juce::PathStrokeType (3.4f));
                            g.setColour (bright); g.strokePath (line, juce::PathStrokeType (1.5f));
                            for (size_t i = 1; i < at.size(); ++i)                          // where the level settles on a new value: it has just moved, and now holds
                            {
                                if (std::abs (db[i] - db[i - 1]) < 0.05f) continue;
                                size_t j = i + 1;                                           // (the next turn that is not the other half of a step: a pair of points a sample apart)
                                while (j < at.size() && at[j] - at[i] <= 2) ++j;
                                // (4.2.29: it holds - to the next turn, or, at the piece's very end, past it: a fade going on into the next piece is passing)
                                const bool holds = j == at.size() ? (at[i] < len || areaHoldsAfter (r.files[f].trackId, r.startSample + len)) : std::abs (db[j] - db[i]) < 0.05f;
                                if (holds)
                                    labels.push_back ({ row, xOf ((double) (r.startSample + at[i]) / rate), yOf (row, db[i]), db[i] });
                            }
                        }
                    }
                    if (inARow) endOfLast[(size_t) row] = endDb;
                }
                if (! seen || labels.empty() || x1 - x0 < 24) continue;
                std::stable_sort (labels.begin(), labels.end(), [] (const Label& a, const Label& b) { return a.x != b.x ? a.x < b.x : a.row < b.row; });
                for (size_t i = 0; i < labels.size();)
                {
                    size_t j = i; bool alike = true;                                        // the figures at one place: the same on every row of the piece?
                    while (j < labels.size() && labels[j].x == labels[i].x) { alike = alike && std::abs (labels[j].db - labels[i].db) < 0.05f; ++j; }
                    const bool once = alike && rowsHere >= 2 && (int) (j - i) == rowsHere;
                    for (size_t k = i; k < (once ? i + 1 : j); ++k)
                    {
                        const auto& L = labels[k];
                        if (pointSays (ed, tracks[(size_t) L.row].id, L.x, L.db, rate)) continue;   // (4.2.29: a point of a volume change there says the same itself)
                        const juce::String text = (L.db <= -99.0f ? juce::String ("off") : std::abs (L.db) < 0.05f ? juce::String ("0 dB") : (L.db > 0.0f ? "+" : "") + juce::String (L.db, 1) + " dB")
                                                  + (once ? ", all tracks" : "");
                        const int w = juce::GlyphArrangement::getStringWidthInt (font, text) + 8, rowTop = top + L.row * rowH;
                        auto box = juce::Rectangle<int> (L.x + 4, (int) L.y - 16, w, 13);
                        if (box.getY() < rowTop + 1) box.setY ((int) L.y + 3);
                        if (box.getX() < labelRight[(size_t) L.row] + 3) continue;
                        labelRight[(size_t) L.row] = box.getRight();
                        g.setColour (juce::Colours::black.withAlpha (0.62f)); g.fillRoundedRectangle (box.toFloat(), 3.0f);
                        g.setColour (bright); g.setFont (font); g.drawText (text, box, juce::Justification::centred, false);
                        if (labelLog != nullptr) labelLog->add (text);                     // (for tools/fit-check)
                    }
                    i = j;
                }
            }
        };
        pieces (ed.regions, true);
        pieces (ed.overdubs, false);
    }
    // ------------------------------------------------------------------------------------------------ 4.2.25: the points of a volume change
    /** How far from the middle of its row a level is drawn, -1 (the bottom edge) .. 1 (the top): 0 dB in the middle, 12 dB either way over four
        fifths of the room - nearly as fine as it was - and what lies beyond in the last fifth: up to +36 dB (the most a change may be), down
        to -48 dB, with "off" on the edge itself. Until 4.2.25 everything past 12 dB lay ON the edge: a point at -12 dB - the change in the
        picture that asked for the points - could not have been seen to go any lower. */
    static float levelFrac (float db) noexcept
    {
        if (db <= -99.0f) return -1.0f;
        const float a = std::abs (db), f = a <= 12.0f ? a / 12.0f * 0.8f : 0.8f + juce::jmin (1.0f, (a - 12.0f) / 36.0f) * 0.2f;
        return db < 0.0f ? -juce::jmin (f, 0.99f) : f;
    }
    /** ... and back: the level that is drawn that far from the middle (the bottom edge: off). */
    static float levelOfFrac (float f) noexcept
    {
        if (f <= -0.995f) return VolumeArea::kOff;
        const float a = juce::jmin (1.0f, std::abs (f));
        const float db = a <= 0.8f ? a / 0.8f * 12.0f : 12.0f + (a - 0.8f) / 0.2f * 36.0f;
        return f < 0.0f ? -juce::jmin (db, 47.5f) : juce::jmin (db, kVolumeChangeMaxDb);
    }
    float levelReach() const noexcept { return (float) rowH * 0.5f - 4.0f; }
    float levelY (int row, float db) const noexcept { return (float) (bandH() + row * rowH) + (float) rowH * 0.5f - levelFrac (db) * levelReach(); }
    float levelAtY (int row, float y) const noexcept { return levelOfFrac (((float) (bandH() + row * rowH) + (float) rowH * 0.5f - y) / juce::jmax (1.0f, levelReach())); }
    static constexpr int kPointReach = 6, kLineReach = 4;                // how near the mouse must be to a point / to the line between two (pixels)

    /** What a track plays at timeline sample t, in dB, WITHOUT one volume change: the level of the piece there (the main pieces, then the
        overdubs) and the other changes over it. That change's own level is added to this - which is where its points are drawn. */
    float levelUnder (const EditDef& ed, const juce::Uuid& track, juce::int64 t, const juce::Uuid& exceptArea) const
    {
        float lin = 1.0f;
        auto in = [&] (const std::vector<EditRegion>& list)
        {
            for (auto& r : list)
                if (t >= r.startSample && t < r.endSample())
                    for (size_t f = 0; f < r.files.size(); ++f)
                        if (r.files[f].trackId == track) { lin = r.levelAt (f, t - r.startSample); return true; }
            return false;
        };
        if (! in (ed.regions)) in (ed.overdubs);
        for (auto& a : ed.areas)
        {
            if (a.id == exceptArea || a.fade != 0 || t < a.from || t >= a.to) continue;
            if (a.drawn()) { if (const auto* sh = a.shapeOf (track)) lin *= VolumeArea::gainOf (*sh, t); }
            else { AreaGain x; if (a.gainFor (track, juce::jmax (1.0, ed.sampleRate), x)) lin *= x.at (t); }
        }
        return juce::jmax (-100.0f, juce::Decibels::gainToDecibels (lin, -100.0f));
    }
    /** The level a point is drawn at: its own, on top of what lies under its change there. */
    float pointShownDb (const EditDef& ed, const VolumeArea& a, const juce::Uuid& track, const VolumeArea::Point& p) const
    {
        return p.db <= VolumeArea::kOff ? -100.0f : juce::jmax (-100.0f, levelUnder (ed, track, p.at, a.id) + p.db);
    }
    /** A point of a volume change under the mouse, or the change's line between two of its points (index -1: a click there makes a point). */
    struct PointHit { juce::Uuid areaId, track; int row = -1, index = -1, key = 0; juce::int64 at = 0; };
    std::optional<PointHit> areaPointAt (const EditDef& ed, juce::Point<int> pos, double rate) const
    {
        if (rowH < 18 || ed.areas.empty() || pos.y < bandH() || pos.x <= viewport.getViewPositionX() + kNameW) return std::nullopt;
        const int row = (pos.y - bandH()) / juce::jmax (1, rowH);
        const auto rt = rowTracks();
        if (! juce::isPositiveAndBelow (row, (int) rt.size()) || ! isTrackRow (row)) return std::nullopt;
        const auto track = rt[(size_t) row].id;
        const auto t = (juce::int64) std::llround ((double) (pos.x - kNameW) / pixelsPerSecond * rate);
        std::optional<PointHit> best; int bestD = 1 << 30;
        for (auto& a : ed.areas)
        {
            if (a.fade != 0 || pos.x < xOf ((double) a.from / rate) - kPointReach || pos.x > xOf ((double) a.to / rate) + kPointReach) continue;
            const auto pts = a.pointsOf (track, rate);
            if (pts.size() < 2) continue;
            for (size_t i = 0; i < pts.size(); ++i)
            {
                const int px = xOf ((double) pts[i].at / rate), py = juce::roundToInt (levelY (row, pointShownDb (ed, a, track, pts[i])));
                const int d = juce::jmax (std::abs (pos.x - px), std::abs (pos.y - py));
                if (d <= kPointReach && d < bestD) { bestD = d; best = PointHit { a.id, track, row, (int) i, pts[i].key, pts[i].at }; }
            }
            if (! best && t > pts.front().at && t < pts.back().at)                      // on its line (a point of another change within reach still wins)
            {
                const float own = VolumeArea::gainOf (pts, t);
                const float shown = own <= 1.0e-5f ? -100.0f : juce::jmax (-100.0f, levelUnder (ed, track, t, a.id) + juce::Decibels::gainToDecibels (own, -100.0f));
                if (std::abs ((float) pos.y - levelY (row, shown)) <= (float) kLineReach) best = PointHit { a.id, track, row, -1, 0, t };
            }
        }
        return best;
    }
    /** A point's own amount as its label says it (4.2.29): "+8.0 dB", "0 dB", "-6.0 dB", "off". */
    static juce::String pointAmountText (float db)
    {
        if (db <= VolumeArea::kOff) return "off";
        if (std::abs (db) < 0.05f) return "0 dB";
        return (db > 0.0f ? "+" : "") + juce::String (db, 1) + " dB";
    }
    /** A small square at every point of every volume change, on the level line of the track it belongs to (a plain change: its four corners),
        with its amount beside it (4.2.29). The one in the hand is larger and white, and says what it is at and when. */
    void paintAreaPoints (juce::Graphics& g, const EditDef& ed, const std::vector<TrackDef>& tracks, double rate, juce::Rectangle<int> clip) const
    {
        if (rowH < 18 || tracks.empty() || ed.areas.empty()) return;
        const auto bright = juce::Colour (0xff5fe8dc);
        // 4.2.29 (asked for on 20 December 2026: "I'd like all the automation dots to always display the amount at that point"): every point
        // says its own amount beside it, small - the first point of a track's change on its left, the last on its right, one at the end of a
        // level part on its left (over that part) and the rest on their right; above the point when the row has room, else below. Two never lie
        // over each other: an amount other than 0 dB is placed first, so a corner's "0 dB" gives way to it. Laid out over the whole width, not
        // just the part being painted, so a part painted again looks the same as the whole.
        struct Amount { int row; juce::Rectangle<int> box; juce::String text; bool zero; };
        std::vector<Amount> amounts;
        const juce::Font tiny (juce::FontOptions (9.5f, juce::Font::bold));
        for (auto& a : ed.areas)
        {
            if (a.fade != 0 || xOf ((double) a.to / rate) + 60 < kNameW || xOf ((double) a.from / rate) - 60 > getWidth()) continue;
            for (int row = 0; row < (int) tracks.size(); ++row)
            {
                const auto& id = tracks[(size_t) row].id;
                const auto pts = a.pointsOf (id, rate);
                for (size_t i = 0; i < pts.size(); ++i)
                {
                    const auto& p = pts[i];
                    const float x = (float) xOf ((double) p.at / rate), y = levelY (row, pointShownDb (ed, a, id, p));
                    const bool held = pointDrag.on && pointDrag.areaId == a.id && (p.key == pointDrag.key || (pointDrag.key2 != 0 && p.key == pointDrag.key2))
                                      && (pointDrag.all || pointDrag.track == id);
                    if (x + 8 >= (float) clip.getX() && x - 8 <= (float) clip.getRight())
                    {
                        const float h = held ? 4.5f : 3.0f;
                        g.setColour (juce::Colours::black.withAlpha (0.8f)); g.fillRect (x - h - 1.0f, y - h - 1.0f, 2.0f * h + 2.0f, 2.0f * h + 2.0f);
                        g.setColour (held ? juce::Colours::white : bright); g.fillRect (x - h, y - h, 2.0f * h, 2.0f * h);
                    }
                    if (held && pointDrag.track == id)                                    // what the one in the hand is at: its level and its time
                    {
                        const juce::String text = pointDrag.key2 != 0 ? pointAmountText (p.db) + (pointDrag.all && p.key == pointDrag.key ? "   all tracks" : "")      // (4.6.0, a stretch: each end says its level)
                                                : pointAmountText (p.db) + "   " + formatTimeShort ((double) p.at / rate, 2) + (pointDrag.all ? "   all tracks" : "");
                        const juce::Font font (juce::FontOptions (11.0f, juce::Font::bold));
                        const int w = juce::GlyphArrangement::getStringWidthInt (font, text) + 10;
                        auto box = juce::Rectangle<int> ((int) x + 9, (int) y - 20, w, 15);
                        if (box.getY() < bandH() + row * rowH + 1) box.setY ((int) y + 7);
                        if (box.getRight() > clip.getRight() - 2) box.setX ((int) x - 9 - w);
                        g.setColour (juce::Colours::black.withAlpha (0.8f)); g.fillRoundedRectangle (box.toFloat(), 3.0f);
                        g.setColour (juce::Colours::white); g.setFont (font); g.drawText (text, box, juce::Justification::centred, false);
                        amounts.push_back ({ row, box, {}, false });                      // (the small ones keep clear of it)
                        continue;
                    }
                    if (held) continue;
                    const juce::String text = pointAmountText (p.db);
                    const int tw = juce::GlyphArrangement::getStringWidthInt (tiny, text) + 6, rowTop = bandH() + row * rowH;
                    const bool left = i == 0 || (i + 1 < pts.size() && std::abs (pts[i - 1].db - p.db) < 0.05f);
                    juce::Rectangle<int> box (left ? juce::roundToInt (x) - 5 - tw : juce::roundToInt (x) + 5, juce::roundToInt (y) - 14, tw, 11);
                    if (box.getY() < rowTop + 1) box.setY (juce::roundToInt (y) + 4);
                    amounts.push_back ({ row, box, text, std::abs (p.db) < 0.05f });
                }
            }
        }
        // place them: the one in the hand first, then the amounts, then the 0 dB corners; one that would lie over one already placed is left out
        std::stable_sort (amounts.begin(), amounts.end(), [] (const Amount& u, const Amount& v)
                          { const int pu = u.text.isEmpty() ? 0 : u.zero ? 2 : 1, pv = v.text.isEmpty() ? 0 : v.zero ? 2 : 1; return pu < pv; });
        std::vector<const Amount*> placed;
        for (auto& m : amounts)
        {
            bool free = m.box.getX() >= kNameW;
            for (auto* q : placed) if (q->row == m.row && q->box.expanded (2, 0).intersects (m.box)) { free = false; break; }
            if (! free) continue;
            placed.push_back (&m);
            if (m.text.isEmpty() || ! m.box.intersects (clip)) continue;
            g.setColour (juce::Colours::black.withAlpha (0.62f)); g.fillRoundedRectangle (m.box.toFloat(), 2.5f);
            g.setColour (bright); g.setFont (tiny); g.drawText (m.text, m.box, juce::Justification::centred, false);
            if (labelLog != nullptr) labelLog->add ("point " + m.text);
        }
    }
    /** The mouse went down on a point, or on the line (then the point is made there: on this track, or with Alt on every track of the change
        whose line is there). A plain change gets its corners as points first (VolumeArea::makeDrawn: no sound changes). False: nothing to hold. */
    bool beginPointDrag (EditDef& ed, const PointHit& h, const juce::MouseEvent& e, double rate)
    {
        auto* a = ed.findArea (h.areaId);
        if (a == nullptr) return false;
        if (app.isPlaying()) app.stopPlayback();                                         // (as a fade's corner: what plays was made before this)
        pointDrag = {}; pointDrag.before = *a;
        const bool all = e.mods.isAltDown();
        a->makeDrawn (rate);
        int key = h.key;
        if (h.index < 0)
        {
            key = all ? a->addPointAll (h.at, rate) : 0;
            if (key == 0) if (const int i = a->addPoint (h.track, h.at, rate); i >= 0) key = (*a->shapeOf (h.track))[(size_t) i].key;
            if (key == 0) { *a = pointDrag.before; return false; }
            pointDrag.added = true;
        }
        const int idx = a->indexOfKey (h.track, key);
        if (idx < 0) { *a = pointDrag.before; return false; }
        pointDrag.on = true; pointDrag.all = all; pointDrag.areaId = h.areaId; pointDrag.track = h.track; pointDrag.key = key; pointDrag.row = h.row;
        pointDrag.base = *a;
        pointDrag.shown0 = pointShownDb (ed, *a, h.track, (*a->shapeOf (h.track))[(size_t) idx]);
        if (pointDrag.added) app.project.markDirty();
        repaint();
        return true;
    }
    /** 4.6.0: the mouse went down, with Ctrl, on a change's line between two of its points: both are taken hold of, to go up or down together
        (dragPointTo). A plain change gets its corners as points first, as for one point. False - nothing to hold: the line there runs between
        the change's first and last point only (they have no level of their own), or the change has gone. */
    bool beginStretchDrag (EditDef& ed, const PointHit& h, const juce::MouseEvent& e, double rate)
    {
        auto* a = ed.findArea (h.areaId);
        if (a == nullptr) return false;
        const auto before = *a;
        a->makeDrawn (rate);
        const auto* sh = a->shapeOf (h.track);
        int i = -1;
        if (sh != nullptr) for (size_t k = 0; k + 1 < sh->size(); ++k) if (h.at >= (*sh)[k].at && h.at <= (*sh)[k + 1].at) { i = (int) k; break; }
        if (i < 0 || (i == 0 && i + 2 == (int) sh->size())) { *a = before; return false; }
        if (app.isPlaying()) app.stopPlayback();                                         // (as for one point: what plays was made before this)
        pointDrag = {}; pointDrag.before = before;
        pointDrag.on = true; pointDrag.all = e.mods.isAltDown(); pointDrag.areaId = h.areaId; pointDrag.track = h.track; pointDrag.row = h.row;
        pointDrag.key = (*sh)[(size_t) i].key; pointDrag.key2 = (*sh)[(size_t) i + 1].key;
        pointDrag.base = *a;
        const float own = VolumeArea::gainOf (*sh, h.at);                                // the line's level under the mouse, as it is drawn
        pointDrag.shown0 = own <= 1.0e-5f ? -100.0f : juce::jmax (-100.0f, levelUnder (ed, h.track, h.at, a->id) + juce::Decibels::gainToDecibels (own, -100.0f));
        repaint();
        return true;
    }
    /** The point goes with the mouse: along in time (never past the points either side of it) and up or down in level, as far as it is drawn
        from where it was taken hold of - on its own track, or (Alt) on every track of the change, each by the same time and the same dB.
        Nothing moves for the first 3 pixels either way, so a level can be changed without the time, and the time without the level. Shift: a
        fifth of the way, for fine work. The first and the last point move in time only. */
    void dragPointTo (EditDef& ed, const juce::MouseEvent& e, double rate)
    {
        auto* a = ed.findArea (pointDrag.areaId);
        if (a == nullptr) { pointDrag = {}; return; }
        const bool fine = e.mods.isShiftDown();
        auto past = [fine] (int d) { const float v = d > 3 ? (float) (d - 3) : d < -3 ? (float) (d + 3) : 0.0f; return fine ? v * 0.2f : v; };
        const bool stretch = pointDrag.key2 != 0;                                        // (4.6.0: two points, up or down only)
        const float dx = stretch ? 0.0f : past (e.getDistanceFromDragStartX()), dy = past (e.getDistanceFromDragStartY());
        if (dx == 0.0f && dy == 0.0f && ! pointDrag.moved) return;
        pointDrag.moved = true;
        const auto dAt = (juce::int64) std::llround ((double) dx / pixelsPerSecond * rate);
        float dDb = 0.0f; bool off = false;
        if (dy != 0.0f)
        {
            const float now = levelAtY (pointDrag.row, levelY (pointDrag.row, pointDrag.shown0) + dy);
            off = now <= VolumeArea::kOff;
            dDb = now - juce::jmax (-48.0f, pointDrag.shown0);
        }
        *a = pointDrag.base;
        auto moveKey = [&] (const juce::Uuid& track, int key)
        {
            const int i = pointDrag.base.indexOfKey (track, key);
            if (i < 0) return;
            const auto bp = (*pointDrag.base.shapeOf (track))[(size_t) i];
            float v = bp.db;
            if (dy != 0.0f)
            {
                v = std::round ((juce::jmax (-48.0f, bp.db) + dDb) * 10.0f) / 10.0f;      // (in tenths of a dB)
                if (v < -47.45f || (off && track == pointDrag.track && ! stretch)) v = VolumeArea::kOff;
            }
            a->movePoint (track, i, bp.at + dAt, v);
        };
        auto moveOn = [&] (const juce::Uuid& track)
        {
            // (a stretch on another track of the change: only where that track has BOTH its points - the ones the tracks were given together)
            if (stretch && (pointDrag.base.indexOfKey (track, pointDrag.key) < 0 || pointDrag.base.indexOfKey (track, pointDrag.key2) < 0)) return;
            moveKey (track, pointDrag.key);
            if (stretch) moveKey (track, pointDrag.key2);
        };
        if (pointDrag.all) { std::vector<juce::Uuid> ids; for (auto& sh : pointDrag.base.shapes) ids.push_back (sh.first); for (auto& id : ids) moveOn (id); }
        else moveOn (pointDrag.track);
        app.project.markDirty(); repaint();
    }
    /** The mouse let go: one undo step for the whole drag. A click on a point that moved nothing leaves the change as it was (a plain one stays
        plain); a track whose points are all back at 0 dB is no longer part of the change, and a change with no track left is gone. */
    void endPointDrag()
    {
        const auto d = pointDrag; pointDrag = {};
        auto* ed = edit();
        auto* a = ed != nullptr ? ed->findArea (d.areaId) : nullptr;
        const bool changed = d.added || d.moved;
        if (a != nullptr)
        {
            if (! changed) *a = d.before;
            else { a->tidy(); if (a->isEmpty()) ed->areas.erase (ed->areas.begin() + (a - ed->areas.data())); }
        }
        if (changed) app.project.changed();
        repaint();
    }
    /** What is done to a point from its menu, or from the box its level is typed into: 'what' 1 - taken away on its track, 2 - on every track,
        3 - its level set to 'db', 4 - the whole change back to its plain shape, 6 - the whole change taken away. One undo step. */
    void changePoint (const PointHit& h, int what, float db = 0.0f)
    {
        auto* ed = edit();
        auto* a = ed != nullptr ? ed->findArea (h.areaId) : nullptr;
        if (a == nullptr) return;
        const double rate = juce::jmax (1.0, ed->sampleRate);
        if (what == 6) { ed->areas.erase (ed->areas.begin() + (a - ed->areas.data())); app.project.changed(); repaint(); return; }
        if (what == 4) { a->makePlain(); if (a->isEmpty()) ed->areas.erase (ed->areas.begin() + (a - ed->areas.data())); app.project.changed(); repaint(); return; }
        a->makeDrawn (rate);
        if (what == 3) { if (const int i = a->indexOfKey (h.track, h.key); i >= 0) a->movePoint (h.track, i, (*a->shapeOf (h.track))[(size_t) i].at, db); }
        else
        {
            std::vector<juce::Uuid> ids;
            if (what == 2) for (auto& sh : a->shapes) ids.push_back (sh.first); else ids.push_back (h.track);
            for (auto& id : ids) a->removePoint (id, a->indexOfKey (id, h.key));
        }
        a->tidy();
        if (a->isEmpty()) ed->areas.erase (ed->areas.begin() + (a - ed->areas.data()));
        app.project.changed(); repaint();
    }
    /** Double-click a point (or "Type its level..." in its menu): its level typed in, in dB ("-inf" or "off": silent). */
    void askPointLevel (const PointHit& h)
    {
        auto* ed = edit();
        const auto* a = ed != nullptr ? ed->findArea (h.areaId) : nullptr;
        if (a == nullptr) return;
        const auto pts = a->pointsOf (h.track, juce::jmax (1.0, ed->sampleRate));
        if (! juce::isPositiveAndBelow (h.index, (int) pts.size())) return;
        if (h.index == 0 || h.index + 1 == (int) pts.size()) { showVolumeArea (app, editId, h.areaId); return; }     // (where it begins and ends: no level of its own - a double-click there opens the adjustment, as it always did)
        const float was = pts[(size_t) h.index].db;
        auto* aw = new juce::AlertWindow ("Level of this point", app.project.nodeName (h.track) + ": dB against the level round the adjustment (0 = no change, -inf = silent).",
                                          juce::MessageBoxIconType::NoIcon, place::anchor());
        aw->addTextEditor ("db", was <= VolumeArea::kOff ? juce::String ("-inf") : juce::String (was, 1));
        aw->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<EditTimeline> safe (this);
        const auto hit = h;
        aw->enterModalState (true, juce::ModalCallbackFunction::create ([aw, safe, hit] (int res)
        {
            const auto text = aw->getTextEditorContents ("db").trim().replaceCharacter (',', '.').upToFirstOccurrenceOf ("d", false, true).trim();
            delete aw;
            if (res != 1 || safe == nullptr || text.isEmpty()) return;
            const bool silent = text.containsIgnoreCase ("inf") || text.equalsIgnoreCase ("off");
            if (! silent && ! text.containsOnly ("+-0123456789.")) { safe->app.setNotice ("\"" + text + "\" is not a level: the point is as it was."); return; }
            safe->changePoint (hit, 3, silent ? VolumeArea::kOff : (float) text.getDoubleValue());
        }));
    }
    /** Right-click on a point. */
    void showPointMenu (const PointHit& h)
    {
        auto* ed = edit();
        const auto* a = ed != nullptr ? ed->findArea (h.areaId) : nullptr;
        if (a == nullptr) return;
        const auto pts = a->pointsOf (h.track, juce::jmax (1.0, ed->sampleRate));
        const bool inner = h.index > 0 && h.index + 1 < (int) pts.size();
        int tracksOn = 0; for (auto& d : a->db) if (a->touches (d.first)) ++tracksOn;
        juce::PopupMenu m;
        m.addSectionHeader ("Volume adjustment: " + app.project.nodeName (h.track));
        m.addItem (1, "Remove this point", inner);
        m.addItem (2, "Remove this point on every track", inner && tracksOn > 1);
        m.addItem (3, "Type its level...", inner);
        m.addSeparator();
        m.addItem (4, "Back to the plain shape (takes the points away)", a->drawn());
        m.addItem (5, "Change this volume adjustment...");
        m.addItem (6, "Remove this volume adjustment");
        juce::Component::SafePointer<EditTimeline> safe (this);
        const auto hit = h; auto* appPtr = &app; const auto eid = editId;
        m.showMenuAsync (juce::PopupMenu::Options(), [safe, hit, appPtr, eid] (int r)
        {
            if (r == 0 || safe == nullptr) return;
            if (r == 3) safe->askPointLevel (hit);
            else if (r == 5) showVolumeArea (*appPtr, eid, hit.areaId);
            else safe->changePoint (hit, r);
        });
    }
    /** For the small-screen check (4.2.25): a -12 dB change over the middle of the edit's first two tracks, worked on with the events a hand
        would send - a corner of one track dragged (that track only), the same with Alt (both tracks, by the same amount), a click on the line (a
        point there, no level changed), a click on a point (nothing), a point taken away - and what came of each written to the log. */
    void checkPoints()
    {
        auto* ed = edit();
        const auto rt = rowTracks();
        if (ed == nullptr || ed->regions.empty() || ed->sampleRate <= 0.0 || rt.size() < 2 || rowH < 18) { juce::Logger::writeToLog ("check: volume points - WRONG: no edit with two track rows to try them on"); return; }
        const double rate = ed->sampleRate;
        const auto len = ed->lengthSamples();
        const auto tA = rt[0].id, tB = rt[1].id;
        ed->areas.clear();
        { VolumeArea a; a.id = juce::Uuid(); a.from = len * 3 / 10; a.to = len * 7 / 10; a.fadeIn = a.fadeOut = (double) len / rate * 0.05; a.setDb (tA, -12.0f); a.setDb (tB, -12.0f); ed->areas.push_back (a); }
        const auto id = ed->areas[0].id;
        auto A = [&] () -> VolumeArea& { return *ed->findArea (id); };
        const int visW = juce::jmax (100, viewport.getMaximumVisibleWidth() - kNameW);
        pixelsPerSecond = juce::jlimit (1.0, 800.0, (double) visW / juce::jmax (0.5, (double) len / rate));      // (the whole edit in view)
        updateSize(); viewport.setViewPosition (0, viewport.getViewPositionY());
        auto ev = [this] (juce::Point<int> at, juce::Point<int> down, bool alt)
        {
            const auto now = juce::Time::getCurrentTime();
            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(), juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier | (alt ? juce::ModifierKeys::altModifier : 0)),
                                     juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
                                     juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY, this, this, now, down.toFloat(), now, 1, at != down);
        };
        auto drag = [&] (juce::Point<int> from, int dx, int dy, bool alt)
        {
            mouseDown (ev (from, from, alt));
            if (dx != 0 || dy != 0) { mouseDrag (ev (from.translated (dx / 2, dy / 2), from, alt)); mouseDrag (ev (from.translated (dx, dy), from, alt)); }
            mouseUp (ev (from.translated (dx, dy), from, alt));
        };
        auto at = [&] (int row, int index)                                              // where a point of a row's track is drawn
        {
            const auto pts = A().pointsOf (rt[(size_t) row].id, rate);
            const auto& p = pts[(size_t) juce::jlimit (0, (int) pts.size() - 1, index)];
            return juce::Point<int> (xOf ((double) p.at / rate), juce::roundToInt (levelY (row, pointShownDb (*ed, A(), rt[(size_t) row].id, p))));
        };
        auto pt = [&] (const juce::Uuid& t, int index) { const auto pts = A().pointsOf (t, rate); return pts[(size_t) juce::jlimit (0, (int) pts.size() - 1, index)]; };
        auto say = [] (const juce::String& did, bool ok) { juce::Logger::writeToLog ("check: volume points - " + did + (ok ? ": as it should be" : ": WRONG")); };
        const auto pieces = ed->regions.size(); const double head = ed->playheadSeconds;
        bool scale = true;                                                               // the scale the levels are drawn on, there and back
        for (float db : { -45.0f, -30.0f, -12.0f, -6.0f, 0.0f, 3.0f, 12.0f, 20.0f, 36.0f }) scale = scale && std::abs (levelOfFrac (levelFrac (db)) - db) < 0.05f;
        say ("the scale of the level line: 12 dB at " + juce::String (levelFrac (12.0f), 2) + " of the way to the edge, -48 dB just short of it, off on it; a level there and back is the same",
             scale && levelOfFrac (-1.0f) == VolumeArea::kOff && levelFrac (-100.0f) == -1.0f && levelFrac (-12.0f) > -0.81f && levelFrac (-30.0f) < levelFrac (-12.0f));
        // a click on a corner: nothing - the change stays plain
        drag (at (0, 1), 0, 0, false);
        say ("a click on a corner: nothing changed (still a plain change)", ! A().drawn() && A().dbOf (tA) == -12.0f);
        // one track's corner dragged: later and higher, that track only
        const auto a1 = pt (tA, 1), b1 = pt (tB, 1);
        const int dx = juce::jmax (12, xOf ((double) pt (tA, 2).at / rate) - xOf ((double) a1.at / rate)) / 4;
        const int up = juce::jmax (6, (int) (levelReach() * 0.3f));
        drag (at (0, 1), dx + 3, -(up + 3), false);
        const auto a1n = pt (tA, 1), b1n = pt (tB, 1);
        const float under = levelUnder (*ed, tA, a1.at, id);                                 // (the piece's own level there: the point is drawn on top of it)
        const float want = levelAtY (0, levelY (0, under - 12.0f) - (float) up) - under;
        say ("a corner of the first track dragged " + juce::String (dx) + " px later and " + juce::String (up) + " px up: " + juce::String ((double) (a1n.at - a1.at) / rate, 2) + " s later, at "
             + juce::String (a1n.db, 1) + " dB (" + juce::String (want, 1) + " is where the mouse went); the second track's as it was (" + juce::String (b1n.db, 1) + " dB)",
             A().drawn() && std::abs (xOf ((double) a1n.at / rate) - xOf ((double) a1.at / rate) - dx) <= 1 && std::abs (a1n.db - want) <= 0.11f && a1n.db > -11.9f && b1n.at == b1.at && b1n.db == b1.db);
        // Alt + drag on the second track's third corner: both tracks, the same time and the same dB
        const auto a2 = pt (tA, 2), b2 = pt (tB, 2);
        drag (at (1, 2), -(dx + 3), -(up + 3), true);
        const auto a2n = pt (tA, 2), b2n = pt (tB, 2);
        say ("Alt + drag on the second track's third corner, " + juce::String (dx) + " px earlier and " + juce::String (up) + " px up: both tracks " + juce::String ((double) (b2.at - b2n.at) / rate, 2)
             + " s earlier, to " + juce::String (b2n.db, 1) + " and " + juce::String (a2n.db, 1) + " dB",
             b2n.at < b2.at && a2n.at - a2.at == b2n.at - b2.at && std::abs ((a2n.db - a2.db) - (b2n.db - b2.db)) < 0.051f && b2n.db > b2.db + 1.0f);
        // a click on the line between two points: a point there, on that track, and nothing heard of it
        {
            const auto mid = (pt (tA, 1).at + pt (tA, 2).at) / 2;
            const float before = ed->areaGainAt (tA, mid), beforeEarly = ed->areaGainAt (tA, (pt (tA, 0).at + pt (tA, 1).at) / 2);
            const float own = VolumeArea::gainOf (A().pointsOf (tA, rate), mid);
            const juce::Point<int> on (xOf ((double) mid / rate), juce::roundToInt (levelY (0, levelUnder (*ed, tA, mid, id) + juce::Decibels::gainToDecibels (own, -100.0f))));
            const auto nA = A().pointsOf (tA, rate).size(), nB = A().pointsOf (tB, rate).size();
            drag (on, 0, 0, false);
            say ("a click on the first track's line between two points: " + juce::String ((int) (A().pointsOf (tA, rate).size() - nA)) + " new point there, the second track's as they were, the level there as it was",
                 A().pointsOf (tA, rate).size() == nA + 1 && A().pointsOf (tB, rate).size() == nB && std::abs (ed->areaGainAt (tA, mid) - before) < 1.0e-3f
                 && std::abs (ed->areaGainAt (tA, (pt (tA, 0).at + pt (tA, 1).at) / 2) - beforeEarly) < 1.0e-4f);
            // ... dragged down past the bottom of the row: off
            drag (at (0, 2), 0, rowH, false);
            say ("that point dragged down past the edge of the row: " + (pt (tA, 2).db <= VolumeArea::kOff ? juce::String ("off") : juce::String (pt (tA, 2).db, 1) + " dB"), pt (tA, 2).db <= VolumeArea::kOff && ed->areaGainAt (tA, mid) == 0.0f);
            // ... and taken away again (as its menu does)
            const auto pts = A().pointsOf (tA, rate);
            changePoint ({ id, tA, 0, 2, pts[2].key, pts[2].at }, 1);
            say ("that point taken away: the first track has " + juce::String ((int) A().pointsOf (tA, rate).size()) + " points again", A().pointsOf (tA, rate).size() == nA);
        }
        // Alt + click on the line: a point on every track
        {
            const auto mid = (pt (tB, 1).at + pt (tB, 2).at) / 2;
            const float own = VolumeArea::gainOf (A().pointsOf (tB, rate), mid);
            const juce::Point<int> on (xOf ((double) mid / rate), juce::roundToInt (levelY (1, levelUnder (*ed, tB, mid, id) + juce::Decibels::gainToDecibels (own, -100.0f))));
            const auto wasA = A().pointsOf (tA, rate), wasB = A().pointsOf (tB, rate);
            drag (on, 0, 0, true);
            const auto pa = A().pointsOf (tA, rate), pb = A().pointsOf (tB, rate);
            bool together = false;                                                       // a point new to each track, at one time and with one number
            for (auto& x : pa)
            {
                bool isNew = true; for (auto& o : wasA) isNew = isNew && o.key != x.key;
                if (isNew) for (auto& y : pb) { bool newB = true; for (auto& o : wasB) newB = newB && o.key != y.key; together = together || (newB && y.key == x.key && y.at == x.at && std::abs (xOf ((double) x.at / rate) - on.x) <= 1); }
            }
            say ("Alt + click on the second track's line: " + juce::String ((int) (pa.size() - wasA.size())) + " new point on the first track and " + juce::String ((int) (pb.size() - wasB.size()))
                 + " on the second, at the same time", pa.size() == wasA.size() + 1 && pb.size() == wasB.size() + 1 && together);
        }
        say ("through all of it: the pieces and the playhead as they were", ed->regions.size() == pieces && ed->playheadSeconds == head && ed->areas.size() == 1);
        app.project.changed();
        repaint();
    }

    /** 3.18.5: a volume change, as the double-click and the right-click menu open it: the piece it is in, where, and its group. */
    struct GainHit { juce::Uuid regionId; juce::int64 at = 0; juce::String group; juce::Uuid areaId = juce::Uuid::null(); };     // (3.50.0: areaId - a volume area of the edit; the rest: a change from before, in a piece)
    /** 3.45.0: one volume change as it is drawn - a lone change, or every point of a "between the 1/2 marks" change (its group, across pieces): where it
        starts (x0) and ends (x1: a lone change - the next change in its piece that moves one of the same tracks, or the piece's end; a group - the end of
        its glide back), the boxes round the rows of the tracks it moves (a run of neighbouring rows is one box: tracks 2, 3 and 7 are two boxes), and
        its points (a triangle where it starts and where its glide back starts; a piece the area only carries on into has no triangle). Changes Fermata
        keeps up to date itself ("normalise volume over next take") and the level a piece starts with are left out. */
    struct GainUnit
    {
        struct Point { int x = 0, glide = 0; bool triangle = true; };
        GainHit hit; int x0 = 0, x1 = 0;
        std::vector<Point> points; std::vector<juce::Rectangle<int>> boxes;
    };
    /** 3.51.0 (asked for on 10 November 2026: "that whole section on the orange track should be encircled"): a volume change made before 3.50.0 was
        written into the pieces, and was drawn piece by piece - a box to the end of the piece it began in, nothing round the next pieces that
        carried it on, and another mark where a later change brought the level back. It is now DRAWN as the area it amounts to - the same
        reading the box makes when the change is opened (volumeareas::takeOutLoneChange, tried on a copy: nothing in the edit changes): one
        box from where the raise begins, through every piece that carries it, to the end of the glide that takes it back, round the tracks it
        raises. A later change that only brings it back is that box's fade out, and is not drawn on its own.
        Worked out again only when the edit has changed. */
    using OldChanges = volumeareas::LoneAreas;                               // (4.2.39: the working out is the core's, volumeareas::loneChangesAsAreas)
    mutable OldChanges oldChanges; mutable juce::uint64 oldChangesHash = 0; mutable bool oldChangesKnown = false;
    const OldChanges& oldChangesAsAreas (const EditDef& ed) const
    {
        // 4.2.39: first, whether the edit has such a change at all (a look through the pieces' changes). It has none unless its volume changes
        // were made before 3.50.0 - and then nothing more is asked. Until now the whole edit was hashed here (Project::undoHash: every piece,
        // every file's path) at EVERY drawing of the timeline, to find out that nothing had changed: also for the thin strip the playing line
        // leaves and moves to, at every refresh of the screen while the edit plays.
        if (! volumeareas::hasLoneChange (ed)) { if (oldChangesKnown) { oldChanges = {}; oldChangesKnown = false; } return oldChanges; }
        const auto h = Project::undoHash (ed);
        if (oldChangesKnown && h == oldChangesHash) return oldChanges;
        oldChangesKnown = true; oldChangesHash = h; oldChanges = volumeareas::loneChangesAsAreas (ed);
        return oldChanges;
    }
    std::vector<GainUnit> gainUnits (const EditDef& ed, const std::vector<TrackDef>& tracks, double rate) const
    {
        std::vector<GainUnit> out;
        const auto& old = oldChangesAsAreas (ed);
        const int top = bandH();
        auto rowOf = [&] (const juce::Uuid& id) { for (size_t i = 0; i < tracks.size(); ++i) if (tracks[i].id == id) return (int) i; return -1; };
        // the rows whose level the change at index i of piece r really moves (0.05 dB or more), from the level just before it
        auto movedRows = [&] (const EditRegion& r, size_t i, std::set<int>& rows)
        {
            const auto& gc = r.gains[i];
            for (size_t f = 0; f < r.files.size() && f < gc.db.size(); ++f)
            {
                const float before = juce::Decibels::gainToDecibels (r.levelAfter (f, i, gc.at), -100.0f), after = juce::jmax (-100.0f, gc.db[f]);
                if (std::abs (after - before) >= 0.05f) if (const int row = rowOf (r.files[f].trackId); row >= 0) rows.insert (row);
            }
        };
        auto boxesFor = [&] (const std::set<int>& rows, int x0, int x1)
        {
            std::vector<juce::Rectangle<int>> b;
            for (auto it = rows.begin(); it != rows.end();)
            {
                const int r0 = *it; int r1 = r0;
                for (++it; it != rows.end() && *it == r1 + 1; ++it) r1 = *it;
                b.push_back ({ x0, top + r0 * rowH + 2, juce::jmax (3, x1 - x0), (r1 - r0 + 1) * rowH - 4 });
            }
            return b;
        };
        std::map<juce::String, size_t> groups;                                          // group -> its unit in 'out'
        std::map<juce::String, std::set<int>> groupRows;
        std::map<juce::String, bool> groupHasEnd; std::map<juce::String, int> groupPieceEnd;
        auto areaUnit = [&] (const VolumeArea& a, GainHit hit)                          // a box round the tracks an area is on, from its start to its end (its fades
        {                                                                                 // shaded), a triangle where it starts and where its fade out begins
            GainUnit u; u.hit = hit;
            u.x0 = xOf ((double) a.from / rate); u.x1 = juce::jmax (u.x0 + 3, xOf ((double) a.to / rate));
            juce::int64 fin = 0, fout = 0; a.fades (rate, fin, fout);
            if (a.drawn()) fin = fout = 0;                                              // (4.2.25: drawn by hand - its glides are whatever its points make them)
            const int inPx = (int) ((double) fin / rate * pixelsPerSecond), outPx = (int) ((double) fout / rate * pixelsPerSecond);
            u.points.push_back ({ u.x0, inPx, true });
            u.points.push_back ({ u.x1 - outPx, outPx, true });
            std::set<int> rows;
            for (auto& d : a.db) if (a.touches (d.first)) if (const int row = rowOf (d.first); row >= 0) rows.insert (row);
            u.boxes = boxesFor (rows, u.x0, u.x1);
            return u;
        };
        auto look = [&] (const EditRegion& r)
        {
            for (size_t i = 0; i < r.gains.size(); ++i)
            {
                const auto& gc = r.gains[i];
                if (gc.autoNorm || (gc.group.isEmpty() && gc.at == 0 && gc.ramp == 0.0)) continue;
                if (gc.group.isEmpty())                                                   // 3.51.0: a change from before 3.50.0 is drawn as the area it amounts to
                {
                    const OldChanges::Key k { r.id, gc.at };
                    if (old.partOfAnother.count (k) != 0) continue;                     // (another one's way back: that one's fade out)
                    if (const auto it = old.areas.find (k); it != old.areas.end()) { out.push_back (areaUnit (it->second, { r.id, gc.at, {} })); continue; }
                }
                const int x = xOf ((double) (r.startSample + gc.at) / rate), gw = juce::jmax (0, (int) (gc.ramp * pixelsPerSecond));
                if (gc.group.isNotEmpty())
                {
                    auto [it, fresh] = groups.emplace (gc.group, out.size());
                    if (fresh) { GainUnit u; u.hit = { r.id, gc.at, gc.group }; u.x0 = x; u.x1 = x + gw; out.push_back (u); }
                    auto& u = out[it->second];
                    u.points.push_back ({ x, gw, gc.role != 2 });
                    u.x0 = juce::jmin (u.x0, x); u.x1 = juce::jmax (u.x1, x + juce::jmax (gw, 1));
                    if (gc.role == 3) groupHasEnd[gc.group] = true;
                    else movedRows (r, i, groupRows[gc.group]);
                    groupPieceEnd[gc.group] = juce::jmax (groupPieceEnd[gc.group], xOf ((double) r.endSample() / rate));     // (no glide back: it lasts to the end of the last piece it is in)
                    continue;
                }
                GainUnit u; u.hit = { r.id, gc.at, {} }; u.x0 = x; u.points.push_back ({ x, gw, true });
                std::set<int> rows; movedRows (r, i, rows);
                // it lasts until a later change in the piece moves one of the same tracks (or the piece ends)
                juce::int64 until = r.endSample();
                for (size_t j = i + 1; j < r.gains.size(); ++j)
                {
                    if (r.gains[j].autoNorm) continue;
                    std::set<int> later; movedRows (r, j, later);
                    bool shared = false; for (int row : later) shared = shared || rows.count (row) > 0;
                    if (shared || rows.empty()) { until = r.startSample + r.gains[j].at; break; }
                }
                u.x1 = juce::jmax (x + gw, xOf ((double) until / rate));
                u.boxes = boxesFor (rows, u.x0, u.x1);
                out.push_back (u);
            }
        };
        for (auto& r : ed.regions) look (r);
        for (auto& r : ed.overdubs) look (r);
        for (auto& [grp, idx] : groups)
        {
            if (! groupHasEnd[grp]) out[idx].x1 = juce::jmax (out[idx].x1, groupPieceEnd[grp]);
            out[idx].boxes = boxesFor (groupRows[grp], out[idx].x0, out[idx].x1);
        }
        for (auto& a : ed.areas) { if (a.fade != 0) continue; GainHit hit; hit.areaId = a.id; out.push_back (areaUnit (a, hit)); }      // 3.50.0: the volume areas (4.2.17: not the long fades)
        return out;
    }
    /** 3.18.5 (3.45.0: the triangle, or the edge of the box round the tracks it moves): the volume change under 'p', if any. */
    std::optional<GainHit> gainMarkAt (EditDef& ed, juce::Point<int> p, double rate)
    {
        if (p.x <= kNameW || p.y < bandH()) return std::nullopt;
        const int top = bandH();
        std::optional<GainHit> best; int bestDist = 1 << 30;
        for (auto& u : gainUnits (ed, rowTracks(), rate))
        {
            for (auto& pt : u.points)                                                   // the triangle at the top of the rows
                if (pt.triangle && p.y >= top && p.y <= top + 13 && std::abs (p.x - pt.x) <= 8 && std::abs (p.x - pt.x) < bestDist) { bestDist = std::abs (p.x - pt.x); best = u.hit; }
            for (auto& b : u.boxes)                                                     // the box: its left and right edges, and the glides inside it
            {
                if (p.y < b.getY() || p.y > b.getBottom()) continue;
                auto closeTo = [&] (int a, int w) { const int d = p.x < a ? a - p.x : (p.x > a + w ? p.x - a - w : 0); if (d <= 4 && d < bestDist) { bestDist = d; best = u.hit; } };     // (3.45.1: not "near", a Windows macro)
                closeTo (b.getX(), 0); closeTo (b.getRight(), 0);
                for (auto& pt : u.points) closeTo (pt.x, pt.glide);
            }
            if (u.boxes.empty() && std::abs (p.x - u.x0) <= 4 && std::abs (p.x - u.x0) < bestDist) { bestDist = std::abs (p.x - u.x0); best = u.hit; }
        }
        return best;
    }
    /** 3.49.0: the triangle of a volume change under 'p' (not the edges of its box): one click on it opens the change. */
    std::optional<GainHit> gainTriangleAt (EditDef& ed, juce::Point<int> p, double rate)
    {
        const int top = bandH();
        if (p.x <= kNameW || p.y < top || p.y > top + 13) return std::nullopt;
        std::optional<GainHit> best; int bestDist = 1 << 30;
        for (auto& u : gainUnits (ed, rowTracks(), rate))
            for (auto& pt : u.points)
                if (pt.triangle && std::abs (p.x - pt.x) <= 8 && std::abs (p.x - pt.x) < bestDist) { bestDist = std::abs (p.x - pt.x); best = u.hit; }
        return best;
    }
    /** 4.2.29: the volume change a right-click at height y, at timeline sample 'at', is inside: one on the track of that row, else any over that
        time (null: none - a long fade does not count, it has its own item). */
    juce::Uuid volumeChangeAt (const EditDef& ed, int y, juce::int64 at) const
    {
        const int row = y >= bandH() ? (y - bandH()) / juce::jmax (1, rowH) : -1;
        const auto& rt = rowTracks();
        const juce::Uuid tid = juce::isPositiveAndBelow (row, (int) rt.size()) ? rt[(size_t) row].id : juce::Uuid::null();
        for (int pass = 0; pass < 2; ++pass)
            for (auto& a : ed.areas)
                if (a.fade == 0 && at >= a.from && at < a.to && (pass == 1 || (! tid.isNull() && a.touches (tid)))) return a.id;
        return juce::Uuid::null();
    }
    void openGainChange (const GainHit& h)
    {
        if (! h.areaId.isNull()) { showVolumeArea (app, editId, h.areaId); return; }  // 3.50.0: a volume area: the one box - amounts, start, end, both fades
        if (showOldChangeAsArea (app, editId, h.regionId, h.at, h.group)) return;      // a change from before 3.50.0: read as the area it amounts to (kept as one with Done)
        if (h.group.isEmpty()) showVolumeChange (app, editId, h.regionId, h.at);       // one that cannot be an area (a piece of the overdub layer): the piece's little mixer, as before
    }

    /** Right-click on a piece: volume changes (and deleting an overdub), and the other versions of the marked part (3.5.0). */
    void showPieceMenu (const juce::MouseEvent& e, EditDef& ed, double t, double rate)
    {
        EditRegion* piece = overdubAt (ed, e.getPosition(), rate);
        const juce::int64 sample = (juce::int64) (juce::jmax (0.0, t) * rate);
        if (piece == nullptr) for (auto& r : ed.regions) if (sample >= r.startSample && sample < r.endSample()) piece = &r;
        if (piece == nullptr) return;
        selectedRegion = piece->id; selectedRegions = { piece->id }; selectedJoin = -1; repaint();
        const auto rid = piece->id; const auto eid = editId; const juce::int64 rel = juce::jlimit ((juce::int64) 0, piece->length(), sample - piece->startSample);
        const bool isOver = ed.isOverdub (rid), hasGains = ! piece->gains.empty();
        juce::PopupMenu m;
        m.addSectionHeader (piece->takeName + (isOver ? "  (overdub)" : ""));
        const int snipK = isOver ? -1 : snipNear (ed, e.getPosition(), rate);         // 3.35.0: on a snip's crossfade: glue it back together
        const juce::Uuid snipB = snipK > 0 ? ed.regions[(size_t) snipK].id : juce::Uuid::null();
        if (snipK > 0) { m.addItem (50, "Remove snip (glue it back together)"); m.addSeparator(); }
        const auto hit = gainMarkAt (ed, e.getPosition(), rate);                     // 3.18.5: on a volume change's line: change it again
        // 4.2.29 (asked for on 20 December 2026: "if I right click on the area where the volume change is, I'd like for there to be an option 'change
        // clip gain amount'"): anywhere inside a volume change (its box, over the row of a track it changes - else any change over that time), its
        // Volume adjustment box - the amounts, and the rest of the change - as a double-click on its line or a corner opens it.
        const juce::Uuid areaHere = volumeChangeAt (ed, e.y, sample);
        if (! areaHere.isNull()) m.addItem (15, "Change clip gain amount...");
        if (hit && ! (! areaHere.isNull() && hit->areaId == areaHere)) m.addItem (10, "Change this volume adjustment...");
        if (hit || ! areaHere.isNull()) m.addSeparator();
        // the area between marks 1 and 2 for all tracks or the ones chosen with Ctrl + Alt + drag
        juce::int64 rangeFrom = 0, rangeTo = 0;
        if (ed.fixIn >= 0 && ed.fixOut > ed.fixIn) { rangeFrom = (juce::int64) std::llround (ed.fixIn * rate); rangeTo = (juce::int64) std::llround (ed.fixOut * rate); }
        const bool haveRange = rangeTo > rangeFrom && ! isOver;
        m.addItem (1, "Change volume from here to next edit...");
        m.addItem (7, "Change volume between the 1/2 marks...", haveRange);
        m.addItem (2, "Change volume between fades (this take only)...");
        m.addSeparator();
        m.addItem (3, "Remove all volume changes in this piece", hasGains);
        // 4.2.17: a long fade of the edit over the place clicked can be taken off here - the way to it once a take has been added after it, when
        // the corner at the end of the edit is the new take's
        juce::Uuid longFadeId = juce::Uuid::null();
        if (! isOver)
            for (auto& a : ed.areas)
            {
                juce::int64 lf = 0, lt = 0; const juce::int64 at = piece->startSample + rel;
                if (a.fade == 0 || ! ed.longFadeSpan (a, lf, lt) || at < lf || at >= lt) continue;
                longFadeId = a.id;
                m.addItem (14, a.fade == VolumeArea::kFadeOut ? "Remove the long fade-out over this music" : "Remove the long fade-in over this music");
                break;
            }
        m.addSeparator();
        // (4.2.30: the marked part may run across edit points - offered on any piece it covers; showVersions says if it runs over a gap)
        m.addItem (9, "Find other versions of the part between the 1/2 marks...", haveRange && rangeFrom < piece->endSample() && rangeTo > piece->startSample);
        if (isOver) { m.addSeparator(); m.addItem (4, "Delete this overdub"); }
        {   // 3.76.0: an fx clip - a piece whose audio an offline change swapped in (ReTouch, Noise mode, a pitch correction, a gain box of the Mastering
            // window, audio back from RX or another program, a re-linked export): back to the recording itself. Offered when at least one of its tracks
            // remembers what it played (RegionFile::before), or - a clip from before 3.76.0 - the take still tells (Project::originalFileOf).
            int can = 0;
            for (auto& f : piece->files)
            {
                RegionFile::Before o;
                if (! f.before.empty() || (app.project.originalFileOf (ed, *piece, f, o) && (o.file != f.file || o.fileStart != f.fileStart))) ++can;
            }
            const bool looksFx = can > 0 || piece->fixIn || piece->fixOut || piece->takeName.contains (" (");
            if (looksFx && ! piece->waiting.active())
            {
                const auto word = piece->takeName.contains (" (") ? piece->takeName.fromLastOccurrenceOf (" (", false, false).upToLastOccurrenceOf (")", false, false) : juce::String();
                m.addSeparator();
                m.addItem (13, can > 0 ? "Revert to the original audio" + (word.isNotEmpty() ? "  (takes \"" + word + "\" off this clip)" : juce::String())
                                       : juce::String ("Revert to the original audio  (not known for this clip: its take has gone)"), can > 0);
            }
        }
        std::vector<juce::File> redrawFiles;                                          // the file of the track that was clicked (else every file of the piece)
        {
            const int row = e.y >= bandH() ? (e.y - bandH()) / juce::jmax (1, rowH) : -1;
            const auto& rt = rowTracks();
            const juce::Uuid tid = juce::isPositiveAndBelow (row, (int) rt.size()) ? rt[(size_t) row].id : juce::Uuid::null();
            for (auto& f : piece->files) if (f.trackId == tid) redrawFiles.push_back (f.file);
            if (redrawFiles.empty()) for (auto& f : piece->files) redrawFiles.push_back (f.file);
        }
        m.addSeparator();
        m.addItem (8, "Re-draw waveform");
        const bool inRx = piece->waiting.active() && piece->waiting.rx;
        if (inRx)                                                                     // 3.22.0 Edit in RX, 3.24.0 any linked program
        {
            const auto prog = piece->waiting.program.isNotEmpty() ? piece->waiting.program : juce::String ("iZotope RX");
            m.addSeparator();
            m.addSectionHeader ("In " + prog + "  (" + piece->waiting.name + ")");
            m.addItem (5, "Bring in what " + prog + " has saved now");
            m.addItem (11, "Open it in " + prog + " again");
            m.addItem (12, "Show the files");
            m.addItem (6, "Cancel: keep the original audio");
        }
        else if (piece->waiting.active())
        {
            m.addSeparator();
            m.addItem (5, "Re-link corrected audio  (" + piece->waiting.name + ")");
            m.addItem (6, "Stop waiting: keep the original audio");
        }
        auto* appPtr = &app;
        juce::Component::SafePointer<juce::Component> self (this);
        juce::Component::SafePointer<EditTimeline> me (this);
        m.showMenuAsync (juce::PopupMenu::Options(), [appPtr, eid, rid, rel, self, rangeFrom, rangeTo, redrawFiles, hit, me, snipB, isOver, longFadeId, areaHere] (int r)
        {
            if (r == 50)
            {
                if (me == nullptr) return;
                auto* e2 = me->edit(); const int k2 = e2 != nullptr ? e2->indexOf (snipB) : -1;
                if (k2 >= 1 && e2->isSnipJoin (k2) && me->onGlue) me->onGlue (k2);
                return;
            }
            if (r == 10) { if (hit && me != nullptr) me->openGainChange (*hit); return; }
            if (r == 15) { showVolumeArea (*appPtr, eid, areaHere); return; }       // (4.2.29: the change's own box)
            if (r == 8) { appPtr->redrawWaveforms (redrawFiles); return; }
            if (r == 9) { if (appPtr->showVersions) appPtr->showVersions (eid, self.getComponent()); return; }
            if (r == 11) { rxlink::openAgain (*appPtr, eid, rid); return; }
            if (r == 12) { rxlink::showFiles (*appPtr, eid, rid); return; }
            auto* ed2 = appPtr->project.findEdit (eid);
            auto* p2 = ed2 ? ed2->findAny (rid) : nullptr;
            if (p2 == nullptr) return;
            if (r == 1)
            {
                // 3.50.0: a volume area of the edit, from here to the end of this piece - its end, and both fades, can be changed in the box (it used to be
                // a level written into the piece, which stopped at the join whatever was wanted). A piece of the overdub layer keeps its own little
                // mixer: an area is of the timeline, and would change what lies under the overdub too.
                if (isOver) showVolumeChange (*appPtr, eid, rid, rel);
                else showNewVolumeArea (*appPtr, eid, p2->startSample + rel, p2->endSample(), false);
            }
            else if (r == 2) showVolumeChange (*appPtr, eid, rid, 0);
            else if (r == 3) { p2->gains.clear(); p2->normaliseIn = false; appPtr->project.changed(); }
            else if (r == 14)                                                         // 4.2.17
            {
                ed2->areas.erase (std::remove_if (ed2->areas.begin(), ed2->areas.end(), [&] (const VolumeArea& a) { return a.fade != 0 && a.id == longFadeId; }), ed2->areas.end());
                appPtr->project.changed();
            }
            else if (r == 7) showNewVolumeArea (*appPtr, eid, rangeFrom, rangeTo, true);
            else if (r == 5) fixtools::relinkEdit (*appPtr, eid, rid, self.getComponent());
            else if (r == 6) { p2->waiting = WaitingPiece(); appPtr->project.changed(); }
            else if (r == 4) { if (appPtr->isPlaying()) appPtr->stopPlayback(); ed2->removeOverdub (rid); appPtr->project.changed(); }
            else if (r == 13)                                                         // 3.76.0: Revert to the original audio
            {
                const auto name = p2->takeName; const int tracks = (int) p2->files.size();
                auto lookup = [appPtr, ed2] (const EditRegion& rg, const RegionFile& f, RegionFile::Before& o) { return appPtr->project.originalFileOf (*ed2, rg, f, o); };
                const int n = ed2->revertToOriginal (rid, lookup);                    // (p2 may be gone after this: the clip heals into its neighbours)
                if (n == 0) { appPtr->setNotice ("Revert to the original audio: nothing was changed - the original of \"" + name + "\" is not known."); return; }
                appPtr->project.changed();
                appPtr->setNotice ("\"" + name + "\" plays the original recording again" + (n < tracks ? " on " + juce::String (n) + " of its " + juce::String (tracks) + " tracks" : juce::String())
                                   + ". The fix's own files are still on the disk: Ctrl + Z brings it back.");
            }
        });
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
            // 4.2.8: fetched by the window's background readers - the saved outline from the Waveforms folder, or (none there) the audio itself
            // (as the take window: neither is opened here, in the middle of drawing)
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
        tuneTakeOfFileKnown = false;                                       // (3.67.0: the takes' files may have changed - see tuningSegs)
        BusyLabel busyLabel ("updating the edit window after a change");
        if (barsH != wantBarsH()) refreshBand();                           // (4.2.11: the bars lane is as high as its marks need - an undo, or marks brought along from a take)
        saver.saveFinished (thumbs, wavesFolder()); updateSize(); repaint();
    }
    void timerCallback() override
    {
        BusyLabel busyLabelHere ("the edit window keeping up (its timer)");      // (4.2.8: named in the log's stall lines)
        // 3.52.0: held behind a process window that is playing (HeldPicture.h) - nothing here asks for a redraw, turns the page or moves the
        // meters until the play is over; then the window is drawn once, as it is by then
        held.notePlaying (app.isPlaying());
        if (held.frozen (app.isPlaying())) return;
        if (held.stale) { held.stale = false; repaint(); }
        else if (held.wanted (viewport.getViewArea(), app.isPlaying())) repaint();      // (the picture to hold, made while nothing plays)
        if (const int keysHeld = modhint::heldFor (*this); keysHeld != shownMods || hintBox.isVisible())     // the box: what the keys being held do here (kept in its place
        {                                                                                                     //  while it shows: the window may be resized or the lanes change)
            if (! (fitHold && keysHeld == 0)) shownMods = keysHeld;
            placeHintBox();
        }
        if (tuneH() != shownTuneH) { shownTuneH = tuneH(); updateSize(); repaint(); }       // 3.63.0: the tuning lane shown or hidden
        if (videoH() != shownVideoH) { shownVideoH = videoH(); updateSize(); repaint(); }   // 3.68.0: the video lane shown or hidden
        if (videoH() > 0)
        {
            if (const int sg = video::stills (app).generation.load(); sg != shownStillsGen) { shownStillsGen = sg; repaint (viewport.getViewArea().withHeight (bandH())); }
            if (++missingTicks >= 60)                                         // (about every 2 s: which clips' files are there)
            {
                missingTicks = 0;
                bool changed = false;
                if (auto* ve = edit())
                    for (auto& v : ve->videos) { const bool m = ! v.file.existsAsFile(); if (videoMissing[v.id] != m) { videoMissing[v.id] = m; changed = true; } }
                if (changed) repaint (viewport.getViewArea().withHeight (bandH()));
            }
        }
        if (tuneH() > 0)
        {
            const int gs = app.tuningStore.generation.load(), gl = app.liveTuning.generation.load();
            if (gs != shownTuningGen || gl != shownLiveGen || app.tuningSet.mode != shownTuningMode || app.tuningSet.aHz != shownTuningA)
            {
                shownTuningGen = gs; shownLiveGen = gl; shownTuningMode = app.tuningSet.mode; shownTuningA = app.tuningSet.aHz;
                repaint (viewport.getViewArea().withHeight (bandH()));
            }
        }
        if (viewing > 0 && viewCopy != nullptr) if (auto* lv = liveEdit()) viewCopy->playheadSeconds = lv->playheadSeconds;      // (3.54.0: see 'viewing')
        cursorToPlayhead();
        // Waveforms being read (after an import, or the first time a project is shown) report every little step. Redrawing the whole window for each
        // one kept the program busy; now it is redrawn at most about 6 times a second while they come in.
        // (3.52.0: once a second while a process window is in use - after a fix its new files' waveforms come in over a few seconds, and each
        //  whole redraw here is time the process window cannot draw in)
        if (thumbsChanged && juce::Time::getMillisecondCounter() - lastThumbRefresh >= (ProcessWindows::get().inUse() ? 1000u : 150u))
        {
            thumbsChanged = false; lastThumbRefresh = juce::Time::getMillisecondCounter();
            saver.saveFinished (thumbs, wavesFolder()); repaint();
        }
        const bool meterMoving = updateMeterFall();
        // While it plays only the meters are redrawn here: the playhead moves by itself with the screen (movePlayhead), redrawing just the thin strip
        // it leaves and the one it moves to. Redrawing every waveform 30 times a second is what made it stutter with many tracks.
        if (app.isPlaying()) { updateSize(); followPlayhead(); repaint (viewport.getViewPositionX(), bandH(), kNameW, getHeight()); }
        else
        {
            // (3.27.1: the name column is repainted when a meter moves or an M / S key changed under it - the mixer's keys are flags with no message - not
            //  every third tick with nothing happening)
            juce::uint64 msSig = 1469598103934665603ull;
            for (auto& t : rowTracks())
                if (const auto st = msOf (t.id); st.mute != nullptr)
                { msSig = (msSig ^ (juce::uint64) (st.mute->get() ? 1 : 0)) * 1099511628211ull; msSig = (msSig ^ (juce::uint64) (st.solo->get() ? 2 : 0)) * 1099511628211ull; }
            if (app.engine.isRecording() || meterMoving || msSig != lastMsSig) repaint (viewport.getViewPositionX(), bandH(), kNameW, getHeight());
            lastMsSig = msSig;
            if (! app.engine.isRecording()) followActive = false;
        }
    }
    bool thumbsChanged = false; juce::uint32 lastThumbRefresh = 0;

    /** Called at every refresh of the screen (VBlankAttachment): puts the moving playhead where the music is now. Only the strip under its old place
        and under its new one are redrawn, so it can move smoothly at the screen's own rate however many tracks the window shows. */
    static constexpr int kNoLine = std::numeric_limits<int>::min();
    void movePlayhead()
    {
        double ph = -1.0;
        if (app.isPlaying() && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == editId) ph = app.playheadSecondsSmooth();
        if (held.frozen (app.isPlaying())) { shownPhX = kNoLine; return; }      // (3.52.0: held behind a process window - no line moves here)
        const int x = ph >= 0.0 ? xOf (ph) : kNoLine;
        if (x == shownPhX) return;
        const int h = juce::jmax (1, getHeight() - rulerH);
        if (shownPhX != kNoLine) repaint (theme::playheadStrip (shownPhX, rulerH, h));      // (the whole reach of the line and its glow, or a trail of glow is left behind it)
        if (x != kNoLine) repaint (theme::playheadStrip (x, rulerH, h));
        shownPhX = x;
    }
    int shownPhX = kNoLine;
    double lastHead = 0.0;
public:
    /** The playhead moved by itself (Stop leaves it where playback got to): the cursor follows. 4.13.1: also asked for by the time display and by
        Play, so that they do not go by where the cursor WAS until this window's next tick - after a Stop the display showed the place the
        play had started from for a moment (0.17 s in the video of 31 December 2026), and a Play pressed in that moment would have begun there. */
    void cursorToPlayhead()
    {
        if (auto* ed = edit())
            if (std::abs (ed->playheadSeconds - lastHead) > 1.0e-9) { lastHead = ed->playheadSeconds; cursorSeconds = ed->playheadSeconds; repaint(); }
    }
private:
    bool widthDrag = false; juce::uint64 lastMsSig = 0;
    bool followActive = false; int lastFollowX = 0;
    /** While this edit plays: when the playhead reaches the right edge the view turns a whole page (also beyond the end of the audio). */
    void followPlayhead()
    {
        const double ph = app.playheadSeconds();
        if (! (ph >= 0 && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == editId)) { followActive = false; return; }
        const int x = xOf (ph), vx = viewport.getViewPositionX(), right = vx + viewport.getMaximumVisibleWidth() - 6;
        const bool outside = x > right || x < vx + kNameW;
        if (! followActive) { followActive = true; if (outside) viewport.setViewPosition (juce::jmax (0, x - kNameW - 12), viewport.getViewPositionY()); }
        else if (x > right && lastFollowX <= right) viewport.setViewPosition (juce::jmax (0, x - kNameW - 12), viewport.getViewPositionY());
        lastFollowX = x;
    }

    AppContext& app;
    juce::Uuid editId;
    juce::Viewport& viewport;
    juce::AudioFormatManager formatManager;
    WaveThumb::Pool thumbPool;
    DirectWaveCache directWave { formatManager };
    XfadeWaveCache xfadeWaves;                                                          // 3.45.0: what each crossfade sounds like, track by track
    std::map<juce::String, std::unique_ptr<WaveThumb>> thumbs;
    bool dragging = false; int dragIndex = -1; std::vector<EditRegion> baseRegions;
    std::optional<editversions::Riders> dragRiders;        // (3.47.0) what lay over the pieces when a drag of pieces began - a slide or a shuffle (see editversions::Riders)
    bool markDrag = false, markActive = false, markAlt = false; double markAnchor = 0.0; int markStartX = 0, markRow0 = 0;     // dragging over audio that is not selected sets marks 1 and 2
    int markLineDrag = 0;                                       // 3.25.0: 1 / 2 while the line of mark 1 / mark 2 is being dragged
    /** 3.25.0: 1 or 2 when p is within 5 px of the line of mark 1 / mark 2 (the nearer one), under the ruler: on the pieces' banners and on the tracks' own rows.
        0 otherwise - on the ruler (a click there still moves the playhead), the visual guide, a bus or lane row, any row while the automation shows (a click there
        is a point), and a numbered edit flag, which keeps its own click (select the join, double-click to trim) even when a mark stands on it. */
    int markLineAt (const EditDef& ed, juce::Point<int> p) const
    {
        if (p.x <= viewport.getViewPositionX() + kNameW + 4 || p.y < rulerH || inGuideLane (p.y)) return 0;      // (+ 4: the name column's edge is dragged to widen it)
        if (p.y >= bandH() && (lanesOn (ed) || ! isTrackRow ((p.y - bandH()) / juce::jmax (1, rowH)))) return 0;
        const double dIn = ed.fixIn >= 0.0 ? std::abs ((double) (xOf (ed.fixIn) - p.x)) : 1.0e9;
        const double dOut = ed.fixOut >= 0.0 ? std::abs ((double) (xOf (ed.fixOut) - p.x)) : 1.0e9;
        if (juce::jmin (dIn, dOut) > 5.0) return 0;
        if (p.y < rulerH + 14 && ! ed.regions.empty())
        {
            const double rate = juce::jmax (1.0, ed.sampleRate);
            for (int k = 0; k <= (int) ed.regions.size(); ++k)
                if (std::abs ((double) (xOf ((double) editPointSample (ed, k) / rate) - p.x)) < 8.0) return 0;
        }
        return dIn <= dOut ? 1 : 2;
    }
    bool dragOverdub = false; juce::int64 overdubBase = 0;
    // 4.2.19: an overdub taken hold of with a plain click - 1 = by its clip or header (it moves), 2 / 3 = by the start / the end of its clip (that
    // end is trimmed); 'overdubMoved' once the mouse has gone far enough to mean it; the piece as it was then, and how far its ends can go
    int overdubGrab = 0; bool overdubMoved = false; EditRegion overdubOld; juce::int64 overdubFloor = 0, overdubCeil = 0;
    bool insertDrag = false, insertSnapped = true; int insertShownX = 0, insertDragIndex = 0, insertGrab = 0; juce::int64 insertDragSample = 0;                 // the insert flag being dragged
    juce::Uuid shuffleId = juce::Uuid::null(); juce::int64 shuffleGrab = 0, shuffleSample = 0, shuffleGhost = 0; bool shuffleMoved = false; int shuffleStartX = 0;     // a piece being shuffled by its banner (null: none; see clipMoveRegion)
    int fadeDrag = 0; juce::Uuid fadeId; double fadeBase = 0.0;      // dragging a piece's fade-in (1) or fade-out (2) from its corner
    /** 4.2.25: a point of a volume change in the hand (beginPointDrag / dragPointTo / endPointDrag). */
    struct PointDrag
    {
        bool on = false, all = false, added = false, moved = false;  // all: Alt - the same point on every track of the change; added: it was made by this click
        juce::Uuid areaId, track; int key = 0, row = 0;
        int key2 = 0;                                                // 4.6.0, a stretch in the hand (Ctrl + drag on the line): the point at its other end (0: one point)
        VolumeArea before, base;                                     // the change before the mouse went down; and with the point in it, before it was moved
        float shown0 = 0.0f;                                         // the level the point was drawn at when it was taken hold of
    } pointDrag;
    juce::VBlankAttachment vblank { this, [this] { movePlayhead(); } };     // (last, so everything it uses exists first)
};

struct EditViewport : public juce::Viewport
{
    void visibleAreaChanged (const juce::Rectangle<int>&) override { if (auto* c = getViewedComponent()) c->repaint(); }
};

/** 3.52.0: freezes the live version of an edit with its mixer as it is now, and returns the number it was frozen as. One place for the Freeze key and
    for comments that come in on the live version (EditWindowComponent::importFeedbackFiles). The caller tells the project and the windows. */
static int freezeLiveVersion (AppContext& app, EditDef& e)
{
    juce::var mix;
    // (4.3.0: the frozen versions belong to the STEREO mix - with the immersive mix loaded, the version keeps the stereo mix, which rests, and
    //  the stereo automation: so a version's listening copy is always the stereo mix it should be)
    if (auto* m = app.project.mixerOfEdit (e.id)) mix = app.project.stereoMixSnapshot (*m);
    // (3.54.0: while the mixer holds an OLDER version's settings to listen with, the version is frozen with the working mixer - the one it was made with)
    if (app.shownMixer (e.id) != 0) if (const auto it = app.versionViews.find (e.id); it != app.versionViews.end() && ! it->second.workingMixer.isVoid()) mix = it->second.workingMixer;
    const int frozen = editversions::freeze (e, mix);
    if (auto* v = e.version (frozen); v != nullptr && v->edit != nullptr) Project::keepStereoAutomation (*v->edit);
    app.project.refreshCommentsCopy (e);                  // (its comments went to the frozen version - the copy kept at their import must not bring them back onto this edit)
    e.compareWith = frozen;
    return frozen;
}

/** 3.42.0: the versions strip, between the buttons and the timeline. A row of tabs - "Edit 1", "Edit 2" ... the live one last, with its subheading box and
    the Freeze button - then one lane for each frozen version's listeners' comments (shown where their music is now; each lane can be closed from its
    version's tab) and, when a version is being compared with, the changes lane: that version's pieces as a picture on its own timeline, and a flag
    for every change this version made since it, with Put back and Hear in each flag's menu. The lanes scroll and zoom with the timeline. */
/** 3.54.0 (asked for on 11 November 2026): a version's key, in two halves. "Edit N" shows and plays that version and leaves the mixer as it
    is; "+ Mixer" shows it and gives the mixer that version's settings too. Each half is lit for what is in use now: the pieces on show, and
    whose mixer. A right-click on either half opens the version's menu. */
struct VersionKey : public juce::Component, public juce::TooltipClient
{
    static constexpr int kEditW = 52, kMixW = 58, kW = kEditW + kMixW;
    int number = 0;
    bool piecesOn = false, mixerOn = false, mixerThere = true;
    juce::String tipEdit, tipMixer;
    std::function<void (bool withMixer)> onChoose;
    std::function<void()> onMenu;
    explicit VersionKey (int n) : number (n)
    {
        setWantsKeyboardFocus (false); setMouseClickGrabsKeyboardFocus (false);
        setMouseCursor (juce::MouseCursor::PointingHandCursor);
        setSize (kW, 22);
    }
    juce::String getTooltip() override { return overMixer ? tipMixer : tipEdit; }
    void paint (juce::Graphics& g) override
    {
        const auto all = getLocalBounds().toFloat().reduced (0.5f);
        auto half = [&] (juce::Rectangle<float> r, bool on, bool live, bool over, const juce::String& text, bool left)
        {
            juce::Path p; p.addRoundedRectangle (r.getX(), r.getY(), r.getWidth(), r.getHeight(), 4.0f, 4.0f, left, ! left, left, ! left);
            g.setColour ((on ? theme::accent : over && live ? theme::button.brighter (0.18f) : theme::button).withAlpha (live ? 1.0f : 0.5f)); g.fillPath (p);
            g.setColour (theme::border); g.strokePath (p, juce::PathStrokeType (1.0f));
            g.setColour ((on ? juce::Colours::white : theme::inkOn (theme::button)).withAlpha (live ? 1.0f : 0.45f));
            g.setFont (juce::FontOptions (12.0f, on ? juce::Font::bold : juce::Font::plain));
            g.drawText (text, r.toNearestInt(), juce::Justification::centred, false);
        };
        half (all.withWidth ((float) kEditW), piecesOn, true, hover == 1, "Edit " + juce::String (number), true);
        half (all.withTrimmedLeft ((float) kEditW - 1.0f), mixerOn, mixerThere, hover == 2, "+ Mixer", false);
    }
    void mouseMove (const juce::MouseEvent& e) override { setHover (e.x >= kEditW ? 2 : 1); }
    void mouseExit (const juce::MouseEvent&) override   { setHover (0); }
    void mouseDown (const juce::MouseEvent& e) override
    {
        if (e.mods.isPopupMenu()) { if (onMenu) onMenu(); return; }
        const bool mixer = e.x >= kEditW;
        if (mixer && ! mixerThere) return;
        if (onChoose) onChoose (mixer);
    }
private:
    int hover = 0; bool overMixer = false;
    void setHover (int h) { overMixer = h == 2; if (h != hover) { hover = h; repaint(); } }
};

class VersionStrip : public juce::Component, public juce::TooltipClient, private juce::Timer
{
public:
    static constexpr int kTabsH = 26, kLaneH = 18, kGhostH = 20;
    /** 3.72.0: its lanes fold away (LaneFold.h) - each one's triangle, at the right of its name; the LANES key's menu brings them back. Their ids:
        "comments:N" (Edit N's comments), "pieces" and "changes" (the compared version's pieces and the changes since it). */
    lanefold::Folds* folds = nullptr;                        // (the window's)
    bool isFolded (const juce::String& id) const { return folds != nullptr && folds->isFolded (id); }
    bool comparing() const { auto* e = edit(); return e != nullptr && timeline.viewing == 0 && e->compareWith > 0 && e->version (e->compareWith) != nullptr; }
    /** Its lanes there are just now, folded or not (for the LANES key's menu). */
    std::vector<lanefold::Lane> foldLanes() const
    {
        std::vector<lanefold::Lane> out;
        auto* e = edit(); if (e == nullptr) return out;
        for (auto& ln : lanes (*e)) out.push_back ({ "comments:" + juce::String (ln.number), "Edit " + juce::String (ln.number) + " comments" });
        if (comparing())
        {
            out.push_back ({ "pieces", "Edit " + juce::String (e->compareWith) + " pieces" });
            out.push_back ({ "changes", "Changes since Edit " + juce::String (e->compareWith) });
        }
        return out;
    }
    juce::String getTooltip() override
    {
        const auto p = getMouseXYRelative();
        for (auto& t : triRects) if (t.rect.expanded (3, 0).contains (p)) return "Fold this lane away, to give the tracks more room (the LANES key, beside the timeline's ruler, brings it back).";
        return {};
    }
    std::function<void (double)> goTo;                       // the window's goTo (seconds on the live timeline)
    std::function<void()> layoutChanged;                     // the strip's height or its keys changed: the window lays out again
    std::function<void()> viewChanged;                       // 3.54.0: another version is on show (or the working edit again): the window locks / unlocks its keys
    /** 3.48.0: the keys share their line with the window's line of text and its lead-in box (see EditWindowComponent::resized). The window says how
        much of the line's right end to keep clear of keys, and asks where the keys end and how little room they can do with. */
    int rightReserve = 0;
    int keysRight() const { return timeline.viewing > 0 ? bannerRight : changesButton.getRight(); }
    int keysNeed() const  { return 4 + (VersionKey::kW + 4) * tabs.size() + 6 + 80 + 8 + 134 + 90 + 4; }
    VersionStrip (AppContext& a, const juce::Uuid& eid, EditTimeline& t, juce::Viewport& vp) : app (a), editId (eid), timeline (t), viewport (vp)
    {
        addAndMakeVisible (subheading);
        // 3.51.0 (asked for on 10 November 2026): a click on the empty part of this line put the keyboard into the subheading box. JUCE does that: a
        // click on something that does not take the keyboard itself hands it to the first thing inside it that does - here, the box. This strip
        // no longer takes part in that; a click on its empty part gives the keyboard to the timeline instead (and so takes it OUT of the box).
        setMouseClickGrabsKeyboardFocus (false);
        subheading.setTextToShowWhenEmpty ("subheading (optional)", theme::dimText.withAlpha (0.7f));
        subheading.setTooltip ("A few words about this version, after its number: 'The Lion - Edit 2 - More reverb'. They go with it when it is frozen, and onto its listening copy.");
        subheading.onFocusLost = [this] { commitSubheading(); };
        subheading.onReturnKey = [this] { commitSubheading(); timeline.grabKeyboardFocus(); };
        subheading.onEscapeKey = [this] { if (auto* e = edit()) subheading.setText (e->subheading, false); timeline.grabKeyboardFocus(); };
        addAndMakeVisible (freezeButton);
        freezeButton.setTooltip ("Freeze this version: it is kept as it is now (pieces, fades, levels, automation, markers, comments and its mixer) and you carry on in the next number. "
                                 "Its comments stay with it, in a lane above the timeline; comments that come back from its listening copy go to that lane too. Exports asks this when it makes a listening copy.");
        freezeButton.onClick = [this] { askFreeze(); };
        addAndMakeVisible (changesButton);
        changesButton.setTooltip ("The changes lane: every change this version made since a frozen one, as flags along the timeline (that version's pieces are drawn above them). "
                                  "Click a flag to put the change back as it was, or to hear that version there. Click here to choose the version to compare with, or to close the lane.");
        changesButton.onClick = [this] { changesMenu(); };
        setWantsKeyboardFocus (false);
        startTimerHz (10);
        rebuildTabs();
    }
    int idealHeight() const
    {
        auto* e = edit(); if (e == nullptr) return 0;
        int h = kTabsH;
        for (auto& ln : lanes (*e)) if (! isFolded ("comments:" + juce::String (ln.number))) h += kLaneH;
        if (comparing()) h += (isFolded ("pieces") ? 0 : kGhostH) + (isFolded ("changes") ? 0 : kLaneH);
        return h + 2;
    }
    void rebuildTabs()
    {
        auto* e = edit(); if (e == nullptr) return;
        tabs.clear();
        const int top = e->versionNumber(), shown = app.shownVersion (editId), mixerOf = app.shownMixer (editId);
        const bool ownMixer = app.project.mixerOfEdit (editId) != nullptr;
        for (int n = 1; n <= top; ++n)
        {
            auto* b = tabs.add (new VersionKey (n));
            const bool live = n == top;
            auto* v = live ? nullptr : e->version (n);
            b->piecesOn = live ? shown == 0 : shown == n;
            b->mixerOn  = live ? mixerOf == 0 : mixerOf == n;
            b->mixerThere = ownMixer && (live || (v != nullptr && ! v->mixer.isVoid()));
            if (live)
            {
                b->tipEdit = "Edit " + juce::String (n) + ", the one you are working on" + (shown > 0 ? ": click to come back to it (the mixer stays as it is)." : ".") + " Right-click for more.  " + e->versionTitle (n);
                b->tipMixer = mixerOf > 0 ? "Back to the edit you are working on AND your own mixer (it has been kept as you left it)."
                                          : juce::String ("The edit you are working on, with your own mixer.");
            }
            else
            {
                b->tipEdit = "Show and play " + e->versionTitle (n) + " as it was frozen (" + (v != nullptr ? v->frozenAt.toString (true, true, false) : juce::String()) + "), through the mixer as it is now. "
                             "Look and listen: nothing in it can be changed, and your working edit is untouched - click Edit " + juce::String (top) + " to come back. Right-click for more.";
                b->tipMixer = ! ownMixer ? juce::String ("This edit has no mixer of its own.")
                            : ! b->mixerThere ? "Edit " + juce::String (n) + " was frozen without its mixer."
                            : "Show and play Edit " + juce::String (n) + " through ITS mixer, as that was when it was frozen. Your own mixer is kept, and comes back with + Mixer on Edit " + juce::String (top) + ".";
            }
            b->onChoose = [this, n] (bool withMixer) { choose (n, withMixer); };
            b->onMenu = [this, n] { tabMenu (n); };
            addAndMakeVisible (b);
        }
        const bool look = timeline.viewing > 0;                    // (a frozen version on show: the working edit's own keys make way for a line that says so)
        subheading.setVisible (! look); freezeButton.setVisible (! look); changesButton.setVisible (! look);
        subheading.setText (e->subheading, false);
        freezeButton.setButtonText ("Freeze as Edit " + juce::String (e->versionNumber()));
        freezeButton.setEnabled (! e->isEmpty() && mixerOf == 0);      // (not while an older version's mixer is in use)
        changesButton.setButtonText (e->compareWith > 0 ? "Changes since Edit " + juce::String (e->compareWith) : juce::String ("Changes..."));
        changesButton.setEnabled (! e->versions.empty());
        changesButton.setToggleState (e->compareWith > 0, juce::dontSendNotification);
        changesButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffc28a00));
        lastVersionCount = (int) e->versions.size(); lastCompare = e->compareWith; lastLanes = (int) lanes (*e).size();
        resized(); repaint();
    }
    void resized() override
    {
        auto r = getLocalBounds().removeFromTop (kTabsH).reduced (0, 2);
        int x = 4;
        for (auto* b : tabs) { b->setBounds (x, r.getY(), VersionKey::kW, r.getHeight()); x += VersionKey::kW + 4; }
        x += 6;
        const int w = getWidth() - rightReserve;                  // (the keys' part of the line)
        bannerLeft = x; bannerRight = juce::jmax (x, juce::jmin (w, x + 470));
        subheading.setBounds (x, r.getY(), juce::jmin (260, juce::jmax (80, w - x - 330)), r.getHeight()); x = subheading.getRight() + 8;
        freezeButton.setBounds (x, r.getY(), 128, r.getHeight()); x += 134;
        changesButton.setBounds (x, r.getY(), juce::jmin (170, juce::jmax (90, w - x - 4)), r.getHeight());
    }
    int timesDrawn = 0;                                       // (4.2.32, for the fit check: how often it has been drawn)
    void paint (juce::Graphics& g) override
    {
        ++timesDrawn;
        g.fillAll (theme::panel.darker (0.15f));
        auto* e = edit(); if (e == nullptr) return;
        const double rate = e->sampleRate > 0.0 ? e->sampleRate : 48000.0;
        const int vx = viewport.getViewPositionX();
        auto xOf = [&] (double sec) { return timeline.xOf (sec) - vx; };
        int y = kTabsH;
        g.setColour (theme::grid.withAlpha (0.6f)); g.fillRect (0, y - 1, getWidth(), 1);
        laneRects.clear(); triRects.clear();
        auto* shown = timeline.edit();                              // (what the timeline shows: the working edit, or the frozen version being looked at)
        if (shown == nullptr) return;
        if (timeline.viewing > 0)                                   // 3.54.0: the line beside the keys says what is on show
        {
            g.setColour (theme::accent); g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            g.drawText ("Edit " + juce::String (timeline.viewing) + " is frozen: look and listen only. Click Edit " + juce::String (e->versionNumber()) + " to carry on working.",
                        bannerLeft, 0, juce::jmax (0, bannerRight - bannerLeft), kTabsH, juce::Justification::centredLeft, true);
        }
        auto triangle = [&] (const juce::String& id, int top, int h, juce::Colour c)          // 3.72.0: each lane's fold
        {
            const auto b = lanefold::triangleBox (0, kNameW, top).withHeight (juce::jmin (h - 2, 14));
            lanefold::paintTriangle (g, b, true, c);
            triRects.push_back ({ id, b });
        };
        for (auto& ln : lanes (*e))
        {
            if (isFolded ("comments:" + juce::String (ln.number))) continue;
            const auto lane = juce::Rectangle<int> (0, y, getWidth(), kLaneH);
            laneRects.push_back ({ ln.number, lane, false });
            g.setColour (theme::ruler.withAlpha (0.55f)); g.fillRect (lane);
            g.setColour (theme::grid.withAlpha (0.6f)); g.fillRect (0, y + kLaneH - 1, getWidth(), 1);
            const auto& notes = ln.from->feedback;
            int open = 0, said = 0; for (auto& n : notes) if (! n.editor) { ++said; if (! n.done) ++open; }      // (the editor's own answers are not comments to deal with)
            g.setColour (juce::Colour (0xff35b7c9));
            g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
            g.drawText ("Edit " + juce::String (ln.number) + " comments  (" + juce::String (open) + " open of " + juce::String (said) + ")", 6, y, kNameW - 30, kLaneH, juce::Justification::centredLeft, true);
            triangle ("comments:" + juce::String (ln.number), y, kLaneH, juce::Colour (0xff35b7c9));
            g.setFont (feedbackui::flagFont());
            for (auto& th : feedback::threads (notes))
            {
                const auto& first = notes[(size_t) th.front()];
                bool floating = false;
                const double sec = editversions::mapSeconds (*ln.from, *shown, first.seconds, &floating);
                const int x = xOf (sec);
                if (x < kNameW) continue;
                const bool done = feedbackui::allDone (notes, th);
                const auto body = done ? juce::Colour (0xff6d7078) : feedbackui::personColour (first);
                const auto text = feedbackui::flagText (notes, th);
                auto f = juce::Rectangle<int> (x, y + 2, feedbackui::flagWidth (text), kLaneH - 4);
                g.setColour (body.withAlpha (floating ? 0.55f : 1.0f)); g.fillRoundedRectangle (f.toFloat(), 3.0f);
                if (feedbackui::hasEditorNote (notes, th)) feedbackui::paintEditorRing (g, f.toFloat());        // 3.51.0: the editor has answered here
                if (floating) { g.setColour (juce::Colours::white.withAlpha (0.7f)); g.drawRoundedRectangle (f.toFloat().reduced (0.5f), 3.0f, 1.0f); }
                g.setColour (done ? juce::Colour (0xffd0d2d8) : juce::Colour (0xff0b1b1e));
                g.drawText (text, f.reduced (6, 0), juce::Justification::centredLeft, true);
                if (done) g.fillRect (f.getX() + 3, f.getCentreY(), f.getWidth() - 6, 1);
            }
            y += kLaneH;
        }
        if (e->compareWith > 0 && timeline.viewing == 0)            // (the changes are changes of the working edit: not drawn over a frozen version)
            if (auto* v = e->version (e->compareWith); v != nullptr && v->edit != nullptr)
            {
                const auto& ve = *v->edit;
                // the version's pieces, on its own timeline
                if (! isFolded ("pieces"))
                {
                    const auto ghost = juce::Rectangle<int> (0, y, getWidth(), kGhostH);
                    g.setColour (theme::ruler.withAlpha (0.35f)); g.fillRect (ghost);
                    g.setColour (juce::Colour (0xffc28a00)); g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
                    g.drawText ("Edit " + juce::String (v->number) + " pieces", 6, y, kNameW - 30, kGhostH, juce::Justification::centredLeft, true);
                    triangle ("pieces", y, kGhostH, juce::Colour (0xffc28a00));
                    g.setFont (juce::FontOptions (10.5f));
                    int k = 0;
                    for (auto& r : ve.regions)
                    {
                        const int x0 = juce::jmax (kNameW, xOf ((double) r.startSample / rate)), x1 = xOf ((double) r.endSample() / rate);
                        if (x1 <= kNameW) { ++k; continue; }
                        auto block = juce::Rectangle<int> (x0, y + 2, juce::jmax (2, x1 - x0), kGhostH - 4);
                        g.setColour ((k++ % 2 == 0 ? juce::Colour (0xff6a8db0) : juce::Colour (0xff8aa0b8)).withAlpha (0.8f)); theme::fillBox (g, block, 3.0f);
                        g.setColour (juce::Colour (0xff0b1b1e)); if (block.getWidth() > 24) g.drawText (r.takeName, block.reduced (3, 0), juce::Justification::centredLeft, true);
                    }
                    for (auto& o : ve.overdubs)
                    {
                        const int x0 = juce::jmax (kNameW, xOf ((double) o.startSample / rate)), x1 = xOf ((double) o.endSample() / rate);
                        if (x1 <= kNameW) continue;
                        g.setColour (juce::Colour (0xff9a6ae0).withAlpha (0.9f)); g.fillRect (x0, y + kGhostH - 5, juce::jmax (2, x1 - x0), 3);
                    }
                    y += kGhostH;
                }
                // the changes
                refreshChanges (*e, ve);
                changeRects.clear();
                if (isFolded ("changes")) { g.setColour (theme::grid); g.fillRect (kNameW - 1, kTabsH, 1, getHeight() - kTabsH); return; }
                const auto lane = juce::Rectangle<int> (0, y, getWidth(), kLaneH);
                laneRects.push_back ({ v->number, lane, true });
                g.setColour (theme::ruler.withAlpha (0.55f)); g.fillRect (lane);
                g.setColour (theme::grid.withAlpha (0.6f)); g.fillRect (0, y + kLaneH - 1, getWidth(), 1);
                g.setColour (juce::Colour (0xffc28a00)); g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
                g.drawText ("Changes since Edit " + juce::String (v->number) + "  (" + juce::String ((int) changes.size()) + ")", 6, y, kNameW - 30, kLaneH, juce::Justification::centredLeft, true);
                triangle ("changes", y, kLaneH, juce::Colour (0xffc28a00));
                g.setFont (feedbackui::flagFont());
                for (size_t i = 0; i < changes.size(); ++i)
                {
                    const auto& c = changes[i];
                    const int x0 = xOf ((double) c.bFrom / rate), x1 = xOf ((double) c.bTo / rate);
                    if (x1 < kNameW) continue;
                    const auto colour = c.kind == editversions::Change::Kind::Lane ? juce::Colour (0xff4a8fe8) : c.onMainTrack() ? juce::Colour (0xffee9a2e) : juce::Colour (0xff9a6ae0);
                    if (x1 > x0) { g.setColour (colour.withAlpha (0.35f)); g.fillRect (juce::jmax (kNameW, x0), y + kLaneH - 4, x1 - juce::jmax (kNameW, x0), 3); }
                    if (x0 < kNameW) continue;
                    auto f = juce::Rectangle<int> (x0, y + 1, feedbackui::flagWidth (c.label), kLaneH - 5);
                    g.setColour (colour); g.fillRoundedRectangle (f.toFloat(), 3.0f);
                    g.setColour (juce::Colour (0xff0b1b1e)); g.drawText (c.label, f.reduced (5, 0), juce::Justification::centredLeft, true);
                    changeRects.push_back ({ (int) i, f });
                }
                y += kLaneH;
            }
        g.setColour (theme::grid); g.fillRect (kNameW - 1, kTabsH, 1, getHeight() - kTabsH);
    }
    void mouseDown (const juce::MouseEvent& ev) override
    {
        timeline.grabKeyboardFocus();                          // (3.51.0: never the subheading box - see the constructor)
        auto* e = edit(); if (e == nullptr) return;
        if (! ev.mods.isPopupMenu() && folds != nullptr)           // 3.72.0: a lane's triangle folds it away
            for (auto& t : triRects) if (t.rect.expanded (3, 0).contains (ev.getPosition())) { folds->set (t.id, true); return; }
        for (auto& lr : laneRects)
        {
            if (! lr.rect.contains (ev.getPosition())) continue;
            if (lr.changes)
            {
                if (ev.x < kNameW || ev.mods.isPopupMenu()) { changesMenu(); return; }
                for (auto& cr : changeRects) if (cr.rect.contains (ev.getPosition())) { changeMenu (cr.index); return; }
                return;
            }
            // the lane of a frozen version's comments - or, while a frozen version is on show, of the working edit's own
            const int number = lr.number;
            const bool ofLive = number == e->versionNumber();
            auto* v = ofLive ? nullptr : e->version (number);
            EditDef* src = ofLive ? e : (v != nullptr ? v->edit.get() : nullptr);
            auto* shown = timeline.edit();
            if (src == nullptr || shown == nullptr) return;
            if (ev.x < kNameW || ev.mods.isPopupMenu()) { tabMenu (number); return; }
            const int vx = viewport.getViewPositionX();
            auto xOfNote = [&, src, shown] (double sec) { return timeline.xOf (editversions::mapSeconds (*src, *shown, sec)) - vx; };
            const auto thread = feedbackui::threadAt (src->feedback, ev.x, xOfNote);
            if (thread.empty()) return;
            const double shownSec = editversions::mapSeconds (*src, *shown, src->feedback[(size_t) thread.front()].seconds);
            juce::Component::SafePointer<VersionStrip> safe (this);
            feedbackui::showThread ([safe, number] () -> EditDef*
                                    {
                                        if (safe == nullptr) return nullptr;
                                        auto* ed = safe->edit(); if (ed == nullptr) return nullptr;
                                        if (number == ed->versionNumber()) return ed;
                                        auto* vv = ed->version (number); return vv ? vv->edit.get() : nullptr;
                                    },
                                    thread, localAreaToGlobal (juce::Rectangle<int> (ev.x, lr.rect.getY(), 1, lr.rect.getHeight())),
                                    [safe] { if (safe != nullptr) { safe->app.project.markDirty(); safe->repaint(); } },
                                    [safe, shownSec] (double) { if (safe != nullptr && safe->goTo) safe->goTo (shownSec); },
                                    editorHand (app, getTopLevelComponent(), e->versionNumber()),
                                    [safe] (const juce::String& key) { auto* le = safe != nullptr ? safe->edit() : nullptr; return le != nullptr ? commentWriter (*le, key) : juce::String(); });
            return;
        }
    }
    /** 'always' false (4.2.32, the timer): it is drawn again only when what it shows is something else (shownKey), and once a second whatever
        happens. */
    void refreshFromEdit (bool always = true)                 // (the window: after an import, a freeze from Mastering, an undo)
    {
        auto* e = edit(); if (e == nullptr) return;
        if ((int) e->versions.size() != lastVersionCount || e->compareWith != lastCompare || tabs.size() != e->versionNumber() || (int) lanes (*e).size() != lastLanes) { rebuildTabs(); if (layoutChanged) layoutChanged(); }
        if (! subheading.hasKeyboardFocus (true) && subheading.getText() != e->subheading) subheading.setText (e->subheading, false);
        const auto key = shownKey (*e);
        if (! always && key == lastShownKey && ++ticksSinceDrawn < kDrawAnywayTicks) return;
        lastShownKey = key; ticksSinceDrawn = 0;
        repaint();
    }

private:
    struct LaneRect { int number; juce::Rectangle<int> rect; bool changes; };
    struct ChangeRect { int index; juce::Rectangle<int> rect; };
    struct TriRect { juce::String id; juce::Rectangle<int> rect; };
    std::vector<TriRect> triRects;                            // (3.72.0: where the lanes' triangles were drawn)
    EditDef* edit() const { return app.project.findEdit (editId); }
    void timerCallback() override { syncView(); refreshFromEdit (false); }
    // 4.2.32 (the whole-program check: "use less processing power for the same result"; measured - two thirds of everything the idle program
    // did with an edit window open). The strip used to be drawn afresh at every tick of its timer, ten times a second for as long as the edit
    // window was open: the strip, its keys and boxes, the window behind them, and the lot sent to the screen. It is now drawn when what it shows
    // is something else - everything paint() reads is in this number: its size and where the timeline is scrolled and zoomed to, which version
    // is on show, the comments of every lane (each one's text, time, ticks), the pieces the flags are placed by, the folded lanes, and what a
    // comparison compares (the same two numbers paint() itself goes by). And still once a second regardless, so that whatever this number may
    // one day fail to cover is a second late at worst, not missing. The window asking (refreshFromEdit()) draws at once, as before.
    static constexpr int kDrawAnywayTicks = 10;
    juce::uint64 lastShownKey = 0; int ticksSinceDrawn = 0;
    juce::uint64 shownKey (EditDef& e) const
    {
        juce::uint64 h = 1469598103934665603ull;
        auto add = [&h] (juce::uint64 v) { h = (h ^ v) * 1099511628211ull; };
        auto str = [&add] (const juce::String& s) { add ((juce::uint64) s.hashCode64()); };
        add ((juce::uint64) getWidth()); add ((juce::uint64) getHeight()); add ((juce::uint64) viewport.getViewPositionX());
        add ((juce::uint64) timeline.xOf (0.0)); add ((juce::uint64) timeline.xOf (3600.0));
        add ((juce::uint64) timeline.viewing); add ((juce::uint64) bannerLeft); add ((juce::uint64) bannerRight);
        add ((juce::uint64) e.versionNumber()); add ((juce::uint64) e.compareWith); add (e.showFeedback ? 1u : 0u); add ((juce::uint64) std::llround (e.sampleRate));
        add ((juce::uint64) theme::panel.getARGB()); add ((juce::uint64) theme::accent.getARGB());
        auto* shown = timeline.edit();
        add (shown != nullptr ? piecesSignature (*shown) : 0u);
        for (auto& ln : lanes (e))
        {
            add ((juce::uint64) ln.number); add (isFolded ("comments:" + juce::String (ln.number)) ? 1u : 0u);
            add (piecesSignature (*ln.from)); add ((juce::uint64) ln.from->feedback.size());
            for (auto& n : ln.from->feedback)
            {
                str (n.key); str (n.who); str (n.bar); str (n.text); str (n.colour); str (n.replyTo);
                add ((juce::uint64) std::llround (n.seconds * 1000.0)); add ((n.done ? 1u : 0u) | (n.editor ? 2u : 0u)); add ((juce::uint64) n.madeIn);
            }
        }
        if (e.compareWith > 0 && timeline.viewing == 0)
            if (auto* v = e.version (e.compareWith); v != nullptr && v->edit != nullptr)
            {
                add ((juce::uint64) v->number); add (isFolded ("pieces") ? 1u : 0u); add (isFolded ("changes") ? 1u : 0u);
                add (Project::undoHash (e)); add (Project::undoHash (*v->edit));
                for (auto& r : v->edit->regions) str (r.takeName);
            }
        return h;
    }
    // ---- 3.54.0: the comments' lanes. Every version that has comments has its lane, whichever version is on show, for as long as the Feedback
    //      key at the top of the window is on (EditDef::showFeedback - the per-version "show its comments lane" of 3.42.0 is gone). While a
    //      frozen version is on show, the working edit's own comments have a lane here too (the timeline's own Feedback line belongs to the
    //      working edit). Each flag stands where its music is in what the timeline shows.
    struct Lane { int number; EditDef* from; };
    std::vector<Lane> lanes (EditDef& e) const
    {
        std::vector<Lane> out;
        if (! e.showFeedback) return out;
        for (auto& v : e.versions) if (v.edit != nullptr && ! v.edit->feedback.empty()) out.push_back ({ v.number, v.edit.get() });
        if (timeline.viewing > 0 && ! e.feedback.empty()) out.push_back ({ e.versionNumber(), &e });
        return out;
    }
    /** A key was clicked: that version on show (with its mixer too, or not). */
    void choose (int n, bool withMixer)
    {
        commitSubheading();
        const auto err = app.showVersion (editId, n, withMixer);
        if (err.isNotEmpty()) showError ("Edit " + juce::String (n), err);
        syncView();
    }
    /** What the application says is on show, brought to the timeline and the keys. Ten times a second too: the view can end from elsewhere (the
        version is removed, the working edit is changed from a take window, another project is opened). */
    void syncView()
    {
        auto* e = edit(); if (e == nullptr) return;
        int want = app.shownVersion (editId);
        if (want > 0)
        {
            const auto hash = piecesSignature (*e);
            if (e->versionEdit (want) == nullptr) { app.showVersion (editId, 0, false); want = 0; }
            else if (timeline.viewing == want && hash != liveHashAtView)       // the working edit was changed meanwhile (a take put into it from a take window, an undo): it is what must be seen
            {
                app.showVersion (editId, 0, false); want = 0;
                app.setNotice ("The edit you are working on was changed: showing it again.");
            }
            else if (timeline.viewing != want) liveHashAtView = hash;
        }
        const int mixer = app.shownMixer (editId);
        if (timeline.viewing != want) timeline.setViewing (want);
        if (want != lastShown || mixer != lastMixer)
        {
            lastShown = want; lastMixer = mixer;
            rebuildTabs();
            if (layoutChanged) layoutChanged();
            if (viewChanged) viewChanged();
        }
    }
    int lastShown = 0, lastMixer = 0, lastLanes = 0, bannerLeft = 0, bannerRight = 0;
    juce::uint64 liveHashAtView = 0;
    /** The working edit's pieces, as a number: changes when a piece is added, removed, moved or trimmed (not for comments, markers or the playhead). */
    static juce::uint64 piecesSignature (const EditDef& e)
    {
        juce::uint64 h = 1469598103934665603ull;
        auto add = [&h] (juce::uint64 v) { h = (h ^ v) * 1099511628211ull; };
        add ((juce::uint64) e.regions.size()); add ((juce::uint64) e.overdubs.size()); add ((juce::uint64) e.lanes.size());
        for (auto& r : e.regions)
        {
            add ((juce::uint64) r.id.hash()); add ((juce::uint64) r.srcIn); add ((juce::uint64) r.srcOut); add ((juce::uint64) r.startSample);
            add ((juce::uint64) r.files.size()); add ((juce::uint64) r.gains.size());
        }
        return h;
    }
    void commitSubheading()
    {
        auto* e = edit(); if (e == nullptr) return;
        const auto t = subheading.getText().trim();
        if (t == e->subheading) return;
        e->subheading = t; app.project.markDirty();
        if (app.refreshTitles) app.refreshTitles();
        rebuildTabs();
    }
    void refreshChanges (const EditDef& live, const EditDef& ve)
    {
        // 3.47.0: what the comparison reads - the pieces, overdubs and automation of the two - and nothing else (undoHash). It was saveHash, which also
        // writes out every frozen version's mixer settings, plug-ins' settings and all, as text: megabytes, at every repaint of this strip (10 times a
        // second while the changes lane is open).
        const auto h = Project::undoHash (live) ^ (Project::undoHash (ve) * 31u);
        if (h == changesHash) return;
        changesHash = h;
        changes = editversions::compare (ve, live);
        for (auto& c : changes)                                                        // the lanes' names (the core only knows the ids)
            if (c.kind == editversions::Change::Kind::Lane)
            {
                juce::String who = "a track";
                for (auto& t : app.project.tracks) if (t.id == c.laneTrack) who = t.name;
                for (auto& b : app.project.buses) if (b.id == c.laneTrack) who = b.name;
                juce::String what = c.laneParam;
                if (autoparam::isSend (c.laneParam)) { what = "send"; for (auto& b : app.project.buses) if (b.id == autoparam::sendDest (c.laneParam)) what = "send to " + b.name; }
                else if (autoparam::isPlugin (c.laneParam)) what = "plug-in";
                c.text = c.text.replace ("Automation (" + c.laneParam + ")", "Automation of " + who + " (" + what + ")");
            }
    }
    void askFreeze()
    {
        auto* e = edit(); if (e == nullptr) return;
        if (e->isEmpty()) { showError ("Freeze", "The edit is empty: there is nothing to freeze yet."); return; }
        commitSubheading();
        const int n = e->versionNumber();
        juce::Component::SafePointer<VersionStrip> safe (this);
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon)
            .withTitle ("Freeze this version")
            .withMessage ("Keep this as \"" + e->versionTitle (n) + "\" and carry on in Edit " + juce::String (n + 1) + "?\n\n"
                          "Edit " + juce::String (n) + " stays as it is now - its pieces, fades, levels, automation, markers, its comments and its mixer. "
                          "Its comments move to a lane of their own above the timeline, where comments that come back from its listening copy go too. "
                          "Everything you change from now on is listed in the changes lane, and any change can be put back.")
            .withButton ("Freeze").withButton ("Cancel").withAssociatedComponent (place::anchor (this)),
            [safe] (int r)
            {
                if (safe == nullptr || r != 1) return;
                safe->freezeNow();
            });
    }
    void freezeNow()
    {
        auto* e = edit(); if (e == nullptr) return;
        const int frozen = freezeLiveVersion (app, *e);
        app.project.markDirty(); app.project.changed();
        if (app.refreshTitles) app.refreshTitles();
        rebuildTabs(); if (layoutChanged) layoutChanged();
        app.setNotice ("Frozen as \"" + e->versionTitle (frozen) + "\". You are now in Edit " + juce::String (e->versionNumber()) + ".");
    }
    void tabMenu (int n)
    {
        auto* e = edit(); if (e == nullptr) return;
        juce::PopupMenu m;
        if (n == e->versionNumber())
        {
            m.addSectionHeader (e->versionTitle (n) + "  (this version)");
            m.addItem (1, "Freeze as Edit " + juce::String (n) + " and carry on in Edit " + juce::String (n + 1) + "...", ! e->isEmpty() && timeline.viewing == 0 && app.shownMixer (editId) == 0);
            m.addItem (2, "Subheading...", timeline.viewing == 0);
        }
        else
        {
            auto* v = e->version (n); if (v == nullptr || v->edit == nullptr) return;
            m.addSectionHeader (e->versionTitle (n) + "  (frozen " + v->frozenAt.toString (true, true, false) + ")");
            // (3.54.0: showing and hearing the version are the key's two halves now; its comments lane follows the Feedback key at the top of the window)
            m.addItem (11, e->compareWith == n ? "Close the changes lane" : "Changes since Edit " + juce::String (n) + "  (the changes lane)", timeline.viewing == 0);
            m.addSeparator();
            m.addItem (13, "Make the working edit as Edit " + juce::String (n) + " was...  (its pieces, fades, levels and automation: Ctrl+Z undoes it)", timeline.viewing == 0);
            m.addItem (14, "Make the working mixer as Edit " + juce::String (n) + "'s was...", timeline.viewing == 0 && app.shownMixer (editId) == 0 && ! v->mixer.isVoid() && app.project.mixerOfEdit (editId) != nullptr);
            m.addSeparator();
            m.addItem (15, n == (int) e->versions.size() ? "Remove this frozen version...  (the freeze undone: its comments come back onto this edit)"
                                                         : "Remove this frozen version...  (the later ones move down a number)",      // 3.52.0: any of them, not only the newest
                       timeline.viewing == 0 && app.shownMixer (editId) == 0);
        }
        juce::Component::SafePointer<VersionStrip> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (n - 1 < tabs.size() ? tabs[n - 1] : nullptr), [safe, n] (int r)
        {
            if (safe == nullptr || r == 0) return;
            auto& self = *safe; auto* ed = self.edit(); if (ed == nullptr) return;
            auto& app = self.app;
            if (r == 1) { self.askFreeze(); return; }
            if (r == 2) { self.subheading.grabKeyboardFocus(); return; }
            auto* v = ed->version (n); if (v == nullptr || v->edit == nullptr) return;
            if (r == 11) { ed->compareWith = ed->compareWith == n ? 0 : n; app.project.markDirty(); self.rebuildTabs(); if (self.layoutChanged) self.layoutChanged(); }
            else if (r == 13)
            {
                juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon)
                    .withTitle ("Put back Edit " + juce::String (n))
                    .withMessage ("Make this edit as \"" + ed->versionTitle (n) + "\" was - its pieces, fades, levels, overdubs and automation? Your markers, comments and the frozen versions stay. Ctrl+Z undoes it.")
                    .withButton ("Put back").withButton ("Cancel").withAssociatedComponent (place::anchor (&self)),
                    [safe, n] (int res)
                    {
                        if (safe == nullptr || res != 1) return;
                        auto* ed2 = safe->edit(); if (ed2 == nullptr) return;
                        auto* v2 = ed2->version (n); if (v2 == nullptr || v2->edit == nullptr) return;
                        const auto& src = *v2->edit;
                        ed2->regions = src.regions; ed2->overdubs = src.overdubs; ed2->lanes = src.lanes; ed2->guide = src.guide; ed2->sampleRate = src.sampleRate > 0.0 ? src.sampleRate : ed2->sampleRate;
                        ed2->leadIn = src.leadIn; ed2->leadInSeconds = src.leadInSeconds; ed2->insertAtEnd();
                        ed2->resolveAutomation();
                        safe->app.project.changed();
                        safe->app.setNotice ("This edit is now as Edit " + juce::String (n) + " was. Ctrl+Z undoes it.");
                    });
            }
            else if (r == 14) self.putBackMixer (n);
            else if (r == 15)
            {
                const bool newest = n == (int) ed->versions.size();
                const int liveNo = ed->versionNumber();
                juce::String msg = "Take the frozen version \"" + ed->versionTitle (n) + "\" away?\n\n";
                if (newest) msg << "This edit becomes Edit " << n << " again, with that version's subheading, and its comments come back onto this edit's own feedback line.";
                else msg << "The versions after it move down a number: Edit " << (n + 1) << " becomes Edit " << n << (liveNo > n + 1 ? ", and so on" : "") << " - this edit, Edit " << liveNo << " now, becomes Edit " << (liveNo - 1)
                         << ". Its comments are kept: they go to " << (n > 1 ? "Edit " + juce::String (n - 1) + "'s lane" : juce::String ("the version that becomes Edit 1")) << ", where their music is there.\n\n"
                         << "A listening copy already sent of a version whose number changes still says the old number: comments that come back from it go to the version that has that number then.";
                msg << "\n\nThe frozen pieces are lost (not the audio). This cannot be undone.";
                juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon)
                    .withTitle ("Remove Edit " + juce::String (n)).withMessage (msg)
                    .withButton ("Remove").withButton ("Cancel").withAssociatedComponent (place::anchor (&self)),
                    [safe, n] (int res)
                    {
                        if (safe == nullptr || res != 1) return;
                        auto* ed2 = safe->edit(); if (ed2 == nullptr) return;
                        if (! editversions::removeVersion (*ed2, n)) return;
                        if (ed2->compareWith > (int) ed2->versions.size()) ed2->compareWith = 0;
                        ed2->showFeedback = true;
                        auto& app2 = safe->app;
                        app2.project.refreshCommentsCopy (*ed2);
                        for (auto& it : app2.project.mastering.items)                 // (a listening copy chosen for a version that has gone, or moved: the newest again)
                            if (it.editId == ed2->id && it.formVersion >= n) it.formVersion = 0;
                        app2.project.markDirty(); app2.project.changed();
                        if (app2.refreshTitles) app2.refreshTitles();
                        safe->rebuildTabs(); if (safe->layoutChanged) safe->layoutChanged();
                    });
            }
        });
    }
    void putBackMixer (int n)
    {
        auto* e = edit(); if (e == nullptr) return;
        auto* v = e->version (n); if (v == nullptr || v->mixer.isVoid()) return;
        auto* m = app.project.mixerOfEdit (editId); if (m == nullptr) return;
        juce::Component::SafePointer<VersionStrip> safe (this);
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon)
            .withTitle ("Put back the mixer of Edit " + juce::String (n))
            .withMessage ("Set this edit's mixer as it was when Edit " + juce::String (n) + " was frozen - every fader, pan, send, low cut and plug-in? (The mixer's Changes list, beside the phase scope, puts them back one at a time instead.)")
            .withButton ("Put back").withButton ("Cancel").withAssociatedComponent (place::anchor (this)),
            [safe, n] (int res)
            {
                if (safe == nullptr || res != 1) return;
                auto* ed = safe->edit(); if (ed == nullptr) return;
                auto* v2 = ed->version (n); if (v2 == nullptr || v2->mixer.isVoid()) return;
                auto* mx = safe->app.project.mixerOfEdit (safe->editId); if (mx == nullptr) return;
                auto& app = safe->app;
                const double sr = app.engine.getSampleRate() > 0.0 ? app.engine.getSampleRate() : 48000.0;
                MixParts all; all.clearEmptySlots = true;
                app.project.applyMix (*mx, v2->mixer, sr, app.engine.getMaxBlock(), all);
                app.engine.rebuildPlan(); app.project.structure.sendChangeMessage();
                app.setNotice ("The mixer is as it was at Edit " + juce::String (n) + ".");
            });
    }
    void changesMenu()
    {
        auto* e = edit(); if (e == nullptr) return;
        juce::PopupMenu m;
        m.addSectionHeader ("The changes lane compares this version with:");
        for (auto& v : e->versions) m.addItem (100 + v.number, e->versionTitle (v.number), true, e->compareWith == v.number);
        m.addSeparator();
        m.addItem (1, "Close the changes lane", e->compareWith > 0);
        juce::Component::SafePointer<VersionStrip> safe (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&changesButton), [safe] (int r)
        {
            if (safe == nullptr || r == 0) return;
            auto* ed = safe->edit(); if (ed == nullptr) return;
            if (r == 1) ed->compareWith = 0; else if (r > 100) ed->compareWith = r - 100;
            safe->app.project.markDirty(); safe->rebuildTabs(); if (safe->layoutChanged) safe->layoutChanged();
        });
    }
    void changeMenu (int index)
    {
        auto* e = edit(); if (e == nullptr || index < 0 || index >= (int) changes.size()) return;
        auto* v = e->version (e->compareWith); if (v == nullptr || v->edit == nullptr) return;
        const auto c = changes[(size_t) index];
        const double rate = e->sampleRate > 0.0 ? e->sampleRate : 48000.0;
        juce::PopupMenu m;
        for (auto& line : juce::StringArray::fromLines (c.text)) if (line.isNotEmpty()) m.addSectionHeader (line);
        m.addItem (1, "Put back from Edit " + juce::String (v->number) + "  (Ctrl+Z undoes it)");
        m.addItem (2, "Hear Edit " + juce::String (v->number) + " here  (how it went before)");
        m.addItem (3, "Hear this version here");
        m.addItem (4, "Go here");
        juce::Component::SafePointer<VersionStrip> safe (this);
        const int compare = e->compareWith;
        m.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (localAreaToGlobal (changeRects.empty() ? juce::Rectangle<int> (0, 0, 1, 1) : [&] { for (auto& cr : changeRects) if (cr.index == index) return cr.rect; return changeRects.front().rect; }())),
                         [safe, c, compare, rate] (int r)
        {
            if (safe == nullptr || r == 0) return;
            auto& self = *safe; auto* ed = self.edit(); if (ed == nullptr) return;
            auto* v2 = ed->version (compare); if (v2 == nullptr || v2->edit == nullptr) return;
            const double bSec = (double) c.bFrom / rate, aSec = (double) c.aFrom / rate;
            if (r == 1)
            {
                const auto err = editversions::putBack (*ed, *v2->edit, c);
                if (err.isNotEmpty()) { showError ("Put back", err); return; }
                self.app.project.changed();
                self.app.setNotice ("Put back as it was in Edit " + juce::String (compare) + ". Ctrl+Z undoes it.");
            }
            else if (r == 2) { const auto err = self.app.playEditVersion (self.editId, compare, juce::jmax (0.0, aSec - 2.0)); if (err.isNotEmpty()) showError ("Hear Edit " + juce::String (compare), err); }
            else if (r == 3) { const auto err = self.app.playEdit (self.editId, juce::jmax (0.0, bSec - 2.0)); if (err.isNotEmpty()) showError ("Play", err); }
            else if (r == 4 && self.goTo) self.goTo (bSec);
        });
    }

    AppContext& app; juce::Uuid editId; EditTimeline& timeline; juce::Viewport& viewport;
    juce::OwnedArray<VersionKey> tabs;
    juce::TextEditor subheading;
    juce::TextButton freezeButton, changesButton;
    std::vector<LaneRect> laneRects; std::vector<ChangeRect> changeRects;
    std::vector<editversions::Change> changes; juce::uint64 changesHash = 0;
    int lastVersionCount = -1, lastCompare = -1;
};

/** 3.72.0: the lanes above the tracks just now, from the top down (the LANES key's menu): the version strip's, then the timeline's band. */
std::vector<lanefold::Lane> EditWindowComponent::foldableLanes() const
{
    std::vector<lanefold::Lane> out;
    if (versionStrip != nullptr) out = versionStrip->foldLanes();
    if (timeline == nullptr) return out;
    out.push_back ({ "markers", "Markers" });
    if (timeline->viewing <= 0) out.push_back ({ "feedback", "Feedback (the listeners' comments)" });
    out.push_back ({ "bars", "Bars" });                                        // (4.2.11)
    if (timeline->guideH() > 0) out.push_back ({ "guide", "Guide" });
    if (timeline->tuneH() > 0) out.push_back ({ "tuning", "Tuning" });
    if (timeline->videoH() > 0) out.push_back ({ "video", "Video" });
    return out;
}

EditWindowComponent::EditWindowComponent (AppContext& a, const juce::Uuid& id) : app (a), editId (id), laneFolds (a, id)
{
    app.wakeMixerOfEdit (editId);                           // 4.2.26: this edit's mixer is called on - its plug-ins start now, if they have not yet (not while a take records:
    wakeOnClick = std::make_unique<WakeOnClick> (*this, [this] { app.wakeMixerOfEdit (editId); });      //  then at the next click in this window once it has stopped, or when the edit is played)
    keymap::KeyMap::setSection (*this, "Edit window");      // 3.69.0: its keys are the "Edit window" list's (HotKeysLines.h, KeyMap.h)
    getProperties().set (ownsRKeyProperty(), true);         // R here butts the selected pieces together: it does not start a recording
    auto* vp = new EditViewport();
    timeline.reset (new EditTimeline (app, editId, *vp));
    vp->setViewedComponent (timeline.get(), false);
    vp->setScrollBarsShown (true, true);
    addAndMakeVisible (vp);
    viewportOwner.reset (vp);
    setWantsKeyboardFocus (true);
    keysKeeper = std::make_unique<KeepKeysOnTimeline> (*vp, *timeline);
    versionStrip = std::make_unique<VersionStrip> (app, editId, *timeline, *vp);          // 3.42.0: the versions
    versionStrip->goTo = [this] (double s) { goTo (s); };
    versionStrip->layoutChanged = [this] { resized(); };
    versionStrip->viewChanged = [this] { applyViewLock(); };                // 3.54.0: a frozen version on show - or the working edit again
    addAndMakeVisible (*versionStrip);
    // 3.72.0: the lanes above the tracks fold away (LaneFold.h): the timeline's and the strip's, one set of folds for the window
    timeline->folds = &laneFolds; versionStrip->folds = &laneFolds;
    timeline->refreshBand();
    timeline->lanesFolded = [this] { return laneFolds.countFolded (foldableLanes()); };
    timeline->onLanesKey = [this] (juce::Rectangle<int> at) { lanefold::showMenu (*this, laneFolds, foldableLanes(), at); };
    laneFolds.onHeightsCleared = [this] { timeline->guideOwnH = 0; };          // (3.79.0: "Lanes back to their usual heights" - the guide's too)
    laneFolds.onChange = [this]
    {
        timeline->refreshBand(); timeline->updateSize();
        resized(); versionStrip->repaint(); timeline->repaint();
    };

    nameCaption.setText ("Piece / Edit Window Name:", juce::dontSendNotification);
    addAndMakeVisible (nameBlock); addAndMakeVisible (infoLabel);

    // the time readout: where this edit's playhead is (moving while the edit plays); white when stopped, blue while anything plays, red while recording
    addAndMakeVisible (clock);
    clock.follow ([this]
                  {
                      if (app.isPlaying() && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == editId) return juce::jmax (0.0, app.playheadSecondsSmooth());
                      if (timeline != nullptr) timeline->cursorToPlayhead();    // (4.13.1: where a Stop has just left the playhead, at once)
                      return transportNow();
                  },
                  [this] { return app.engine.isRecording() ? TimeReadout::State::recording : app.isPlaying() ? TimeReadout::State::playing : TimeReadout::State::stopped; });
    clock.onJump = [this] (double s) { goTo (s); };
    clock.onFormatChanged = [this] { resized(); };
    nameEditor.setText (edit() ? edit()->name : "", false);
    auto commitEditName = [this]
    {
        if (auto* e = edit()) if (nameEditor.getText().isNotEmpty() && e->name != nameEditor.getText()) { e->name = nameEditor.getText(); if (app.project.syncEditMixers()) app.project.structureChanged(); else app.project.changed(); if (app.refreshTitles) app.refreshTitles(); }
    };
    nameEditor.onFocusLost = commitEditName;
    nameEditor.onReturnKey = [this, commitEditName] { commitEditName(); timeline->grabKeyboardFocus(); };     // Enter: the keyboard goes back to the timeline (its keys work at once)
    infoLabel.setColour (juce::Label::textColourId, theme::text);
    infoLabel.setMinimumHorizontalScale (1.0f);              // (3.48.0: on its shared line it is cut short with dots when room is short, not squeezed narrow)
    infoLabel.setTooltip ("How many takes are in this edit, its length, and marks 1 and 2. Click a join and press T (or double-click it) to trim; drag a piece to slide it; right-click a piece for its volume.");
    // 3.16.0: the edit always begins at 0:00 (the opening fade's first sample) - or, ticked, this many seconds later
    leadInBox.setTooltip ("The edit always begins at 0:00: move the opening fade or the first piece and everything moves with it. Tick this to leave this many seconds of silence before it instead.");
    leadInSecs.setTooltip ("Seconds of silence before the first edit (to a hundredth of a second)");
    leadInSecs.setInputRestrictions (7, "0123456789.");
    leadInSecs.setJustification (juce::Justification::centredRight);
    leadInUnit.setText ("s", juce::dontSendNotification);
    leadInUnit.setColour (juce::Label::textColourId, theme::text);
    if (auto* e = edit())
    {
        leadInBox.setToggleState (e->leadIn, juce::dontSendNotification);
        leadInSecs.setText (juce::String (e->leadInSeconds, 2), false);
    }
    leadInSecs.setEnabled (leadInBox.getToggleState());
    leadInBox.onClick = [this] { leadInSecs.setEnabled (leadInBox.getToggleState()); commitLeadIn(); };
    leadInSecs.onReturnKey = [this] { commitLeadIn(); timeline->grabKeyboardFocus(); };
    leadInSecs.onFocusLost = [this] { commitLeadIn(); };
    addAndMakeVisible (leadInBox); addAndMakeVisible (leadInSecs); addAndMakeVisible (leadInUnit);

    tracksButton.setTooltip ("The tracks (audio rows) of THIS edit: add one, remove one, or show every project track again. Drag a track's name up or down to change the order. Each track has its own mixer strip.");
    tracksButton.onClick = [this] { showTracksMenu(); };
    importButton.setTooltip ("Bring a multitrack recording (a multichannel / polyphonic WAV, or one mono / stereo file per track) into THIS edit, e.g. an already edited programme to mix. "
                             "You can also drag the files onto this window. Each track goes on its own row.");
    importButton.onClick = [this] { fixtools::showImportMenu (app, juce::Uuid::null(), &importButton, editId); };
    addAndMakeVisible (importButton);
    feedbackButton.setTooltip ("Comments from listeners: import the file they sent back (or a marker list exported from a review website) and see their comments as flags along the top of this timeline (click a flag to read it, tick it off, or write a reply: your replies go out in the next listening copy, where the listeners see the conversation). The file they send back ends in .fmnotes; a file with all the pieces puts each piece's comments on its own edit. Make the listening copy in Exports, on the Listening copy tab.");
    feedbackButton.onClick = [this] { showFeedbackMenu(); };
    addAndMakeVisible (feedbackButton); feedbackButton.setWantsKeyboardFocus (false);
    scoreButton.setTooltip ("The score of this edit (a PDF), in a window of its own that you can pin. Click: open / close it. The first time it asks for the PDF and keeps a copy of it in the project's PDFs folder. "
                            "Right-click: choose another PDF, or take the score off this edit.");
    scoreButton.onClick = [this] { scoreKey(); };
    // 3.68.0: the edit's video (Video.h)
    pictureButton.setTooltip ("The edit's video. Click: open / close the picture (the first time, it asks for the video file and lines it up with the music: "
                              "by its timecode, else by the camera's sound). Right-click: add more, the camera's sound, show / hide the video lane.");
    pictureButton.setClickingTogglesState (false);
    pictureButton.onClick = [this]
    {
        auto* e = edit(); if (e == nullptr) return;
        if (e->videos.empty()) video::addVideos (app, editId, getTopLevelComponent());
        else video::togglePicture (app, editId);
    };
    pictureButton.onMenu = [this] { timeline->showVideoLaneMenu (&pictureButton); };
    pictureButton.setWantsKeyboardFocus (false);
    addAndMakeVisible (pictureButton);
    scoreButton.onMenu = [this] { scoreMenu(); };
    scoreButton.setWantsKeyboardFocus (false);
    addAndMakeVisible (scoreButton);
    markersToggle.setTooltip ("Show or hide your own markers (the amber flags on the top line). Right-click that line to add one.");
    feedbackToggle.setTooltip ("Show or hide the comments: this edit's flags on the line under the markers, and the lane of every frozen version's comments above the timeline "
                               "(one colour for each person, a gold ring where you have written).");
    if (auto* e0 = edit()) { markersToggle.setToggleState (e0->showMarkers, juce::dontSendNotification); feedbackToggle.setToggleState (e0->showFeedback, juce::dontSendNotification); }
    markersToggle.onClick = [this] { if (auto* e1 = edit()) { e1->showMarkers = markersToggle.getToggleState(); app.project.markDirty(); timeline->repaint(); } };
    feedbackToggle.onClick = [this]
    {
        if (auto* e1 = edit()) { e1->showFeedback = feedbackToggle.getToggleState(); app.project.markDirty(); timeline->repaint(); }
        if (versionStrip != nullptr) { versionStrip->refreshFromEdit(); resized(); }      // (3.54.0: every version's comments lane goes with it)
    };
    for (auto* b : { &markersToggle, &feedbackToggle }) { addAndMakeVisible (b); b->setWantsKeyboardFocus (false); }
    addAndMakeVisible (tracksButton);
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<EditWindowComponent> (this)] { if (safe != nullptr) safe->checkMixerStrips(); });
    playButton.onClick = [this] { togglePlay(); };
    startButton.setTooltip ("Go to the start of the edit [Home]. While playing, play carries on from there.");
    backButton.setTooltip ("Back 5 seconds");
    fwdButton.setTooltip ("Forward 5 seconds");
    endTransportButton.setTooltip ("Go to the end of the last piece [End]. You can play on beyond it: the silence after the audio plays too.");
    startButton.onClick = [this] { goTo (0.0); };
    backButton.onClick = [this] { jumpBy (-5.0); };
    fwdButton.onClick = [this] { jumpBy (5.0); };
    endTransportButton.onClick = [this] { goToEnd(); };
    for (auto* b : { &startButton, &backButton, &fwdButton, &endTransportButton }) { addAndMakeVisible (b); b->setWantsKeyboardFocus (false); }
    trimButton.onClick = [this] { trimSelected(); };
    snipButton.onClick = [this] { snipAtPlayhead(); };                                      // 3.35.0: Snip (F1) and Glue (F3) beside the Trim window
    glueButton.onClick = [this] { setGlueMode (! timeline->glueMode); };
    deleteButton.onClick = [this] { deleteSelected(); };
    leftButton.onClick = [this] { moveSelected (-1); };
    rightButton.onClick = [this] { moveSelected (1); };
    endButton.onClick = [this] { if (auto* e = edit()) { e->insertAtEnd(); app.project.changed(); } };
    bounceButton.onClick = [this] { openBounce(); };
    videoButton.onClick = [this] { if (app.showVideoExport) app.showVideoExport (editId, this); };
    aafButton.onClick = [this] { if (app.showAafExport) app.showAafExport (editId, this); };
    automationButton.setClickingTogglesState (true);
    automationButton.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffc28a00));
    automationButton.setTooltip ("Automation: shows the automation rows - draw fader, pan, gain, send and plug-in moves on every track, Int Bus, Ext Bus and VCA (the buses and VCAs are listed under the tracks). "
                                 "Click to add a point, drag to move it, right-click / Shift-click / Ctrl-click to delete (hold Alt while dragging for fine moves). The label on the left of a row chooses what it shows; the + box adds another row under a track or bus "
                                 "and the - box takes one away. What is drawn plays (and is part of Bounce Out) whether the rows are shown or not. The points stay on the same music when the edit changes. Restart playback to hear changes.");
    automationButton.setToggleState (edit() != nullptr && edit()->automationOn, juce::dontSendNotification);
    automationButton.onClick = [this] { if (auto* e = edit()) { e->automationOn = automationButton.getToggleState(); app.project.changed(); timeline->updateSize(); timeline->repaint(); } };       // (the rows change: the buses and VCAs come under the tracks, or go)
    // With no 1 / 2 flags set, a piece that was selected whole (Ctrl + click) is loaded in full into the process window.
    // (4.2.26: an OVERDUB that was clicked, with no marks set, opens in ReTouch, the ReHarmoniSer and the Pitch window too - on its own audio, whole:
    //  overdubForTools(), and the tools' ...Overdub functions. It is not given marks, as a main piece is here: the marks are a stretch of the edit's
    //  main line, and the overdub lies over it.)
    auto withWholePiece = [this] (std::function<void()> run)
    {
        auto* e = edit(); bool temp = false;
        if (e != nullptr && (e->fixIn < 0.0 || e->fixOut <= e->fixIn) && ! timeline->selectedRegion.isNull() && ! e->isOverdub (timeline->selectedRegion))
            if (auto* r = e->findAny (timeline->selectedRegion))
            {
                const double rt = e->sampleRate > 0 ? e->sampleRate : 48000.0;
                e->fixIn = (double) r->startSample / rt; e->fixOut = (double) r->endSample() / rt; e->fixTracks.clear(); temp = true;
            }
        run();
        if (temp) if (auto* e2 = edit()) { e2->fixIn = -1.0; e2->fixOut = -1.0; }
    };
    pitchButton.setTooltip ("Two tabs. Pitch curve: draw a line of pitch against time between marks 1 and 2 (+100 cents at the top, -100 at the bottom), for a note that drifts flat or sharp; audition it, then accept or revert. "
                            "Pitch process: shifts the audio between the marks by semitones and / or cents (it can also process extra audio at each end, up to 9 s, so the edit points can be moved outward later). "
                            "With no marks set and an overdub clicked: that overdub, from its first sound to its last.");
    pitchButton.onClick = [this, withWholePiece] { if (const auto od = overdubForTools(); ! od.isNull()) { fixtools::pitchTabsOverdub (app, editId, od, this); return; } withWholePiece ([this] { fixtools::pitchTabsEdit (app, editId, this); }); };
    repairButton.setTooltip ("Shows the audio between marks 1 and 2 of all tracks as one spectrogram. Draw a box round a noise (drag its edges to adjust it) and rebuild it from the clean sound next to it (ReTouch), turn it up or down (Gain), "
                             "take the background noise out of it with the room tone (Denoise), or use De-click to find and mend clicks. Key: Enter, with marks 1 and 2 set. "
                             "With no marks set and an overdub clicked: that overdub's own audio, from its first sound to its last.");
    repairButton.onClick = [this, withWholePiece] { if (const auto od = overdubForTools(); ! od.isNull()) { fixtools::repairOverdub (app, editId, od, this); return; } withWholePiece ([this] { fixtools::repairEdit (app, editId, this); }); };
    roomToneButton.setTooltip ("Room tone: tells Fermata which part of the recording holds nothing but the room, on every track - a take marked as the room tone in a take window (right-click the take), "
                               "or marks 1 - 2 of this edit. Every track's noise is learned from it once and kept with the project; the ReTouch and Noise mode windows then denoise any box you draw with it.");
    roomToneButton.onClick = [this] { fixtools::roomToneEdit (app, editId, this); };
    noiseModeButton.setTooltip ("Noise mode: the whole edit in one spectral window (built once at several zoom levels) with Gain, ReTouch, De-click and the denoiser all to hand while it plays. "
                                "Each fix goes into the edit at once and the next works on the result; Undo takes one off; Write back to clip keeps them (the window stays open); Finished closes it. No marks needed.");
    noiseModeButton.onClick = [this] { fixtools::noiseModeEdit (app, editId, this); };
    reharmoniserButton.setTooltip ("ReHarmoniSer: retunes single out-of-tune notes in the audio between marks 1 and 2 of all tracks, every track in exactly the same way; check it by ear, then Write back to clip. "
                                   "With no marks set and an overdub clicked: the notes of that overdub, from its first sound to its last");
    reharmoniserButton.onClick = [this, withWholePiece] { if (const auto od = overdubForTools(); ! od.isNull()) { fixtools::reharmoniserOverdub (app, editId, od, this); return; } withWholePiece ([this] { fixtools::reharmoniserEdit (app, editId, this); }); };
    retimerButton.setTooltip ("ReTimEr: slows down or speeds up the music without changing its pitch, on every track together - the piece you clicked (evenly, with 20 s of its take "
                              "either side so its edit points can still be trimmed), or the part between marks 1 and 2 (with a ramp into the new speed and one back out). "
                              "Everything after it moves along. Listen to it, then Write back to clip.");
    retimerButton.onClick = [this] { openRetimer (app, editId, timeline->selectedRegion, this); };
    alignButton.setTooltip ("Align spot mics: measure how much earlier each spot mic hears the music than the main pair, on this edit (between marks 1 and 2, "
                            "or all of it), and delay it to line up - in every mixer; the files are not changed. Useful in post when there was no time in the session.");
    alignButton.onClick = [this] { if (app.showAlign) app.showAlign (true, editId); };
    exportProcButton.setTooltip ("Export for Processing: the part between marks 1 and 2 (every track, or the ones chosen with Ctrl + Alt + drag), out to other software. "
                                 "A menu: Create files to edit (to the Processing Media folder; re-link them afterwards with a right-click on the 'Waiting for corrected audio' block), "
                                 "or Open in a program you have linked (iZotope RX, Melodyne ...): it opens with 2 seconds extra each side, and each file saved there comes back "
                                 "into the edit by itself, replacing only the marked part (Ctrl+Z takes it out). Add a program... links another one");
    exportProcButton.onClick = [this] { rxlink::showExportMenu (app, editId, &exportProcButton); };       // (3.24.0: a menu; the Edit in RX button of 3.22.0 is in it)
    undoFixButton.setTooltip ("Undo the last pitch correction, repair, de-click, denoise, ReTimEr or export for processing (the original audio files were never touched)");
    undoFixButton.onClick = [this] { fixtools::undoLastFix (app); };
    bounceButton.setTooltip ("Make a master file of this edit through its own mixer (or another mixer)");
    aafButton.setTooltip ("Export AAF: this edit as an AAF for Pro Tools, Resolve or Pyramix - the pieces of every track with their crossfades, the takes' files linked by their paths, and each file's source timecode from the LTC track");
    videoButton.setTooltip ("Export for video edit: the stereo mix of this edit, the takes' timecode as audio with no fades, and a check file with both - three files of exactly the same length for the picture editor");
    bounceButton.setColour (juce::TextButton::buttonOnColourId, theme::accent);        // lit (gold) only while the Bounce Out window is open, which is also while it is bouncing (see timerCallback)
    mixerButton.setTooltip ("Opens the mixer of this edit. The edit always plays through it (and is bounced through it), so each piece can have its own mix. It started as a copy of the processing mixer");
    ltcButton.setTooltip ("Show or hide the LTC (timecode) track of this edit. The LTC pieces never fade or crossfade: each starts hard, and stops one sample before the next piece's fade-in begins.");
    ltcButton.onClick = [this]
    {
        if (auto* e = edit())
        {
            e->showLtc = ! e->showLtc;
            ltcButton.setToggleState (e->showLtc, juce::dontSendNotification);     // (4.2.1: lit while the LTC track is shown)
            app.project.changed(); timeline->repaint();
        }
    };
    ltcButton.setColour (juce::TextButton::buttonOnColourId, theme::accent);
    if (auto* e0 = edit()) ltcButton.setToggleState (e0->showLtc, juce::dontSendNotification);
    guideToggle.setTooltip ("Shows or hides the visual guide: a take (or part of one) of one track, shown above the tracks to line the edit's timing up against - "
                            "for example the run-through recorded at the start of the session. Set it in a take window: right-click a track's clip > Use as edit window visual guide track. "
                            "Drag the guide sideways to line it up; its S plays it on its own. It never plays with the edit and is never bounced.");
    guideToggle.setClickingTogglesState (true);
    guideToggle.setColour (juce::TextButton::buttonOnColourId, theme::accent);
    guideToggle.onClick = [this]
    {
        if (auto* e = edit())
        {
            e->showGuide = guideToggle.getToggleState();
            if (! e->showGuide && timeline->guideSolo) timeline->setGuideSolo (false);
            app.project.markDirty(); timeline->updateSize(); timeline->repaint();
        }
    };
    timeline->onGuideChanged = [this] { refreshGuideButton(); };
    timeline->onGlue = [this] (int k) { glueSnip (k); };
    refreshGuideButton();
    mixerButton.onClick = [this] { if (auto* m = app.project.mixerOfEdit (editId)) { if (app.showMixer) app.showMixer (m->id); } };
    zoomInButton.onClick = [this] { timeline->zoom (1.5); };
    zoomOutButton.onClick = [this] { timeline->zoom (1.0 / 1.5); };
    slipLeftToggle.setTooltip ("When you slide a piece, every piece BEFORE it slides with it (off: they stay where they are).");
    slipRightToggle.setTooltip ("When you slide a piece, every piece AFTER it slides with it (off: they stay where they are).");
    shuffleToggle.setTooltip ("Shuffle on: drag a piece by its top banner and it stays put while its outline follows the mouse; once the outline is more than half-way across the piece next to it, the two swap places (their joins get the standard crossfade, nothing else moves). Keep dragging to pass more pieces. The Slip buttons are not used. Off: a piece goes wherever you drop it, leaving silence if you want.");
    insertFlagToggle.setToggleState (app.showInsertFlag, juce::dontSendNotification);
    insertFlagToggle.setTooltip ("Show or hide the INSERT flag (where the next take will be placed). Hide it while you are only working on fades.");
    insertFlagToggle.onClick = [this] { app.setShowInsertFlag (insertFlagToggle.getToggleState()); };
    shuffleToggle.onClick = [this] { timeline->shuffleMode = shuffleToggle.getToggleState(); };
    slipLeftToggle.setToggleState (app.trimSlipLeft, juce::dontSendNotification);          // the same Slip Left / Slip Right setting as the trim window: on by default, remembered
    slipRightToggle.setToggleState (app.trimSlipRight, juce::dontSendNotification);
    timeline->slipLeft = app.trimSlipLeft; timeline->slipRight = app.trimSlipRight;
    slipLeftToggle.onClick  = [this] { timeline->slipLeft = slipLeftToggle.getToggleState(); app.setTrimSlip (slipLeftToggle.getToggleState(), app.trimSlipRight); };     // (the other one as it is now)
    slipRightToggle.onClick = [this] { timeline->slipRight = slipRightToggle.getToggleState(); app.setTrimSlip (app.trimSlipLeft, slipRightToggle.getToggleState()); };
    for (auto* b : std::initializer_list<juce::Button*> { &playButton, &trimButton, &snipButton, &glueButton, &deleteButton, &leftButton, &rightButton, &endButton, &zoomInButton, &zoomOutButton, &bounceButton, &videoButton, &aafButton, &mixerButton, &ltcButton, &guideToggle, &automationButton, &pitchButton, &repairButton, &roomToneButton, &noiseModeButton, &reharmoniserButton, &retimerButton, &exportProcButton, &undoFixButton, &alignButton,
                                                          &slipLeftToggle, &slipRightToggle, &shuffleToggle, &insertFlagToggle })
    {
        addAndMakeVisible (b);
        b->setWantsKeyboardFocus (false);
    }
    trimButton.setColour (juce::TextButton::buttonOnColourId, theme::accent);          // lit (gold) only while this edit's Trim window is open (see timerCallback)
    playButton.setIcon (Icon::Play, "Play / Stop [Space]"); startButton.setIcon (Icon::Start, "Return to start [Home]"); backButton.setIcon (Icon::Rewind, "Rewind 5 seconds");
    fwdButton.setIcon (Icon::Forward, "Forward 5 seconds"); endTransportButton.setIcon (Icon::End, "Go to the end [End]");
    trimButton.setIcon (Icon::Trim, "Trim Window [T]"); snipButton.setIcon (Icon::Snip, "Snip at the playhead [F1]"); glueButton.setIcon (Icon::Glue, "Glue mode [F3]: click a snip to glue it back together");
    glueButton.setColour (juce::TextButton::buttonOnColourId, theme::accent);          // lit while glue mode is on
    deleteButton.setIcon (Icon::Delete, "Delete piece"); leftButton.setIcon (Icon::Earlier, "Move earlier"); rightButton.setIcon (Icon::Later, "Move later");
    bounceButton.setIcon (Icon::Bounce, "Bounce Out"); videoButton.setIcon (Icon::VideoExport, "Export for video edit"); aafButton.setIcon (Icon::AafExport, "Export AAF"); mixerButton.setIcon (Icon::Mixer, "Edit Mixer"); automationButton.setIcon (Icon::Automation, "Automation");
    guideToggle.setIcon (Icon::Guide, "Visual guide (show / hide)");
    pitchButton.setIcon (Icon::Pitch, "Pitch & Pitch curve"); repairButton.setIcon (Icon::Repair, "ReTouch, DeClick & Denoise [Enter]"); reharmoniserButton.setIcon (Icon::Reharm, "ReHarmoniSer [H]"); alignButton.setIcon (Icon::Align, "Align spot mics");
    roomToneButton.setIcon (Icon::RoomTone, "Room tone"); noiseModeButton.setIcon (Icon::NoiseMode, "Noise mode"); retimerButton.setIcon (Icon::ReTimEr, "ReTimEr");
    undoFixButton.setIcon (Icon::Undo, "Undo fix"); tracksButton.setIcon (Icon::Tracks, "Tracks"); feedbackButton.setIcon (Icon::Feedback, "Feedback");
    endButton.setIcon (Icon::NextAtEnd, "Next goes at end"); exportProcButton.setIcon (Icon::ExportProc, "Export for Processing"); importButton.setIcon (Icon::ImportMulti, "Multitrack import");
    markersToggle.setIcon (Icon::Markers, "Markers"); feedbackToggle.setIcon (Icon::FeedbackMarkers, "Feedback markers");
    slipLeftToggle.setIcon (Icon::SlipLeft, "Slip Left"); slipRightToggle.setIcon (Icon::SlipRight, "Slip Right"); shuffleToggle.setIcon (Icon::Shuffle, "Shuffle"); insertFlagToggle.setIcon (Icon::InsertFlag, "Insert flag");
    for (auto* t : { &markersToggle, &feedbackToggle, &slipLeftToggle, &slipRightToggle, &shuffleToggle, &insertFlagToggle })
    { t->setClickingTogglesState (true); t->setColour (juce::TextButton::buttonOnColourId, theme::accent); }
    playheadMode.setTooltip ("Playhead behaviour. Lit: the playhead moves with the time, so after Stop the next Play carries on from where you stopped. "
                             "Off: it jumps back to where playback began. (The same setting in every window.)");
    playheadMode.onClick = [this] { app.setPlayheadFollows (! app.playheadFollows); };
    playheadMode.setToggleState (app.playheadFollows, juce::dontSendNotification);
    playheadMode.setWantsKeyboardFocus (false);
    addAndMakeVisible (playheadMode);
    waveColourBtn.setTooltip ("WaveColour. Lit: the waveforms are coloured by their sound. The hue is the pitch (red low, green middle, blue high); vivid colour is a clear note, pale colour is noise; BLACK is a thump below 100 Hz, such as a kicked mic stand (right-click: how readily a quieter knock is drawn black - Normal, Light, Medium, Strong). Off: ordinary waveforms. (The same in every window.)");
    waveColourBtn.onClick = [this] { app.setWaveColourOn (editId, ! app.waveColourOn (editId)); };      // (4.2.23: this window's own)
    waveColourBtn.onMenu = [this] { app.showWaveColourMenu (&waveColourBtn, editId); };      // 3.61.0: how readily a knock is drawn black
    waveColourBtn.setToggleState (app.waveColourOn (editId), juce::dontSendNotification);
    waveColourBtn.setWantsKeyboardFocus (false);
    addAndMakeVisible (waveColourBtn);
    waveCompressBtn.setTooltip ("Compressed waveforms (the picture only, never the sound). Lit: quiet passages are drawn much bigger and loud ones a little smaller, so music that swings from fff to ppp shows both. "
                                "Click: on / off. Right-click: Light, Medium or Strong. (The take, edit and trim windows each have their own; remembered.)");
    waveCompressBtn.onClick = [this] { app.setWaveCompress (AppContext::waveEdit, app.waveCompress[AppContext::waveEdit] > 0 ? 0 : app.waveCompressLast[AppContext::waveEdit]); };
    waveCompressBtn.onMenu = [this] { app.showWaveCompressMenu (AppContext::waveEdit, &waveCompressBtn); };
    waveCompressBtn.setToggleState (app.waveCompress[AppContext::waveEdit] > 0, juce::dontSendNotification);
    waveCompressBtn.setWantsKeyboardFocus (false);
    addAndMakeVisible (waveCompressBtn);
    tuningBtn.setTooltip ("Tuning line. Lit: a lane under the take banners shows the ensemble's tuning across each take - green on pitch, red going sharp, blue going flat (+-25 c across the lane), measured while a take records and kept with it. "
                            "Right-click: Relative (from where each take starts) or Absolute (from A = 440 Hz, or the A you set), the tracks it is measured from, show / hide. Hover over the line for the value. (The same in every window.)");                // 3.63.0
    tuningBtn.onClick = [this] { app.setTuningShow (! app.tuningShow); };
    tuningBtn.onMenu = [this] { app.showTuningMenu (&tuningBtn, true); };
    tuningBtn.setToggleState (app.tuningShow, juce::dontSendNotification);
    tuningBtn.setWantsKeyboardFocus (false);
    addAndMakeVisible (tuningBtn);
    loopToggle.setTooltip ("Loop: when lit, Play repeats the area between marks 1 and 2 (the same marks the pitch and repair tools use) over and over until you press Stop. Key L.");
    loopToggle.onClick = [this] { loopChanged(); };
    loopToggle.setWantsKeyboardFocus (false);
    addAndMakeVisible (loopToggle);

    timeline->updateSize();
    app.project.addChangeListener (this);
    startTimerHz (10);
    // 4.1.0 (asked for on 6 December 2026): each picture button's name, to be written in the button (Project menu > Names on buttons), and its
    // tooltip cut to its name, its key and ONE short sentence. What the tooltips used to say, in full, is in docs/BUTTONS.md, for the manual.
    playButton.setWords ("Play", "Play / Stop [Space]: plays from the playhead, or stops.");
    startButton.setWords ("Start", "Return to start [Home]: goes to the start of the edit.");
    backButton.setWords ("-5 s", "Rewind: back 5 seconds.");
    fwdButton.setWords ("+5 s", "Forward: on 5 seconds.");
    endTransportButton.setWords ("End", "Go to the end [End]: goes to the end of the last piece.");
    trimButton.setWords ("Trim", "Trim Window [T]: opens the selected join in the trim window.");
    snipButton.setWords ("Snip", "Snip [F1]: cuts the piece at the playhead.");
    glueButton.setWords ("Glue", "Glue [F3]: click a snip to join it back together.");
    deleteButton.setWords ("Delete", "Delete piece: removes the selected piece.");
    leftButton.setWords ("Earlier", "Move earlier: moves the selected piece one place earlier.");
    rightButton.setWords ("Later", "Move later: moves the selected piece one place later.");
    bounceButton.setWords ("Bounce", "Bounce Out: makes a master file of this edit through its mixer.");
    videoButton.setWords ("Video", "Export for video edit: the mix, the timecode and a check file for the picture editor.");
    aafButton.setWords ("AAF", "Export AAF: this edit as an AAF for Pro Tools, Resolve or Pyramix.");
    mixerButton.setWords ("Mixer", "Edit Mixer: opens the mixer this edit plays through.");
    automationButton.setWords ("Autom.", "Automation: shows the rows for drawing fader, pan, send and plug-in moves.");
    pitchButton.setWords ("Pitch", "Pitch: corrects the pitch between marks 1 and 2.");
    repairButton.setWords ("ReTouch", "ReTouch, DeClick & Denoise [Enter]: repairs noises between marks 1 and 2, on a spectrogram.");
    reharmoniserButton.setWords ("ReHarm", "ReHarmoniSer [H]: retunes single notes between marks 1 and 2.");
    retimerButton.setWords ("ReTimEr", "ReTimEr: slows down or speeds up the music without changing its pitch.");
    undoFixButton.setWords ("Undo fix", "Undo fix: undoes the last pitch correction, repair, ReTimEr or export for processing.");
    tracksButton.setWords ("Tracks", "Tracks: adds, removes and orders the tracks of this edit.");
    feedbackButton.setWords ("Feedback", "Feedback: imports listeners' comments and shows them as flags.");
    endButton.setWords ("To end", "Next goes at end: moves the INSERT flag to the end of the edit.");
    exportProcButton.setWords ("Export", "Export for Processing: sends the part between marks 1 and 2 out to other software.");
    importButton.setWords ("Import", "Multitrack import: brings a multitrack recording into this edit.");
    alignButton.setWords ("Align", "Align spot mics: measures and sets each spot mic's delay against the main pair.");
    roomToneButton.setWords ("Room", "Room tone: tells fermata which part of the recording is only the room.");
    noiseModeButton.setWords ("Noise", "Noise mode: the whole edit in one spectral window, with the repair tools to hand.");
    slipLeftToggle.setWords ("Slip L", "Slip Left: the pieces before the one you slide move with it.");
    slipRightToggle.setWords ("Slip R", "Slip Right: the pieces after the one you slide move with it.");
    shuffleToggle.setWords ("Shuffle", "Shuffle: drag a piece by its banner to swap it with its neighbour.");
    insertFlagToggle.setWords ("INSERT", "Insert flag: shows or hides the INSERT flag.");
    markersToggle.setWords ("Markers", "Markers: shows or hides your markers.");
    feedbackToggle.setWords ("Comments", "Feedback markers: shows or hides the listeners' comments.");
    guideToggle.setWords ("Guide", "Visual guide: shows or hides the guide take above the tracks.");
    // 4.2.1 (asked for on 6 December 2026: "These 4 icons were not updated. They need the title, resizing to be the same size as the other icons and their
    // hover over descriptions shortening ... PDF, Video and LTC should also have some little icons and made into squares"): the small toggles and the
    // word keys get their names and one-sentence tooltips like the rest. What their tooltips said in full is in docs/BUTTONS.md.
    playheadMode.setWords ("Playhead", "Playhead: lit, Play carries on from where you stopped; off, it goes back to where it began.");
    waveColourBtn.setWords ("Colour", "WaveColour: colours the waveforms by their sound (right-click: how readily a knock shows black).");
    waveCompressBtn.setWords ("Compress", "Compressed waveforms: draws quiet passages bigger - the picture only (right-click: how much).");
    tuningBtn.setWords ("Tuning", "Tuning line: shows the ensemble's tuning across each take (right-click: its settings).");
    loopToggle.setWords ("Loop", "Loop [L]: Play repeats the part between marks 1 and 2 until you stop it.");
    scoreButton.setWords ("PDF", "Score: opens or closes this edit's PDF (right-click: choose another).");
    pictureButton.setWords ("Video", "Video: opens or closes the edit's picture (right-click: the video's menu).");
    ltcButton.setIcon (Icon::Ltc, {});
    ltcButton.setWords ("LTC", "LTC: shows or hides this edit's timecode track.");
    setSize (juce::jlimit (900, 1700, juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()->userArea.getWidth() - 60), 420);
}

void EditWindowComponent::checkStep (const juce::String& what)
{
    if (what.startsWith ("overdub-tool:")) { checkOverdubTool (what.fromFirstOccurrenceOf (":", false, false)); return; }      // (4.2.26)
    if (what == "wake-click") { if (wakeOnClick != nullptr && wakeOnClick->wake) wakeOnClick->wake(); return; }               // (4.2.26: what a click anywhere in the window asks for)
    if (what == "strip")
    {
        // 4.2.32 (for tools/fit-check): the versions strip is no longer drawn ten times a second - only when what it shows is something else, and
        // once a second regardless. Left alone for 3 s it is drawn about 3 times (it was 30); then two things it shows are changed behind its
        // back, with nobody asking it to draw: the timeline is scrolled, and a comment of a frozen version is ticked off. Each must be on the
        // screen within its timer's next ticks.
        if (versionStrip == nullptr || viewportOwner == nullptr) { juce::Logger::writeToLog ("check: strip - WRONG: this edit window has no versions strip"); return; }
        juce::Component::SafePointer<EditWindowComponent> safe (this);
        const int d0 = versionStrip->timesDrawn;
        juce::Timer::callAfterDelay (3000, [safe, d0]
        {
            if (safe == nullptr || safe->versionStrip == nullptr) return;
            const int idle = safe->versionStrip->timesDrawn - d0;
            const int d1 = safe->versionStrip->timesDrawn;
            const int xWas = safe->viewportOwner->getViewPositionX();
            safe->viewportOwner->setViewPosition (xWas + 60, safe->viewportOwner->getViewPositionY());
            const bool scrolled = safe->viewportOwner->getViewPositionX() != xWas;
            juce::Timer::callAfterDelay (450, [safe, idle, d1, scrolled]
            {
                if (safe == nullptr || safe->versionStrip == nullptr) return;
                const bool afterScroll = ! scrolled || safe->versionStrip->timesDrawn > d1;
                const int d2 = safe->versionStrip->timesDrawn;
                bool ticked = false;
                if (auto* e = safe->app.project.findEdit (safe->editId))
                    for (auto& v : e->versions)
                        if (v.edit != nullptr && ! v.edit->feedback.empty()) { v.edit->feedback.front().done = ! v.edit->feedback.front().done; ticked = true; break; }
                juce::Timer::callAfterDelay (450, [safe, idle, afterScroll, scrolled, d2, ticked]
                {
                    if (safe == nullptr || safe->versionStrip == nullptr) return;
                    const bool afterTick = safe->versionStrip->timesDrawn > d2;
                    const bool ok = idle <= 5 && afterScroll && ticked && afterTick;
                    juce::Logger::writeToLog ("check: strip - left alone for 3 s the versions strip was drawn " + juce::String (idle) + " times (it was 30; once a second now); "
                                              "drawn again within half a second of the timeline being scrolled: " + (! scrolled ? "(the timeline is too short to scroll here)" : afterScroll ? "yes" : "NO") + "; and of a comment being ticked off: "
                                              + (! ticked ? "(no frozen version with a comment to tick)" : afterTick ? "yes" : "NO") + " - " + (ok ? "as it should be" : "WRONG"));
                });
            });
        });
        return;
    }
    if (timeline != nullptr) timeline->checkStep (what);
}

/** For the small-screen check (tools/fit-check, 4.2.26): the edit's first overdub is clicked with no marks 1 / 2 set and one of the tool buttons is
    pressed - "retouch", "reharmoniser" or "pitch" - as the person would. What the buttons are given is written to the log first: the overdub when
    nothing is marked; nothing of the kind once marks are set, or when a main piece is the one that was clicked. */
void EditWindowComponent::checkOverdubTool (const juce::String& tool)
{
    auto note = [] (const juce::String& what, bool ok, const juce::String& detail)
    { juce::Logger::writeToLog ("check: overdub tools - " + what + ": " + detail + (ok ? " - as it should be" : " - WRONG")); };
    auto* e = edit();
    if (e == nullptr || timeline == nullptr || e->overdubs.empty() || e->regions.empty()) { note ("an edit with an overdub", false, "there is none"); return; }
    const auto od = e->overdubs.front().id, mainPiece = e->regions.front().id;
    const double in = e->fixIn, out = e->fixOut;
    e->fixIn = e->fixOut = -1.0;
    timeline->selectedRegion = od; timeline->selectedRegions = { od }; timeline->selectedJoin = -1;
    const bool given = overdubForTools() == od;
    e->fixIn = 1.0; e->fixOut = 2.0;
    const bool marksWin = overdubForTools().isNull();
    e->fixIn = e->fixOut = -1.0;
    timeline->selectedRegion = mainPiece;
    const bool mainIsNot = overdubForTools().isNull();
    timeline->selectedRegion = od;
    note ("the overdub clicked, no marks", given, given ? "the tools are given the overdub" : "they are not given it");
    note ("the overdub clicked, marks 1 and 2 set", marksWin, marksWin ? "the tools work between the marks" : "the overdub is given all the same");
    note ("a main piece clicked, no marks", mainIsNot, mainIsNot ? "no overdub is given" : "an overdub is given");
    juce::ignoreUnused (in, out);                               // (the marks stay off: the tool opens on the overdub)
    if (tool == "retouch") repairButton.onClick();
    else if (tool == "reharmoniser") reharmoniserButton.onClick();
    else if (tool == "pitch") pitchButton.onClick();
}

EditWindowComponent::~EditWindowComponent()
{
    app.endVersionView (editId);                           // 3.54.0: a frozen version on show, or its mixer in use, ends with the window
    versionStrip.reset(); app.clearTransportHandler (this); app.project.removeChangeListener (this);
}

/** 3.54.0: while a frozen version is on show (look and listen) every key of this window that changes the edit is dim; they come back with the
    working edit. Left alone: the transport, the zoom and view keys, the score, the mixer, the markers' and the comments' keys. */
void EditWindowComponent::applyViewLock()
{
    const bool work = timeline == nullptr || timeline->viewing == 0;
    for (juce::Component* c : std::initializer_list<juce::Component*> { &trimButton, &snipButton, &glueButton, &deleteButton, &leftButton, &rightButton, &bounceButton, &videoButton, &aafButton,
                                 &automationButton, &pitchButton, &repairButton, &reharmoniserButton, &retimerButton, &undoFixButton, &tracksButton, &endButton, &exportProcButton,
                                 &importButton, &alignButton, &roomToneButton, &noiseModeButton, &slipLeftToggle, &slipRightToggle, &shuffleToggle, &insertFlagToggle, &guideToggle,
                                 &loopToggle, &ltcButton, &leadInBox, &leadInSecs, &nameEditor })
        c->setEnabled (work);
    if (work) { if (auto* e = edit()) leadInSecs.setEnabled (e->leadIn); refreshGuideButton(); }
    resized(); repaint();
}

void EditWindowComponent::resized()
{
    if (trimVeil != nullptr) { trimVeil->setBounds (getLocalBounds()); trimVeil->toFront (false); }      // (4.2.24)
    auto r = getLocalBounds().reduced (6);
    using grid::FlowItem;
    shownNames = IconButton::showNames();                         // (4.1.0: with their names in them the picture buttons are bigger)
    int ih = shownNames ? 32 : 26;                                // the picture buttons: 46 x 32 with their names in them (4.2.0: 32 high, was 38), 34 x 26 without
    const int clockW = clock.getIdealWidth (kClockH) + 4;
    // the picture buttons: to the right of the time readout, on as many lines as they need (two fit in the readout's height)
    auto itemsFor = [&] (const int IW, const int IH)
    {
        return std::vector<FlowItem>
        {
            { &startButton, IW, IH, 2 }, { &backButton, IW, IH, 2 }, { &playButton, IW, IH, 2 }, { &fwdButton, IW, IH, 2 }, { &endTransportButton, IW, IH, 6 }, { &playheadMode, IW, IH, 2 }, { &waveColourBtn, IW, IH, 2 }, { &waveCompressBtn, IW, IH, 2 }, { &tuningBtn, IW, IH, 2 }, { &loopToggle, IW, IH, 14 },
            { &trimButton, IW, IH, 2 }, { &snipButton, IW, IH, 2 }, { &glueButton, IW, IH, 8 }, { &deleteButton, IW, IH, 14 },
            { &leftButton, IW, IH, 2 }, { &rightButton, IW, IH, 6 }, { &endButton, IW, IH, 14 },
            { &bounceButton, IW, IH, 2 }, { &videoButton, IW, IH, 2 }, { &aafButton, IW, IH, 2 }, { &mixerButton, IW, IH, 6 }, { &ltcButton, IW, IH, 6 }, { &guideToggle, IW, IH, 14 },
            { &automationButton, IW, IH, 14 },
            { &pitchButton, IW, IH, 2 }, { &repairButton, IW, IH, 2 }, { &roomToneButton, IW, IH, 2 }, { &noiseModeButton, IW, IH, 2 }, { &reharmoniserButton, IW, IH, 2 }, { &retimerButton, IW, IH, 10 }, { &exportProcButton, IW + 8, IH, 2 }, { &undoFixButton, IW, IH, 14 }, { &alignButton, IW, IH, 14 },
            { &tracksButton, IW, IH, 2 }, { &importButton, IW + 8, IH, 14 }, { &feedbackButton, IW, IH, 8 }, { &markersToggle, IW, IH, 2 }, { &feedbackToggle, IW + 8, IH, 8 }, { &scoreButton, IW, IH, 2 }, { &pictureButton, IW, IH, 14 },
            { &slipLeftToggle, IW + 8, IH, 2 }, { &slipRightToggle, IW + 8, IH, 6 }, { &shuffleToggle, IW, IH, 2 }, { &insertFlagToggle, IW, IH, 14 }
        };
    };
    auto items = itemsFor (shownNames ? 46 : 34, ih);
    const std::vector<FlowItem> zoomItems { { &zoomOutButton, 34 }, { &zoomInButton, 34 } };
    // the head: the edit's name (its caption above it), then the time readout; the buttons to the right of the readout, a group never split between two lines
    const int y0 = r.getY() + 4;
    const int btnRight = r.getRight() - grid::cornerReserve;      // (clear of the pin and sun / moon buttons in the corner)
    // 3.73.0: the buttons on two lines whenever squeezing can do it (HeadButtons.h) - narrower buttons and gaps, and the name box 170 wide (240),
    // then 150 when the groups may split too
    auto nameWAt = [] (int level) { return level == 0 ? 240 : level == 1 ? 170 : 150; };
    auto roomAt = [&] (int level) { return btnRight - (r.getX() + nameWAt (level) + 10 + clockW + 14); };
    auto way = headbuttons::choose (items, roomAt);
    if (shownNames && way.lines > 2)                           // 4.2.0: a window too narrow for two lines of NAMED buttons: two lines come first, the names go
    {
        auto plain = itemsFor (34, 26);
        auto plainWay = headbuttons::choose (plain, roomAt);
        if (plainWay.lines < way.lines) { items = std::move (plain); way = std::move (plainWay); ih = 26; }
    }
    const int nameW = nameWAt (way.level);
    int x = r.getX();
    nameBlock.setBounds (x, y0, nameW, nameBlock.idealHeight()); x += nameW + 10;
    clock.setBounds (x, y0, clockW, kClockH);                  x += clockW + 14;
    int headH = juce::jmax (nameBlock.getBottom(), y0 + kClockH + 4) - r.getY();
    if (btnRight - x >= 300)
    {
        headH = juce::jmax (headH, grid::flow (juce::Rectangle<int> (x, r.getY(), btnRight - x, headH), way.items, true, nullptr, way.keepGroups));
        lanefold::placeZoomKeys (r, zoomOutButton, zoomInButton, ih);         // 3.72.0: - and + on the second line, under the corner's buttons
    }
    else                                                       // a narrow window: the buttons go under the head, across the whole width
    {
        auto all = items; all.insert (all.end(), zoomItems.begin(), zoomItems.end());
        headH += grid::flow (juce::Rectangle<int> (r.getX(), r.getY() + headH, r.getWidth(), 0), all, true, nullptr, true);
    }
    r.removeFromTop (headH + 2);
    // 3.48.0 (asked for on 10 November 2026): one line where there were two. The versions' keys (the Edit tabs, the subheading, Freeze, Changes) come
    // first - they stay where they are whatever the text says - then the line of text (how many takes, how long, the hint), then the lead-in box at
    // the right. The text gives way first (it is cut short with dots); only when not even "9 Takes, 04:53" would fit - a narrow window, or many
    // frozen versions - does the text keep a line of its own above the keys, as it had from 3.42.0.
    constexpr int leadInW = 16 + 58 + 4 + 232, textLeast = 150;
    auto textAndLeadIn = [this] (juce::Rectangle<int> row)
    {
        leadInUnit.setBounds (row.removeFromRight (16));
        leadInSecs.setBounds (row.removeFromRight (58).reduced (0, 1));
        row.removeFromRight (4);
        leadInBox.setBounds (row.removeFromRight (232));
        infoLabel.setBounds (row.reduced (4, 0));
    };
    if (versionStrip != nullptr && r.getWidth() - leadInW - textLeast >= versionStrip->keysNeed())
    {
        const auto strip = r.removeFromTop (versionStrip->idealHeight());
        versionStrip->rightReserve = leadInW + textLeast;
        versionStrip->setBounds (strip); versionStrip->resized();           // (resized by hand: the keys' room may have changed though the strip's own size has not)
        auto row = strip.withHeight (VersionStrip::kTabsH).reduced (0, 2);
        row.setLeft (strip.getX() + versionStrip->keysRight() + 6);
        textAndLeadIn (row);
        r.removeFromTop (2);
    }
    else
    {
        textAndLeadIn (r.removeFromTop (22));
        r.removeFromTop (4);
        if (versionStrip != nullptr)
        {
            versionStrip->rightReserve = 0;
            versionStrip->setBounds (r.removeFromTop (versionStrip->idealHeight())); versionStrip->resized();
            r.removeFromTop (2);
        }
    }
    if (viewportOwner != nullptr) { viewportOwner->setBounds (r); if (timeline != nullptr) timeline->updateSize(); }
}

bool EditWindowComponent::isInterestedInFileDrag (const juce::StringArray& files)
{
    if (app.editHeldByTrim (editId)) return false;                // (4.2.24: locked while its Trim window is open)
    for (auto& f : files) { juce::File x (f); if (x.isDirectory() || fixtools::isAudioFile (x)) return true; }
    return false;
}

void EditWindowComponent::filesDropped (const juce::StringArray& files, int, int)
{
    if (timeline->viewing > 0) { app.setNotice ("A frozen version is on show: look and listen only. Click the newest Edit key to carry on working."); return; }
    juce::Array<juce::File> list; for (auto& f : files) list.add (juce::File (f));
    fixtools::importTakes (app, juce::Uuid::null(), list, this, editId);
}

void EditWindowComponent::commitLeadIn()
{
    auto* e = edit();
    if (e == nullptr) return;
    const double secs = std::round (juce::jlimit (0.0, 3600.0, leadInSecs.getText().getDoubleValue()) * 100.0) / 100.0;       // (to a hundredth of a second)
    leadInSecs.setText (juce::String (secs, 2), false);
    const bool on = leadInBox.getToggleState();
    if (e->leadIn == on && std::abs (e->leadInSeconds - secs) < 0.0001) return;
    e->leadIn = on; e->leadInSeconds = secs;
    app.project.changed();                                                 // (the edit moves to its new start on the next tick: AppContext::anchorEdits)
}

double EditWindowComponent::transportNow() const
{
    auto* e = edit();
    if (e == nullptr) return 0.0;
    if (app.isPlaying() && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == editId) return juce::jmax (0.0, app.playheadSeconds());
    return timeline->cursorSeconds >= 0 ? timeline->cursorSeconds : e->playheadSeconds;
}

void EditWindowComponent::goTo (double seconds)
{
    auto* e = edit();
    if (e == nullptr || app.engine.isRecording()) return;
    seconds = juce::jmax (0.0, seconds);
    e->playheadSeconds = seconds; timeline->cursorSeconds = seconds;
    if (app.isPlaying() && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == editId)
    {
        const auto err = play (seconds);
        if (err.isNotEmpty()) showError ("Play", err);
    }
    app.project.changed();
    timeline->scrollTo (seconds);
}

juce::String EditWindowComponent::play (double from, double to, bool loop, bool goOn)
{
    auto* e = edit();
    if (timeline->guideSolo && e != nullptr && e->guide.active() && e->showGuide) return app.playEditGuide (editId, from, to, loop, goOn);
    return app.playEdit (editId, from, to, loop, goOn);
}

juce::String EditWindowComponent::playAtmosPass()
{
    auto* e = edit();
    if (e == nullptr) return "That edit no longer exists";
    if (e->isEmpty()) return "The edit is empty: there is nothing to play through the Dolby Atmos Composer";
    const double rate = e->sampleRate > 0.0 ? e->sampleRate : 48000.0;
    const double from = juce::jmax (0.0, (double) e->audibleStart() / rate - kAtmosLeadSeconds);
    const double to = (double) e->audibleEnd() / rate + kAtmosTailSeconds;
    const auto err = app.playEdit (editId, from, to);
    if (err.isEmpty())
        app.setNotice ("Atmos pass: playing from " + juce::String (from, 1) + " s to " + juce::String (to, 1) + " s. The Dolby Atmos Composer writes its file while this plays; its in and out points should be "
                       + juce::String ((double) e->audibleStart() / rate, 2) + " s and " + juce::String ((double) e->audibleEnd() / rate, 2) + " s.");
    return err;
}

void EditWindowComponent::replayFromPlayhead()
{
    if (! (app.isPlaying() && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == editId)) return;
    double a = 0.0, b = 0.0;
    const auto err = app.playInfo.loopLen > 0.0 && loopRange (a, b) ? play (a, b, true, true) : play (juce::jmax (0.0, app.playheadSeconds()));
    if (err.isNotEmpty()) showError ("Play", err);
}

void EditWindowComponent::refreshGuideButton()
{
    auto* e = edit();
    const bool has = e != nullptr && e->guide.active();
    guideToggle.setEnabled (has);
    guideToggle.setToggleState (has && e->showGuide, juce::dontSendNotification);
}

void EditWindowComponent::goToEnd() { if (auto* e = timeline->edit()) goTo (e->lengthSeconds()); }      // (what is on show: the working edit, or a frozen version)

void EditWindowComponent::transportKey (AppContext::TransportKey k)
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

// ----------------------------------------------------------------------------- the score (3.51.0: ScoreWindow.h)
void EditWindowComponent::scoreKey() { score::toggle (app, editId, getTopLevelComponent()); }        // (3.72.0: in ScoreWindow.h, shared with the take window's PDF key)
void EditWindowComponent::scoreMenu() { score::showMenu (app, editId, &scoreButton); }

// ----------------------------------------------------------------------------- listeners' comments
void EditWindowComponent::showFeedbackMenu()
{
    auto* e = edit(); if (e == nullptr) return;
    int open = 0, done = 0; for (auto& n : e->feedback) if (! n.editor) (n.done ? done : open)++;       // (the editor's own notes are not there to be ticked off)
    juce::PopupMenu m;
    m.addItem (1, "Import comments from a file...");
    m.addItem (2, "Write a note of your own at the playhead...");          // 3.51.0: it goes out in the next listening copy, with a gold ring
    m.addSeparator();
    m.addItem (3, "Mark every comment as done", open > 0);
    m.addItem (4, "Take away the comments marked done (" + juce::String (done) + ")", done > 0);
    m.addItem (5, "Take away all comments (" + juce::String ((int) e->feedback.size()) + ")...", ! e->feedback.empty());
    juce::Component::SafePointer<EditWindowComponent> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&feedbackButton), [safe] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto* ed = safe->edit(); if (ed == nullptr) return;
        auto& app = safe->app;
        if (r == 1) safe->importFeedback();
        else if (r == 2)
        {
            const double at = ed->playheadSeconds;
            feedbackui::askEditorNote ("A note of your own", "At " + timefmt::minSecText (at) + ", where the playhead is. It is kept with this version's comments, with a gold ring, and goes out in the next listening copy.",
                                       {}, editorHand (app, safe->getTopLevelComponent(), ed->versionNumber()), false,
                                       [safe, at] (const juce::String& who, const juce::String& text)
                                       {
                                           if (safe == nullptr) return;
                                           if (auto* ed2 = safe->edit()) { feedbackui::addEditorNote (*ed2, at, who, text, {}, ed2->versionNumber()); ed2->showFeedback = true; safe->feedbackToggle.setToggleState (true, juce::dontSendNotification); safe->app.project.markDirty(); safe->timeline->repaint(); }
                                       });
        }
        else if (r == 3) { for (auto& n : ed->feedback) if (! n.editor) n.done = true; app.project.refreshCommentsCopy (*ed); app.project.markDirty(); safe->timeline->repaint(); }
        else if (r == 4)
        {
            ed->feedback.erase (std::remove_if (ed->feedback.begin(), ed->feedback.end(), [] (const FeedbackNote& n) { return n.done && ! n.editor; }), ed->feedback.end());
            app.project.refreshCommentsCopy (*ed);             // (3.52.0: what is taken away stays away - the copy kept at the import used to bring it back at the next opening, once none were left)
            app.project.markDirty(); safe->timeline->repaint();
        }
        else if (r == 5)
        {
            juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon)
                .withTitle ("Take away all comments").withMessage ("Take every listener comment off this edit, and your own notes on it? (The files the listeners' comments came from are not touched; you can import them again. Your own notes are gone for good.)")
                .withButton ("Take away").withButton ("Cancel").withAssociatedComponent (place::anchor (safe.getComponent())),
                [safe] (int result)
                {
                    if (safe == nullptr || result != 1) return;
                    if (auto* ed2 = safe->edit()) { ed2->feedback.clear(); safe->app.project.refreshCommentsCopy (*ed2); safe->app.project.markDirty(); safe->timeline->repaint(); }
                });
        }
    });
}

void EditWindowComponent::importFeedback()
{
    auto* st = app.props.getUserSettings();
    juce::File start (st != nullptr ? st->getValue ("feedbackFolder") : juce::String());
    if (! start.isDirectory()) start = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);
    feedbackChooser = std::make_unique<juce::FileChooser> ("Choose the comments file(s) sent back by listeners (or exported from a review website)", start, "*.fmnotes;*.json;*.txt;*.csv;*.tsv");
    juce::Component::SafePointer<EditWindowComponent> safe (this);
    feedbackChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectMultipleItems, [safe] (const juce::FileChooser& fc)
    {
        if (safe == nullptr) return;
        auto files = fc.getResults(); files.removeIf ([] (const juce::File& f) { return f == juce::File(); });
        if (files.isEmpty()) return;
        if (auto* st2 = safe->app.props.getUserSettings()) { st2->setValue ("feedbackFolder", files[0].getParentDirectory().getFullPathName()); safe->app.props.saveIfNeeded(); }
        bool needFps = false;
        for (auto& f : files)                                                    // JSON (our own listening copy) has plain seconds; a marker list has timecode with frames
        {
            juce::FileInputStream in (f); char c[64] = {}; const int n = in.failedToOpen() ? 0 : in.read (c, 63);
            const juce::String head = textFromBytes (c, (size_t) n).trimStart().trimCharactersAtStart (juce::String::charToString (0xFEFF)).trimStart();
            if (! head.startsWithChar ('{') && ! head.startsWithChar ('[')) needFps = true;
        }
        double fps = 25.0;
        if (auto* st2 = safe->app.props.getUserSettings()) fps = st2->getDoubleValue ("feedbackFps", 25.0);
        if (! needFps) { safe->importFeedbackFiles (files, fps); return; }
        auto* w = new juce::AlertWindow ("Timecode in this file", "The times in this file are timecode: hours:minutes:seconds:FRAMES. "
                                         "How many frames a second does the website use? (It only moves a comment by less than a second, so a good guess is fine. 25 is usual in the UK and Europe.)", juce::MessageBoxIconType::QuestionIcon, place::anchor());
        const char* names[] = { "24", "25", "29.97", "30", "50", "60" }; const double vals[] = { 24, 25, 29.97, 30, 50, 60 };
        juce::StringArray items; int sel = 2; for (int i = 0; i < 6; ++i) { items.add (names[i]); if (std::abs (vals[i] - fps) < 0.01) sel = i + 1; }
        w->addComboBox ("fps", items, "Frames per second");
        w->getComboBoxComponent ("fps")->setSelectedId (sel, juce::dontSendNotification);
        w->addButton ("Import", 1, juce::KeyPress (juce::KeyPress::returnKey)); w->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, files, vals] (int r)
        {
            const int id = w->getComboBoxComponent ("fps")->getSelectedId();
            if (safe == nullptr || r != 1) return;
            const double f = vals[juce::jlimit (0, 5, id - 1)];
            if (auto* st3 = safe->app.props.getUserSettings()) { st3->setValue ("feedbackFps", f); safe->app.props.saveIfNeeded(); }
            safe->importFeedbackFiles (files, f);
        }), true);
    });
}

namespace
{
/** One file's comments (or one piece's, from a listening copy that held several pieces), read and matched to its edit, waiting to be put in. */
struct IncomingComments
{
    juce::File file;
    juce::String label, where;
    feedback::Parsed p;
    juce::Uuid editId;
    bool several = false;
};
}

/** 3.52.0, the user's workflow (10 November 2026): the comments say which version they are on, and the import does what follows from that.
    - On a frozen version: into that version's lane, added to what is there. No question.
    - On the version being worked on: one question - start the next edit and show them above it (the version is frozen as it is now, the next
      starts out the same, the comments go to the frozen version's lane, where each can be answered), or keep them on this version.
    So the first file of Edit 1's comments starts Edit 2, and a second listener's file of Edit 1 comments just joins the first in the lane.
    Comments are only ever ADDED (a comment already there, by its key, is updated): until 3.51.0 the first file of an import replaced the
    listeners' comments the version had, which threw away one listener's when the next one's file came in. */
void EditWindowComponent::importFeedbackFiles (juce::Array<juce::File> files, double frameRate)
{
    auto items = std::make_shared<std::vector<IncomingComments>>();
    juce::String report;
    for (auto& f : files)
    {
        juce::MemoryBlock data;
        if (! f.loadFileAsData (data)) { report += f.getFileName() + ": could not be read.\n"; continue; }
        feedback::Parsed parsed;
        const auto err = feedback::parse (data.getData(), data.getSize(), frameRate, f.getFileName(), parsed);
        if (err.isNotEmpty()) { report += f.getFileName() + ": " + err + "\n"; continue; }
        const bool several = ! parsed.parts.empty();                  // a listening copy that held all the pieces: each piece's comments go to its own edit
        std::vector<feedback::Parsed*> groups;
        if (several) for (auto& part : parsed.parts) groups.push_back (&part); else groups.push_back (&parsed);
        for (auto* gp : groups)
        {
            auto& p = *gp;
            const auto label = f.getFileName() + (several ? " - " + p.piece : juce::String());
            EditDef* target = several ? nullptr : edit();
            juce::String where;
            if (p.editId.isNotEmpty())
                if (auto* te = app.project.findEdit (juce::Uuid (p.editId))) { if (te != target && ! several) where = " (they were made on the edit '" + te->name + "', so they went there)"; target = te; }
            if (target == nullptr && several)
                for (auto& e2 : app.project.edits) if (e2->name == p.piece) { target = e2.get(); break; }
            if (target == nullptr)
            {
                if (several) report += label + ": " + juce::String ((int) p.notes.size()) + " comment" + (p.notes.size() == 1 ? "" : "s") + " not imported: the edit they were made on is no longer in this project.\n";
                continue;
            }
            IncomingComments in;
            in.file = f; in.label = label; in.where = where; in.p = p; in.editId = target->id; in.several = several;
            items->push_back (std::move (in));
        }
    }

    // the edits whose comments are on the version being worked on (a file that does not say which version - an old copy, a review website's list - is taken as on it)
    std::vector<juce::Uuid> liveOnes;
    juce::StringArray liveNames;
    for (auto& in : *items)
    {
        auto* te = app.project.findEdit (in.editId);
        if (te == nullptr || te->isEmpty() || in.p.notes.empty()) continue;
        if (in.p.version != 0 && in.p.version != te->versionNumber()) continue;
        if (std::find (liveOnes.begin(), liveOnes.end(), te->id) != liveOnes.end()) continue;
        liveOnes.push_back (te->id);
        liveNames.add ("\"" + te->name + "\" (Edit " + juce::String (te->versionNumber()) + ")");
    }

    juce::Component::SafePointer<EditWindowComponent> safe (this);
    auto putIn = [safe, items, report, frameRate] (std::vector<juce::Uuid> startNext) mutable
    {
        if (safe == nullptr) return;
        auto& self = *safe;
        auto& app = self.app;
        std::map<juce::String, int> frozenAs;                    // edit id -> the number its live version was frozen as, just now
        juce::StringArray started;
        for (auto& id : startNext)
            if (auto* te = app.project.findEdit (id))
                if (! te->isEmpty())
                {
                    const int n = freezeLiveVersion (app, *te);
                    frozenAs[id.toString()] = n;
                    started.add ("\"" + te->name + "\": Edit " + juce::String (n) + " is kept as it was, and you are now in Edit " + juce::String (te->versionNumber()));
                }
        int total = 0; bool toOthers = false, toLanes = false;
        std::map<juce::String, std::vector<juce::File>> kept;     // the files read for each edit's live version, saved in the project's comments folder
        for (auto& in : *items)
        {
            auto& p = in.p;
            auto* target = app.project.findEdit (in.editId);
            if (target == nullptr) continue;
            int version = p.version;
            const auto fz = frozenAs.find (target->id.toString());
            const bool justFrozen = fz != frozenAs.end() && (version == 0 || version == fz->second);
            if (justFrozen) version = fz->second;
            // the comments were made on a version of the edit (the listening copy says which): they go to that version - the live one, or a frozen one's lane
            EditDef* versionEdit = target;
            juce::String versionNote;
            if (version > 0 && version != target->versionNumber())
            {
                if (auto* ve = target->versionEdit (version)) { versionEdit = ve; versionNote = " (on Edit " + juce::String (version) + ": its lane above the timeline)"; }
                else versionNote = " (made on Edit " + juce::String (version) + ", which this project does not have: put on this version)";
            }
            else if (version == 0 && ! target->versions.empty()) versionNote = " (the file does not say which version: put on this one)";
            const double offset = p.hasOffset ? p.offset : (versionEdit->sampleRate > 0.0 ? (double) versionEdit->firstSample() / versionEdit->sampleRate : 0.0);
            const double len = versionEdit->lengthSeconds();
            int late = 0;
            for (auto& n : p.notes) { n.seconds += offset; if (len > 0.0 && n.seconds > len + 2.0) ++late; }
            int updated = 0;
            const int added = feedback::merge (versionEdit->feedback, p.notes, &updated);     // added to what is there: another listener's comments are never replaced
            if (versionEdit == target) { kept[target->id.toString()].push_back (in.file); target->showFeedback = true; }
            else { toLanes = true; target->showFeedback = true; if (auto* v = target->version (version)) v->laneShown = true; }
            total += added;
            if (target != self.edit()) toOthers = true;
            report += in.label + ": " + juce::String (added) + " new comment" + (added == 1 ? "" : "s") + " from " + juce::String ((int) p.notes.size()) + " in the file" + in.where + versionNote + (in.several ? " (on the edit '" + target->name + "')" : juce::String())
                    + (updated > 0 ? ", " + juce::String (updated) + " already there and updated" : juce::String())
                    + (p.format == "marker list" ? ". Timecode read at " + juce::String (frameRate) + " frames a second" : juce::String())
                    + (late > 0 ? ". " + juce::String (late) + " fall after the end of the edit" : juce::String()) + ".\n";
        }
        for (auto& kv : kept) if (auto* te = app.project.findEdit (juce::Uuid (kv.first))) app.project.saveCommentsCopy (*te, kv.second);
        app.project.markDirty();
        if (! started.isEmpty()) { app.project.changed(); if (app.refreshTitles) app.refreshTitles(); }
        if (safe == nullptr) return;                              // (changed() can rebuild windows)
        if (self.timeline != nullptr) self.timeline->repaint();
        if (self.versionStrip != nullptr) { self.versionStrip->refreshFromEdit(); self.resized(); }
        juce::String tail;
        if (! started.isEmpty()) tail << "\n\n" << started.joinIntoString ("\n") << ".";
        if (total > 0)
            tail << "\n\n" << (toLanes ? "The comments are in the version's lane above the timeline. Click one to read it and to write your reply."
                                       : "The flags are along the top of the timeline. Click one to read it.")
                 << (toOthers ? " Comments on other pieces are on their own edits: open those edits to see them." : "");
        juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (total > 0 ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon)
            .withTitle ("Comments").withMessage ((report.trim() + tail).trim()).withButton ("OK").withAssociatedComponent (place::anchor (safe.getComponent())),
            nullptr);
    };

    if (liveOnes.empty()) { putIn ({}); return; }
    const bool one = liveOnes.size() == 1;
    auto* first = app.project.findEdit (liveOnes[0]);
    const int n = first != nullptr ? first->versionNumber() : 1;
    juce::String msg;
    if (one)
        msg << "These comments are on Edit " << n << " of \"" << (first != nullptr ? first->name : juce::String()) << "\" - the version you are working on.\n\n"
            << "Start Edit " << (n + 1) << " and show them above it?\n\n"
            << "Edit " << n << " is then kept exactly as it is now, Edit " << (n + 1) << " starts out the same, and the comments sit in the Edit " << n
            << " lane above the timeline. Click one to read it and write your reply as you make the changes.\n\n"
            << "Or keep them on Edit " << n << " and carry on working in it.";
    else
        msg << "These comments are on the version you are working on of:\n   " << liveNames.joinIntoString ("\n   ") << "\n\n"
            << "Start the next edit of each and show the comments above it?\n\n"
            << "Each version is then kept exactly as it is now, the next starts out the same, and the comments sit in the kept version's lane above the timeline. "
            << "Click one to read it and write your reply as you make the changes.\n\n"
            << "Or keep them on these versions and carry on working in them.";
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon)
        .withTitle (one ? "Comments on Edit " + juce::String (n) : juce::String ("Comments on the versions you are working on"))
        .withMessage (msg)
        .withButton (one ? "Start Edit " + juce::String (n + 1) : juce::String ("Start the next edits"))
        .withButton (one ? "Keep on Edit " + juce::String (n) : juce::String ("Keep on these versions"))
        .withButton ("Cancel").withAssociatedComponent (place::anchor (this)),
        [putIn, liveOnes] (int r) mutable
        {
            if (r == 1) putIn (liveOnes);
            else if (r == 2) putIn ({});
        });
}

void EditWindowComponent::showTracksMenu()
{
    auto* e = edit();
    if (e == nullptr) return;
    juce::PopupMenu m;
    m.addSectionHeader ("Tracks of this edit");
    m.addItem (1, "Add a new mono track");
    m.addItem (2, "Add a new stereo track");
    const auto shown = app.project.editTracks (*e);
    bool anyOther = false;
    juce::PopupMenu add;
    for (size_t i = 0; i < app.project.tracks.size(); ++i)
    {
        bool in = false; for (auto* t : shown) if (t->id == app.project.tracks[i].id) in = true;
        if (! in) { add.addItem (1000 + (int) i, app.project.tracks[i].name); anyOther = true; }
    }
    m.addSubMenu ("Add a track the project already has", add, anyOther);
    juce::PopupMenu rem;
    for (size_t i = 0; i < shown.size(); ++i) rem.addItem (2000 + (int) i, shown[i]->name);
    m.addSubMenu ("Remove a track (its audio leaves this edit; Undo brings it back)", rem, shown.size() > 0);
    m.addSeparator();
    m.addItem (3, "Show every project track, in the project's order", ! e->trackIds.empty());
    juce::Component::SafePointer<EditWindowComponent> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&tracksButton), [this, safe] (int r)
    {
        if (safe == nullptr || r == 0) return;                           // (the window may have been closed while the menu was up)
        auto* ed = edit();
        if (ed == nullptr) return;
        if (r == 3) { ed->trackIds.clear(); app.project.changed(); return; }
        if (r == 1 || r == 2)
        {
            app.project.materialiseEditTracks (*ed);
            auto& t = app.project.addTrack ("Track " + juce::String ((int) app.project.tracks.size() + 1), r == 2 ? TrackFormat::Stereo : TrackFormat::Mono, 0);
            t.inputs.fill (-1);                                         // an edit track has no microphone: it only carries audio
            ed->trackIds.push_back (t.id);
            app.project.changed(); return;
        }
        if (r >= 1000 && r < 2000)
        {
            const int i = r - 1000;
            if (juce::isPositiveAndBelow (i, (int) app.project.tracks.size()))
            {
                app.project.materialiseEditTracks (*ed);
                ed->trackIds.push_back (app.project.tracks[(size_t) i].id); app.project.changed();
            }
            return;
        }
        if (r >= 2000)
        {
            const auto sh = app.project.editTracks (*ed);
            const int i = r - 2000;
            if (juce::isPositiveAndBelow (i, (int) sh.size())) removeTrackFromEdit (sh[(size_t) i]->id);
        }
    });
}

void EditWindowComponent::removeTrackFromEdit (const juce::Uuid& trackId)
{
    auto* e = edit();
    if (e == nullptr) return;
    app.project.materialiseEditTracks (*e);
    e->trackIds.erase (std::remove (e->trackIds.begin(), e->trackIds.end(), trackId), e->trackIds.end());
    auto strip = [&] (std::vector<EditRegion>& rs)
    {
        for (auto& r : rs)
        {
            // 3.27.1: a piece out in a program (or waiting for corrected audio) stops waiting for that track's file only - the others still come back
            // (it used to be left with a files list the piece no longer matched, so every save was turned down without a word)
            if (r.waiting.active() && r.waiting.tracks.empty() && r.waiting.files.size() == r.files.size())
                for (auto& f : r.files) r.waiting.tracks.push_back (f.trackId);
            if (r.waiting.active() && ! r.waiting.tracks.empty())
                for (int k = (int) r.waiting.tracks.size() - 1; k >= 0; --k)
                    if (r.waiting.tracks[(size_t) k] == trackId && (size_t) k < r.waiting.files.size())
                    { r.waiting.tracks.erase (r.waiting.tracks.begin() + k); r.waiting.files.erase (r.waiting.files.begin() + k); }
            if (r.waiting.active() && r.waiting.files.empty()) r.waiting = WaitingPiece();
            for (int fi = (int) r.files.size() - 1; fi >= 0; --fi)
                if (r.files[(size_t) fi].trackId == trackId)
                {
                    r.files.erase (r.files.begin() + fi);
                    for (auto& g : r.gains) if (fi < (int) g.db.size()) g.db.erase (g.db.begin() + fi);       // the volume changes are lined up with the files
                }
        }
    };
    strip (e->regions); strip (e->overdubs);
    e->lanes.erase (std::remove_if (e->lanes.begin(), e->lanes.end(), [&] (const AutoLane& l) { return l.trackId == trackId; }), e->lanes.end());
    app.project.changed();
}

void EditWindowComponent::checkMixerStrips()
{
    auto* e = edit();
    if (e == nullptr || app.isPlaying()) return;
    const auto missing = app.project.missingTracksOf (*e);
    if (missing.empty() || stripAskOpen) return;
    stripAskOpen = true;
    juce::String names; for (auto& m : missing) names << (names.isEmpty() ? "" : ", ") << m.second.first;
    const auto id = editId;
    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::QuestionIcon)
        .withTitle ("More audio tracks than mixer strips")
        .withMessage ("There are more audio tracks in this edit (" + names + ") than there are mixer strips for them. Would you like to add the missing strips?\n\n"
                      "Yes: the tracks come back (without a microphone input), with a strip in every mixer, and play.\n"
                      "No: the audio of those tracks stays silent.")
        .withButton ("Yes, add the strips").withButton ("No, leave them silent")
        .withAssociatedComponent (place::anchor (this)),
        [safe = juce::Component::SafePointer<EditWindowComponent> (this), this, id, missing] (int result)
        {
            if (safe == nullptr) return;
            stripAskOpen = false;
            if (result != 1) { skipStripAsk = true; return; }
            for (auto& m : missing) app.project.restoreTrack (m.first, m.second.first, m.second.second);
            if (auto* ed = app.project.findEdit (id)) if (! ed->trackIds.empty()) for (auto& m : missing) ed->trackIds.push_back (m.first);
            app.project.changed();
        });
}

void EditWindowComponent::togglePlay()
{
    if (app.isPlaying()) { app.stopPlayback (true); return; }
    auto* e = edit();
    if (e == nullptr) return;
    timeline->cursorToPlayhead();                                     // (4.13.1: from where the last Stop left the playhead, also when pressed straight after it)
    if (! skipStripAsk) checkMixerStrips();
    double a = 0.0, b = 0.0;
    if (loopToggle.getToggleState() && loopRange (a, b))             // loop on and marks 1 / 2 set: go round that area
    {
        const auto err = play (a, b, true, true);
        if (err.isNotEmpty()) showError ("Play", err);
        return;
    }
    if (loopToggle.getToggleState()) app.setNotice ("Loop is on, but marks 1 and 2 are not both set: playing normally.");
    auto err = play (timeline->cursorSeconds >= 0 ? timeline->cursorSeconds : 0.0);
    if (err.isNotEmpty()) showError ("Play", err);
}

bool EditWindowComponent::loopRange (double& from, double& to) const
{
    auto* e = app.project.findEdit (editId);
    if (timeline != nullptr && timeline->viewing > 0) return false;       // (3.54.0: marks 1 and 2 are the working edit's)
    if (e == nullptr || e->fixIn < 0.0 || e->fixOut <= e->fixIn) return false;
    from = e->fixIn; to = e->fixOut;
    return true;
}

void EditWindowComponent::toggleLoop()
{
    loopToggle.setToggleState (! loopToggle.getToggleState(), juce::dontSendNotification);
    loopChanged();
}

int EditWindowComponent::deskActState (const juce::String& what) const
{
    if (what == "mark1" || what == "mark2" || what == "align") return 0;
    if (what == "trim")     return trimButton.getToggleState() ? 1 : 0;
    if (what == "markers")  { auto* e = edit(); return e != nullptr && e->showMarkers ? 1 : 0; }
    if (what == "feedback") { auto* e = edit(); return e != nullptr && e->showFeedback ? 1 : 0; }
    return -1;
}

void EditWindowComponent::deskAct (const juce::String& what)
{
    if (timeline->viewing > 0 && what != "markers" && what != "feedback") { app.setNotice ("A frozen version is on show: look and listen only. Click the newest Edit key to carry on working."); return; }
    if (what == "mark1") setFixMark (true);
    else if (what == "mark2") setFixMark (false);
    else if (what == "align") { if (app.showAlign) app.showAlign (true, editId); }
    else if (what == "trim") trimSelected();
    else if (what == "markers") markersToggle.triggerClick();
    else if (what == "feedback") feedbackToggle.triggerClick();
}

void EditWindowComponent::loopChanged()
{
    const bool on = loopToggle.getToggleState();
    const bool mine = app.isPlaying() && ! app.engine.isRecording() && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == editId;
    double a = 0.0, b = 0.0;
    if (on && ! loopRange (a, b)) { app.setNotice ("Loop: set marks 1 and 2 first (the loop plays the area between them)."); return; }
    if (! mine) return;
    if (on) { const auto err = play (a, b, true, true); if (err.isNotEmpty()) showError ("Play", err); }        // switched on while playing: start going round now
    else app.engine.releasePlaybackLoop();                                                                                  // switched off: plays straight on past mark 2
}

/** R: the selected piece is moved so it starts exactly where the piece before it ends (everything after it moves with it), ready to be trimmed. */
void EditWindowComponent::buttSelected()
{
    auto* e = edit();
    if (e == nullptr) return;
    const int ri = e->indexOf (timeline->selectedRegion);
    if (ri < 0) { app.setNotice ("Click a piece first, then press R to butt it up against the piece before it"); return; }
    if (ri == 0) { app.setNotice ("This is the first piece: there is nothing before it to butt up against"); return; }
    const auto d = e->closeGap (ri);
    app.setNotice (d == 0 ? "It already meets the piece before it" : "Moved up against the piece before it (" + juce::String (std::abs (d) / juce::jmax (1.0, e->sampleRate) * 1000.0, 0) + " ms " + (d < 0 ? "earlier" : "later") + ")");
    if (d != 0) { app.project.changed(); timeline->repaint(); }
}

juce::Uuid EditWindowComponent::overdubForTools() const
{
    auto* e = edit();
    if (e == nullptr || timeline == nullptr) return juce::Uuid::null();
    if (e->fixIn >= 0.0 && e->fixOut > e->fixIn) return juce::Uuid::null();          // marks 1 and 2 are set: the tools work between them
    const auto id = timeline->selectedRegion;
    return (! id.isNull() && e->isOverdub (id)) ? id : juce::Uuid::null();
}

void EditWindowComponent::trimSelected()
{
    auto* e = edit();
    if (e == nullptr) return;
    int idx = timeline->selectedJoin;                 // an edit point (a numbered flag) that was clicked: 0 = the start of the edit, n = its end
    const int n = (int) e->regions.size();
    if (idx < 0)                          // a piece is selected: trim the join before it (or after it, for the first)
    {
        const int ri = e->indexOf (timeline->selectedRegion);
        idx = ri > 0 ? ri : (ri == 0 ? (n > 1 ? 1 : 0) : -1);
    }
    if (idx < 0 || idx > n || n == 0) { showError ("Trim", "Click one of the numbered flags at the top of the edit (a join, or the start or end of the edit), then press T."); return; }
    if (app.showTrim) app.showTrim (editId, e->regions[(size_t) (idx == n ? n - 1 : idx)].id, idx == n);
}

/** Key 4 here: take the part marked with 1 and 2 in a take window of this edit and lay it down at this edit's playhead, over the same length of what is there;
    Shift + 4 (insert): cut what is there in two and push everything after it later. */
void EditWindowComponent::placeFromTakeWindow (bool insert)
{
    if (timeline->viewing > 0) { app.setNotice ("A frozen version is on show: look and listen only. Click the newest Edit key to carry on working."); return; }
    TakeWindowDef* best = nullptr;
    for (auto& w : app.project.takeWindows)
        if (w->targetEdit == editId && w->findGroup (w->editTake) != nullptr && w->editIn >= 0.0 && w->editOut > w->editIn)
            if (best == nullptr || w->id == app.recordTarget) best = w.get();                // prefer the take window used last
    if (best == nullptr)
    {
        showError ("Place at playhead [4]", "Nothing is waiting to be placed. In a take window, press 1 and 2 to mark the part you want (it must send to this edit), "
                                            "then click here where it should go and press 4.");
        return;
    }
    auto err = app.copyMarkedToEdit (best->id, true, nullptr, insert);
    if (err.isNotEmpty()) showError (insert ? "Insert at playhead [Shift + 4]" : "Place at playhead [4]", err);
}

void EditWindowComponent::deleteSelected()
{
    auto* e = edit();
    if (e == nullptr) return;
    if (e->isOverdub (timeline->selectedRegion))
    {
        if (app.isPlaying()) app.stopPlayback();
        e->removeOverdub (timeline->selectedRegion);
        timeline->selectedRegion = juce::Uuid::null(); timeline->selectedRegions.clear();
        app.project.changed();
        return;
    }
    const int i = e->indexOf (timeline->selectedRegion);
    if (i < 0) return;
    if (app.isPlaying()) app.stopPlayback();
    e->removeRegion (i);
    timeline->selectedRegion = juce::Uuid::null(); timeline->selectedJoin = -1;
    app.project.changed();
}

void EditWindowComponent::moveSelected (int delta)
{
    auto* e = edit();
    if (e == nullptr) return;
    const int i = e->indexOf (timeline->selectedRegion);
    if (i < 0) return;
    if (app.isPlaying()) app.stopPlayback();
    const editversions::Riders riders (*e);
    e->moveRegion (i, i + delta);
    riders.carry (*e);                                     // (3.47.0: what lay over the pieces goes where they go)
    app.project.changed();
}

/** 1 / 2: the part to pitch-correct or repair starts / ends at the playhead (or the cursor when nothing plays). */
/** A click on any empty part of the window (not a button) lets go of the selected pieces. */
void EditWindowComponent::mouseDown (const juce::MouseEvent&)
{
    grabKeyboardFocus();
    if (timeline != nullptr)
    {
        timeline->selectedRegion = juce::Uuid::null(); timeline->selectedRegions.clear(); timeline->moveRegion = juce::Uuid::null(); timeline->selectedJoin = -1;
        timeline->repaint();
    }
}

void EditWindowComponent::setFixMark (bool in)
{
    auto* e = edit();
    if (e == nullptr) return;
    double t = app.playheadSeconds();
    if (! (t >= 0 && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == editId)) t = timeline->cursorSeconds;
    if (t < 0) { showError (in ? "Mark 1" : "Mark 2", "Click on the timeline (or play the edit) to say where, then press " + juce::String (in ? "1" : "2") + "."); return; }
    (in ? e->fixIn : e->fixOut) = t;
    if (e->fixIn >= 0 && e->fixOut >= 0 && e->fixOut <= e->fixIn) (in ? e->fixOut : e->fixIn) = -1.0;
    app.project.changed();
}

/** F1: a snip at the playhead (the moving one while this edit plays, else the white one): the piece there is cut with a short, normal crossfade that is not an
    edit point ("sn" on its flag, no number). The new join is selected, so T (or a double-click on the flag) opens it in the Trim window to roll the two
    sides together. Playback is not stopped: snips can be dropped in while listening (what is playing does not change). */
void EditWindowComponent::snipAtPlayhead()
{
    auto* e = edit();
    if (e == nullptr) return;
    double t = app.playheadSeconds();
    if (! (t >= 0 && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == editId)) t = timeline->cursorSeconds;
    if (t < 0 || e->regions.empty()) { showError ("Snip", "Click on the timeline (or play the edit) to say where, then press F1."); return; }
    const double rate = e->sampleRate > 0 ? e->sampleRate : 48000.0;
    juce::String why;
    const int k = e->snipAt ((juce::int64) std::llround (t * rate), why);
    if (k < 0) { app.setNotice ("Snip: " + why); return; }
    timeline->selectedJoin = k; timeline->selectedRegion = e->regions[(size_t) k].id; timeline->selectedRegions = { timeline->selectedRegion };
    app.project.changed();
    app.setNotice ("Snip at " + formatTimeShort (t, 3) + ": press T (or double-click its \"sn\" flag) to open it in the Trim window and roll the two sides together.");
    timeline->repaint();
}

/** 3.35.0, glue mode (the glue button, F3; Esc or F3 again leaves it): the snips are lit and the cursor is the glue pot; a click on one glues it. */
void EditWindowComponent::setGlueMode (bool on)
{
    timeline->setGlueMode (on);
    glueButton.setToggleState (on, juce::dontSendNotification);
    if (on)
    {
        int n = 0; if (auto* e = edit()) for (int k = 1; k < (int) e->regions.size(); ++k) if (e->isSnipJoin (k)) ++n;
        app.setNotice (n == 0 ? juce::String ("Glue mode: there are no snips in this edit (F1 makes one). The glue button, F3 or Esc leaves glue mode.")
                              : "Glue mode: click a snip (its \"sn\" flag or its crossfade, lit in yellow) to glue it back together, as though it had never been made. The glue button, F3 or Esc leaves glue mode.");
    }
    else app.setNotice ("Glue mode off.");
}

/** 3.35.0: the snip at join k glued back together (EditDef::glueSnip): one piece again, the take playing straight on. Undo brings the snip back. */
void EditWindowComponent::glueSnip (int k)
{
    auto* e = edit();
    if (e == nullptr || ! e->isSnipJoin (k)) return;
    const double rate = e->sampleRate > 0 ? e->sampleRate : 48000.0;
    const double t = (double) e->editPointSample (k) / rate;
    const auto& a = e->regions[(size_t) k - 1]; const auto& b = e->regions[(size_t) k];
    const juce::int64 rolled = (a.startSample - a.srcIn) - (b.startSample - b.srcIn);    // > 0: a moment had been rolled out at the snip (it comes back, and what follows moves later)
    if (rolled != 0 && app.isPlaying() && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == editId) app.stopPlayback();   // (the timing changes)
    juce::String why;
    const int i = e->glueSnip (k, why);
    if (i < 0) { app.setNotice ("Glue: " + why); return; }
    timeline->selectedJoin = -1; timeline->selectedRegion = e->regions[(size_t) i].id; timeline->selectedRegions = { timeline->selectedRegion };
    app.project.changed();
    const auto ms = juce::String (std::abs ((double) rolled) / rate * 1000.0, 0);
    app.setNotice ("Snip at " + formatTimeShort (t, 3) + " glued: the take plays straight on there again"
                   + (rolled > 0 ? " (the " + ms + " ms rolled out of it is back; what follows moved " + ms + " ms later)"
                                 : rolled < 0 ? " (the " + ms + " ms it played twice has gone; what follows moved " + ms + " ms earlier)" : juce::String())
                   + ". Undo brings the snip back.");
    timeline->repaint();
}

/** P: with pieces selected, marks 1 and 2 go to the very start of the first and the very end of the last of them (sample-exact). */
void EditWindowComponent::markWholeSelected()
{
    auto* e = edit();
    if (e == nullptr) return;
    double from = 1e12, to = -1.0;
    auto take = [&] (const EditRegion& r)
    {
        if (! timeline->isSelected (r.id) || r.sampleRate <= 0) return;
        from = juce::jmin (from, (double) r.startSample / r.sampleRate);
        to   = juce::jmax (to,   (double) r.endSample()  / r.sampleRate);
    };
    for (auto& r : e->regions)  take (r);
    for (auto& r : e->overdubs) take (r);
    if (to < 0) { showError ("Marks 1 and 2", "Click a piece first (or Ctrl + click several), then press P to put marks 1 and 2 round all of it."); return; }
    e->fixIn = from; e->fixOut = to;
    e->fixTracks.clear();                  // 3.25.0: round the whole piece on every track (Ctrl + Alt + click tracks inside the marks to pick some)
    app.project.changed();
}

void EditWindowComponent::openBounce()
{
    auto* e = edit();
    if (e == nullptr || ! app.showBounce) return;
    if (e->isEmpty()) { showError ("Bounce Out", "The edit is empty."); return; }
    BounceContext c;
    c.kind = BounceContext::Kind::Edit; c.id = editId; c.defaultName = e->name;
    for (auto& r : e->regions)  if (timeline->isSelected (r.id)) c.selected.push_back (r.id);
    for (auto& r : e->overdubs) if (timeline->isSelected (r.id)) c.selected.push_back (r.id);
    app.showBounce (c);
}

/** 4.2.24: the veil over an edit window whose Trim window is open. It takes every click, drag and turn of the wheel, so nothing under it can
    be changed; the window is still seen through it. A click on it brings the Trim window to the front. */
namespace
{
struct TrimVeil : juce::Component
{
    TrimVeil (AppContext& a, const juce::Uuid& e) : app (a), editId (e) { setInterceptsMouseClicks (true, false); setWantsKeyboardFocus (false); setMouseCursor (juce::MouseCursor::PointingHandCursor); }
    void paint (juce::Graphics& g) override
    {
        g.fillAll (juce::Colours::black.withAlpha (0.16f));
        const juce::String text ("Locked: this edit's Trim window is open. Write Back To Clip, or close the Trim window, to work here. (Click to go to it.)");
        g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        const int w = juce::jmin (getWidth() - 16, juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), text) + 28);
        const auto box = juce::Rectangle<int> ((getWidth() - w) / 2, 6, juce::jmax (40, w), 26);
        g.setColour (theme::wellDark.withAlpha (0.92f)); g.fillRoundedRectangle (box.toFloat(), 5.0f);
        g.setColour (theme::warn); g.drawRoundedRectangle (box.toFloat().reduced (0.5f), 5.0f, 1.0f);
        g.drawFittedText (text, box.reduced (10, 2), juce::Justification::centred, 1, 0.7f);
    }
    void mouseDown (const juce::MouseEvent&) override { app.trimToFront (editId); }
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override {}
    AppContext& app; juce::Uuid editId;
};
}

void EditWindowComponent::setTrimLock (bool on)
{
    if (! on) { trimVeil.reset(); return; }
    if (trimVeil == nullptr) { trimVeil = std::make_unique<TrimVeil> (app, editId); addAndMakeVisible (*trimVeil); }
    trimVeil->setBounds (getLocalBounds());
    trimVeil->toFront (false);
}

bool EditWindowComponent::keyPressed (const juce::KeyPress& k)
{ BusyLabel busyLabelHere ("a key pressed in the edit window");
    if (app.editHeldByTrim (editId))                                     // 4.2.24: locked while its Trim window is open - Space still stops what plays, nothing else is done
    {
        if (k == juce::KeyPress::spaceKey) { if (! spaceIsForRecording() && app.isPlaying()) app.stopPlayback(); }
        else if (k.getTextCharacter() != 0 || k.getKeyCode() == juce::KeyPress::deleteKey || k.getKeyCode() == juce::KeyPress::backspaceKey)
            app.setNotice ("This edit's Trim window is open: Write Back To Clip, or close the Trim window, to work in the edit window.");
        return true;
    }
    const auto c = juce::CharacterFunctions::toLowerCase (k.getTextCharacter());
    if (k == juce::KeyPress::homeKey) { goTo (0.0); return true; }
    if (k == juce::KeyPress::endKey)  { goToEnd();  return true; }
    if (timeline->viewing > 0)                                           // 3.54.0: a frozen version is on show - only the keys that look and listen
    {
        if (k == juce::KeyPress::escapeKey)                              // Esc: back to the working edit (the mixer stays as it is)
        {
            const auto err = app.showVersion (editId, 0, false);
            if (err.isNotEmpty()) showError ("Edit", err);
            return true;
        }
        if (c == '.' || c == '>') { app.changeWaveZoom (1.4f);        return true; }
        if (c == ',' || c == '<') { app.changeWaveZoom (1.0f / 1.4f); return true; }
        if (k == juce::KeyPress::spaceKey) { if (! spaceIsForRecording()) togglePlay(); return true; }
        if (k == juce::KeyPress::leftKey)  { timeline->zoom (1.0 / 1.4);          return true; }
        if (k == juce::KeyPress::rightKey) { timeline->zoom (1.4);                return true; }
        if (k == juce::KeyPress::upKey)    { timeline->zoomVertical (1.0 / 1.25); return true; }
        if (k == juce::KeyPress::downKey)  { timeline->zoomVertical (1.25);       return true; }
        if (c == 'c' && ! k.getModifiers().isAnyModifierKeyDown()) { timeline->centreOnPlayhead(); return true; }
        app.setNotice ("Edit " + juce::String (timeline->viewing) + " is frozen: look and listen only. Click the newest Edit key (or press Esc) to carry on working.");
        return true;
    }
    if (c == 'p') { markWholeSelected(); return true; }
    if ((c == '1' || c == '2') && ! k.getModifiers().isAnyModifierKeyDown()) { setFixMark (c == '1'); return true; }
    if (c == '9' && ! k.getModifiers().isAnyModifierKeyDown())                 // 4.2.11: a bar mark at the playhead (the moving one while this edit plays, else the white one) - BarStrip.h
    {
        if (timeline->viewing > 0) { app.setNotice ("A frozen version is shown: its bar marks cannot be changed."); return true; }
        double t = app.playheadSeconds();
        if (! (t >= 0 && app.playInfo.kind == AppContext::PlayInfo::Kind::Edit && app.playInfo.id == editId)) t = timeline->cursorSeconds;
        if (t < 0) { app.setNotice ("Bar mark: click on the timeline (or play the edit) to say where, then press 9."); return true; }
        timeline->askBarMark (t);
        return true;
    }
    if (k == juce::KeyPress::F1Key && ! k.getModifiers().isAnyModifierKeyDown()) { snipAtPlayhead(); return true; }
    if (k == juce::KeyPress::F3Key && ! k.getModifiers().isAnyModifierKeyDown()) { setGlueMode (! timeline->glueMode); return true; }      // 3.35.0
    if (k == juce::KeyPress::escapeKey && timeline->glueMode) { setGlueMode (false); return true; }
    if (c == '5' && ! k.getModifiers().isAnyModifierKeyDown())            // 5: take the 1 / 2 flags away; a piece selected whole is then what the process windows load
    {
        if (auto* e = edit()) { e->fixIn = -1.0; e->fixOut = -1.0; e->fixTracks.clear(); app.project.changed(); }
        return true;
    }
    if (timeline->guideIsSelected())                                     // 3.43.0: the guide's name box is selected - these size the guide alone
    {
        if (c == '.' || c == '>') { timeline->guideWaveBy (1.4f);        return true; }
        if (c == ',' || c == '<') { timeline->guideWaveBy (1.0f / 1.4f); return true; }
        if (k == juce::KeyPress::upKey)   { timeline->guideHeightBy (1.0 / 1.25); return true; }
        if (k == juce::KeyPress::downKey) { timeline->guideHeightBy (1.25);       return true; }
    }
    if (c == '.' || c == '>') { app.changeWaveZoom (1.4f);        return true; }          // . bigger waveforms
    if (c == ',' || c == '<') { app.changeWaveZoom (1.0f / 1.4f); return true; }          // , smaller
    if (k == juce::KeyPress::spaceKey) { if (! spaceIsForRecording()) togglePlay(); return true; }
    if (k == juce::KeyPress::leftKey)  { timeline->zoom (1.0 / 1.4);          return true; }     // arrows zoom: left / right = horizontal,
    if (k == juce::KeyPress::rightKey) { timeline->zoom (1.4);                return true; }     // up / down = vertical (same keys as the take window)
    if (k == juce::KeyPress::upKey)    { timeline->zoomVertical (1.0 / 1.25); return true; }
    if (k == juce::KeyPress::downKey)  { timeline->zoomVertical (1.25);       return true; }
    if (c == 'c' && ! k.getModifiers().isAnyModifierKeyDown()) { timeline->centreOnPlayhead(); return true; }
    if (c == 'l' && ! k.getModifiers().isAnyModifierKeyDown()) { loopToggle.setToggleState (! loopToggle.getToggleState(), juce::dontSendNotification); loopChanged(); return true; }
    if (c == 't') { trimSelected(); return true; }
    if (k == juce::KeyPress::returnKey || c == 'h')              // Enter: Repair & DeClick; H: ReHarmoniSer: both for the part between marks 1 and 2
    {
        auto* e = edit();
        if (e == nullptr || ((e->fixIn < 0.0 || e->fixOut <= e->fixIn) && overdubForTools().isNull())) return false;      // (4.2.26: or an overdub clicked, with no marks)
        if (k == juce::KeyPress::returnKey) repairButton.onClick(); else reharmoniserButton.onClick();
        return true;
    }
    if (c == 'r' && ! k.getModifiers().isAnyModifierKeyDown()) { buttSelected(); return true; }
    if (isShiftFour (k)) { placeFromTakeWindow (true); return true; }                                         // same as Shift + 4 in a take window: an insert
    if (c == '4' && ! k.getModifiers().isAnyModifierKeyDown()) { placeFromTakeWindow(); return true; }     // same as key 4 in a take window: replaces the same length
    if (k == juce::KeyPress::deleteKey || k == juce::KeyPress::backspaceKey) { deleteSelected(); return true; }
    return false;
}

void EditWindowComponent::changeListenerCallback (juce::ChangeBroadcaster*) { refreshGuideButton(); repaint(); }

int EditWindowComponent::takesInThisEdit (const EditDef& e)
{
    bool same = takesCount >= 0 && takesCounted.size() == e.regions.size();
    for (size_t i = 0; same && i < e.regions.size(); ++i) same = takesCounted[i].first == e.regions[i].windowId && takesCounted[i].second == e.regions[i].takeName;
    if (! same)
    {
        takesCounted.clear(); takesCounted.reserve (e.regions.size());
        for (auto& r : e.regions) takesCounted.emplace_back (r.windowId, r.takeName);
        takesCount = takesInEdit (e);
    }
    return takesCount;
}

void EditWindowComponent::timerCallback()
{ BusyLabel busyLabelHere ("the edit window's head keeping up (its timer)");
    if (auto* fc = juce::Component::getCurrentlyFocusedComponent(); fc != nullptr && isParentOf (fc)) app.setTransportHandler (this, [this] { togglePlay(); });
    if (shownNames != IconButton::showNames()) resized();        // (4.1.0: Project menu > Names on buttons was switched)
    if (const bool held = app.editHeldByTrim (editId); held != (trimVeil != nullptr)) setTrimLock (held);      // (4.2.24: locked while its Trim window is open)
    if (insertFlagToggle.getToggleState() != app.showInsertFlag) insertFlagToggle.setToggleState (app.showInsertFlag, juce::dontSendNotification);
    if (slipLeftToggle.getToggleState() != app.trimSlipLeft)   { slipLeftToggle.setToggleState (app.trimSlipLeft, juce::dontSendNotification);   timeline->slipLeft = app.trimSlipLeft; }
    if (slipRightToggle.getToggleState() != app.trimSlipRight) { slipRightToggle.setToggleState (app.trimSlipRight, juce::dontSendNotification); timeline->slipRight = app.trimSlipRight; }
    playButton.setButtonText (app.isPlaying() ? "Stop [Space]" : "Play [Space]");
    if (playheadMode.getToggleState() != app.playheadFollows) playheadMode.setToggleState (app.playheadFollows, juce::dontSendNotification);
    if (waveColourBtn.getToggleState() != app.waveColourOn (editId)) { waveColourBtn.setToggleState (app.waveColourOn (editId), juce::dontSendNotification); repaint(); }
    if (tuningBtn.getToggleState() != app.tuningShow) tuningBtn.setToggleState (app.tuningShow, juce::dontSendNotification);      // (3.63.0)
    if (shownKnock != knockweight::level().load()) { shownKnock = knockweight::level().load(); waveColourBtn.repaint(); }     // (3.61.0: its dots)
    if (waveCompressBtn.getToggleState() != (app.waveCompress[AppContext::waveEdit] > 0)) { waveCompressBtn.setToggleState (app.waveCompress[AppContext::waveEdit] > 0, juce::dontSendNotification); repaint(); }
    if (app.windowIsOpen) { const bool on = app.windowIsOpen (score::windowKey (editId)); if (scoreButton.getToggleState() != on) scoreButton.setToggleState (on, juce::dontSendNotification); }
    if (auto* el = edit(); el != nullptr && ltcButton.getToggleState() != el->showLtc) ltcButton.setToggleState (el->showLtc, juce::dontSendNotification);     // (4.2.1: lit while the LTC track is shown, whichever version is up)
    if (const bool on = video::pictureOpen (app, editId); pictureButton.getToggleState() != on) { pictureButton.setToggleState (on, juce::dontSendNotification); timeline->repaint(); }     // (3.68.0: lit while the picture is open)     // (lit while the score is open)
    if (app.windowIsOpen)         // Trim and Bounce Out are lit only while their window is open (closing the Bounce Out window also ends a bounce that is running)
    {
        const bool trimOpen = app.windowIsOpen ("trim:" + editId.toString()), bounceOpen = app.windowIsOpen ("bounce:" + editId.toString());
        if (trimButton.getToggleState() != trimOpen)     trimButton.setToggleState (trimOpen, juce::dontSendNotification);
        if (bounceButton.getToggleState() != bounceOpen) bounceButton.setToggleState (bounceOpen, juce::dontSendNotification);
    }
    clock.setSampleRate (app.engine.getSampleRate());
    if (timeline != nullptr) timeline->followRestLines();                  // 3.48.0: the dashed line of a lane with no points lies where its control stands
    if (auto* e = edit())                                                  // (an undo, or another window, may have changed the lead-in)
    {
        if (feedbackToggle.getToggleState() != e->showFeedback) feedbackToggle.setToggleState (e->showFeedback, juce::dontSendNotification);      // (3.54.0: an import switches the comments on)
        if (leadInBox.getToggleState() != e->leadIn) { leadInBox.setToggleState (e->leadIn, juce::dontSendNotification); leadInSecs.setEnabled (e->leadIn); }
        if (! leadInSecs.hasKeyboardFocus (true) && std::abs (leadInSecs.getText().getDoubleValue() - e->leadInSeconds) > 0.004) leadInSecs.setText (juce::String (e->leadInSeconds, 2), false);
    }
    if (auto* e = edit())
        infoLabel.setText (juce::String (takesInThisEdit (*e)) + (takesInThisEdit (*e) == 1 ? " Take" : " Takes") + (e->overdubs.empty() ? juce::String() : ", " + juce::String ((int) e->overdubs.size()) + " overdub(s)") + ", " + formatTimeShort (e->lengthSeconds(), 0)
                           + (e->fixIn >= 0 ? "   [1] " + formatTimeShort (e->fixIn, 2) : juce::String())
                           + (e->fixOut >= 0 ? "   [2] " + formatTimeShort (e->fixOut, 2) : juce::String())
                           , juce::dontSendNotification);     // (4.1.0: the hint that followed - "click a join and press T ..." - was always cut short on this shared line: it is the line's tooltip now)
}
} // namespace td
