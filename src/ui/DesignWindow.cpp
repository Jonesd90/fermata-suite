#include "DesignWindow.h"

namespace td
{
juce::TextButton* DesignComponent::Page::addButton (const juce::String& text, std::function<void()> fn)
{
    auto* b = buttons.add (new juce::TextButton (text));
    b->onClick = std::move (fn);
    addAndMakeVisible (b);
    return b;
}

void DesignComponent::Page::resized()
{
    auto r = getLocalBounds().reduced (6);
    auto bottom = r.removeFromBottom (34);
    note.placeRightOf (bottom);
    grid.setBounds (r);
    int x = bottom.getX();
    for (auto* b : buttons)
    {
        const int w = juce::jmax (90, b->getBestWidthForHeight (28) + 10);
        b->setBounds (x, bottom.getY() + 4, w, 28);
        x += w + 6;
    }
}

void DesignComponent::IoPage::resized()
{
    auto r = getLocalBounds().reduced (6);
    { auto nb = r.removeFromBottom (24); note.placeRightOf (nb); }
    auto left = r.removeFromLeft (r.getWidth() / 2 - 3);
    r.removeFromLeft (6);
    inCaption.setBounds (left.removeFromTop (22));  ins.setBounds (left);
    outCaption.setBounds (r.removeFromTop (22));    outs.setBounds (r);
}

DesignComponent::DesignComponent (AppContext& a) : app (a)
{
    buildIoPage(); buildTracksPage(); buildBusPage (intPage, false); buildBusPage (extPage, true); buildVcaPage(); buildMixersPage();
    const auto bg = theme::panel;
    tabs.addTab ("1. I/O", bg, &ioPage, false);
    tabs.addTab ("2. Audio tracks", bg, &tracksPage, false);
    tabs.addTab ("3. Int buses", bg, &intPage, false);
    tabs.addTab ("4. Ext buses", bg, &extPage, false);
    tabs.addTab ("5. VCAs", bg, &vcaPage, false);
    tabs.addTab ("6. Mixers", bg, &mixersPage, false);
    addAndMakeVisible (tabs);
    lockNote.setColour (juce::Label::textColourId, theme::warn);
    addAndMakeVisible (lockNote);
    app.project.structure.addChangeListener (this);
    startTimerHz (4);
    setSize (940, 560);
}

DesignComponent::~DesignComponent() { app.project.structure.removeChangeListener (this); }

void DesignComponent::resized()
{
    auto r = getLocalBounds();
    lockNote.setBounds (r.removeFromBottom (22).reduced (8, 0));
    tabs.setBounds (r);
}

bool DesignComponent::locked() const { return app.engine.isRecording(); }

void DesignComponent::timerCallback()
{
    lockNote.setText (locked() ? "Recording - the project design is locked until you stop." : "", juce::dontSendNotification);
}

void DesignComponent::changeListenerCallback (juce::ChangeBroadcaster*) { refreshAll(); }

void DesignComponent::refreshAll()
{
    ioPage.ins.refresh(); ioPage.outs.refresh(); tracksPage.grid.refresh(); intPage.grid.refresh(); extPage.grid.refresh(); vcaPage.grid.refresh(); mixersPage.grid.refresh();
}

int DesignComponent::nextFreeInput() const
{
    int next = 0;
    for (auto& t : app.project.tracks)
        for (int c = 0; c < t.channelCount(); ++c) next = juce::jmax (next, t.inputOf (c) + 1);
    return juce::jmin (next, juce::jmax (0, (int) app.project.inputs.size() - 1));
}

juce::StringArray DesignComponent::inputItems (bool withNone) const
{
    juce::StringArray items;
    if (withNone) items.add ("(none)");
    for (int i = 0; i < (int) app.project.inputs.size(); ++i) items.add (app.project.inputLabel (i));
    return items;
}

int DesignComponent::parseInputItem (const juce::String& s)
{
    if (s.isEmpty() || s.startsWith ("(")) return -1;
    return s.upToFirstOccurrenceOf (" - ", false, false).getIntValue() - 1;
}

// -------------------------------------------------------------------- I/O
void DesignComponent::buildIoPage()
{
    auto& p = app.project;
    ioPage.inCaption.setText ("Inputs (from the audio driver)", juce::dontSendNotification);
    ioPage.outCaption.setText ("Outputs (from the audio driver)", juce::dontSendNotification);
    for (auto* l : { &ioPage.inCaption, &ioPage.outCaption }) { l->setFont (juce::FontOptions (15.0f, juce::Font::bold)); ioPage.addAndMakeVisible (l); }

    auto& gi = ioPage.ins;
    gi.setRowCountProvider ([&p] { return (int) p.inputs.size(); });
    gi.addColumn ({ "#", 38, GridEditor::Type::ReadOnly, [] (int r) { return juce::String (r + 1); }, {}, {}, {} });
    gi.addColumn ({ "Driver channel", 150, GridEditor::Type::ReadOnly, [&p] (int r) { return p.inputs[(size_t) r].driverName; }, {}, {}, {} });
    gi.addColumn ({ "Name", 170, GridEditor::Type::Text,
                    [&p] (int r) { return p.inputs[(size_t) r].name; },
                    [this, &p] (int r, const juce::String& v) { if (! locked()) p.setInputName (r, v); else refreshAll(); }, {}, {} });
    gi.addColumn ({ "Used by track", 130, GridEditor::Type::ReadOnly,
                    [&p] (int r)
                    {
                        juce::StringArray names;
                        for (auto& t : p.tracks) for (int c = 0; c < t.channelCount(); ++c) if (t.inputOf (c) == r) { names.addIfNotAlreadyThere (t.name); break; }
                        return names.joinIntoString (", ");
                    }, {}, {}, {} });

    auto& go = ioPage.outs;
    go.setRowCountProvider ([&p] { return (int) p.outputs.size(); });
    go.addColumn ({ "#", 38, GridEditor::Type::ReadOnly, [] (int r) { return juce::String (r + 1); }, {}, {}, {} });
    go.addColumn ({ "Driver channel", 150, GridEditor::Type::ReadOnly, [&p] (int r) { return p.outputs[(size_t) r].driverName; }, {}, {}, {} });
    go.addColumn ({ "Name", 170, GridEditor::Type::Text,
                    [&p] (int r) { return p.outputs[(size_t) r].name; },
                    [this, &p] (int r, const juce::String& v) { if (! locked()) { p.outputs[(size_t) r].name = v; p.structureChanged(); } }, {}, {} });
    go.addColumn ({ "Fed by Ext bus", 200, GridEditor::Type::ReadOnly,
                    [&p] (int r)
                    {
                        return p.outputFedBy (r);
                    }, {}, {}, {} });

    ioPage.addAndMakeVisible (ioPage.ins); ioPage.addAndMakeVisible (ioPage.outs);
    ioPage.note.setText ("These lists always match the audio driver chosen in Project > Audio settings (every channel the driver offers is opened). "
                         "Give the channels names here (a mono track on an input takes its name, and that name is shown at the top of its mixer strip); tracks pick their inputs on the Tracks tab, in the main window or at the top of each mixer strip.", juce::dontSendNotification);
    ioPage.note.setJustificationType (juce::Justification::topLeft);
    ioPage.addAndMakeVisible (ioPage.note);
}

// -------------------------------------------------------------------- audio tracks
void DesignComponent::buildTracksPage()
{
    auto& p = app.project;
    auto& g = tracksPage.grid;
    g.setRowCountProvider ([&p] { return (int) p.tracks.size(); });
    g.addColumn ({ "#", 34, GridEditor::Type::ReadOnly, [] (int r) { return juce::String (r + 1); }, {}, {}, {} });
    g.addColumn ({ "Name", 200, GridEditor::Type::Text,
                   [&p] (int r) { return p.tracks[(size_t) r].name; },
                   [this, &p] (int r, const juce::String& v) { if (! locked()) { p.tracks[(size_t) r].name = v; p.structureChanged(); } }, {}, {} });
    g.addColumn ({ "Type", 90, GridEditor::Type::Combo,
                   [&p] (int r) { auto f = p.tracks[(size_t) r].format; return f == TrackFormat::Mono ? "Mono" : f == TrackFormat::Stereo ? "Stereo" : "Surround"; },
                   [this, &p] (int r, const juce::String& v)
                   {
                       if (locked()) { refreshAll(); return; }
                       auto& t = p.tracks[(size_t) r];
                       const int first = juce::jmax (0, t.inputOf (0));
                       t.format = v == "Mono" ? TrackFormat::Mono : v == "Stereo" ? TrackFormat::Stereo : TrackFormat::Surround;
                       p.assignInputsFrom (t, first);            // stereo: first, first+1 ...
                       p.structureChanged();
                   }, { "Mono", "Stereo", "Surround" }, {} });
    g.addColumn ({ "Ch", 40, GridEditor::Type::Text,
                   [&p] (int r) { return juce::String (p.tracks[(size_t) r].channelCount()); },
                   [this, &p] (int r, const juce::String& v)
                   {
                       auto& t = p.tracks[(size_t) r];
                       if (! locked() && t.format == TrackFormat::Surround)
                       {
                           const int first = juce::jmax (0, t.inputOf (0));
                           t.surroundChannels = juce::jlimit (3, kMaxTrackChannels, v.getIntValue());
                           p.assignInputsFrom (t, first);
                           p.structureChanged();
                       }
                       else refreshAll();
                   }, {}, {} });
    g.addColumn ({ "Input (first channel)", 215, GridEditor::Type::Combo,
                   [&p] (int r) { return p.inputLabel (p.tracks[(size_t) r].inputOf (0)); },
                   [this, &p] (int r, const juce::String& v)
                   {
                       if (locked()) { refreshAll(); return; }
                       auto& t = p.tracks[(size_t) r];
                       const int in = parseInputItem (v);
                       if (in >= 0) p.assignInputsFrom (t, in);   // a stereo track fills in the next input as well
                       else t.inputs[0] = -1;
                       p.structureChanged();
                   }, {}, [this] (int) { return inputItems (true); } });
    g.addColumn ({ "Input (second channel)", 215, GridEditor::Type::Combo,
                   [&p] (int r)
                   {
                       auto& t = p.tracks[(size_t) r];
                       if (t.format == TrackFormat::Mono) return juce::String ("-");
                       if (t.format == TrackFormat::Surround) return juce::String ("(follows the first)");
                       return p.inputLabel (t.inputOf (1));
                   },
                   [this, &p] (int r, const juce::String& v)
                   {
                       auto& t = p.tracks[(size_t) r];
                       if (locked() || t.format != TrackFormat::Stereo) { refreshAll(); return; }
                       t.inputs[1] = parseInputItem (v);
                       p.structureChanged();
                   }, {}, [this, &p] (int r)
                   {
                       auto f = p.tracks[(size_t) r].format;
                       if (f == TrackFormat::Mono) return juce::StringArray { "-" };
                       if (f == TrackFormat::Surround) return juce::StringArray { "(follows the first)" };
                       return inputItems (true);
                   } });

    auto add = [this, &p] (TrackFormat f, const char* label)
    {
        if (locked()) return;
        const int first = nextFreeInput();
        juce::String n = juce::String (label) + " " + juce::String ((int) p.tracks.size() + 1);
        if (f == TrackFormat::Mono && juce::isPositiveAndBelow (first, (int) p.inputs.size()) && p.inputs[(size_t) first].name.isNotEmpty())
            n = p.inputs[(size_t) first].name;
        p.addTrack (n, f, first);
        tracksPage.grid.refresh();                                   // show it in the list straight away
        tracksPage.grid.selectRow ((int) p.tracks.size() - 1);
    };
    tracksPage.addButton ("Add mono track",     [add] { add (TrackFormat::Mono, "Mono"); });
    tracksPage.addButton ("Add stereo track",   [add] { add (TrackFormat::Stereo, "Stereo"); });
    tracksPage.addButton ("Add surround track", [add] { add (TrackFormat::Surround, "Surround"); });
    auto move = [this, &p] (int row, int delta)
    {
        if (locked() || row < 0) return;
        const int to = row + delta;
        if (! juce::isPositiveAndBelow (to, (int) p.tracks.size())) return;
        p.moveTrack (row, to);
        tracksPage.grid.selectRow (to);
    };
    // 3.86.0 (asked for on 30 November 2026: "delete multiple audio files at once by shift clicking them or ctrl clicking them in the usual way ... and
    // then press the delete button and it confirms to delete however many tracks are selected"): any number of rows at once, asked once for all
    auto removeRows = [this, &p] (std::vector<int> rows)
    {
        std::vector<juce::Uuid> ids; juce::StringArray names;
        for (int row : rows) if (juce::isPositiveAndBelow (row, (int) p.tracks.size())) { ids.push_back (p.tracks[(size_t) row].id); names.add (p.tracks[(size_t) row].name); }
        if (ids.empty()) return;
        if (locked()) { showError ("Recording", "The project design is locked while recording."); return; }
        const int n = (int) ids.size();
        juce::String list;
        for (int i = 0; i < names.size() && i < 12; ++i) list << "\n    " << names[i];
        if (names.size() > 12) list << "\n    ... and " << (names.size() - 12) << " more";
        const auto title = n == 1 ? juce::String ("Delete track") : "Delete " + juce::String (n) + " tracks";
        const auto question = n == 1 ? "Delete the track '" + names[0] + "'?" : "Delete these " + juce::String (n) + " tracks?" + list;
        confirmAsync (title, question + "\n\nFiles already recorded stay on the disk; only the " + (n == 1 ? "track is" : "tracks are") + " removed from the project.",
                      n == 1 ? juce::String ("Delete") : "Delete " + juce::String (n) + " tracks",
                      [this, &p, ids]
                      {
                          for (auto& id : ids)
                              for (size_t i = 0; i < p.tracks.size(); ++i) if (p.tracks[i].id == id) { p.removeTrack ((int) i); break; }
                          tracksPage.grid.refresh();
                          tracksPage.grid.deselectAll();
                          refreshAll();
                      });
    };
    auto remove = [removeRows] (int row) { removeRows ({ row }); };
    // 4.1.0 (asked for on 6 December 2026): the tracks are dragged into their order - one, or every selected one together (Shift / Ctrl + click
    // selects several); Move up / Move down move all the selected ones a step. Tracks that were apart are together afterwards, in the order they had.
    auto moveRows = [this, &p] (std::vector<int> rows, int insertBefore)
    {
        if (rows.empty()) return;
        if (locked()) { showError ("Recording", "The project design is locked while recording."); return; }
        const int n = (int) rows.size();
        const int at = p.moveTracks (std::move (rows), insertBefore);
        if (at < 0) return;
        tracksPage.grid.refresh();
        tracksPage.grid.selectRow (at);
        for (int i = 1; i < n; ++i) tracksPage.grid.addToSelection (at + i);
    };
    auto step = [this, &p, move, moveRows] (int delta)
    {
        const auto rows = tracksPage.grid.getSelectedRows();
        if (rows.size() <= 1) { move (tracksPage.grid.getSelectedRow(), delta); return; }
        if (delta < 0) { if (rows.front() > 0) moveRows (rows, rows.front() - 1); else moveRows (rows, 0); }                    // (at the top already: gathered there)
        else           { if (rows.back() + 1 < (int) p.tracks.size()) moveRows (rows, rows.back() + 2); else moveRows (rows, (int) p.tracks.size()); }
    };
    g.onReorder = moveRows;
    tracksPage.addButton ("Move up",   [step] { step (-1); });
    tracksPage.addButton ("Move down", [step] { step (1); });
    tracksPage.addButton ("Delete selected", [this, removeRows] { removeRows (tracksPage.grid.getSelectedRows()); });
    g.addColumn ({ "", 52, GridEditor::Type::Button, [] (int) { return juce::String ("Up"); },   [move] (int r, const juce::String&) { move (r, -1); }, {}, {} });
    g.addColumn ({ "", 60, GridEditor::Type::Button, [] (int) { return juce::String ("Down"); }, [move] (int r, const juce::String&) { move (r, 1); }, {}, {} });
    g.addColumn ({ "", 80, GridEditor::Type::Button, [] (int) { return juce::String ("Delete"); }, [remove] (int r, const juce::String&) { remove (r); }, {}, {} });
    g.setMultipleSelection (true);
    g.onDeleteKey = remove;
    g.onDeleteRows = removeRows;
    g.addContextItems = [this, move, remove, removeRows, &p] (int row, juce::PopupMenu& m)
    {
        if (! juce::isPositiveAndBelow (row, (int) p.tracks.size())) return;
        const auto sel = tracksPage.grid.getSelectedRows();
        m.addItem ("Move up",   row > 0, false, [move, row] { move (row, -1); });
        m.addItem ("Move down", row + 1 < (int) p.tracks.size(), false, [move, row] { move (row, 1); });
        m.addSeparator();
        if (sel.size() > 1) m.addItem ("Delete the " + juce::String ((int) sel.size()) + " selected tracks", [removeRows, sel] { removeRows (sel); });
        else m.addItem ("Delete track '" + p.tracks[(size_t) row].name + "'", [remove, row] { remove (row); });
    };
    tracksPage.note.setText ("Drag a track up or down by its name to change the order; with several selected (Ctrl+click, Shift+click) they move together, and Move up / Move down move them all. "
                             "Pick the input (or inputs) of each track here. Choosing a stereo track's first input fills in the next one too - change the second if you need to. "
                             "Click a row to select it - Ctrl+click to add more, Shift+click for a run of them; Delete selected (or the Delete key, or right-click) removes them all after one question, and the Delete button on a row removes that one. Each armed track creates its own file: 005 - Take - violin.wav", juce::dontSendNotification);
    tracksPage.note.setJustificationType (juce::Justification::topLeft);
}

// -------------------------------------------------------------------- Int buses and Ext buses
void DesignComponent::buildBusPage (Page& page, bool external)
{
    auto& p = app.project;
    auto& g = page.grid;
    const juce::String kind = external ? "Ext bus" : "Int bus";
    auto globalIndex = [&p, external] (int r) { const auto v = p.busIndices (external); return juce::isPositiveAndBelow (r, (int) v.size()) ? v[(size_t) r] : -1; };
    g.setRowCountProvider ([&p, external] { return (int) p.busIndices (external).size(); });
    g.addColumn ({ "#", 34, GridEditor::Type::ReadOnly, [] (int r) { return juce::String (r + 1); }, {}, {}, {} });
    g.addColumn ({ "Name", 300, GridEditor::Type::Text,
                   [&p, globalIndex] (int r) { const int i = globalIndex (r); return i >= 0 ? p.buses[(size_t) i].name : juce::String(); },
                   [this, &p, globalIndex] (int r, const juce::String& v) { const int i = globalIndex (r); if (i >= 0 && ! locked()) { p.buses[(size_t) i].name = v; p.structureChanged(); } }, {}, {} });

    {   // 3.39.0: the bus's channel format - stereo, or a surround format (the monitor formats, + headphones, only for an Ext Bus)
        juce::StringArray names;
        for (auto f : surround::offered (external)) names.add (surround::name (f));
        g.addColumn ({ "Format", 150, GridEditor::Type::Combo,
                       [&p, globalIndex] (int r) { const int i = globalIndex (r); return i >= 0 ? surround::name (p.buses[(size_t) i].format) : juce::String(); },
                       [this, &p, globalIndex, external] (int r, const juce::String& v)
                       {
                           const int i = globalIndex (r);
                           if (i < 0) return;
                           if (locked()) { refreshAll(); return; }
                           for (auto f : surround::offered (external))
                               if (surround::name (f) == v) { p.setBusFormat (p.buses[(size_t) i].id, f); break; }
                       }, names, {} });
    }
    page.addButton ("Add " + kind.toLowerCase(), [this, &p, &page, external, kind]
    {
        if (locked()) return;
        p.addBus (kind + " " + juce::String ((int) p.busIndices (external).size() + 1), external);
        page.grid.refresh();                                          // shows at the end of the list, in the order added
        page.grid.selectRow ((int) p.busIndices (external).size() - 1);
    });
    auto move = [this, &p, &page, globalIndex, external] (int r, int delta)
    {
        if (locked() || r < 0) return;
        const int i = globalIndex (r);
        if (i < 0) return;
        if (! juce::isPositiveAndBelow (r + delta, (int) p.busIndices (external).size())) return;     // (3.46.1: Up on the first row / Down on the last used to take the selection away)
        p.moveBus (i, delta);
        page.grid.selectRow (r + delta);
    };
    auto remove = [this, &p, globalIndex, kind] (int r)
    {
        const int i = globalIndex (r);
        if (i < 0) return;
        if (locked()) { showError ("Recording", "The project design is locked while recording."); return; }
        const auto id = p.buses[(size_t) i].id;
        confirmAsync ("Delete " + kind.toLowerCase(), "Delete the " + kind.toLowerCase() + " '" + p.buses[(size_t) i].name + "'?\n\nSends to it are removed with it.", "Delete",
                      [this, &p, id]
                      {
                          for (size_t k = 0; k < p.buses.size(); ++k) if (p.buses[k].id == id) { p.removeBus ((int) k); break; }
                          refreshAll();
                      });
    };
    g.addColumn ({ "", 52, GridEditor::Type::Button, [] (int) { return juce::String ("Up"); },   [move] (int r, const juce::String&) { move (r, -1); }, {}, {} });
    g.addColumn ({ "", 60, GridEditor::Type::Button, [] (int) { return juce::String ("Down"); }, [move] (int r, const juce::String&) { move (r, 1); }, {}, {} });
    g.addColumn ({ "", 80, GridEditor::Type::Button, [] (int) { return juce::String ("Delete"); }, [remove] (int r, const juce::String&) { remove (r); }, {}, {} });
    g.onDeleteKey = remove;
    page.addButton ("Move up",   [&page, move] { move (page.grid.getSelectedRow(), -1); });
    page.addButton ("Move down", [&page, move] { move (page.grid.getSelectedRow(), 1); });
    page.addButton ("Delete selected", [&page, remove] { remove (page.grid.getSelectedRow()); });
    g.addContextItems = [move, remove, globalIndex, &p] (int row, juce::PopupMenu& m)
    {
        const int i = globalIndex (row);
        if (i < 0) return;
        const int count = (int) p.busIndices (p.buses[(size_t) i].external).size();
        m.addItem ("Move up",   row > 0, false, [move, row] { move (row, -1); });
        m.addItem ("Move down", row + 1 < count, false, [move, row] { move (row, 1); });
        m.addSeparator();
        m.addItem ("Delete '" + p.buses[(size_t) i].name + "'", [remove, row] { remove (row); });
    };
    page.note.setText (external
        ? "An Ext Bus can be fed by any audio track or Int Bus (dials at the top of their mixer strips) and MUST go to driver outputs - pick the pair "
          "on the bus's own strip in each mixer - or nowhere at all. Ext buses are the only way out to the audio driver (there is no Main output). Listed in the order you added them; use Up / Down to rearrange.\n"
          "Format: stereo, or a surround format (5.1 to 9.1.6) - a surround Ext Bus goes to one driver output per speaker. The two '+ headphones' formats are for the Ext Bus that carries the "
          "Dolby Atmos Composer: its speakers, then a headphone pair. A surround Ext Bus is never a main output."
        : "An Int Bus is fed by dials on audio tracks and other Int Buses. It can go on to audio tracks, other Int Buses or Ext Buses (its own dials), "
          "Listed in the order you added them; use Up / Down to rearrange, Delete to remove.\n"
          "Format: stereo, or a surround format (5.1, 7.1, 7.1.2, 5.1.4, 7.1.4, 9.1.4, 9.1.6) - a surround reverb's bus, say. A mono or stereo channel sent to a surround bus is placed "
          "by the send's panner (click the send dial).", juce::dontSendNotification);
    page.note.setJustificationType (juce::Justification::topLeft);
}

// -------------------------------------------------------------------- VCAs
void DesignComponent::buildVcaPage()
{
    auto& p = app.project;
    auto& g = vcaPage.grid;
    g.setRowCountProvider ([&p] { return (int) p.vcas.size(); });
    g.addColumn ({ "VCA", 60, GridEditor::Type::ReadOnly, [&p] (int r) { return juce::isPositiveAndBelow (r, (int) p.vcas.size()) ? juce::String (p.vcas[(size_t) r].number) : juce::String(); }, {}, {}, {} });
    g.addColumn ({ "Name (shown as  4 - Strings )", 300, GridEditor::Type::Text,
                   [&p] (int r) { return juce::isPositiveAndBelow (r, (int) p.vcas.size()) ? p.vcas[(size_t) r].name : juce::String(); },
                   [this, &p] (int r, const juce::String& v) { if (juce::isPositiveAndBelow (r, (int) p.vcas.size()) && ! locked()) { p.vcas[(size_t) r].name = v; p.structureChanged(); } }, {}, {} });
    vcaPage.addButton ("Add VCA", [this, &p]
    {
        if (locked()) return;
        if (p.addVca ({}, true) == nullptr) { showError ("VCAs", "There can be at most " + juce::String (kMaxVcas) + " VCAs."); return; }
        vcaPage.grid.refresh();
        vcaPage.grid.selectRow ((int) p.vcas.size() - 1);
    });
    auto remove = [this, &p] (int r)
    {
        if (! juce::isPositiveAndBelow (r, (int) p.vcas.size())) return;
        if (locked()) { showError ("Recording", "The project design is locked while recording."); return; }
        const auto id = p.vcas[(size_t) r].id;
        confirmAsync ("Delete VCA", "Delete VCA " + p.vcas[(size_t) r].label() + "?\n\nThe strips it controlled keep their own faders; they are simply no longer under it.", "Delete",
                      [this, &p, id] { p.removeVca (id); refreshAll(); });
    };
    g.addColumn ({ "", 80, GridEditor::Type::Button, [] (int) { return juce::String ("Delete"); }, [remove] (int r, const juce::String&) { remove (r); }, {}, {} });
    g.onDeleteKey = remove;
    vcaPage.addButton ("Delete selected", [this, remove] { remove (vcaPage.grid.getSelectedRow()); });
    g.addContextItems = [remove, &p] (int row, juce::PopupMenu& m)
    {
        if (! juce::isPositiveAndBelow (row, (int) p.vcas.size())) return;
        m.addItem ("Delete VCA " + p.vcas[(size_t) row].label(), [remove, row] { remove (row); });
    };
    vcaPage.note.setText ("A VCA is a fader that carries no audio. In a mixer, its Assign button chooses the audio tracks and Int Buses it controls: moving the VCA by -4 dB lowers each of them by 4 dB "
                          "while every strip keeps its own fader position and automation. A strip can be under several VCAs (their gains add) and shows a glowing number for each. "
                          "VCAs added here appear in the processing mixer (and in the Edit mixers); in the other mixers use the + Strip button under the Phase scope button. The VCA's fader can be automated; "
                          "a name is optional and shows after the number.", juce::dontSendNotification);
    vcaPage.note.setJustificationType (juce::Justification::topLeft);
}

// -------------------------------------------------------------------- mixers
void DesignComponent::buildMixersPage()
{
    auto& p = app.project;
    auto& g = mixersPage.grid;
    g.setRowCountProvider ([&p] { return (int) p.mixers.size(); });
    g.addColumn ({ "Mixer name", 260, GridEditor::Type::Text,
                   [&p] (int r) { return p.mixers[(size_t) r]->name; },
                   [&p] (int r, const juce::String& v)
                   {
                       auto& mx = *p.mixers[(size_t) r];
                       if (! mx.editId.isNull()) { if (auto* e = p.findEdit (mx.editId)) e->name = v; }      // an Edit's mixer carries its Edit's name
                       mx.name = v; p.syncEditMixers(); p.structureChanged();
                   }, {}, {} });
    g.addColumn ({ "Outputs (set on each Ext bus in the mixer)", 330, GridEditor::Type::ReadOnly, [&p] (int r) { return p.mixerOutputsText (*p.mixers[(size_t) r]); }, {}, {}, {} });
    mixersPage.addButton ("Add mixer", [this, &p]
    {
        p.addMixer ("Cue mixer " + juce::String (p.cueEnd()));
        p.structureChanged();
        mixersPage.grid.refresh();
        mixersPage.grid.selectRow (p.cueEnd() - 1);
    });
    auto remove = [this, &p] (int r)
    {
        if (r < 0 || r >= (int) p.mixers.size()) return;
        if (r == 0) { showError ("Mixers", "The processing mixer cannot be deleted. Only cue mixers can."); return; }
        if (r >= p.cueEnd()) { showError ("Mixers", "This is the mixer of an Edit. It goes when the Edit goes; it cannot be deleted on its own."); return; }
        const auto id = p.mixers[(size_t) r]->id;
        confirmAsync ("Delete mixer", "Delete the mixer '" + p.mixers[(size_t) r]->name + "'?", "Delete",
                      [this, &p, id]
                      {
                          for (size_t i = 0; i < p.mixers.size(); ++i) if (p.mixers[i]->id == id) { p.removeMixer ((int) i); break; }
                          refreshAll();
                      });
    };
    auto open = [this, &p] (int r) { if (juce::isPositiveAndBelow (r, (int) p.mixers.size()) && app.showMixer) app.showMixer (p.mixers[(size_t) r]->id); };   // (3.46.1: the row is checked - the list can have got shorter while the menu was up)
    g.addColumn ({ "", 80, GridEditor::Type::Button, [] (int) { return juce::String ("Delete"); }, [remove] (int r, const juce::String&) { remove (r); }, {}, {} });
    g.onDeleteKey = remove;
    mixersPage.addButton ("Delete selected", [this, remove] { remove (mixersPage.grid.getSelectedRow()); });
    mixersPage.addButton ("Open selected mixer", [this, open] { open (mixersPage.grid.getSelectedRow()); });
    g.addContextItems = [remove, open, &p] (int row, juce::PopupMenu& m)
    {
        if (! juce::isPositiveAndBelow (row, (int) p.mixers.size())) return;
        m.addItem ("Open mixer", [open, row] { open (row); });
        m.addItem ("Delete mixer", row > 0, false, [remove, row] { remove (row); });
    };
    mixersPage.note.setText ("Each mixer is completely independent: its own solos, mutes, levels, sends and plug-ins, and its own Ext buses with their own driver outputs "
                             "- so different listeners can hear different mixes. The first mixer is the processing mixer and cannot be deleted; the next ones are cue mixers. Every Edit also gets a mixer of its own (listed last): the Edit always plays through it, and the Exports window bounces each piece through its own.", juce::dontSendNotification);
    mixersPage.note.setJustificationType (juce::Justification::topLeft);
}
} // namespace td
