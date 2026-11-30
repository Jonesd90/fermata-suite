#pragma once
#include "AppContext.h"
#include "Uikit.h"
#include "TakeListImport.h"

namespace td
{
/** fermata 3.85.0: "Import a take list" - the window that shows what a take list (TakeListImport.h) would do before anything is done.

    Each part of the list (a run of takes that counts up from a low number: a piece, or one sitting of one) has a box that says which take
    window it belongs to - set by the names where they are alike, set by the person where they are not - and under it a row for every take:
    what the list says, the bars the take has now, the bars it would get, and the list's note. Two tick boxes: whether bars that are already
    entered are replaced (the list is the truth: on) and whether the list's notes go into the takes' notes. Import does it all as one step
    of undo; Cancel does nothing. */
class TakeListComponent : public juce::Component
{
public:
    static constexpr int kRowH = 19, kPartH = 34;

    TakeListComponent (AppContext& a, const juce::File& f, takelist::List l) : app (a), file (f), list (std::move (l)), rows (*this)
    {
        intro.setColour (juce::Label::textColourId, theme::text); intro.setFont (juce::FontOptions (13.0f));
        intro.setJustificationType (juce::Justification::topLeft);
        intro.setText (file.getFileName() + ": " + juce::String (list.takes()) + (list.takes() == 1 ? " take in " : " takes in ") + juce::String ((int) list.parts.size())
                           + (list.parts.size() == 1 ? " part" : " parts") + " (a part is a run of takes that counts up; the name beside its first take is the piece's).\n"
                           "Check that each part goes to the right take window. The list's take 7 is that window's take 7. Nothing changes until you press Import.",
                       juce::dontSendNotification);
        addAndMakeVisible (intro);
        for (auto& w : app.project.takeWindows) { windowIds.push_back (w->id); windowNames.add (w->name); }
        const auto guess = takelist::guessWindows (list, windowNames);
        for (size_t p = 0; p < list.parts.size(); ++p)
        {
            auto box = std::make_unique<juce::ComboBox>();
            box->addItem ("(not imported)", 1);
            for (int i = 0; i < windowNames.size(); ++i) box->addItem (windowNames[i], i + 2);
            // one part and one take window: there is nothing to choose
            const int g = guess[p] >= 0 ? guess[p] : (list.parts.size() == 1 && windowNames.size() == 1 ? 0 : -1);
            box->setSelectedId (g + 2, juce::dontSendNotification);
            box->setTooltip ("The take window whose takes this part of the list is about. (not imported): leave this part out.");
            box->onChange = [this] { rebuild(); };
            rows.addAndMakeVisible (*box);
            boxes.push_back (std::move (box));
        }
        replaceBox.setButtonText ("Replace bars that are already entered"); replaceBox.setToggleState (true, juce::dontSendNotification);
        replaceBox.setTooltip ("Ticked: the list is the truth - a take that already has bars gets the list's. Not ticked: only takes with no bars get them; the others are kept as they are.");
        notesBox.setButtonText ("Add the list's notes to the takes' notes"); notesBox.setToggleState (true, juce::dontSendNotification);
        notesBox.setTooltip ("What the list says beside a take (a false start, which bars are good, the pass) is added to that take's notes. Notes already there are kept; nothing is added twice.");
        for (auto* b : { &replaceBox, &notesBox }) { b->onClick = [this] { rebuild(); }; addAndMakeVisible (*b); }
        summary.setColour (juce::Label::textColourId, theme::text); summary.setFont (juce::FontOptions (12.5f));
        summary.setJustificationType (juce::Justification::centredLeft); summary.setMinimumHorizontalScale (1.0f);
        addAndMakeVisible (summary);
        importButton.setButtonText ("Import"); importButton.setColour (juce::TextButton::buttonColourId, theme::accent);
        importButton.onClick = [this] { doImport(); };
        cancelButton.setButtonText ("Cancel"); cancelButton.onClick = [this] { close(); };
        addAndMakeVisible (importButton); addAndMakeVisible (cancelButton);
        viewport.setViewedComponent (&rows, false); viewport.setScrollBarsShown (true, false);
        addAndMakeVisible (viewport);
        rebuild();
        setSize (980, 640);
    }

