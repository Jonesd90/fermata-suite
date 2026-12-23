#pragma once
// The fix tools' shared parts (3.18.6: FixTools.cpp was split in two; see FixTools.cpp and FixToolsEdits.cpp). Only those two files include this.
// What was 'static' there is 'inline' here: one copy for both files (gMakeProcessPage and gProcessPage among them).
#include "WinOwner.h"
#include <tuple>
#include "FixTools.h"
#include "BusyWindow.h"
#include "../reharmoniser/ReHarmoniserEditor.h"
#include "../core/ImportPlan.h"
#include "../core/ProjectCopy.h"
#include "../core/Aaf.h"
#include "../core/SpectralPicture.h"
#include "../core/EditFix.h"
#include "../core/SpectralPyramid.h"
#include "../core/BoxEdges.h"
#include "../core/Workers.h"
#include "../core/Consonants.h"
#include "TimeReadout.h"
#include <array>
#include <atomic>
#include <thread>
#include <mutex>
#include <map>
#include <set>
#include <limits>
#include "../core/AudioFormats.h"
#include "SpectralWindow.h"                                    // 3.35.0: the ReTouch window, shared with fermata:Live

namespace td { namespace fixtools
{
// ======================================================================================================== helpers

/** 3.18.0: heavy work asks first while Rec mode is on (AppContext::recModeHolds). True = held: the caller stops there. If the person switches Rec off,
    'again' runs - with the window it was asked from, or nullptr if that has gone since. */
inline bool heldByRec (AppContext& app, const juce::String& what, juce::Component* parent, std::function<void (juce::Component*)> again)
{
    juce::Component::SafePointer<juce::Component> sp (parent);
    return app.recModeHolds (what, [sp, again] { again (sp.getComponent()); });
}

/** Remembers where a window was and how big, until the next time it opens (a window that can be resized). */
struct BoundsKeeper : juce::ComponentListener
{
    juce::String key; juce::Rectangle<int> last;
    void componentMovedOrResized (juce::Component& c, bool, bool) override { last = c.getBounds(); }
    void componentBeingDeleted (juce::Component& c) override
    {
        if (last.getWidth() > 100 && last.getHeight() > 100) uiPrefs().setValue ("win." + key, last.toString());
        c.removeComponentListener (this); delete this;
    }
};

/** The Pitch window: two tabs, Pitch curve (first) and Pitch process. The curve page is the whole tool as it always was; the process page is the little semitone / cents dialog. */
class PitchTabs : public juce::Component
{
public:
    PitchTabs (std::unique_ptr<juce::Component> curve, std::unique_ptr<juce::Component> process)
    {
        pages[0] = std::move (curve); pages[1] = std::move (process);
        natural1 = { pages[1]->getWidth(), pages[1]->getHeight() };
        const char* names[] = { "Pitch curve", "Pitch process" };
        for (int i = 0; i < 2; ++i)
        {
            addChildComponent (*pages[(size_t) i]);
            auto& t = tabs[i]; t.setButtonText (names[i]); t.setClickingTogglesState (false); t.setWantsKeyboardFocus (false);
            t.setColour (juce::TextButton::buttonOnColourId, theme::accent);
            t.onClick = [this, i] { show (i); };
            addAndMakeVisible (t);
        }
        setWantsKeyboardFocus (true);
        setSize (juce::jmax (pages[0]->getWidth(), natural1.x), pages[0]->getHeight() + kHead);
        show (0);
    }
    bool keyPressed (const juce::KeyPress& k) override { return pages[(size_t) cur]->keyPressed (k); }
    void resized() override
    {
        auto r = getLocalBounds(); auto head = r.removeFromTop (kHead).reduced (6, 4);
        tabs[0].setBounds (head.removeFromLeft (130)); head.removeFromLeft (4); tabs[1].setBounds (head.removeFromLeft (130));
        pages[0]->setBounds (r);
        pages[1]->setBounds (juce::Rectangle<int> (natural1.x, natural1.y).withCentre ({ r.getCentreX(), r.getY() + natural1.y / 2 + 12 }));
    }
    void paint (juce::Graphics& g) override { g.fillAll (theme::window); }
private:
    static constexpr int kHead = 34;
    void show (int i)
    {
        cur = i; for (int k = 0; k < 2; ++k) tabs[k].setToggleState (k == i, juce::dontSendNotification);          // (by hand: a radio group would run the click action of the tab it turns off, which switches back)
        for (int k = 0; k < 2; ++k) pages[(size_t) k]->setVisible (k == i);
        if (i == 0) pages[0]->grabKeyboardFocus();
    }
    std::unique_ptr<juce::Component> pages[2]; juce::TextButton tabs[2]; juce::Point<int> natural1; int cur = 0;
};

/** A page that only says why it is not available. */
class NotePage : public juce::Component
{
public:
    explicit NotePage (const juce::String& t) : text (t) { setSize (470, 150); }
    void paint (juce::Graphics& g) override { g.setColour (theme::text); g.setFont (juce::FontOptions (14.0f)); g.drawFittedText (text, getLocalBounds().reduced (20), juce::Justification::centred, 6); }
private:
    juce::String text;
};

/** Set while pitchEdit / pitchTake are called only to MAKE the Pitch process page (they put it here instead of opening a window of its own). */
inline bool gMakeProcessPage = false;
inline std::unique_ptr<juce::Component> gProcessPage;
/** The curve page, with the process page beside it as a second tab when there is one (and a note in its place when the two streams of an edit point are open). */
inline std::unique_ptr<juce::Component> withPitchTabs (std::unique_ptr<juce::Component> curve, bool streams)
{
    if (gProcessPage == nullptr) return curve;
    std::unique_ptr<juce::Component> proc;
    if (! streams) { proc = std::move (gProcessPage); gProcessPage.reset(); }
    else proc = std::make_unique<NotePage> ("Pitch process works on the whole marked part at once, so it is not offered while the part contains an edit point (the two streams). "
                                                  "Draw the pitch line in each stream here, or mark a part without the edit point to use Pitch process.");        // (the page stays in gProcessPage for the second stream)
    return std::make_unique<PitchTabs> (std::move (curve), std::move (proc));
}

/** A tool's window whose content may hold its closing back: 'mayClose' is asked when the close button or Escape is pressed, and says false when it has
    asked the user something first (the answer then closes the window itself, with closeDialogOf). As JUCE's own dialog window otherwise. */
class GuardedDialogWindow : public juce::DialogWindow
{
public:
    GuardedDialogWindow (const juce::String& title, juce::Colour bg, float scale) : juce::DialogWindow (title, bg, true, true, scale) {}
    std::function<bool()> mayClose;
    void closeButtonPressed() override { if (mayClose == nullptr || mayClose()) setVisible (false); }
    bool escapeKeyPressed() override { closeButtonPressed(); return true; }
    // 3.71.0: fitted to the screen and its contents (FitLayout.h)
    fit::WindowFit fitter { *this };
    void resized() override { juce::DialogWindow::resized(); fitter.windowResized(); }
    void childBoundsChanged (juce::Component* c) override { if (! fitter.adjusting()) juce::DialogWindow::childBoundsChanged (c); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { if (! fitter.wheel (w)) juce::DialogWindow::mouseWheelMove (e, w); }
};

/** Opens a tool's window (modal, deleted when closed). 'mayClose' (optional): see GuardedDialogWindow. */

// ======================================================================================================== OUT STREAM / IN STREAM
/** When the marks 1 / 2 contain an edit point, an offline tool opens TWO windows over the same marked part: the OUT STREAM (the take that plays up to the edit, and carries on past it
    through its handle) and the IN STREAM (the take that plays from the edit, and starts before it). Each is corrected on its own and written back into its own piece, so the edit and its
    fades stay exactly where they are and no rendered piece over the join is needed. */
struct StreamSel
{
    bool on = false; juce::String label;
    std::vector<juce::Uuid> ids;                 // the pieces of this stream, in order
    bool extAfter = false, extBefore = false;    // OUT: carries on past its last piece to the end of the marked part; IN: starts before its first piece, at the start of the marked part
    bool has (const juce::Uuid& id) const { return std::find (ids.begin(), ids.end(), id) != ids.end(); }
    /** The stretch of the marked part [from,to) (timeline samples) that piece r of this stream is asked for (what is loaded, and what is corrected). */
    void span (const EditRegion& r, juce::int64 from, juce::int64 to, juce::int64& lo, juce::int64& hi) const
    {
        const bool first = ! ids.empty() && r.id == ids.front(), last = ! ids.empty() && r.id == ids.back();
        lo = (extBefore && first) ? from : juce::jmax (from, r.startSample);
        hi = (extAfter && last) ? to : juce::jmin (to, r.endSample());
        lo = juce::jmax (lo, r.startSample - r.srcIn);                                       // not before the first sample of the take
        if (r.sourceLength > 0) hi = juce::jmin (hi, r.startSample + (r.sourceLength - r.srcIn));
    }
};

inline juce::String regionsSignature (const std::vector<EditRegion>& v)
{
    juce::String s;
    for (auto& r : v) s << r.id.toString() << ':' << r.startSample << ':' << r.srcIn << ':' << r.srcOut << ':' << r.inStart << ':' << r.inEnd << ':' << r.outStart << ':' << r.outEnd << ';';
    return s;
}

/** What a stream window holds: a coloured banner that says which stream it is, and the tool's own window below it. */
class StreamFrame : public juce::Component
{
public:
    StreamFrame (std::unique_ptr<juce::Component> content, juce::Colour tint, juce::String big, juce::String smallCaption)
        : inner (std::move (content)), colour (tint), bigText (std::move (big)), smallText (std::move (smallCaption))
    {
        addAndMakeVisible (*inner);
        setSize (inner->getWidth(), inner->getHeight() + kBanner);
    }
    void focusInner() { inner->grabKeyboardFocus(); }
    void paint (juce::Graphics& g) override
    {
        auto r = getLocalBounds().removeFromTop (kBanner);
        g.setColour (colour); g.fillRect (r);
        g.setColour (juce::Colours::white); g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
        const int w = juce::GlyphArrangement::getStringWidthInt (juce::Font (juce::FontOptions (22.0f, juce::Font::bold)), bigText);
        g.drawText (bigText, r.withTrimmedLeft (14).withWidth (w + 8), juce::Justification::centredLeft);
        g.setColour (juce::Colours::white.withAlpha (0.9f)); g.setFont (juce::FontOptions (13.0f));
        g.drawText (smallText, r.withTrimmedLeft (14 + w + 24).withTrimmedRight (10), juce::Justification::centredLeft, true);
    }
    void resized() override { auto r = getLocalBounds(); r.removeFromTop (kBanner); inner->setBounds (r); }
    static constexpr int kBanner = 38;
    std::unique_ptr<juce::Component> inner;
private:
    juce::Colour colour; juce::String bigText, smallText;
};

struct StreamPair : std::enable_shared_from_this<StreamPair>
{
    AppContext* app = nullptr; juce::Uuid eid; std::vector<EditRegion> base; juce::String undoLabel, title;
    std::function<std::vector<RegionJob>*()> jobsOf[2]; juce::String suffix[2];
    bool on[2] = { false, false };                           // which stream's corrected pieces are in the edit just now
    std::function<bool()> commit[2]; bool written[2] = { false, false };
    std::unique_ptr<juce::DialogWindow> win[2];
    bool closing = false, committed = false;
    juce::String lastSig;