    void paint (juce::Graphics& g) override { g.fillAll (theme::window); }
    void resized() override
    {
        auto r = getLocalBounds().reduced (10);
        intro.setBounds (r.removeFromTop (38));
        r.removeFromTop (4);
        auto bottom = r.removeFromBottom (grid::btnH + 4);
        // (the key that does it on the left, Cancel on the right)
        cancelButton.setBounds (bottom.removeFromRight (96).withSizeKeepingCentre (96, grid::btnH)); bottom.removeFromRight (6);
        importButton.setBounds (bottom.removeFromRight (120).withSizeKeepingCentre (120, grid::btnH)); bottom.removeFromRight (12);
        summary.setBounds (bottom);
        r.removeFromBottom (4);
        auto ticks = r.removeFromBottom (grid::btnH);
        replaceBox.setBounds (ticks.removeFromLeft (290)); ticks.removeFromLeft (10);
        notesBox.setBounds (ticks.removeFromLeft (300));
        r.removeFromBottom (6);
        viewport.setBounds (r);
        layoutRows();
    }

private:
    struct Rows : public juce::Component
    {
        TakeListComponent& o;
        explicit Rows (TakeListComponent& owner) : o (owner) {}
        void paint (juce::Graphics& g) override { o.paintRows (g); }
    };

    // the columns of a take's row: where each starts (the last one takes the rest)
    struct Cols { int take = 10, listed = 70, now = 230, after = 400, note = 600; };
    Cols cols() const
    {
        Cols c;
        const int w = juce::jmax (700, rows.getWidth());
        c.listed = 70; c.now = 70 + (w - 80) * 17 / 100; c.after = c.now + (w - 80) * 17 / 100; c.note = c.after + (w - 80) * 24 / 100;
        return c;
    }
    int partTop (size_t p) const { int y = kRowH + 4; for (size_t i = 0; i < p; ++i) y += kPartH + (int) list.parts[i].rows.size() * kRowH + 10; return y; }

    void layoutRows()
    {
        const int w = juce::jmax (700, viewport.getMaximumVisibleWidth());
        rows.setSize (w, partTop (list.parts.size()) + 6);
        for (size_t p = 0; p < boxes.size(); ++p) boxes[p]->setBounds (w - 300, partTop (p) + (kPartH - grid::btnH) / 2, 290, grid::btnH);
    }

    static juce::String bars (int in, int out) { return in <= 0 ? juce::String ("-") : out > in ? juce::String (in) + " - " + juce::String (out) : juce::String (in); }

    void paintRows (juce::Graphics& g)
    {
        const auto c = cols();
        const int w = rows.getWidth();
        const auto clip = g.getClipBounds();
        g.fillAll (theme::row);
        g.setColour (theme::dimText); g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        g.drawText ("Take", c.take, 2, c.listed - c.take, kRowH, juce::Justification::centredLeft);
        g.drawText ("In the list", c.listed, 2, c.now - c.listed, kRowH, juce::Justification::centredLeft);
        g.drawText ("Bars in fermata now", c.now, 2, c.after - c.now, kRowH, juce::Justification::centredLeft);
        g.drawText ("After the import", c.after, 2, c.note - c.after, kRowH, juce::Justification::centredLeft);
        g.drawText ("The list's note", c.note, 2, w - c.note - 6, kRowH, juce::Justification::centredLeft);
        for (size_t p = 0; p < list.parts.size(); ++p)
        {
            const auto& part = list.parts[p];
            int y = partTop (p);
            if (y > clip.getBottom()) break;
            const int partBottom = y + kPartH + (int) part.rows.size() * kRowH;
            if (partBottom < clip.getY()) continue;
            g.setColour (theme::panel); g.fillRect (0, y, w, kPartH);
            g.setColour (theme::text); g.setFont (juce::FontOptions (13.5f, juce::Font::bold));
            const int first = part.rows.empty() ? 0 : part.rows.front().take, last = part.rows.empty() ? 0 : part.rows.back().take;
            g.drawText ((part.name.isEmpty() ? juce::String ("(no name in the list)") : part.name) + "   -   takes " + juce::String (first) + " to " + juce::String (last),
                        10, y, w - 300 - 160, kPartH, juce::Justification::centredLeft, true);
            const bool chosen = windowOf (p) >= 0;
            g.setColour (chosen ? theme::text : theme::warn); g.setFont (juce::FontOptions (12.5f));
            g.drawText (chosen ? "goes to" : "which take window?", w - 300 - 150, y, 142, kPartH, juce::Justification::centredRight);
            y += kPartH;
            g.setFont (juce::FontOptions (12.5f));
            for (size_t i = 0; i < part.rows.size(); ++i, y += kRowH)
            {
                if (y + kRowH < clip.getY() || y > clip.getBottom()) continue;
                const auto& r = part.rows[i];
                if (i % 2 == 1) { g.setColour (theme::rowAlt); g.fillRect (0, y, w, kRowH); }
                const bool mapped = i < plans[p].size();
                g.setColour (mapped ? theme::text : theme::dimText.withAlpha (0.7f));
                g.drawText (juce::String (r.take).paddedLeft ('0', 2), c.take, y, c.listed - c.take, kRowH, juce::Justification::centredLeft);
                g.drawText ((r.from.isEmpty() ? juce::String ("-") : r.from) + (r.to.isNotEmpty() ? " - " + r.to : juce::String()), c.listed, y, c.now - c.listed - 6, kRowH, juce::Justification::centredLeft, true);
                juce::String note = takelist::noteOf (r);
                if (mapped)
                {
                    const auto& ch = plans[p][i];
                    using W = takelist::Change;
                    if (ch.what == W::NoTake)
                    {
                        g.setColour (theme::warn);
                        g.drawText ("this take window has no take " + juce::String (r.take), c.now, y, c.note - c.now - 6, kRowH, juce::Justification::centredLeft, true);
                    }
                    else
                    {
                        g.setColour (theme::dimText);
                        g.drawText (bars (ch.oldIn, ch.oldOut), c.now, y, c.after - c.now - 6, kRowH, juce::Justification::centredLeft, true);
                        juce::String t; juce::Colour col = theme::dimText;
                        switch (ch.what)
                        {
                            case W::Set:      t = bars (ch.newIn, ch.newOut); col = theme::text; break;
                            case W::Replaces: t = bars (ch.newIn, ch.newOut) + "   (replaces " + bars (ch.oldIn, ch.oldOut) + ")"; col = theme::warn; break;
                            case W::Same:     t = "the same"; break;
                            case W::Kept:     t = "kept: " + bars (ch.oldIn, ch.oldOut); break;
                            case W::NoBars:   t = "no bar in the list"; break;
                            case W::NoTake:   break;
                        }
                        g.setColour (col);
                        g.drawText (t, c.after, y, c.note - c.after - 6, kRowH, juce::Justification::centredLeft, true);
                    }
                    g.setColour (ch.notesChange ? theme::text : theme::dimText.withAlpha (0.7f));
                    if (ch.notesChange) note = "+ " + note;
                }
                g.drawText (note, c.note, y, w - c.note - 6, kRowH, juce::Justification::centredLeft, true);
            }
        }
    }

    int windowOf (size_t p) const { const int id = boxes[p]->getSelectedId(); return id >= 2 && id - 2 < (int) windowIds.size() ? id - 2 : -1; }
    takelist::Options options() const { takelist::Options o; o.replace = replaceBox.getToggleState(); o.notes = notesBox.getToggleState(); return o; }

    /** The plans again (a box or a tick changed), and what they add up to. A later part's plan is made against the window as the earlier
        parts will have left it only where two parts share a window - told apart below, in words. */
    void rebuild()
    {
        plans.assign (list.parts.size(), {});
        int set = 0, replaced = 0, kept = 0, same = 0, noTake = 0, notes = 0, left = 0;
        juce::StringArray twice;
        std::vector<int> used;
        for (size_t p = 0; p < list.parts.size(); ++p)
        {
            const int wi = windowOf (p);
            if (wi < 0) { ++left; continue; }
            auto* w = app.project.findTakeWindow (windowIds[(size_t) wi]);
            if (w == nullptr) { ++left; continue; }
            if (std::find (used.begin(), used.end(), wi) != used.end()) twice.addIfNotAlreadyThere (w->name);
            used.push_back (wi);
            plans[p] = takelist::plan (list.parts[p], *w, options());
            for (auto& c : plans[p])
            {
                using W = takelist::Change;
                set += c.what == W::Set; replaced += c.what == W::Replaces; kept += c.what == W::Kept; same += c.what == W::Same; noTake += c.what == W::NoTake;
                notes += c.notesChange;
            }
        }
        juce::StringArray s;
        s.add (juce::String (set + replaced) + (set + replaced == 1 ? " take gets bars" : " takes get bars") + (replaced > 0 ? " (" + juce::String (replaced) + " replace bars already entered)" : juce::String()));
        if (same > 0) s.add (juce::String (same) + " already right");
        if (kept > 0) s.add (juce::String (kept) + " kept as they are");
        if (notes > 0) s.add (juce::String (notes) + (notes == 1 ? " note added" : " notes added"));
        if (noTake > 0) s.add (juce::String (noTake) + " of the list not in their take window");
        if (left > 0) s.add (juce::String (left) + (left == 1 ? " part not imported" : " parts not imported"));
        if (! twice.isEmpty()) s.add ("two parts go to " + twice.joinIntoString (", ") + ": for a take number in both, the later part is the one that counts");
        summary.setText (s.joinIntoString ("  -  "), juce::dontSendNotification);
        summary.setTooltip (summary.getText());
        importButton.setEnabled (set + replaced + notes > 0);
        rows.repaint();
    }