    /** The edit = the original + the corrected pieces of every stream that is 'on' (always computed from the original, so the order does not matter). False if the edit was changed by hand meanwhile. */
    bool refresh()
    {
        auto* e = app->project.findEdit (eid); if (e == nullptr) return false;
        if (regionsSignature (e->regions) != lastSig) return false;
        e->regions = base;
        bool ok = true;
        for (int s = 0; s < 2; ++s)
        {
            if (! on[s]) continue;
            auto* jb = jobsOf[s] ? jobsOf[s]() : nullptr;
            const auto cur = e->regions;
            if (jb == nullptr || jb->empty() || ! applyRegionJobs (*e, cur, *jb, suffix[s])) { e->regions = cur; on[s] = false; ok = false; }
        }
        app->project.changed();
        lastSig = regionsSignature (e->regions);
        return ok;
    }
    bool put (int s, bool want)
    {
        if (on[s] == want) return true;
        on[s] = want;
        return refresh();
    }
    void focus (int s)
    {
        if (win[s] == nullptr) return;
        win[s]->toFront (true);
        if (auto* f = dynamic_cast<StreamFrame*> (win[s]->getContentComponent())) f->focusInner();
    }
    /** Both windows close and, unless everything was written, nothing of what was made is kept. */
    void closeAll()
    {
        if (closing) return;
        closing = true;
        auto self = shared_from_this();
        juce::MessageManager::callAsync ([self]
        {
            self->win[0].reset(); self->win[1].reset();                      // (a window that is closed without being written puts everything back itself)
            if (! self->committed)
            {
                for (int q = 0; q < 2; ++q)                                  // a stream that was written back is only kept when the other one is too
                    if (self->written[q]) if (auto* jb = self->jobsOf[q] ? self->jobsOf[q]() : nullptr) { for (auto& rj : *jb) for (auto& r : rj.results) r.file.deleteFile(); jb->clear(); }
                self->on[0] = self->on[1] = false;
                self->refresh();
            }
        });
    }
    /** A stream window's 'Write back': that window goes away (the keyboard then belongs to the other one) and its corrected audio waits. When both streams have been written back,
        both go into the edit together, as one undo step. Closing the remaining window instead cancels everything. */
    void wrote (int s, std::function<bool()> c)
    {
        commit[s] = std::move (c); written[s] = true;
        if (! (written[0] && written[1]))
        {
            auto self = shared_from_this();
            juce::MessageManager::callAsync ([self, s] { if (self->closing) return; self->win[s].reset(); self->focus (1 - s); });
            return;
        }
        if (committed) return;
        committed = true;
        for (int q = 0; q < 2; ++q) { auto* jb = jobsOf[q] ? jobsOf[q]() : nullptr; on[q] = jb != nullptr && ! jb->empty(); }
        bool any = on[0] || on[1];
        bool ok = true;
        if (any) ok = refresh();
        if (ok)
        {
            for (int q = 0; q < 2; ++q) { if (commit[q]) commit[q](); if (auto* jb = jobsOf[q] ? jobsOf[q]() : nullptr) for (auto& rj : *jb) rj.results.clear(); }      // (the new files are kept now)
            if (any) app->armFixUndo (undoLabel, [a = app, id = eid, old = base] { if (auto* e = a->project.findEdit (id)) { e->regions = old; a->project.changed(); } }, true, eid);   // (3.27.1: through armFixUndo, so Undo fix checks THIS edit has not changed since)
        }
        else
        {
            if (auto* e = app->project.findEdit (eid)) { e->regions = base; app->project.changed(); }
            for (int q = 0; q < 2; ++q) if (auto* jb = jobsOf[q] ? jobsOf[q]() : nullptr) { for (auto& rj : *jb) for (auto& r : rj.results) r.file.deleteFile(); jb->clear(); }
            for (int q = 0; q < 2; ++q) on[q] = false;
            juce::AlertWindow::showAsync (juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::InfoIcon).withTitle (title)
                                              .withMessage ("The edit was changed while the two streams were open (or the corrected audio no longer fits it), so nothing was changed. Please try again.").withButton ("OK"), nullptr);
        }
        closing = true;
        auto self = shared_from_this();
        juce::MessageManager::callAsync ([self] { self->win[0].reset(); self->win[1].reset(); });
    }
};

class StreamWindow : public juce::DialogWindow
{
public:
    StreamWindow (const juce::String& t, juce::Colour bg, std::weak_ptr<StreamPair> p) : juce::DialogWindow (t, bg, true, true), pair (std::move (p)) {}
    ~StreamWindow() override { removeMouseListener (&raiser); }
    void closeButtonPressed() override { if (auto p = pair.lock()) p->closeAll(); }
    /** Escape does nothing here (JUCE's dialog window hid itself on Escape, which left this one of the pair hidden but open, with its fixes in the edit; closing
        both windows throws away what has not been written back, so that is left to the close button or Cancel). */
    bool escapeKeyPressed() override { return true; }
    /** Clicking Stop / Play (or anything else in the tool) must never send the window behind the main window: after every click the window is put back on top, without taking the focus.
        (A separate listener that only looks at mouse-ups: the window itself must NOT get the mouse events of its children, or a drag on the spectrogram would move the window.) */
    struct RaiseAfterClick : public juce::MouseListener
    {
        explicit RaiseAfterClick (juce::Component& o) : owner (&o) {}
        void mouseUp (const juce::MouseEvent&) override
        {
            juce::Component::SafePointer<juce::Component> self (owner);
            juce::Timer::callAfterDelay (120, [self] { if (self != nullptr && self->isVisible()) self->toFront (false); });
        }
        juce::Component* owner;
    };
    RaiseAfterClick raiser { *this };
    std::weak_ptr<StreamPair> pair;
    // 3.71.0: fitted to its contents (FitLayout.h)
    fit::WindowFit fitter { *this };
    void resized() override { juce::DialogWindow::resized(); fitter.windowResized(); }
    void childBoundsChanged (juce::Component* c) override { if (! fitter.adjusting()) juce::DialogWindow::childBoundsChanged (c); }
    void mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w) override { if (! fitter.wheel (w)) juce::DialogWindow::mouseWheelMove (e, w); }
};

/** The two windows side by side, each tinted (orange = the out stream, as in the trim window; blue = the in stream); closing either one closes both. */
inline void launchStream (const std::shared_ptr<StreamPair>& pair, int slot, std::unique_ptr<juce::Component> content, const juce::String& title, juce::Component* around)
{
    const auto tint = slot == 0 ? juce::Colour (0xffc4511a) : juce::Colour (0xff1f6f8b);
    auto w = std::make_unique<StreamWindow> (title, theme::window.interpolatedWith (tint, 0.28f), pair);
    const juce::String big = slot == 0 ? "OUT STREAM" : "IN STREAM";
    const juce::String smallCaption = slot == 0 ? "the take that plays UP TO the edit point (carried on past it, where its crossfade uses it)  -  Write back closes this window; the other stream is then yours"
                                         : "the take that plays FROM the edit point (started before it, where its crossfade uses it)  -  Write back closes this window; the other stream is then yours";
    w->setContentOwned (new StreamFrame (std::move (content), tint.darker (0.15f), big, smallCaption), true);
    w->setUsingNativeTitleBar (true);
    w->setResizable (true, true);
    juce::Rectangle<int> area (0, 0, 1900, 1000);
    if (around != nullptr) area = juce::Desktop::getInstance().getDisplays().getDisplayForRect (around->getScreenBounds())->userArea;
    else if (auto* d = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay()) area = d->userArea;
    const int half = area.getWidth() / 2;
    w->setBounds (juce::Rectangle<int> (area.getX() + (slot == 0 ? 0 : half), area.getY(), half, area.getHeight()).reduced (4));
    w->setVisible (true);
    w->addMouseListener (&w->raiser, true);                      // (so that a click on any button inside it is seen: see StreamWindow::RaiseAfterClick)
    if (around != nullptr) if (auto* top = around->getTopLevelComponent()) makeOwnedBy (*w, *top);        // an owned window always stays above the window that owns it
    w->toFront (true);
    pair->win[slot] = std::move (w);
}

/** 0 = no edit point between the marks (the tool works as it always did), 1 = exactly one (the two streams), -1 = more than one (a message was shown). */
inline int detectStreams (const EditDef& e, juce::int64 from, juce::int64 to, StreamSel& out, StreamSel& in, const juce::String& title)
{
    std::vector<int> touched;
    for (int i = 0; i < (int) e.regions.size(); ++i) if (e.regions[(size_t) i].endSample() > from && e.regions[(size_t) i].startSample < to) touched.push_back (i);
    int join = -1, joins = 0;
    for (size_t q = 1; q < touched.size(); ++q) if (touched[q] == touched[q - 1] + 1 && ! e.isFixJoin (touched[q])) { ++joins; join = (int) q; }
    if (joins == 0) return 0;
    if (joins > 1) { say (title, "The marked part contains " + juce::String (joins) + " edit points. Two streams (OUT and IN) can be corrected at one edit point at a time: mark a shorter part with only one edit point in it."); return -1; }
    out = StreamSel(); in = StreamSel();
    out.on = in.on = true; out.label = "OUT STREAM"; in.label = "IN STREAM"; out.extAfter = true; in.extBefore = true;
    for (int q = 0; q < (int) touched.size(); ++q) (q < join ? out : in).ids.push_back (e.regions[(size_t) touched[(size_t) q]].id);
    return 1;
}

inline std::shared_ptr<StreamPair> makePair (AppContext& app, const juce::Uuid& eid, const juce::String& title, const juce::String& undoLabel)
{
    auto p = std::make_shared<StreamPair>();
    p->app = &app; p->eid = eid; p->title = title; p->undoLabel = undoLabel;
    if (auto* e = app.project.findEdit (eid)) p->base = e->regions;
    p->lastSig = regionsSignature (p->base);
    return p;
}

/** 3.35.0: the ReTouch window is shared with fermata:Live (SpectralWindow.h); an OUT / IN STREAM window closes its pair. */
inline const bool streamCloseHooked = [] { closeDialogHook() = [] (juce::DialogWindow* dw) { if (auto* sw = dynamic_cast<StreamWindow*> (dw)) { sw->closeButtonPressed(); return true; } return false; }; return true; }();
inline const bool fermataDialogsHooked = [] { openDialogHook() = [] (std::unique_ptr<juce::Component> c, const juce::String& t, juce::Component* around) { launchDialog (std::move (c), t, around); }; return true; }();

// ======================================================================================================== applying a fix to the model
inline juce::File takeFixDest (const juce::File& orig, const FixSpec& spec)
{
    auto stem = orig.getFileNameWithoutExtension();
    const int p = stem.lastIndexOf (" (");
    if (p > 0 && stem.endsWith (")") && (stem.substring (p).containsAnyOf ("+-") || stem.contains ("repair") || stem.contains ("declick") || stem.contains ("pitch curve") || stem.contains ("consonant"))) stem = stem.substring (0, p);
    return audioops::uniqueFile (orig.getParentDirectory().getChildFile (stem + " (" + spec.shortName() + ").wav"));
}

inline void setUndoForTake (AppContext& app, const juce::Uuid& wid, const juce::Uuid& gid, std::vector<TakeFile> oldFiles, const juce::String& label)
{
    app.armFixUndo (label, [&app, wid, gid, oldFiles]
    {
        if (auto* w = app.project.findTakeWindow (wid)) if (auto* g = w->findGroup (gid)) { g->files = oldFiles; app.project.changed(); }
    }, false, wid, gid);
}

inline void setUndoForEdit (AppContext& app, const juce::Uuid& eid, std::vector<EditRegion> oldRegions, const juce::String& label)
{
    app.armFixUndo (label, [&app, eid, oldRegions]
    {
        if (auto* e = app.project.findEdit (eid)) { e->regions = oldRegions; app.project.changed(); }
    }, true, eid);
}

/** 4.2.26 (asked for on 18 December 2026: "if the user clicks on an 'overdubbed' bit of audio with no 1/2 selection made, then they should be able
    to bring up any of the offline processor tools to manipulate that audio section" - and on the 19th: "I tried clicking on an overdubbed bit of
    audio but it didn't allow me to open it in the retouch"): WHICH pieces of an edit an offline tool works on - its main line (the pieces between
    marks 1 and 2, as always), or ONE overdub, whole. An overdub lies over the edit in a list of its own (EditDef::overdubs) and the tools read
    and wrote only the main line; a tool that takes a PieceLayer reads its pieces through pieces() and writes them back through put() and
    applyJobs(), and is otherwise the same for both.

    An overdub is always worked on from its first sample to its last: the corrected clip then takes the place of the whole clip - one clip
    still, with its id, its place, its fades and its level - where a part of it would have left three clips that move apart. */
struct PieceLayer
{
    juce::Uuid overdub = juce::Uuid::null();                   // null: the main line
    bool isOverdub() const noexcept { return ! overdub.isNull(); }
    /** The stretch of the edit a tool works on, in samples: marks 1 and 2 for the main line, an overdub from its first sample to its last.
        False: the marks are not set / the overdub is no longer in the edit. */
    bool range (const EditDef& e, juce::int64& from, juce::int64& to) const
    {
        const double rate = e.sampleRate > 0 ? e.sampleRate : 48000.0;
        if (! isOverdub())
        {
            if (e.fixIn < 0.0 || e.fixOut <= e.fixIn) return false;
            from = (juce::int64) std::llround (e.fixIn * rate); to = (juce::int64) std::llround (e.fixOut * rate);
            return true;
        }
        for (auto& o : e.overdubs) if (o.id == overdub) { from = o.startSample; to = o.endSample(); return to > from; }
        return false;
    }
    /** The tracks a tool is kept to: the ones marked with Ctrl + Alt + drag belong to marks 1 and 2, so an overdub is always every track it has. */
    std::vector<juce::Uuid> tracks (const EditDef& e) const { return isOverdub() ? std::vector<juce::Uuid>() : e.fixTracks; }
    /** Why a tool cannot open on the overdub just now (empty: it can - and always for the main line, whose own checks are the tool's). */
    juce::String whyNot (const EditDef& e) const
    {
        if (! isOverdub()) return {};
        for (auto& o : e.overdubs)
            if (o.id == overdub)
                return o.waiting.active() ? juce::String ("This overdub is out in another program (or waiting for corrected audio): bring that back, or cancel it, first.") : juce::String();
        return "That overdub is no longer in the edit.";
    }
    /** The layer's pieces as they are now: the main line's, or the one overdub (none: it is no longer in the edit). */
    std::vector<EditRegion> pieces (const EditDef& e) const
    {
        if (! isOverdub()) return e.regions;
        std::vector<EditRegion> v;
        for (auto& o : e.overdubs) if (o.id == overdub) v.push_back (o);
        return v;
    }
    /** Puts pieces back in the layer's place. False (nothing changed): the overdub is gone, or what is given is not one clip. */
    bool put (EditDef& e, const std::vector<EditRegion>& v) const
    {
        if (! isOverdub()) { e.regions = v; return true; }
        if (v.size() != 1) return false;
        for (auto& o : e.overdubs) if (o.id == overdub) { o = v.front(); o.id = overdub; return true; }
        return false;
    }
    /** applyRegionJobs for the layer: 'base' is what pieces() gave when the jobs were made. The main line: as ever, in the edit. An overdub: the
        same work on a stand-in edit that holds nothing but the clip (so nothing of the edit's own pieces can be reached), and the corrected clip
        put in its place. False: nothing of the edit changed (the reason is in gApplyWhy and the log, as applyRegionJobs leaves it). */
    bool applyJobs (EditDef& e, const std::vector<EditRegion>& base, const std::vector<RegionJob>& jobs, const juce::String& suffix) const
    {
        if (! isOverdub()) return applyRegionJobs (e, base, jobs, suffix);
        EditDef alone; alone.sampleRate = e.sampleRate;
        if (! applyRegionJobs (alone, base, jobs, suffix)) return false;
        if (alone.regions.size() != 1) { gApplyWhy = "the overdub would have been cut into " + juce::String ((int) alone.regions.size()) + " clips"; juce::Logger::writeToLog ("applyJobs (overdub) refused: " + gApplyWhy); return false; }
        if (! put (e, alone.regions)) { gApplyWhy = "the overdub is no longer in the edit"; return false; }
        return true;
    }
    /** The step "Undo fix" takes back: the layer's pieces as they were. */
    void setUndo (AppContext& app, const juce::Uuid& eid, std::vector<EditRegion> old, const juce::String& label) const
    {
        if (! isOverdub()) { setUndoForEdit (app, eid, std::move (old), label); return; }
        const auto layer = *this;
        app.armFixUndo (label, [&app, eid, old, layer]
        {
            if (auto* e = app.project.findEdit (eid)) if (layer.put (*e, old)) app.project.changed();
        }, true, eid);
    }
};

inline juce::File editFixDest (const juce::File& folder, const EditRegion& r, const RegionFile& f, const FixSpec& spec)
{
    return audioops::uniqueFile (folder.getChildFile (sanitiseForFile (r.takeName.upToFirstOccurrenceOf (" (", false, false) + " - " + f.trackName) + " (" + spec.shortName() + ").wav"));
}

/** Prepares the file lists of one piece [a,b) of a region (message thread). */
inline bool prepRegionJob (const juce::File& folder, const EditRegion& r, RegionJob& j, juce::int64 a, juce::int64 b, juce::int64 outFrom, juce::int64 outTo,
                           juce::int64 fixFrom, juce::int64 fixTo, const FixSpec& spec, const std::vector<juce::Uuid>& onlyTracks = {})
{
    j.regionId = r.id; j.a = a; j.b = b; j.outFrom = outFrom; j.outTo = outTo; j.fixFrom = fixFrom; j.fixTo = fixTo;
    j.ops = { audioops::FixOp { spec, fixFrom, fixTo } };
    for (size_t fi = 0; fi < r.files.size(); ++fi)
    {
        auto& f = r.files[fi];
        if (! onlyTracks.empty() && std::find (onlyTracks.begin(), onlyTracks.end(), f.trackId) == onlyTracks.end()) continue;
        j.idx.push_back (fi); j.trackOf.push_back (f.trackId);
        j.src.push_back (f.file); j.fileStart.push_back (f.fileStart); j.dest.push_back (editFixDest (folder, r, f, spec));
        // two files of one region must not get the same new name
        for (size_t k = 0; k + 1 < j.dest.size(); ++k) if (j.dest[k] == j.dest.back()) j.dest.back() = audioops::uniqueFile (j.dest.back().getSiblingFile (j.dest.back().getFileNameWithoutExtension() + " b.wav"));
    }
    return ! j.src.empty();
}

/** Job thread: makes the new short files of one region job. */
inline juce::String runRegionJob (RegionJob& j, AudioJob& job, float p0, float p1)        // (what to do is in j.ops, made by prepRegionJob)
{
    j.results.clear();
    // 3.30.0: the piece's files side by side, on as many threads as the machine has to spare (each file's work is its own: its reader, its ops, its new file)
    std::vector<audioops::PieceResult> made (j.src.size());
    std::atomic<int> done { 0 };
    const int threads = workers::threadsForMemory ((int) j.src.size(), 2 * (j.outTo - j.outFrom + (juce::int64) (16.0 * 96000.0)) * 40);     // (3.30.1: within the memory)
    const auto began = juce::Time::getHighResolutionTicks();                 // (4.2.18: how long the files took goes to the log)
    const auto err = workers::forEach ((int) j.src.size(), [&] (int ki) -> juce::String
    {
        const size_t k = (size_t) ki;
        juce::String e;
        auto ops = j.ops;                                       // a denoise: this file's own room-tone profiles go into its ops
        for (auto& o : ops) if (o.spec.kind == FixSpec::Kind::Denoise) o.spec.dnProfiles = j.profilesFor ? j.profilesFor (k, o.spec) : nullptr;
        for (auto& o : ops) if (o.spec.kind == FixSpec::Kind::Paste) audioops::resolvePaste (o.spec, k < j.trackOf.size() ? j.trackOf[k] : juce::Uuid::null());     // (its own track's channels of a pasted consonant)
        auto res = audioops::fixPiece (formats(), j.src[k], j.fileStart[k], j.outFrom, j.outTo, ops, j.dest[k], e);
        if (! res.ok) return e.isNotEmpty() ? e : juce::String ("Could not write " + j.dest[k].getFileName());
        made[k] = res;
        job.setProgress (p0 + (p1 - p0) * (float) (done.fetch_add (1) + 1) / (float) j.src.size());
        return {};
    }, [&job] { return job.cancelled(); }, threads);
    workers::logTiming ("the new files of a piece written (" + juce::String ((int) j.src.size()) + (j.src.size() == 1 ? " file, " : " files, ") + juce::String ((int) j.ops.size())
                        + (j.ops.size() == 1 ? " change)" : " changes)"), threads, workers::secondsSince (began) + (err.isNotEmpty() ? "  (" + err + ")" : juce::String()));
    if (err.isNotEmpty()) { for (auto& r : made) if (r.ok) r.file.deleteFile(); return err; }
    for (auto& r : made) j.results.push_back (r);
    // 4.2.34: the piece's new files only count once the window has put them into the edit. Cancel pressed during the last of them ("Cancelled.":
    // no window uses the result, and only some of them deleted the files) left them in the Fixes folder; the job takes them away (AudioJob::addTidy).
    std::vector<juce::File> files; for (auto& r : made) if (r.ok) files.push_back (r.file);
    job.addTidy ([files] { for (auto& f : files) f.deleteFile(); });
    return {};
}

/** The denoiser's settings as a window hands them to the file code: its parameters and the boxes it learns the room tone from (seconds from the start of the area). */
struct SpectralDenoiseSettings
{
    denoise::Params params;
    std::vector<denoise::SelRect> sel;                        // the boxes the room tone was learned from (its time ranges and its part of the spectrum)
};

/** One piece's file on one track along a stretch of an edit (all times are samples of the stretch: 0 = its start; srcA is the take sample at dst).
    3.33.0: AS THE EDIT PLAYS IT - over the piece's whole audible span (the start of its fade-in to the end of its fade-out) with its fades and its volume changes,
    so that where two pieces cross-fade both are read and added together, exactly as they are heard. (It used to be only the piece "on top" there, switched hard
    at each edit point: two takes butted together, which the pictures of Noise mode and the ReTouch window drew as a full-height line - a "click" never heard.)
    'shaped' false: the file just as it is (a stream window's own take: no fades, nothing of the other take). */
struct TrackPart
{
    juce::File file; juce::int64 fileStart = 0, srcA = 0, n = 0, dst = 0;
    bool shaped = false;
    juce::int64 inStart = 0, inLen = 0, outStart = 0, outLen = 0;         // the fades (length 0 = none)
    FadeCurve inCurve = FadeCurve::EqualPower, outCurve = FadeCurve::EqualPower;
    std::vector<GainStep> steps;                                          // the piece's own volume changes
    std::vector<AreaGain> areas;                                          // 3.50.0: the edit's volume areas over it (times in samples of the stretch)
    bool flat() const noexcept { return ! shaped || (inLen == 0 && outLen == 0 && steps.empty() && areas.empty()); }
    /** The gain at stretch sample d: the fades and the volume changes, worked out as PlaybackSession::renderSegments does. */
    float gainAt (juce::int64 d) const noexcept
    {
        if (! shaped) return 1.0f;
        float g = 1.0f;
        if (inLen > 0)  g *= d < inStart ? 0.0f : d >= inStart + inLen ? 1.0f : fadeGain (inCurve, (float) (d - inStart) / (float) inLen, true);
        if (outLen > 0) g *= d < outStart ? 1.0f : d >= outStart + outLen ? 0.0f : fadeGain (outCurve, (float) (d - outStart) / (float) outLen, false);
        if (! steps.empty())
        {
            float s = 1.0f;
            for (auto& st : steps) { if (d < st.at) break; s = (st.ramp > 0 && d < st.at + st.ramp) ? st.from + (st.to - st.from) * (float) (d - st.at) / (float) st.ramp : st.to; }
            g *= s;
        }
        for (auto& a : areas) g *= a.at (d);
        return g;
    }
};
/** File 'fi' of piece r over [from, to) of the timeline, as it is heard (see TrackPart); false when the piece is not heard there. The fades and the volume
    changes follow the same rules as playback (core/Playback.cpp, addRegionSegments) - the level given to the piece as a whole holds from its first sound. */
inline bool heardPart (const EditRegion& r, size_t fi, juce::int64 from, juce::int64 to, TrackPart& p, const EditDef* edit = nullptr)
{
    const auto a = juce::jmax (from, r.fadeInBegin()), b = juce::jmin (to, r.fadeOutFinish());
    if (b <= a || fi >= r.files.size()) return false;
    const auto& f = r.files[fi];
    p = TrackPart();
    p.file = f.file; p.fileStart = f.fileStart; p.srcA = r.srcIn + (a - r.startSample); p.n = b - a; p.dst = a - from; p.shaped = true;
    if (r.fadeInFinish() > r.fadeInBegin())   { p.inStart = r.fadeInBegin() - from;  p.inLen = r.fadeInFinish() - r.fadeInBegin();   p.inCurve = r.curve; }
    if (r.fadeOutFinish() > r.fadeOutBegin()) { p.outStart = r.fadeOutBegin() - from; p.outLen = r.fadeOutFinish() - r.fadeOutBegin(); p.outCurve = r.outCurveValue(); }
    for (size_t k = 0; k < r.gains.size(); ++k)
    {
        const auto& g = r.gains[k];
        GainStep st;
        st.at = r.startSample + g.at - from;
        st.ramp = (juce::int64) std::llround (g.ramp * r.sampleRate);
        st.from = r.levelAfter (fi, k, g.at);
        st.to = fi < g.db.size() ? dbToLinear (g.db[fi]) : 1.0f;
        if (k == 0 && ! g.autoNorm && g.at <= (juce::int64) (0.001 * r.sampleRate)) { st.at = juce::jmin (st.at, r.fadeInBegin() - from); st.ramp = 0; st.from = st.to; }
        p.steps.push_back (st);
    }
    if (edit != nullptr)                                                  // 3.50.0: the edit's volume areas, as segmentsForEdit gives them to the player
        for (auto g : edit->gainsOver (f.trackId, a, b, r)) { g.shift (-from); p.areas.push_back (g); }      // (4.2.17: and its long fades)
    return true;
}
/** The tracks of an edit between 'from' and 'to' and, for each, the pieces heard along that stretch (see TrackPart: with their fades, so a cross-fade has both).
    'only' (Ctrl + Alt + drag) limits the tracks. Built on the message thread from the regions as they are now; read on any thread. */
struct TrackParts
{
    std::vector<juce::Uuid> ids; std::vector<juce::String> names; std::vector<std::vector<TrackPart>> parts;
    int pieces = 0;
};
inline TrackParts buildTrackParts (const EditDef& e, juce::int64 from, juce::int64 to, const std::vector<juce::Uuid>& only)
{
    TrackParts tp;
    for (auto& r : e.regions) if (r.endSample() > from && r.startSample < to)
    {
        ++tp.pieces;
        for (auto& f : r.files)
        {
            if (! only.empty() && std::find (only.begin(), only.end(), f.trackId) == only.end()) continue;
            if (std::find (tp.ids.begin(), tp.ids.end(), f.trackId) == tp.ids.end()) { tp.ids.push_back (f.trackId); tp.names.push_back (f.trackName); tp.parts.emplace_back(); }
        }
    }
    for (auto& r : e.regions)
        for (size_t fi = 0; fi < r.files.size(); ++fi)
        {
            const auto ti = std::find (tp.ids.begin(), tp.ids.end(), r.files[fi].trackId);
            if (ti == tp.ids.end()) continue;
            TrackPart p;
            if (heardPart (r, fi, from, to, p, &e)) tp.parts[(size_t) (ti - tp.ids.begin())].push_back (std::move (p));
        }
    return tp;
}
/** Readers kept open between calls ('cache', optional, keeps every reader it opened, for the next call). */
struct ReaderCache { std::map<juce::String, std::unique_ptr<juce::AudioFormatReader>> readers; std::mutex lock; };
/** The part of 'pt' inside [at, at + n) of the stretch: its channels as the file has them ('ch'), and where they land ('o': samples after 'at'). False: nothing there. */
inline bool readPart (const TrackPart& pt, juce::int64 at, juce::int64 n, std::vector<std::vector<float>>& ch, juce::int64& o, ReaderCache* cache)
{
    ch.clear();
    const auto p0 = juce::jmax (at, pt.dst), p1 = juce::jmin (at + n, pt.dst + pt.n);         // the part of this piece inside the range (stretch samples)
    if (p1 <= p0) return false;
    juce::int64 rel = pt.srcA - pt.fileStart + (p0 - pt.dst), cnt = p1 - p0;
    o = p0 - at;
    if (rel < 0) { cnt += rel; o -= rel; rel = 0; }                                             // before the start of the file: silence
    if (cnt <= 0) return false;
    if (cache != nullptr)
    {
        std::lock_guard<std::mutex> l (cache->lock);
        auto& r = cache->readers[pt.file.getFullPathName()];
        if (r == nullptr) r = audioops::openReader (formats(), pt.file);
        if (r == nullptr) return false;
        audioops::readRange (*r, rel, cnt, ch);
    }
    else { auto r = audioops::openReader (formats(), pt.file); if (r == nullptr) return false; audioops::readRange (*r, rel, cnt, ch); }
    return ! ch.empty();
}
/** The mono mix of one track over [at, at + n) of the stretch (samples from its start), as heard: silence where no piece is heard. */
inline void readTrackMix (const std::vector<TrackPart>& parts, juce::int64 at, juce::int64 n, float* dst, ReaderCache* cache = nullptr)
{
    std::fill (dst, dst + n, 0.0f);
    std::vector<std::vector<float>> ch;
    for (auto& pt : parts)
    {
        juce::int64 o = 0;
        if (! readPart (pt, at, n, ch, o, cache)) continue;
        const float inv = 1.0f / (float) ch.size();
        const size_t len = ch[0].size();
        const bool flat = pt.flat();
        for (size_t k = 0; k < len && o + (juce::int64) k < n; ++k)
        {
            float s = 0.0f;
            for (auto& x : ch) s += k < x.size() ? x[k] : 0.0f;
            s *= inv;
            if (! flat) s *= pt.gainAt (at + o + (juce::int64) k);
            dst[(size_t) o + k] += s;
        }
    }
}
/** Every channel of one track over [at, at + n) of the stretch, as heard: as many channels as the widest of its files (at least one); a file with fewer gives
    its last channel to the rest (a mono piece among stereo ones). Returns false when no piece is heard there at all ('out' is then one channel of silence). */
inline bool readTrackChannels (const std::vector<TrackPart>& parts, juce::int64 at, juce::int64 n, std::vector<std::vector<float>>& out, ReaderCache* cache = nullptr)
{
    std::vector<std::vector<std::vector<float>>> got (parts.size());
    std::vector<juce::int64> where (parts.size(), 0);
    size_t nc = 1; bool any = false;
    for (size_t i = 0; i < parts.size(); ++i)
        if (readPart (parts[i], at, n, got[i], where[i], cache)) { nc = juce::jmax (nc, got[i].size()); any = true; }
    out.assign (nc, std::vector<float> ((size_t) juce::jmax ((juce::int64) 0, n), 0.0f));
    for (size_t i = 0; i < parts.size(); ++i)
    {
        if (got[i].empty()) continue;
        const auto& pt = parts[i];
        const bool flat = pt.flat();
        for (size_t c = 0; c < nc; ++c)
        {
            const auto& src = got[i][juce::jmin (c, got[i].size() - 1)];
            for (size_t k = 0; k < src.size() && where[i] + (juce::int64) k < n; ++k)
                out[c][(size_t) where[i] + k] += flat ? src[k] : src[k] * pt.gainAt (at + where[i] + (juce::int64) k);
        }
    }
    return any;
}
/** The files' room-tone profiles, per track per channel, from the parts of them that lie under the boxes (the boxes' times are seconds from the start of the
    stretch).

    4.2.24 (reported on 18 December 2026, with a picture of the Noise mode window saying "The boxes do not reach any audio of" one of twenty tracks:
    "I have selected a quiet part where there is only noise and it won't process it?" - then: "please just leave that track out but give a warning"):
    a track that has audio elsewhere in the edit but none under the room-tone box used to stop the whole denoise. Now it gets no profile (its entry in
    'out' stays empty: a denoise leaves a file without a profile exactly as it is) and its name goes into 'leftOut' for the warning. An error only when
    NO track has any audio under the boxes. */
inline juce::String learnFileProfiles (const TrackParts& tp, const SpectralDenoiseSettings& s, double rate, std::vector<std::vector<denoise::Profile>>& out, AudioJob& j,
                                       juce::StringArray* leftOut = nullptr)
{
    out.assign (tp.ids.size(), {});
    // only the boxes are read from each piece (with a quarter of a second more each side, for the analysis window): the piece under a box can be a whole
    // movement, tens of minutes of every track, which was all read just to learn from a few seconds of it
    std::vector<std::pair<juce::int64, juce::int64>> reads;                                   // (samples of the stretch tp covers, merged)
    for (auto& sp : denoise::selectedSpans (s.sel))
    {
        const auto a = juce::jmax ((juce::int64) 0, (juce::int64) std::floor ((sp.first - 0.25) * rate)), b = (juce::int64) std::ceil ((sp.second + 0.25) * rate);
        if (! reads.empty() && a <= reads.back().second) reads.back().second = juce::jmax (reads.back().second, b); else reads.push_back ({ a, b });
    }
    for (size_t i = 0; i < tp.parts.size(); ++i)
    {
        std::vector<denoise::ProfileLearner> learners;
        for (auto& pt : tp.parts[i])
            for (auto& rd : reads)
            {
                if (j.cancelled()) return "Cancelled.";
                juce::int64 d0 = juce::jmax (pt.dst, rd.first), d1 = juce::jmin (pt.dst + pt.n, rd.second);      // the part of this piece the box reaches
                if (d1 <= d0) continue;
                juce::int64 rel = pt.srcA - pt.fileStart + (d0 - pt.dst);                                          // (its file sample)
                if (rel < 0) { d0 -= rel; rel = 0; }
                if (d1 <= d0) continue;
                auto r = audioops::openReader (formats(), pt.file); if (r == nullptr) continue;
                std::vector<std::vector<float>> ch; audioops::readRange (*r, rel, d1 - d0, ch);
                if (learners.size() < ch.size()) learners.resize (ch.size());
                for (size_t cc = 0; cc < ch.size(); ++cc) learners[cc].add (ch[cc].data(), (juce::int64) ch[cc].size(), rate, s.params, s.sel, (double) d0 / rate);
            }
        bool heard = ! learners.empty();                                                                           // (no piece of this track lies under the boxes at all)
        for (auto& l : learners) heard = heard && l.covered() > 0;                                                 // (... or what lies there holds nothing to learn from)
        if (! heard) { if (leftOut != nullptr) leftOut->addIfNotAlreadyThere (tp.names[i]); continue; }            // left out: no profile, named in the warning
        for (auto& l : learners) out[i].push_back (l.finish());
    }
    for (auto& t : out) if (! t.empty()) return {};
    return "The room-tone box lies over a part of the edit where no track has any audio. Draw it over a quiet stretch where the tracks have sound, and press L again.";
}
/** 4.2.24: the warning for tracks a denoise left out (learnFileProfiles) - "" when there are none. */
inline juce::String denoiseLeftOutText (const juce::StringArray& names)
{
    if (names.isEmpty()) return {};
    return juce::String (names.size() == 1 ? "NOT denoised: " : "NOT denoised (" + juce::String (names.size()) + " tracks): ") + names.joinIntoString (", ")
         + " - the room-tone box lies where " + (names.size() == 1 ? "it has" : "they have") + " no audio. To denoise "
         + (names.size() == 1 ? "it" : "them") + " too, press L on a quiet stretch where " + (names.size() == 1 ? "it has" : "they have") + " sound.";
}
/** A denoise among the changes of an edit's pieces: gives every job the room-tone profiles of its files - the project's for the file's track, or, for a
    change whose room tone is a box of the loaded area, profiles learned from the real files under that box (once per box). The box's time is seconds from
    the start of the area 'tp' covers. */
inline juce::String attachRoomTone (std::vector<RegionJob>& jobs, const std::vector<RepairOp>& ops, const std::vector<EditRegion>& regions, const TrackParts& tp,
                                    std::shared_ptr<const Project::RoomTone> projectRT, double rate, AudioJob& j, juce::StringArray* leftOut = nullptr)
{
    bool any = false; for (auto& o : ops) any = any || o.spec.kind == FixSpec::Kind::Denoise;
    if (! any) return {};
    // each box used as the room tone (usually one), learned once: per track, one profile per channel
    auto boxes = std::make_shared<std::map<juce::String, std::vector<std::vector<denoise::Profile>>>>();
    for (auto& o : ops)
    {
        if (o.spec.kind != FixSpec::Kind::Denoise || ! (o.spec.dnBoxT1 > o.spec.dnBoxT0)) continue;
        const auto key = o.spec.roomKey();
        if (boxes->count (key)) continue;
        SpectralDenoiseSettings s; s.params = o.spec.dn;
        for (auto& sp : o.spec.roomSpans()) s.sel.push_back (denoise::SelRect { sp.first, sp.second, 0.0, 1.0e9, true });      // (3.29.0: every stretch of the selection)
        std::vector<std::vector<denoise::Profile>> out;
        juce::StringArray left;                                                   // (4.2.24: tracks with no audio under the box - left as they are, and named)
        const auto err = learnFileProfiles (tp, s, rate, out, j, &left);
        if (err.isNotEmpty()) return err;
        if (! left.isEmpty())
        {
            juce::Logger::writeToLog ("Denoise: the room-tone box reaches no audio of " + left.joinIntoString (", ") + " - left as " + (left.size() == 1 ? "it is" : "they are"));
            if (leftOut != nullptr) for (auto& n : left) leftOut->addIfNotAlreadyThere (n);
        }
        for (auto& t : out) for (auto& pr : t) pr.weight.clear();                 // (the whole spectrum: the box being denoised sets the range)
        (*boxes)[key] = std::move (out);
    }
    bool usesProject = false; for (auto& o : ops) usesProject = usesProject || (o.spec.kind == FixSpec::Kind::Denoise && ! (o.spec.dnBoxT1 > o.spec.dnBoxT0));
    auto ids = std::make_shared<std::vector<juce::Uuid>> (tp.ids);
    for (auto& rj : jobs)
    {
        const EditRegion* r = nullptr; for (auto& x : regions) if (x.id == rj.regionId) r = &x;
        if (r == nullptr) continue;
        auto trackOfFile = std::make_shared<std::vector<juce::Uuid>>();
        for (auto fi : rj.idx) trackOfFile->push_back (fi < r->files.size() ? r->files[fi].trackId : juce::Uuid::null());
        if (usesProject)                                                          // the project's room tone must have every track of the piece, at this rate (a track
            for (auto fi : rj.idx)                                                // without one used to be left as it was, though the denoise said it was done)
            {
                if (fi >= r->files.size()) continue;
                const auto& f = r->files[fi];
                const auto* t = projectRT != nullptr ? projectRT->forTrack (f.trackId) : nullptr;
                if (t == nullptr || t->perChannel.empty() || ! t->perChannel.front().valid())
                    return "The project's room tone has nothing for " + f.trackName + ". Learn it again with the edit window's Room tone button, "
                           "or draw a box over room only and press L (or leave that track out with Ctrl + Alt + drag).";
                if (std::abs (t->perChannel.front().sampleRate - rate) > 0.5)
                    return "The project's room tone for " + f.trackName + " was learned at " + juce::String (t->perChannel.front().sampleRate / 1000.0, 1) + " kHz, but this audio is at "
                           + juce::String (rate / 1000.0, 1) + " kHz. Learn it again with the edit window's Room tone button, or draw a box over room only and press L.";
            }
        rj.profilesFor = [boxes, ids, trackOfFile, projectRT] (size_t k, const FixSpec& spec) -> std::shared_ptr<const std::vector<denoise::Profile>>
        {
            if (k >= trackOfFile->size()) return nullptr;
            const auto tid = (*trackOfFile)[k];
            if (spec.dnBoxT1 > spec.dnBoxT0)
            {
                auto it = boxes->find (spec.roomKey());
                if (it == boxes->end()) return nullptr;
                for (size_t i = 0; i < ids->size() && i < it->second.size(); ++i) if ((*ids)[i] == tid && ! it->second[i].empty()) return std::make_shared<const std::vector<denoise::Profile>> (it->second[i]);
                return nullptr;
            }
            if (projectRT == nullptr) return nullptr;
            if (auto* t = projectRT->forTrack (tid)) if (! t->perChannel.empty()) return std::make_shared<const std::vector<denoise::Profile>> (t->perChannel);
            return nullptr;
        };
    }
    return {};
}
/** One repair / de-click / gain job per piece of 'regions' between 'from' and 'to': the changes that fall inside each piece, in its own samples (as the
    repair window's prepare, without the OUT / IN streams), the files made (job thread). */
inline juce::String runRepairJobs (std::vector<RegionJob>& jobs, AudioJob& j)
{
    // (3.30.0: each piece's files run side by side inside runRegionJob; the pieces themselves one after another, so the progress reads in order)
    for (size_t i = 0; i < jobs.size(); ++i)
    {
        const auto err = runRegionJob (jobs[i], j, (float) i / (float) jobs.size(), (float) (i + 1) / (float) jobs.size());
        if (err.isNotEmpty()) { for (auto& rj : jobs) for (auto& r : rj.results) r.file.deleteFile(); jobs.clear(); return err; }
    }
    return {};
}
/** Job thread: the lost samples of every change that looks for them (De-click, or a box round a click), found on all the tracks of its piece together - they are
    one event, at the same sample on every track, and the finder wants a jump seen on a fifth of the tracks before it takes it for one (on its own, each file took
    any odd sample of its own for one, and the tracks were then mended differently: their timing no longer agreed where the time squeeze put samples back).
    Read five seconds at a time, every track, so a De-click over a whole edit does not need it all in memory. */
inline juce::String findLostTogether (std::vector<RegionJob>& jobs, double rate, AudioJob& j)
{
    const auto pad = (juce::int64) (0.25 * rate), chunk = (juce::int64) (5.0 * rate);
    juce::int64 total = 0, done = 0;                                          // (for the progress bar)
    for (auto& rj : jobs) for (auto& op : rj.ops) if (! op.spec.lostKnown && audioops::findsLost (op.spec, rate, op.s0, op.s1)) total += op.s1 - op.s0;
    for (auto& rj : jobs)
        for (auto& op : rj.ops)
        {
            if (op.spec.lostKnown || ! audioops::findsLost (op.spec, rate, op.s0, op.s1)) continue;
            std::vector<std::unique_ptr<juce::AudioFormatReader>> readers;
            for (auto& f : rj.src) readers.push_back (audioops::openReader (formats(), f));
            std::vector<FixSpec::Lost> lost;
            for (juce::int64 w0 = op.s0; w0 < op.s1; w0 += chunk)
            {
                if (j.cancelled()) return "Cancelled.";
                if (total > 0) j.setProgress ((float) ((double) done / (double) total));
                done += juce::jmin (chunk, op.s1 - w0);
                const auto w1 = juce::jmin (op.s1, w0 + chunk), c0 = w0 - pad, c1 = w1 + pad;            // (take samples: the stretch searched, and what is read round it)
                std::vector<std::vector<float>> all;
                for (size_t k = 0; k < readers.size(); ++k)
                {
                    if (readers[k] == nullptr) continue;
                    std::vector<std::vector<float>> ch;
                    if (! audioops::readRange (*readers[k], c0 - rj.fileStart[k], c1 - c0, ch)) return "Could not read " + rj.src[k].getFileName();
                    for (auto& c : ch) all.push_back (std::move (c));
                }
                if (all.empty()) continue;
                for (auto l : audioops::findLost (all, rate, (long) (w0 - c0), (long) (w1 - c0), op.spec.sensitivity)) { l.at += w0 - op.s0; lost.push_back (l); }
            }
            op.spec.lost = std::move (lost); op.spec.lostKnown = true;
        }
    // 3.30.1: two changes of one piece over the very same stretch (rectangles stacked in pitch) found the same lost samples twice, and the piece then had
    // them put back twice (a double time squeeze): the second and later ones get nothing to put back
    for (auto& rj : jobs)
        for (size_t a = 0; a < rj.ops.size(); ++a)
            for (size_t b = a + 1; b < rj.ops.size(); ++b)
                if (! rj.ops[a].spec.lost.empty() && rj.ops[b].s0 == rj.ops[a].s0 && rj.ops[b].s1 == rj.ops[a].s1) { rj.ops[b].spec.lost.clear(); rj.ops[b].spec.lostKnown = true; }
    return {};
}

/** Noise mode's fixes: one job per piece of 'regions' between 'from' and 'to' that a change reaches. The piece put into the edit is the span of the changes in
    that region with a quarter of a second more each side (within the region): the joins - 30 ms cross-fades with the take as it was - then lie on sound the fix
    did not change. (The piece used to be just the box: a box shorter than 60 ms, about the size of a click, was left out of the edit altogether although the fix
    said it was done, and the outer 15 ms of a longer box kept some of the old sound in the cross-fades.) The time squeeze that puts lost samples back stays 35 ms
    clear of the piece's ends, so the joins cross-fade sound with the same timing. */
inline juce::String prepareRepairJobs (const juce::File& fixFolder, const std::vector<EditRegion>& regions, juce::int64 from, juce::int64 to, double rate, const std::vector<RepairOp>& ops,
                                       const std::vector<juce::Uuid>& only, std::vector<RegionJob>& jobs, AudioJob& j, bool makeFiles = true)
{
    if (ops.empty()) return "Nothing to do.";
    const auto h = (juce::int64) (1.0 * rate), shortest = (juce::int64) (0.03 * rate);
    const auto margin = (juce::int64) (0.25 * rate), xf = (juce::int64) (0.035 * rate);
    for (auto& r : regions)
    {
        if (r.endSample() <= from || r.startSample >= to) continue;
        const auto r0 = juce::jmax (from, r.startSample), r1 = juce::jmin (to, r.endSample());
        if (r1 - r0 < 2) continue;
        std::vector<audioops::FixOp> mine;
        juce::int64 lo = r1, hi = r0;                                           // the span of the changes inside this region
        for (auto& o : ops)
        {
            const auto i0 = juce::jmax (r0, from + o.t0), i1 = juce::jmin (r1, from + o.t1);
            if (i1 - i0 < 2) continue;
            if (o.spec.kind == FixSpec::Kind::Paste)                            // 3.36.0 (Noise mode's Consonants): a pasted consonant keeps its own start, even where it reaches
            {                                                                   // across this piece's start - each piece adds its own part of it, in the right place
                mine.push_back (audioops::FixOp { o.spec, r.srcIn + (from + o.t0 - r.startSample), r.srcIn + (from + o.t1 - r.startSample) });
                lo = juce::jmin (lo, i0); hi = juce::jmax (hi, i1);
                continue;
            }
            if (o.t1 - o.t0 > shortest && i1 - i0 <= shortest) continue;
            mine.push_back (audioops::FixOp { o.spec, r.srcIn + (i0 - r.startSample), r.srcIn + (i1 - r.startSample) });
            if (mine.back().spec.mask != nullptr) mine.back().spec.maskLead += i0 - (from + o.t0);      // 3.33.0: cut at the piece's start - begun part of the way into its soft mask
            lo = juce::jmin (lo, i0); hi = juce::jmax (hi, i1);
        }
        if (mine.empty() || hi <= lo) continue;
        lo = juce::jmax (r0, lo - margin); hi = juce::jmin (r1, hi + margin);  // the piece that is made again and put in
        const auto pa = r.srcIn + (lo - r.startSample), pb = r.srcIn + (hi - r.startSample);
        for (auto& op : mine)
            if (audioops::findsLost (op.spec, rate, op.s0, op.s1)) { op.spec.lostLo = (pa + xf) - op.s0; op.spec.lostHi = (pb - xf) - op.s0; }
        RegionJob rj;
        fixFolder.createDirectory();
        prepRegionJob (fixFolder, r, rj, pa, pb, pa - h, pb + h, pa, pb, ops.back().spec, only);
        rj.ops = mine;
        jobs.push_back (std::move (rj));
    }
    if (jobs.empty()) return "Nothing to do in this area.";
    if (! makeFiles) return {};
    if (const auto err = findLostTogether (jobs, rate, j); err.isNotEmpty()) { jobs.clear(); return err; }
    return runRepairJobs (jobs, j);
}

/** The ReTouch window's consonant list (3.6.0): the project's kept consonants, keeping one (its files in the project's Consonants folder, then the list),
    renaming, deleting (its files too) and reading one back. Message thread. */
inline void wireConsonants (RepairContext& c, AppContext& app)
{
    c.consonantList = [&app] { return app.project.consonants; };
    c.keepConsonant = [&app] (const ConsonantAudio& a, const juce::String& name, const juce::String& from, juce::Uuid& id) -> juce::String
    {
        ConsonantDef d; d.id = juce::Uuid(); d.name = name; d.from = from; d.made = juce::Time::getCurrentTime();
        const auto err = consonants::save (a, d, app.project.consonantsFolder());
        if (err.isNotEmpty()) return err;
        app.project.consonants.push_back (d);
        id = d.id;
        app.project.changed();
        juce::Logger::writeToLog ("Consonant kept: \"" + name + "\" from " + from + ", " + juce::String ((int) d.tracks.size()) + " tracks, "
                                  + juce::String (juce::roundToInt (1000.0 * (double) d.length / d.sampleRate)) + " ms, in " + app.project.consonantsFolder().getFullPathName());
        return {};
    };
    c.renameConsonant = [&app] (const juce::Uuid& id, const juce::String& name)
    {
        for (auto& d : app.project.consonants) if (d.id == id) d.name = name;
        app.project.changed();
    };
    c.forgetConsonant = [&app] (const juce::Uuid& id)
    {
        auto& v = app.project.consonants;
        for (auto it = v.begin(); it != v.end(); ++it)
            if (it->id == id) { for (auto& t : it->tracks) t.file.deleteFile(); v.erase (it); break; }
        app.project.changed();
    };
    c.loadConsonant = [&app] (const juce::Uuid& id, juce::String& err) -> std::shared_ptr<const ConsonantAudio>
    {
        const auto* d = app.project.findConsonant (id);
        if (d == nullptr) { err = "That consonant is no longer kept in this project."; return nullptr; }
        return consonants::load (*d, formats(), err);
    };
}


// ---- small look-ups used on both sides (take window, edit window) ----
inline TakeWindowDef* takeWin (AppContext& app, const juce::Uuid& wid) { return app.project.findTakeWindow (wid); }

/** The take and the marked part (seconds in the take) from the take window's marks 1 / 2 marks; null + message if none. */
inline TakeGroup* markedTake (TakeWindowDef& w, double& in, double& out, const juce::String& title)
{
    auto* g = w.findGroup (w.editTake);
    if (g == nullptr || w.editIn < 0.0 || w.editOut <= w.editIn)
    {
        say (title, "First mark the part with mark 1 and mark 2 (in one take). To be safe, mark a little more than you need.");
        return nullptr;
    }
    in = w.editIn; out = juce::jmin (w.editOut, g->lengthSeconds());
    return g;
}

inline EditDef* editOf (AppContext& app, const juce::Uuid& id) { return app.project.findEdit (id); }
}} // namespace td::fixtools