    void doImport()
    {
        auto& P = app.project;
        int takes = 0, windows = 0;
        for (size_t p = 0; p < list.parts.size(); ++p)
        {
            const int wi = windowOf (p);
            auto* w = wi >= 0 ? P.findTakeWindow (windowIds[(size_t) wi]) : nullptr;
            if (w == nullptr) continue;
            // planned again here, against the window as it is now: an earlier part may have gone into the same window a moment ago
            const auto plan = takelist::plan (list.parts[p], *w, options());
            const int n = takelist::apply (plan, *w);
            if (n == 0) continue;
            takes += n; ++windows;
            // the pieces of the edits carry their take's bars (the score's marks and the take chart read them there): as the take window sets them
            for (auto& c : plan)
                if (c.what == takelist::Change::Set || c.what == takelist::Change::Replaces)
                    for (auto& e : P.edits)
                    {
                        for (auto& reg : e->regions)  if (reg.takeId == c.id) { reg.barIn = c.newIn; reg.barOut = c.newOut; }
                        for (auto& reg : e->overdubs) if (reg.takeId == c.id) { reg.barIn = c.newIn; reg.barOut = c.newOut; }
                    }
        }
        if (takes > 0)
        {
            P.changed();                                                         // (one change: one step of undo)
            juce::Logger::writeToLog ("Take list: " + file.getFileName() + " - " + juce::String (takes) + " takes of " + juce::String (windows) + " take windows set from it");
            auto& desk = juce::Desktop::getInstance();
            for (int i = 0; i < desk.getNumComponents(); ++i) if (auto* c = desk.getComponent (i)) c->repaint();       // the take windows and charts that are open
        }
        const auto done = juce::String (takes) + (takes == 1 ? " take was" : " takes were") + " set from the list. Undo (Ctrl+Z) takes the whole import back.";
        close();
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "Take list imported", done);
    }
    void close() { if (app.closeWindowByKey) app.closeWindowByKey ("takelist"); }

    AppContext& app;
    juce::File file;
    takelist::List list;
    std::vector<juce::Uuid> windowIds; juce::StringArray windowNames;
    std::vector<std::vector<takelist::Change>> plans;         // per part; empty: the part has no take window
    juce::Label intro, summary;
    juce::Viewport viewport;
    Rows rows;
    std::vector<std::unique_ptr<juce::ComboBox>> boxes;
    juce::ToggleButton replaceBox, notesBox;
    juce::TextButton importButton, cancelButton;
};

/** The menu's "Import a take list": asks for the PDF, reads it, and opens the window - or says why it could not be read. */
inline void importTakeListDialog (AppContext& app)
{
    if (app.project.takeWindows.empty()) { showError ("Import a take list", "This project has no take windows yet: a take list sets the bars of takes that are already here."); return; }
    auto chooser = std::make_shared<juce::FileChooser> ("Import a take list (a PDF saved from a spreadsheet)",
                                                        app.project.projectFolder() != juce::File() ? app.project.projectFolder() : juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.pdf");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [&app, chooser] (const juce::FileChooser& fc)
    {
        const auto f = fc.getResult();
        if (f == juce::File()) return;
        const auto doc = pdftext::read (f);
        const auto list = takelist::parse (doc);                          // (read here for what it has to say; the window reads it again for itself)
        if (list.error.isNotEmpty()) { showError ("Import a take list", list.error); return; }
            if (app.showTakeList) app.showTakeList (f);
    });
}
} // namespace td
