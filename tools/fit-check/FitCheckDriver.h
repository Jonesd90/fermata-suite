#pragma once
/** The small-screen check's scenes for fermata (3.71.0; tools/fit-check.sh): every window and dialog it can open on the project given (Checker.h
    does the looking). Built into fermata only by that script (FERMATA_FIT_CHECK=1), never into the program the user runs. */
#include "Checker.h"
#include "../../src/ui/PreampSetup.h"
#include "../../src/ui/CpuCoresPanel.h"
#include "../../src/ui/PluginManager.h"
#include "../../src/ui/MixChangesPanel.h"
#include "../../src/ui/VersionsWindow.h"
#include "../../src/ui/AafExportWindow.h"
#include "../../src/ui/VideoExportWindow.h"
#include "../../src/ui/ProjectRateDialog.h"
#include "../../src/ui/VolumeDialog.h"
#include "../../src/ui/FixTools.h"
#include "../../src/ui/RxLink.h"
#include "../../src/ui/TrackHead.h"
#include "../../src/ui/ImmersiveUi.h"
#include "../../src/ui/MixerWindow.h"                                     // 4.2.24 (mixer-meters: its check)
#include "../../src/ui/FixToolsCommon.h"                                  // 4.2.24 (denoise-leftout: the room-tone learning itself)
#include "../../src/ui/SpectralWindow.h"
#include "../../src/core/EditVersions.h"
#include "../../src/core/MasterRender.h"
#include "../../src/ui/SpecEditWindow.h"                                   // 3.75.0 (specedit-box: its check steps)
#include "../../src/ui/GridEditor.h"                                       // 3.86.0 (designer-tracks: several rows selected)
#include "../../src/reharmoniser/ReHarmoniserEditor.h"                     // 3.87.0 (reharmoniser-voices: its check steps)
#include <set>
#include <ctime>
#include <random>
#include <cstdio>
#include <malloc.h>                                                        // 4.2.39 (soak: the memory in use - the check is built for Linux only)
#include <unistd.h>
#include "../../src/ui/TakeVersions.h"

namespace td::fitcheck
{
class Driver : public Checker
{
public:
    Driver (AppContext& c, juce::Component& mainWin, juce::File outDir) : Checker (mainWin, std::move (outDir)), app (c) {}

    void start()
    {
        auto& P = app.project;
        const juce::Uuid take = ! P.takeWindows.empty() ? P.takeWindows.front()->id : juce::Uuid::null();
        const juce::Uuid edit = ! P.edits.empty() ? P.edits.front()->id : juce::Uuid::null();
        const juce::Uuid mixer = ! P.mixers.empty() ? P.mixers.front()->id : juce::Uuid::null();
        juce::Uuid region;
        if (! P.edits.empty() && P.edits.front()->regions.size() > 1) region = P.edits.front()->regions[1].id;
        auto* M = &main;
        // 4.10.2: the icon of a saved project, written beside the pictures to be looked at - the .ico as Windows gets it, and its biggest picture
        { const auto ico = makeFermataFileIco(); out.getChildFile ("project-icon.ico").replaceWithData (ico.getData(), ico.getSize()); }
        add ("main", [] {}, {}, true);
        add ("audio-settings", [this] { if (app.showAudioSettings) app.showAudioSettings(); });
        add ("preamps", [this] { showPreampSetup (app); });
        add ("designer", [this] { if (app.showDesign) app.showDesign(); });
        // 3.86.0: the Audio tracks page with three tracks selected at once (Ctrl / Shift + click), as Delete selected then sees them
        add ("designer-tracks", [this]
        {
            if (app.showDesign) app.showDesign();
            auto& desk = juce::Desktop::getInstance();
            for (int i = 0; i < desk.getNumComponents(); ++i)
                if (auto* top = desk.getComponent (i); top != nullptr && top->getName() == "Project Designer")
                {
                    std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
                    {
                        if (auto* t = dynamic_cast<juce::TabbedComponent*> (&c)) t->setCurrentTabIndex (1);
                        for (auto* k : c.getChildren()) walk (*k);
                    };
                    walk (*top);
                    std::function<void (juce::Component&)> pick = [&] (juce::Component& c)
                    {
                        if (auto* g = dynamic_cast<GridEditor*> (&c); g != nullptr && g->isShowing())
                        { g->deselectAll(); for (int r : { 0, 2, 3 }) g->addToSelection (r); }
                        for (auto* k : c.getChildren()) pick (*k);
                    };
                    pick (*top);
                }
        });
        add ("media", [this] { if (app.showMedia) app.showMedia(); });
        add ("mastering", [this] { if (app.showMastering) app.showMastering(); }, { "Listening copy", "Virtual Master", "DDP", "Levels", "Atmos", "Full Session Export" });
        // 4.7.0: a whole session from another program (Project menu): six files in a folder inside the chosen one, two takes close together
        // and a third a quarter of an hour later - sorted into two pieces by the break
        add ("import-session", [this]
        {
            const auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("fermata-fit-session").getChildFile ("Evening session");
            dir.getParentDirectory().deleteRecursively();
            const auto audio = dir.getChildFile ("Audio Files");
            audio.createDirectory();
            const auto t0 = juce::Time (2026, 9, 3, 14, 0, 0, 0, true);
            struct Tk { int n; double secs; int minute; };
            for (const Tk& k : { Tk { 1, 3.0, 0 }, Tk { 2, 1.0, 1 }, Tk { 3, 3.0, 15 } })
                for (const char* mic : { "Main-L", "Main-R" })
                {
                    const auto f = audio.getChildFile ("Evening " + juce::String (k.n).paddedLeft ('0', 3) + "_" + mic + ".wav");      // (as Pyramix names its files)
                    {
                        juce::WavAudioFormat wav;
                        std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
                        if (os == nullptr) continue;
                        auto w = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (48000.0).withNumChannels (1).withBitsPerSample (24));
                        if (w == nullptr) continue;
                        juce::AudioBuffer<float> b (1, (int) (k.secs * 48000.0)); b.clear();
                        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
                    }
                    f.setLastModificationTime (t0 + juce::RelativeTime::minutes (k.minute) + juce::RelativeTime::seconds (k.secs));
                }
            fixtools::importSessionFolder (app, dir, nullptr);
        });
        add ("organiser", [this] { if (app.showOrganiser) app.showOrganiser(); });
        add ("takedisplay", [this] { if (app.showTakeDisplay) app.showTakeDisplay(); });
        add ("pitchpipe", [this] { if (app.showPitchPipe) app.showPitchPipe(); });
        add ("click", [this] { if (app.showClick) app.showClick(); });
        add ("takeversions", [this]                                   // (4.2.7: the other versions of a marked part: 2 s of the second take)
        {
            if (app.project.takeWindows.empty() || app.project.takeWindows.front()->groups.size() < 2) return;
            auto& w = *app.project.takeWindows.front();
            w.editTake = w.groups[1].id; w.editIn = 1.0; w.editOut = 3.0; w.editTracks.clear();
            if (app.showTakeWindow) app.showTakeWindow (w.id);
            td::takeversions::begin (app, w.id);
            if (app.showTakeVersions) app.showTakeVersions (w.id);
        });
        add ("smartorganiser", [this] { if (! app.project.takeWindows.empty()) app.setFindMusic (app.project.takeWindows.front()->id, true); if (app.showSmartOrganiser) app.showSmartOrganiser(); });      // (4.2.6)
        add ("surface", [this] { if (app.showSurfacePanel) app.showSurfacePanel(); });
        add ("hotkeys", [this] { if (app.showHotKeys) app.showHotKeys(); });
        add ("recmonitor", [this] { if (app.showRecordMonitor) app.showRecordMonitor(); });
        add ("bridge", [this] { if (app.showBridge) app.showBridge(); });
        add ("cpumonitor", [this] { cpuPreviewCores = 12; if (app.showCpuMonitor) app.showCpuMonitor(); }, { "2 PLAY", "Auto" });      // (4.11.0: the monitor, a role held and let go)
        add ("cpucores", [this] { cpuPreviewCores = 12; showCpuCoresPanel (app); },                   // (4.10.0: twelve made-up cores - a PC that cannot keep cores shows none)
             { "Core 9", "Core 10", "Core 11", "Keep CPU cores for Fermata's audio" });                // (and switched on: the settings as they are when in use)
        add ("plugins", [this] { showPluginManager (app); });
        add ("samplerate", [this, M] { chooseProjectRate (app, "Project sample rate", "Which sample rate is this project?", 48000.0, "OK", true, [] (double) {}, M); });
        if (! take.isNull())
        {
            add ("takewindow", [this, take] { if (app.showTakeWindow) app.showTakeWindow (take); });
            add ("takewindow-keys", [this, take] { if (app.showTakeWindow) app.showTakeWindow (take); juce::Timer::callAfterDelay (600, [] { if (auto* c = findTakeWindow()) c->checkStep ("keys"); }); });     // (4.2.28)
            add ("takewindow-folded", [this, take] { foldAll (take); if (app.showTakeWindow) app.showTakeWindow (take); foldAll (take, false); });     // 3.72.0: its lanes folded
            // 3.89.0: the take chart down (every take a readable line: they scroll when there are many), and zoomed in and scrolled
            add ("takewindow-chart", [this, take] { if (app.showTakeWindow) app.showTakeWindow (take); juce::Timer::callAfterDelay (800, [] { if (auto* c = findTakeWindow()) c->checkStep ("chart"); }); }, { "Fit all" });
            add ("takewindow-chart-zoomed", [this, take] { if (app.showTakeWindow) app.showTakeWindow (take); juce::Timer::callAfterDelay (800, [] { if (auto* c = findTakeWindow()) c->checkStep ("chart-zoomed"); }); }, { "Takes +" });
            add ("takewindow-tall", [this, take] { tallLanes (take); if (app.showTakeWindow) app.showTakeWindow (take); tallLanes (take, false); });   // 3.79.0: the tuning lane dragged taller, scale 100 c
            add ("align-take", [this, take] { app.tuningSet.scale = 25; if (app.showAlign) app.showAlign (false, take); });     // (the scale back: the scene before left it at 100)
        }
        if (! take.isNull())
            add ("takewindow-bars", [this, take, edit]                    // 4.2.11: the bars lane - bar marks on the first three takes, and two on the edit
            {
                if (auto* w = app.project.findTakeWindow (take); w != nullptr && w->groups.size() >= 3)
                {
                    for (auto& g : w->groups) g.barMarks.clear();
                    td::addBarMark (w->groups[0].barMarks, 0.4, 1); td::addBarMark (w->groups[0].barMarks, 2.6, 12); td::addBarMark (w->groups[0].barMarks, 4.9, 12, 2);
                    td::addBarMark (w->groups[1].barMarks, 1.2, 40, 4); td::addBarMark (w->groups[2].barMarks, 3.0, 165, 10);
                }
                if (auto* e = app.project.findEdit (edit)) { e->barMarks.clear(); td::addBarMark (e->barMarks, 1.0, 7); td::addBarMark (e->barMarks, 6.5, 40, 2); }
                if (app.showTakeWindow) app.showTakeWindow (take);
                if (! edit.isNull() && app.showEdit) app.showEdit (edit);
            });
        if (! take.isNull() && ! edit.isNull())
            add ("takewindow-used", [this, take, edit]                    // 4.2.9: the "already used" overlay - the take window sends to the edit, and two of the
            {                                                             // edit's pieces are said to be parts of its first and third takes
                auto* w = app.project.findTakeWindow (take); auto* e = app.project.findEdit (edit);
                if (w != nullptr && e != nullptr && w->groups.size() >= 3)
                {
                    w->targetEdit = edit;
                    int i = 0;
                    for (auto& rg : e->regions)
                    {
                        auto& g = w->groups[i == 0 ? 0 : 2];
                        rg.takeId = g.id; rg.windowId = w->id; rg.sampleRate = g.sampleRate > 0.0 ? g.sampleRate : 48000.0;
                        rg.srcIn = (juce::int64) ((i == 0 ? 0.0 : 2.5) * rg.sampleRate); rg.srcOut = (juce::int64) ((i == 0 ? 3.0 : 5.0) * rg.sampleRate);
                        if (++i >= 2) break;
                    }
                }
                if (app.showTakeWindow) app.showTakeWindow (take);
            });
        if (! edit.isNull())
        {
            add ("editwindow", [this, edit] { if (app.showEdit) app.showEdit (edit); });
            // 4.2.28: the box that says what Ctrl / Alt / Shift do - every mix of them checked (in the log), Shift's left showing for the picture
            add ("plugins-elsewhere", [this] { pluginsElsewhere(); });          // (4.2.28: in the log only - it opens nothing)
            add ("editwindow-levels", [this, edit] { if (app.showEdit) app.showEdit (edit); juce::Timer::callAfterDelay (600, [] { if (auto* w = findEditWindow()) w->checkStep ("level-labels"); }); });     // (4.2.29)
            add ("editwindow-sendlanes", [this, edit] { if (app.showEdit) app.showEdit (edit); juce::Timer::callAfterDelay (600, [] { if (auto* w = findEditWindow()) w->checkStep ("send-lanes"); }); });     // (4.2.28)
            // 4.2.32: the versions strip draws when what it shows changes, not ten times a second (EditWindowComponent::checkStep "strip")
            add ("editwindow-strip", [this, edit] { freezeOnce (edit); if (app.showEdit) app.showEdit (edit); juce::Timer::callAfterDelay (900, [] { if (auto* w = findEditWindow()) w->checkStep ("strip"); }); }, {}, false, 6500);
            add ("editwindow-keys", [this, edit] { if (app.showEdit) app.showEdit (edit); juce::Timer::callAfterDelay (600, [] { if (auto* w = findEditWindow()) w->checkStep ("keys"); }); });
            add ("editwindow-folded", [this, edit] { foldAll (edit); if (app.showEdit) app.showEdit (edit); foldAll (edit, false); });              // 3.72.0: its lanes folded
            add ("editwindow-tall", [this, edit] { tallLanes (edit); if (app.showEdit) app.showEdit (edit); tallLanes (edit, false); });              // 3.79.0: its lanes dragged taller
            add ("versions", [this, edit, M] { app.tuningSet.scale = 25; mark (edit); if (app.showVersions) app.showVersions (edit, M); });
            // 4.2.14: with take matching switched on, so that the window itself opens (its "In the edit now" line above the list)
            add ("versions-open", [this, edit, M]
            {
                for (auto& w : app.project.takeWindows) w->takeMatching = true;
                mark (edit); if (app.showVersions) app.showVersions (edit, M);
            });
            // 4.2.30: marked across the first edit point: the window opens (it used to refuse), listens to the edit and searches
            add ("versions-across", [this, edit, M]
            {
                for (auto& w : app.project.takeWindows) w->takeMatching = true;
                if (auto* e = app.project.findEdit (edit); e != nullptr && e->regions.size() > 1 && e->sampleRate > 0.0)
                {
                    const double j = (double) e->regions[1].startSample / e->sampleRate;
                    e->fixIn = juce::jmax (0.0, j - 1.5); e->fixOut = j + 1.5;
                }
                if (app.showVersions) app.showVersions (edit, M);
                juce::Timer::callAfterDelay (8000, [] { if (auto* v = findVersionsWindow()) v->checkStep ("across"); else juce::Logger::writeToLog ("check: find other versions across an edit point - the window did not open - WRONG"); });
            }, {}, false, 9000);
            // 4.2.31: Make it fit and Match pitch ticked, Prepare all pressed: every line's pitch measured, every version's audio made
            add ("versions-pitch", [this, edit, M]
            {
                for (auto& w : app.project.takeWindows) w->takeMatching = true;
                mark (edit); if (app.showVersions) app.showVersions (edit, M);
                juce::Timer::callAfterDelay (6000, [] { if (auto* v = findVersionsWindow()) v->checkStep ("pitch-on"); });
                juce::Timer::callAfterDelay (40000, [] { if (auto* v = findVersionsWindow()) v->checkStep ("pitch"); else juce::Logger::writeToLog ("check: match pitch and prepare all - the window did not open - WRONG"); });
            }, {}, false, 42000);
            add ("retouch", [this, edit, M] { mark (edit); fixtools::repairEdit (app, edit, M); });
            add ("retouch-dehum", [this, edit, M] { mark (edit); fixtools::repairEdit (app, edit, M); }, { "De-hum [H]", "Gain [G]" });      // (4.2.28: De-hum as tall as Gain)
            // 4.2.18: ... and with a fix made in it (RepairDialog::checkStep): the mend on every track, the changed part of the overview picture made
            // again, the "Fix timing" line in the log. (The Loop button is pressed only to have the window looked at again once the fix is in.)
            add ("retouch-fix", [this, edit, M]
                 {
                     mark (edit); fixtools::repairEdit (app, edit, M);
                     juce::Timer::callAfterDelay (1200, [] { if (auto* c = findRepair()) c->checkStep ("fix"); });
                 }, { "Loop" });
            add ("noisemode", [this, edit, M] { mark (edit); fixtools::noiseModeEdit (app, edit, M); });
            add ("pitch", [this, edit, M] { mark (edit); fixtools::pitchEdit (app, edit, M); });
            add ("pitchcurve", [this, edit, M] { mark (edit); fixtools::pitchCurveEdit (app, edit, M); });
            add ("reharmoniser", [this, edit, M] { mark (edit); fixtools::reharmoniserEdit (app, edit, M); });
            add ("video-export", [this, edit, M] { if (app.showVideoExport) app.showVideoExport (edit, M); });
            add ("aaf-export", [this, edit, M] { if (app.showAafExport) app.showAafExport (edit, M); });
            add ("bounce-edit", [this, edit] { if (app.showBounce) { BounceContext b; b.kind = BounceContext::Kind::Edit; b.id = edit; b.defaultName = "Fit check"; app.showBounce (b); } });
            add ("volume-area", [this, edit] { showNewVolumeArea (app, edit, 0, 48000 * 4, false); });
            if (! region.isNull()) add ("trim", [this, edit, region] { if (app.showTrim) app.showTrim (edit, region, false); });
            // 4.6.0: the Trim window at the START of the edit (the take slides under the start; the fade's two halves)
            add ("trim-start", [this, edit]
            {
                auto* e = app.project.findEdit (edit);
                if (e != nullptr && ! e->regions.empty() && app.showTrim) app.showTrim (edit, e->regions.front().id, false);
            });
            // 4.2.19, made again for 4.2.24: ... and its own copy of the edit (TrimComponent::checkStep): what is adjusted in it is in the window only -
            // the edit, its history and its saved state untouched; Ctrl+Z / Ctrl+Y in the window step through it; Write Back To Clip is one step.
            // What happened is in the log. (On the join between the first two of the pieces fxJoins makes: it needs a piece each side.)
            if (! region.isNull()) add ("trim-undo", [this, edit]
            {
                fxJoins (edit, true);
                if (auto* e = app.project.findEdit (edit); e != nullptr && e->regions.size() >= 2 && app.showTrim) app.showTrim (edit, e->regions[1].id, false);
                juce::Timer::callAfterDelay (700, [] { if (auto* c = findTrim()) c->checkStep ("undo"); });
            }, { "Loop" });
            // 4.2.31: a fix join whose crossfade has been moved away from its mark (a third of a second later, as the Trim window can leave it):
            // after the next change the pieces' edges are on the middle of the crossfade, and the Trim window's join line is put there too
            if (! region.isNull()) add ("trim-fxjoin", [this, edit]
            {
                fxJoins (edit, true);
                auto* e = app.project.findEdit (edit);
                int k = -1;
                if (e != nullptr) for (int j = 1; j < (int) e->regions.size(); ++j) if (e->isFixJoin (j) && ! e->isSnipJoin (j)) { k = j; break; }
                if (k < 0) { juce::Logger::writeToLog ("check: fix join on its crossfade - no fix join to try - WRONG"); return; }
                auto& a = e->regions[(size_t) k - 1]; auto& b = e->regions[(size_t) k];
                const double shift = juce::jmin (0.33, 0.4 * (double) b.length() / e->sampleRate);
                a.outStart += shift; a.outEnd += shift; b.inStart += shift; b.inEnd += shift;
                const auto markWas = b.startSample, fadeIn = b.fadeInBegin(), fadeOut = a.fadeOutFinish();
                app.project.changed();
                e = app.project.findEdit (edit);
                const auto& a2 = e->regions[(size_t) k - 1]; const auto& b2 = e->regions[(size_t) k];
                const auto mid = e->editPointSample (k);
                const bool ok = b2.startSample == mid && a2.endSample() == mid && mid != markWas && b2.fadeInBegin() == fadeIn && a2.fadeOutFinish() == fadeOut && e->isFixJoin (k);
                juce::Logger::writeToLog ("check: fix join on its crossfade - the crossfade moved " + juce::String (shift * 1000.0, 0) + " ms after the mark: the mark went from "
                                          + juce::String (markWas) + " to " + juce::String (b2.startSample) + ", the crossfade's middle is " + juce::String (mid)
                                          + ", the fades " + (b2.fadeInBegin() == fadeIn && a2.fadeOutFinish() == fadeOut ? "where they were" : "MOVED") + (ok ? " - as it should be" : " - WRONG"));
                if (app.showTrim) app.showTrim (edit, b2.id, false);
                juce::Timer::callAfterDelay (700, [] { if (auto* c = findTrim()) c->checkStep ("fxjoin"); else juce::Logger::writeToLog ("check: fix join on its crossfade - the Trim window did not open - WRONG"); });
            });
            // 3.72.0: with a frozen version (its comments' lane, its pieces and the changes since it, above the timeline) - open, then folded. Last:
            // the edit is changed by it (in the project's copy)
            add ("editwindow-versions", [this, edit] { freezeOnce (edit); if (app.showEdit) app.showEdit (edit); });
            add ("editwindow-versions-folded", [this, edit] { freezeOnce (edit); foldAll (edit); if (app.showEdit) app.showEdit (edit); foldAll (edit, false); });
        }
        if (! mixer.isNull())
        {
            add ("help", [this] { if (app.showHelp) app.showHelp(); });           // 4.2.15: the help window (F12), at the main window's page
            add ("mixer", [this, mixer] { if (app.showMixer) app.showMixer (mixer); });
            // 4.2.24: the METERS strip stands right after the Main strip, wherever that is - as the mixer opens, with the Main strip dragged to first
            // place, with it pinned at the left, and put back (MixerComponent::checkMeters; the answer is in the log)
            add ("mixer-meters", [this, mixer]
            {
                if (auto* m = app.findMixer (mixer))                 // (an Ext Bus - the first, or a new one called Main - is made this mixer's main output: the scenes after this one have a Main strip too)
                {
                    juce::Uuid ext = juce::Uuid::null();
                    for (auto& b : app.project.buses) if (b.external && ext.isNull()) ext = b.id;
                    if (ext.isNull()) { ext = app.project.addBus ("Main", true).id; app.project.syncMixers(); app.project.structureChanged(); }
                    if (auto* st = m->busFor (ext)) st->isMain.set (true);
                }
                if (app.showMixer) app.showMixer (mixer);
                juce::Timer::callAfterDelay (500, [] { if (auto* c = findMixerWindow()) c->checkMeters(); });
            });
            // 4.2.14: strips pinned at both sides - the first track and the first bus at the left, the last track and the last bus at the right
            add ("mixer-pinned", [this, mixer]
            {
                if (auto* m = app.findMixer (mixer))
                {
                    if (! app.project.tracks.empty()) m->setPin (app.project.tracks.front().id, 1);
                    if (app.project.tracks.size() > 1) m->setPin (app.project.tracks.back().id, 2);
                    if (! app.project.buses.empty()) { m->setPin (app.project.buses.front().id, 1); if (app.project.buses.size() > 1) m->setPin (app.project.buses.back().id, 2); }
                }
                if (app.showMixer) app.showMixer (mixer);
            });
            // ... and the left area narrower than its strips: it scrolls on its own
            add ("mixer-pinned-narrow", [this, mixer]
            {
                if (auto* m = app.findMixer (mixer)) { for (auto& t : app.project.tracks) m->setPin (t.id, 1); m->pinLeftWidth = 150; }
                if (app.showMixer) app.showMixer (mixer);
            });
            // 4.2.19: the mixer opens where its strips were left - here the narrow left area, 30 pixels along (kept with the project as a window's
            // place is). What is kept a moment after it has opened goes to the log: still "0 0 30 0" means the view was put back.
            add ("mixer-view", [this, mixer]
            {
                if (auto* m = app.findMixer (mixer)) { for (auto& t : app.project.tracks) m->setPin (t.id, 1); m->pinLeftWidth = 150; }
                const auto key = "mixerview:" + mixer.toString();
                app.project.windowBounds[key] = "0 0 30 0";
                if (app.showMixer) app.showMixer (mixer);
                juce::Timer::callAfterDelay (800, [this, key] { juce::Logger::writeToLog ("check: mixer view - opened at \"0 0 30 0\", kept now: \"" + app.project.windowBounds[key] + "\""); });
            });
            add ("mixchanges", [this, mixer] { showMixChangesPanel (app, mixer); });
            // 4.2.20: the track meters' look (trackhead::paintMeterBar) at a row of levels, mono and stereo, written as a picture of its own
            // (meter-bars.png) - no audio plays here, so the meters in the windows stay empty
            add ("meter-bars", [this]
            {
                juce::Image im (juce::Image::RGB, 520, 300, true);
                {
                    juce::Graphics g (im);
                    g.fillAll (juce::Colour (0xff3c4a5c));
                    struct Row { float db, holdDb; int ch; };
                    const Row rows[] = { { -80.0f, -80.0f, 1 }, { -45.0f, -38.0f, 1 }, { -34.0f, -28.0f, 2 }, { -20.0f, -14.0f, 2 }, { -12.0f, -6.0f, 1 }, { -5.0f, -1.0f, 2 }, { -1.0f, 0.0f, 2 }, { 0.0f, 0.0f, 1 } };
                    int y = 12;
                    for (auto& r : rows)
                    {
                        for (int big = 0; big < 2; ++big)                                   // (as small as in a row of the take window, and larger)
                        {
                            const juce::Rectangle<int> meter (big ? 250 : 16, y, big ? 250 : 150, big ? 22 : 9);
                            for (int c = 0; c < r.ch; ++c)
                                trackhead::paintMeterBar (g, trackhead::meterBar (meter, c, r.ch), juce::Decibels::decibelsToGain (r.db - (float) c * 3.0f, -80.0f), juce::Decibels::decibelsToGain (r.holdDb - (float) c * 3.0f, -80.0f));
                        }
                        y += 34;
                    }
                }
                juce::FileOutputStream os (out.getChildFile ("meter-bars.png"));
                if (os.openedOk()) { os.setPosition (0); os.truncate(); juce::PNGImageFormat().writeImageToStream (im, os); }
            });
        }
        // 3.74.0: the Spectrogram Editing window - it renders the piece and measures it, so it is looked at a second time, once that is done
        if (! edit.isNull())
        {
            add ("specedit", [this, edit] { if (app.showSpecEdit) app.showSpecEdit (edit); });
            add ("specedit-measured", [this, edit] { soundInRender (edit); if (app.showSpecEdit) app.showSpecEdit (edit); }, { "Figures", "Peaks and gain", "Changes", "Plug-in" });
            // 3.75.0: its highest peak picked and boxed and the gain put in; 3.76.0: then, from the Changes page, changed (taken off, its box selected
            // again, made again) and taken off (the last scene: it changes the edit - in the project's copy - and leaves the gain's piece files in its
            // Fixes folder)
            add ("specedit-box", [this, edit]
                 {
                     soundInRender (edit); if (app.showSpecEdit) app.showSpecEdit (edit);
                     juce::Timer::callAfterDelay (3600, [] { if (auto* c = findSpecEdit()) c->checkStep ("pick"); });       // (once the render has been measured: well before Box it is clicked)
                 }, { "Peaks and gain", "Plug-in", "Figures", "Peaks and gain", "Box it", "Reduce", "Figures", "Plug-in", "Changes", "Change it...", "Reduce", "Figures", "Plug-in", "Changes", "Take it off", "Peaks and gain", "Redo", "Changes", "Peaks and gain", "Undo (1)", "Changes" });     // (the pages in between give the picture, then the gain, time to be made; then its Undo - 3.81.0: Redo puts it back, Undo takes it off again)
            // 3.84.0: the edit window with joins an offline fix made, shown ("fx" lit) and hidden (the pieces either side as one clip). Last: they
            // cut the edit's longest piece in three.
            add ("editwindow-fx", [this, edit] { fxJoins (edit, true); if (app.showEdit) app.showEdit (edit); });
            add ("editwindow-fx-hidden", [this, edit] { fxJoins (edit, false); if (app.showEdit) app.showEdit (edit); });
            // 4.2.19: an overdub (3 s of the first piece's take, laid 6 s in) with the mouse worked on it as a hand would - a click, dragged by its
            // header and by its clip, its clip's end and start drawn in (EditWindowComponent::checkStep; what each did is in the log)
            add ("editwindow-overdub", [this, edit]
            {
                if (auto* e = app.project.findEdit (edit); e != nullptr && ! e->regions.empty() && e->sampleRate > 0.0)
                {
                    const auto sr = (juce::int64) e->sampleRate;
                    size_t longest = 0;                             // (the longest piece: a scene before this one may have cut the first into short ones - seen with 4.2.20)
                    for (size_t i = 1; i < e->regions.size(); ++i) if (e->regions[i].length() > e->regions[longest].length()) longest = i;
                    auto r = e->regions[longest];
                    r.id = juce::Uuid(); r.gains.clear(); r.fixIn = r.fixOut = r.snipIn = r.snipOut = false; r.normaliseIn = false; r.waiting = {};
                    r.srcIn += sr; r.srcOut = juce::jmin (r.srcOut, r.srcIn + 3 * sr);
                    e->overdubs.clear();
                    if (r.srcOut > r.srcIn) e->addOverdub (r, 6 * sr);
                }
                if (app.showEdit) app.showEdit (edit);
                juce::Timer::callAfterDelay (700, [] { if (auto* c = findEditWindow()) c->checkStep ("overdub"); });
            });
            // 4.2.17: long fades - the final fade-out over the last 60 % of the edit and the opening fade-in over its first fifth, across the fx
            // joins made above (the white slopes over the banners, the tints down the tracks)
            add ("editwindow-longfade", [this, edit]
            {
                fxJoins (edit, true);
                if (auto* e = app.project.findEdit (edit); e != nullptr && e->sampleRate > 0.0)
                {
                    const double len = (double) e->lengthSamples() / e->sampleRate;
                    e->setEdgeFadeLength (true, len * 0.6); e->setEdgeFadeLength (false, len * 0.2);
                }
                if (app.showEdit) app.showEdit (edit);
            });
            // 4.2.20: a join as in the user's edit - the piece after it begins 0.3 s after the piece before ends, its fade-in drawn back to lie on
            // the other's fade-out - and then any change: the join is committed (EditDef::commitJoin), and the edit window draws no gap. In the log.
            add ("editwindow-gapjoin", [this, edit]
            {
                fxJoins (edit, true);
                if (auto* e = app.project.findEdit (edit); e != nullptr && e->regions.size() >= 2 && e->sampleRate > 0.0)
                {
                    e->regions[0].fixOut = false; e->regions[1].fixIn = false;                     // (the first join an ordinary edit point; the others stay as fxJoins made them, for the scenes after this one)
                    const auto gap = (juce::int64) std::llround (0.3 * e->sampleRate);
                    for (size_t i = 1; i < e->regions.size(); ++i) e->regions[i].startSample += gap;
                    auto& a = e->regions[0]; auto& b = e->regions[1];
                    a.outStart = -0.015; a.outEnd = 0.015; b.inStart = -0.3 - 0.015; b.inEnd = -0.3 + 0.015;
                    const double before = e->joinGapSeconds (1) * 1000.0; const bool meets = e->soundMeets (1);
                    const auto lies = b.startSample - b.srcIn;
                    app.project.changed();
                    const double after = e->joinGapSeconds (1) * 1000.0;
                    juce::Logger::writeToLog ("check: gap join - " + juce::String (before, 1) + " ms between the two pieces, their fades " + (meets ? "meet" : "do NOT meet") + "; after a change "
                                              + juce::String (after, 1) + " ms between them, the audio " + (e->regions[1].startSample - e->regions[1].srcIn == lies ? "where it was" : "MOVED") + ": "
                                              + (meets && before > 299.0 && after == 0.0 && e->regions[1].startSample - e->regions[1].srcIn == lies ? "as it should be" : "WRONG"));
                }
                if (app.showEdit) app.showEdit (edit);
            });
            // 3.87.0: the ReHarmoniSer's Section ReFinement with two made-up voices found - named by their tracks, the target said in full - and then
            // with the wide one ticked, so the warning and its button show (the Loop button is pressed only to have the window looked at again, once
            // the audio is in)
            add ("reharmoniser-voices", [this, edit, M]
                 {
                     mark (edit); fixtools::reharmoniserEdit (app, edit, M);
                     juce::Timer::callAfterDelay (1200, [] { if (auto* c = findReharmoniser()) c->checkStep ("voices"); });
                 }, { "Loop" });
            add ("reharmoniser-voices-steer", [this, edit, M]
                 {
                     mark (edit); fixtools::reharmoniserEdit (app, edit, M);
                     juce::Timer::callAfterDelay (1200, [] { if (auto* c = findReharmoniser()) c->checkStep ("voices-steer"); });
                 }, { "Loop" });
            // 3.85.0: "Import a take list", with the made-up list of the tests. So that the picture has rows of every kind, the first take
            // window is given the name of one of the list's pieces and bars for one of its takes that the list would replace. Last of all.
            // 4.2.21: the channels in the picture. ReTouch: its own check (RepairDialog::checkStep "channels") takes the choice through a fix, Undo,
            // Redo and Show before, each picture compared with one made afresh - in the log. Noise mode: opened with the first track left out
            // (as if kept with the project), then its picture built from one track, from both, from one again. The ReHarmoniSer: opened with the
            // second channel hidden - it is not analysed until it is shown. And the list itself, drawn with 5 and with 48 made-up tracks.
            add ("retouch-channels", [this, edit, M]
            {
                app.project.windowBounds.erase ("picturechannels:off");
                mark (edit); fixtools::repairEdit (app, edit, M);
                juce::Timer::callAfterDelay (900, [] { if (auto* c = findRepair()) c->checkStep ("channels"); });
                juce::Timer::callAfterDelay (3200, [this]
                {
                    const auto it = app.project.windowBounds.find ("picturechannels:off");
                    const int n = it != app.project.windowBounds.end() ? (int) picchan::ids (it->second).size() : 0;
                    juce::Logger::writeToLog ("check: channels - kept with the project: " + juce::String (n) + " track(s) left out: " + (n == 1 ? "as it should be" : "WRONG"));
                });
            }, { "Loop", "Loop" });
            add ("noisemode-channels", [this, edit, M]
            {
                app.project.windowBounds.erase ("picturechannels:off");
                if (auto* e = app.project.findEdit (edit); e != nullptr && ! e->regions.empty() && ! e->regions.front().files.empty())
                    app.project.windowBounds["picturechannels:off"] = e->regions.front().files.front().trackId.toString();
                mark (edit); fixtools::noiseModeEdit (app, edit, M);
                juce::Timer::callAfterDelay (900, [] { if (auto* c = findJobDialog()) c->checkStep ("channels"); });
            }, { "Loop", "Loop" });
            add ("reharmoniser-see", [this, edit, M]
            {
                app.project.windowBounds.erase ("seemixer:alone"); app.project.windowBounds.erase ("seemixer:hidden");
                if (auto* e = app.project.findEdit (edit); e != nullptr && ! e->regions.empty() && e->regions.front().files.size() >= 2)
                    app.project.windowBounds["seemixer:hidden"] = e->regions.front().files[1].trackId.toString() + ":0";
                mark (edit); fixtools::reharmoniserEdit (app, edit, M);
                juce::Timer::callAfterDelay (600, [] { if (auto* c = findReharmoniser()) c->checkStep ("see"); });
                juce::Timer::callAfterDelay (4200, [this]
                {
                    const bool none = app.project.windowBounds.count ("seemixer:hidden") == 0 && app.project.windowBounds.count ("seemixer:alone") == 0;
                    juce::Logger::writeToLog (juce::String ("check: see mixer - kept with the project after Show all: ") + (none ? "nothing hidden, nothing alone: as it should be" : "something still kept: WRONG"));
                });
            }, { "See mixer", "See mixer", "See mixer" });
            // 4.8.0: the Exports window's Levels page with previews to measure. Every ticked piece gets a preview of its own length (five
            // minutes at the most) filled with notes at a loudness of its own, kept as its up-to-date render; the first two pieces get a
            // level of their own. Looked at twice: the second time the measuring is done.
            add ("levels", [this]
            {
                auto& md = app.project.mastering;
                RenderParams rp;
                // (the project of the check has no output to render and one edit: it gets an Ext bus, and two more edits made of the first one's pieces)
                if (makeRenderParams (app.project, md, rp).isNotEmpty()) app.project.addBus ("Out", true);
                {
                    const EditDef* first = nullptr; int filled = 0;
                    for (auto& e : app.project.edits) if (e != nullptr && ! e->isEmpty()) { if (first == nullptr) first = e.get(); ++filled; }
                    if (first != nullptr && filled < 3)
                    {
                        const auto regions = first->regions; const auto window = first->windowId; const double rate = first->sampleRate;
                        for (int k = filled; k < 3; ++k)
                        {
                            auto& e = app.project.addEdit ("Edit " + juce::String (k + 1), window);
                            e.sampleRate = rate;
                            for (size_t i = 0; i < regions.size() && (k == 1 || i == 0); ++i) { auto r = regions[i]; r.id = juce::Uuid(); r.gains.clear(); r.waiting = {}; e.insertRegion (r); }
                        }
                    }
                }
                app.project.changed();
                md.sync (app.project.edits);
                if (makeRenderParams (app.project, md, rp).isEmpty())
                {
                    MasterRenders store (MasterRenders::folderFor (app.project));
                    store.folder().createDirectory();
                    int k = 0;
                    for (auto& it : md.items)
                    {
                        auto* e = app.project.findEdit (it.editId);
                        if (e == nullptr || e->isEmpty() || ! it.include) continue;
                        const double rate = e->sampleRate > 0.0 ? e->sampleRate : 48000.0;
                        const juce::int64 frames = juce::jlimit ((juce::int64) rate, (juce::int64) (300.0 * rate), masterLengthSamples (*e, md.tailSeconds));
                        const auto f = store.tempFile (e->id);
                        f.deleteFile();
                        {
                            std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
                            auto w = os != nullptr ? juce::WavAudioFormat().createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (32)
                                                                                                     .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint)) : nullptr;
                            const double amp = 0.12 + 0.2 * (double) ((k * 5) % 4);
                            juce::AudioBuffer<float> b (2, (int) rate);
                            for (juce::int64 pos = 0; w != nullptr && pos < frames; pos += b.getNumSamples())
                            {
                                const int n = (int) juce::jmin ((juce::int64) b.getNumSamples(), frames - pos);
                                for (int i = 0; i < n; ++i)
                                {
                                    const double t = (double) (pos + i) / rate, note = std::floor (t / 1.7), in = t - note * 1.7;
                                    const double hz = 110.0 * std::pow (2.0, std::fmod (note * 7.0 + (double) k * 3.0, 24.0) / 12.0);
                                    const double env = std::exp (-in * 1.4) * (0.35 + 0.65 * std::abs (std::sin (t * 0.11 + (double) k))) * amp;
                                    b.setSample (0, i, (float) (env * (0.8 * std::sin (6.283185307 * hz * t) + 0.25 * std::sin (6.283185307 * hz * 3.01 * t))));
                                    b.setSample (1, i, (float) (env * (0.7 * std::sin (6.283185307 * hz * t + 0.9) + 0.3 * std::sin (6.283185307 * hz * 2.0 * t))));
                                }
                                w->writeFromAudioSampleBuffer (b, 0, n);
                            }
                        }
                        store.commit (e->id, masterRenderFingerprint (app.project, *e, rp), rate, frames, f);
                        it.levelDb = k == 0 ? -1.5f : k == 1 ? 2.0f : 0.0f;
                        ++k;
                    }
                    juce::Logger::writeToLog ("check: levels - " + juce::String (k) + " piece(s) given a preview to measure");
                }
                if (app.showMastering) app.showMastering();
            }, { "Levels", "Levels" });
            add ("channels-panel", [this]
            {
                for (int count : { 5, 48 })
                {
                    juce::StringArray names; std::vector<char> on;
                    static const char* const kNames[] = { "Flute", "Oboe", "Clarinet", "Bassoon", "Horn", "Trumpet", "Trombone", "Timpani", "Harp", "Violin 1", "Violin 2", "Viola", "Cello", "Bass", "Choir L", "Choir R" };
                    for (int i = 0; i < count; ++i) { names.add (juce::String (kNames[i % 16]) + (i >= 16 ? " " + juce::String (i / 16 + 1) : juce::String())); on.push_back ((char) (i % 3 == 1 || count == 5 ? 1 : 0)); }
                    if (count == 5) on[3] = 0;
                    fixtools::PictureChannelsPanel panel (names, on);
                    juce::Component back; back.setSize (panel.getWidth() + 24, panel.getHeight() + 24); back.setOpaque (false);
                    panel.setLookAndFeel (&main.getLookAndFeel());
                    back.addAndMakeVisible (panel); panel.setTopLeftPosition (12, 12);
                    juce::Image img (juce::Image::ARGB, back.getWidth(), back.getHeight(), true);
                    { juce::Graphics g (img); g.fillAll (theme::panel); back.paintEntireComponent (g, true); }
                    const auto f = out.getChildFile ("channels-panel-" + juce::String (count) + ".png"); f.deleteFile();
                    if (auto os = f.createOutputStream()) { juce::PNGImageFormat png; png.writeImageToStream (img, *os); }
                    panel.setLookAndFeel (nullptr);
                }
            });
            // 4.2.22: a track's name line and its meter either side of the middle of its box, and the solid line between tracks. The boxes drawn
            // at a row of heights (track-heads.png: with the meter; with the edit window's lane label), then both windows with tall rows - each
            // checks where the lines stand and that a click on the M takes where it is drawn and not where it used to be (in the log).
            add ("track-heads", [this]
            {
                const int heights[] = { 14, 22, 30, 44, 51, 56, 70, 100, 150, 210 };
                const int W = 190, pad = 12;
                int total = 0; for (int h : heights) total = juce::jmax (total, h);
                juce::Image img (juce::Image::ARGB, (W + pad) * (int) std::size (heights) + pad, (total + 30) * 2 + 40, true);
                juce::Graphics g (img); g.fillAll (juce::Colour (0xff14181d));
                g.setFont (juce::FontOptions (11.0f));
                for (int pass = 0; pass < 2; ++pass)                             // 0: with the meter; 1: with the lane's label line
                    for (int k = 0; k < (int) std::size (heights); ++k)
                    {
                        const int h = heights[k], x = pad + k * (W + pad), y0 = 22 + pass * (total + 36);
                        g.setColour (juce::Colours::white.withAlpha (0.7f)); g.drawText (juce::String (h) + (pass == 0 ? " px, meter" : " px, lane label"), x, y0 - 16, W, 14, juce::Justification::centredLeft);
                        for (int rowN = 0; rowN < (h <= 70 ? 2 : 1); ++rowN)
                        {
                            const int top = y0 + rowN * h;
                            if (top + h > y0 + total) break;
                            const auto tc = rowN == 0 ? juce::Colour (0xff3d8bd4) : juce::Colour (0xffd4873d);
                            juce::Rectangle<int> r (x, top, W, h);
                            g.setColour (theme::panel); g.fillRect (r); g.setColour (tc.withAlpha (0.20f)); g.fillRect (r); g.setColour (tc); g.fillRect (r.removeFromLeft (6));
                            const auto H = trackhead::row (x, top, W, h, pass == 0 ? 32 : 0, pass == 0, 6, pass == 0 ? 0 : 18);
                            trackhead::paintName (g, H.name, rowN == 0 ? "Clarinet 1" : "Clarinet 2");
                            trackhead::paintMute (g, H.mute, false, H.letters); trackhead::paintSolo (g, H.solo, rowN == 1, H.letters);
                            if (pass == 0) { trackhead::paintMeterBar (g, trackhead::meterBar (H.meter, 0, 1), -14.0f, -9.0f); trackhead::paintArm (g, H.right, rowN == 0, H.rightLetters); }
                            else { g.setColour (theme::border); g.drawRoundedRectangle (H.under.withTrimmedRight (50).toFloat(), 3.0f, 1.0f); }
                            g.setColour (juce::Colours::red.withAlpha (0.35f)); g.fillRect (x + W - 3, top + h / 2, 3, 1);          // (the middle of the box)
                            trackhead::paintDivider (g, x, top + h, W, h);
                        }
                    }
                const auto f = out.getChildFile ("track-heads.png"); f.deleteFile();
                if (auto os = f.createOutputStream()) { juce::PNGImageFormat png; png.writeImageToStream (img, *os); }
            });
            add ("takewindow-heads", [this, take]
            {
                if (app.showTakeWindow) app.showTakeWindow (take);
                juce::Timer::callAfterDelay (700, [] { if (auto* w = findTakeWindow()) w->checkStep ("heads"); });
            });
            add ("editwindow-heads", [this, edit]
            {
                if (app.showEdit) app.showEdit (edit);
                juce::Timer::callAfterDelay (700, [] { if (auto* w = findEditWindow()) w->checkStep ("heads"); });
            });
            add ("editwindow-heads-lanes", [this, edit]
            {
                if (app.showEdit) app.showEdit (edit);
                juce::Timer::callAfterDelay (700, [] { if (auto* w = findEditWindow()) w->checkStep ("heads-lanes"); });
                juce::Timer::callAfterDelay (6000, [this, edit] { if (auto* e = app.project.findEdit (edit)) e->automationOn = false; });       // (the lanes away again, for the scenes after this one)
            });
            // 4.2.23: WaveColour is each window's own - the edit window's switched on (the take window's stays off), then the other way round, read
            // from the two windows' rainbow buttons. The Trim window's waveforms at a fixed size, and its Waves + / - buttons. And the main
            // thread's part of Space's quick stop (the watcher itself is Windows' - and nothing plays here).
            add ("wavecolour-windows", [this, take, edit]
            {
                if (app.showTakeWindow) app.showTakeWindow (take);
                if (app.showEdit) app.showEdit (edit);
                app.setWaveColourOn (take, false); app.setWaveColourOn (edit, true);
                auto lit = [] (juce::Component* w) -> int
                {
                    std::function<RainbowButton* (juce::Component&)> in = [&] (juce::Component& c) -> RainbowButton*
                    {
                        if (auto* b = dynamic_cast<RainbowButton*> (&c)) return b;
                        for (auto* k : c.getChildren()) if (auto* b = in (*k)) return b;
                        return nullptr;
                    };
                    auto* b = w != nullptr ? in (*w) : nullptr;
                    return b == nullptr ? -1 : b->getToggleState() ? 1 : 0;
                };
                juce::Timer::callAfterDelay (700, [this, take, edit, lit]
                {
                    const int e1 = lit (findEditWindow()), t1 = lit (findTakeWindow());
                    const bool any1 = app.waveColour;
                    app.setWaveColourOn (edit, false); app.setWaveColourOn (take, true);
                    juce::Timer::callAfterDelay (600, [this, take, edit, lit, e1, t1, any1]
                    {
                        const int e2 = lit (findEditWindow()), t2 = lit (findTakeWindow());
                        const bool kept = app.project.windowBounds.count ("wavecolour:" + take.toString()) == 1 && app.project.windowBounds.count ("wavecolour:" + edit.toString()) == 0;
                        app.setWaveColourOn (take, false);
                        const bool ok = e1 == 1 && t1 == 0 && e2 == 0 && t2 == 1 && any1 && kept && ! app.waveColour;
                        juce::Logger::writeToLog (juce::String ("check: wavecolour - the edit window's on: its button ") + (e1 == 1 ? "lit" : "NOT lit") + ", the take window's " + (t1 == 0 ? "dark" : "NOT dark")
                                                  + "; then the take window's on and the edit window's off: " + (t2 == 1 && e2 == 0 ? "the other way round" : "NOT the other way round")
                                                  + "; kept with the project for the take window alone: " + (kept ? "yes" : "NO") + (ok ? ": as it should be" : ": WRONG"));
                    });
                });
            });
            if (! region.isNull()) add ("trim-waves", [this, edit]
            {
                fxJoins (edit, true);
                if (auto* e = app.project.findEdit (edit); e != nullptr && e->regions.size() >= 2 && app.showTrim) app.showTrim (edit, e->regions[1].id, false);
                juce::Timer::callAfterDelay (700, [] { if (auto* c = findTrim()) c->checkStep ("waves"); });
            }, { "Loop" });
            add ("space-quickstop", [this] { juce::Logger::writeToLog (app.checkQuickStopFinish()); });
            // 4.2.32 (the whole-program check: "use less processing power for the same result"): what the program costs while NOTHING happens -
            // a take window, an edit window and a mixer open, nothing playing, nobody touching it. The processor time the whole program (every
            // thread) uses over 20 s is written to the log, so a change can be measured against the build before it. (FIT_ONLY=idle.)
            // 4.2.33 (the whole-program check, saving): while a backup newer than the project waits for the person's answer, no automatic save may
            // write into the backup folder - the first of a session clears it. A copy of the project is given a newer backup by hand (the
            // project's own file, a window file that only the backup has, and a window file that is EMPTY - one that cannot be read) and is
            // opened as the program opens a project, and then: (1) from the moment the project is read the hold is on; (2) an automatic save
            // asked for now - as the one after a take is - writes nothing, and the backup's files are as they were; (3) "Open the backup" is
            // pressed: it is refused because of the empty file, the project's file is as it was, the question is asked again with the
            // reason, and the hold is still on; (4) "keep my last save" is answered and the hold lets go; (5) the next automatic save is
            // written. The project the check began with is opened again at the end. (A copy, because opening a project saves the one that is
            // open first, and that save - rightly - clears the open project's own backup.)
            add ("backup-held", [this]
            {
                auto& p = app.project;
                const auto orig = p.projectFile;
                juce::String err; app.saveNow (false, &err, true); app.waitForSaves();
                const auto copyDir = orig.getParentDirectory().getSiblingFile (orig.getParentDirectory().getFileName() + " backup-held");
                copyDir.deleteRecursively();
                const bool copied = orig.getParentDirectory().copyDirectoryTo (copyDir);
                const auto file = copyDir.getChildFile (orig.getFileName());
                const auto bDir = copyDir.getChildFile (td::Project::kBackupFolderName);
                const auto b = bDir.getChildFile (file.getFileName());
                const auto only = bDir.getChildFile ("Edit Windows").getChildFile ("only in the backup.fmedit");
                const auto empty = bDir.getChildFile ("Edit Windows").getChildFile ("cut off.fmedit");
                bDir.deleteRecursively(); only.getParentDirectory().createDirectory();
                juce::Thread::sleep (1100);                                  // (a file time a whole second after the project's)
                const bool made = copied && b.replaceWithText (file.loadFileAsString()) && only.replaceWithText ("{}") && empty.replaceWithText ("");
                const auto bWas = b.loadFileAsString(), fileWas = file.loadFileAsString();
                const bool opened = app.openProject (file);
                const bool heldAtOnce = app.backupAwaitsAnswer();
                p.markDirty();
                app.saveNow (true);
                // answers the backup's question with the given button (1 = "Open the backup", 0 = the last button, "keep my last save") and every other box with 0
                auto answer = [] (int button)
                {
                    int questions = 0;
                    for (int i = juce::ModalComponentManager::getInstance()->getNumModalComponents(); --i >= 0;)
                        if (auto* c = juce::ModalComponentManager::getInstance()->getModalComponent (i))
                        {
                            const bool q = c->getName().containsIgnoreCase ("automatic backup");
                            if (q) ++questions;
                            c->exitModalState (q ? button : 0);
                        }
                    return questions;
                };
                juce::Timer::callAfterDelay (1500, [this, orig, copyDir, file, fileWas, b, only, bWas, made, opened, heldAtOnce, answer]
                {
                    app.waitForSaves();
                    const bool untouched = only.existsAsFile() && b.loadFileAsString() == bWas && app.project.backupDirty.load();
                    const int asked = answer (1);                                               // "Open the backup"
                    juce::Timer::callAfterDelay (800, [this, orig, copyDir, file, fileWas, b, only, bWas, made, opened, heldAtOnce, untouched, asked, answer]
                    {
                        // refused: nothing of the project changed, the backup still there, the question open again, the hold still on
                        const bool refused = file.loadFileAsString() == fileWas && app.project.projectFile == file && only.existsAsFile() && b.loadFileAsString() == bWas
                                             && app.backupAwaitsAnswer();
                        const int askedAgain = answer (0);                                       // "Keep my last save"
                        juce::Timer::callAfterDelay (600, [this, orig, copyDir, b, only, made, opened, heldAtOnce, untouched, asked, refused, askedAgain]
                        {
                            const bool letGo = ! app.backupAwaitsAnswer();
                            app.project.markDirty();
                            app.saveNow (true);
                            juce::Timer::callAfterDelay (1500, [this, orig, copyDir, b, only, made, opened, heldAtOnce, untouched, asked, refused, askedAgain, letGo]
                            {
                                app.waitForSaves();
                                const bool writtenAfter = b.existsAsFile() && ! only.existsAsFile();
                                const bool ok = made && opened && heldAtOnce && untouched && asked == 1 && refused && askedAgain == 1 && letGo && writtenAfter;
                                juce::Logger::writeToLog (juce::String ("check: backup-held - a newer backup made by hand: ") + (made ? "yes" : "NO") + "; the project opened: " + (opened ? "yes" : "NO")
                                                          + "; automatic saves held from the moment it was read: " + (heldAtOnce ? "yes" : "NO")
                                                          + "; an automatic save asked for while the question was open left the backup as it was: " + (untouched ? "yes" : "NO")
                                                          + "; the question was there (" + juce::String (asked) + ") and \"Open the backup\", with a file of the backup that cannot be read, changed nothing and kept the hold: " + (refused ? "yes" : "NO")
                                                          + "; the question was asked again (" + juce::String (askedAgain) + "), answered, and the hold let go: " + (letGo ? "yes" : "NO")
                                                          + "; the next automatic save was written: " + (writtenAfter ? "yes" : "NO") + " - " + (ok ? "as it should be" : "WRONG"));
                                app.project.forgetBackup();
                                app.openProject (orig);
                                copyDir.deleteRecursively();
                            });
                        });
                    });
                });
            }, {}, false, 9000);
            // 4.2.34 (the whole-program check, files that leave and come back): a part sent to a linked program, saved there, and brought back by
            // the once-a-second watcher - the whole way, with real files (linkedProgramScene; in the log). On its own: FIT_ONLY=linked-program.
            add ("linked-program", [this, edit] { linkedProgramScene (edit); }, {}, false, 17000);
            add ("idle", [this, take, edit, mixer]
            {
                if (app.showTakeWindow) app.showTakeWindow (take);
                if (app.showEdit) app.showEdit (edit);
                if (app.showMixer) app.showMixer (mixer);
                juce::Timer::callAfterDelay (5000, []
                {
                    const auto c0 = std::clock(); const double t0 = juce::Time::getMillisecondCounterHiRes();
                    juce::Timer::callAfterDelay (20000, [c0, t0]
                    {
                        const double cpuMs = 1000.0 * (double) (std::clock() - c0) / (double) CLOCKS_PER_SEC, wallMs = juce::Time::getMillisecondCounterHiRes() - t0;
                        juce::Logger::writeToLog ("check: idle - with a take window, an edit window and a mixer open and nothing happening, the whole program used "
                                                  + juce::String (cpuMs, 0) + " ms of processor time in " + juce::String (wallMs / 1000.0, 1) + " s ("
                                                  + juce::String (100.0 * cpuMs / juce::jmax (1.0, wallMs), 2) + " % of one core)");
                    });
                });
            }, {}, false, 27000);
            // 4.2.39 (the whole-program check, snappiness): what the playing line costs to draw in the take window and in the edit window - the
            // two thin strips it leaves and moves to, at every refresh of the screen while something plays (checkLineCost in each; in the log)
            add ("line-cost", [this, take, edit]
            {
                if (app.showTakeWindow) app.showTakeWindow (take);
                if (app.showEdit) app.showEdit (edit);
                juce::Timer::callAfterDelay (2500, [] { if (auto* c = findTakeWindow()) c->checkStep ("line-cost"); });
                juce::Timer::callAfterDelay (7000, [] { if (auto* w = findEditWindow()) w->checkStep ("line-cost"); });
            }, {}, false, 12500);
            // 4.2.39: a part of the edit's timeline drawn again looks exactly as it does in a drawing of the whole (EditTimeline::checkStripsMatch)
            add ("strips-match", [this, edit]
            {
                if (app.showEdit) app.showEdit (edit);
                juce::Timer::callAfterDelay (2500, [] { if (auto* w = findEditWindow()) w->checkStep ("strips-match"); });
            }, {}, false, 6000);
            // 4.2.39 (the whole-program check, snappiness and a long session): a session of changes with a take window, an edit window and a mixer
            // open - looking for memory that grows and for changes that get slower as it goes on (soakScene; in the log). Only when asked for by name
            // (FIT_ONLY=soak): it runs for FIT_SOAK_SECONDS (180 unless given), which the whole check has no time for.
            if (juce::StringArray::fromTokens (juce::SystemStats::getEnvironmentVariable ("FIT_ONLY", {}), ",", "").contains ("soak"))
                add ("soak", [this, take, edit, mixer] { soakScene (take, edit, mixer); }, {}, false, soakSeconds() * 1000 + 8000);
            // 4.2.24: the Trim window's two stream buttons and its shuttle dial (TrimComponent::checkStep "dial")
            if (! region.isNull()) add ("trim-dial", [this, edit]
            {
                fxJoins (edit, true);
                if (auto* e = app.project.findEdit (edit); e != nullptr && e->regions.size() >= 2 && app.showTrim) app.showTrim (edit, e->regions[1].id, false);
                juce::Timer::callAfterDelay (700, [] { if (auto* c = findTrim()) c->checkStep ("dial"); });
            });
            // 4.2.24: the edit window is locked while its Trim window is open (the veil takes the mouse, the keys are refused, the project's Ctrl+Z is
            // the Trim window's) - the picture shows the two together - and, in the scene after it, free again once the Trim window has closed
            if (! region.isNull()) add ("trim-lock", [this, edit]
            {
                fxJoins (edit, true);
                if (app.showEdit) app.showEdit (edit);
                if (auto* e = app.project.findEdit (edit); e != nullptr && e->regions.size() >= 2 && app.showTrim) app.showTrim (edit, e->regions[1].id, false);
                juce::Timer::callAfterDelay (700, [this, edit]
                {
                    auto* w = findEditWindow(); auto* e = app.project.findEdit (edit);
                    const bool held = app.editHeldByTrim (edit), veiled = w != nullptr && w->checkLocked();
                    const auto hash = e != nullptr ? td::Project::undoHash (*e) : 0;
                    const size_t pieces = e != nullptr ? e->regions.size() : 0;
                    bool keys = w != nullptr;
                    if (w != nullptr) for (int k : { (int) juce::KeyPress::deleteKey, (int) 't', (int) 'g', (int) '5' }) keys = w->keyPressed (juce::KeyPress (k, juce::ModifierKeys(), (juce::juce_wchar) (k < 128 ? k : 0))) && keys;
                    e = app.project.findEdit (edit);
                    const bool same = e != nullptr && td::Project::undoHash (*e) == hash && e->regions.size() == pieces;
                    juce::Logger::writeToLog (juce::String ("check: trim lock - with its Trim window open the edit window is held: ") + (held ? "yes" : "NO") + "; the veil is over all of it and takes the mouse: "
                                              + (veiled ? "yes" : "NO") + "; Delete, T, G and 5 pressed in it are refused and the edit is as it was: " + (keys && same ? "yes" : "NO")
                                              + (held && veiled && keys && same ? ": as it should be" : ": WRONG"));
                });
            });
            if (! region.isNull()) add ("trim-unlock", [this, edit]
            {
                fxJoins (edit, true);
                if (app.showEdit) app.showEdit (edit);
                if (auto* e = app.project.findEdit (edit); e != nullptr && e->regions.size() >= 2 && app.showTrim) app.showTrim (edit, e->regions[1].id, false);
                juce::Timer::callAfterDelay (500, [this, edit]
                {
                    const bool was = app.editHeldByTrim (edit);
                    if (app.closeTrim) app.closeTrim (edit);
                    juce::Timer::callAfterDelay (600, [this, edit, was]
                    {
                        auto* w = findEditWindow();
                        const bool free = ! app.editHeldByTrim (edit) && w != nullptr && ! w->checkLocked();
                        juce::Logger::writeToLog (juce::String ("check: trim unlock - held while the Trim window was open: ") + (was ? "yes" : "NO") + "; the Trim window closed without Write Back: the edit window is free again: "
                                                  + (free ? "yes" : "NO") + (was && free ? ": as it should be" : ": WRONG"));
                    });
                });
            });
            // 4.2.24: a denoise whose room-tone box lies where one track has no audio leaves that track out and names it (it used to refuse the whole
            // denoise) - the real learning, on the check project's own files: every track; one track's pieces taken away; every track's
            add ("denoise-leftout", [this, edit]
            {
                using namespace td::fixtools;
                auto* e = app.project.findEdit (edit);
                if (e == nullptr || e->regions.empty() || e->sampleRate <= 0.0) { juce::Logger::writeToLog ("check: denoise left out - WRONG: no edit to learn from"); return; }
                const double rate = e->sampleRate, len = e->lengthSeconds();
                const auto tp = buildTrackParts (*e, 0, e->lengthSamples(), {});
                SpectralDenoiseSettings s;
                s.sel.push_back (td::denoise::SelRect { len * 0.25, juce::jmin (len, len * 0.25 + 1.5), 0.0, 1.0e9, true });
                td::AudioJob job;
                std::vector<std::vector<td::denoise::Profile>> all, some, none;
                juce::StringArray left0, left1, left2;
                const auto e0 = learnFileProfiles (tp, s, rate, all, job, &left0);
                auto tp1 = tp; juce::String gone;
                if (tp1.parts.size() >= 2) { gone = tp1.names.back(); tp1.parts.back().clear(); }
                const auto e1 = learnFileProfiles (tp1, s, rate, some, job, &left1);
                auto tp2 = tp; for (auto& p : tp2.parts) p.clear();
                const auto e2 = learnFileProfiles (tp2, s, rate, none, job, &left2);
                const bool whole = e0.isEmpty() && left0.isEmpty() && all.size() == tp.ids.size() && ! all.empty() && ! all.front().empty() && ! all.back().empty();
                const bool one = gone.isNotEmpty() && e1.isEmpty() && left1.size() == 1 && left1[0] == gone && some.size() == tp.ids.size() && some.back().empty() && ! some.front().empty()
                              && denoiseLeftOutText (left1).contains (gone) && denoiseLeftOutText ({}).isEmpty();
                const bool refused = e2.isNotEmpty();
                juce::Logger::writeToLog (juce::String ("check: denoise left out - ") + juce::String ((int) tp.ids.size()) + " tracks, each with audio under the room-tone box: all learned, none left out: "
                                          + (whole ? "yes" : "NO") + "; one track with no audio there: the others learned, that one left out and named in the warning: " + (one ? "yes" : "NO")
                                          + "; no track with any audio there: refused: " + (refused ? "yes" : "NO") + (whole && one && refused ? ": as it should be" : ": WRONG"));
            });
            // 4.2.24: a title in the edit window's name strip stays in view when its piece begins to the left of what is shown (EditTimeline::checkTitle)
            add ("editwindow-title", [this, edit]
            {
                if (app.showEdit) app.showEdit (edit);
                juce::Timer::callAfterDelay (700, [] { if (auto* w = findEditWindow()) w->checkStep ("title"); });
            });
            // 4.2.25: Play band and the consonant's level in the ReTouch window (RepairDialog::checkBandLevel; in the log), left on the Consonants tab
            add ("retouch-band-level", [this, edit, M]
            {
                mark (edit); fixtools::repairEdit (app, edit, M);
                juce::Timer::callAfterDelay (1200, [] { if (auto* c = findRepair()) c->checkStep ("band-level"); });
            });
            // 4.2.26: an Edit's mixer that has not started its plug-ins yet starts them when it is called on - its edit window opening, a click in
            // that window, then its own window opening (AppContext::wakeMixer; in the log). With a stand-in for the plug-in: this machine has none.
            add ("lazy-mixer", [this, edit] { lazyMixerScene (edit); });
            // 4.2.26: the offline tools on an overdub that was clicked, with no marks set - through the edit window's own buttons (in the log: what the
            // buttons are given). ReTouch goes all the way: a fix, Write back, and what became of the overdub - one clip still, where it was, on
            // corrected files, the main line untouched - then Undo fix. The ReHarmoniSer and the Pitch window: as they open on it.
            add ("retouch-overdub", [this, edit] { overdubToolScene (edit, "retouch", true); }, {}, false, 9500);
            add ("reharmoniser-overdub", [this, edit] { overdubToolScene (edit, "reharmoniser", false); });
            add ("pitch-overdub", [this, edit] { overdubToolScene (edit, "pitch", false); });
            // ... and a volume change drawn by hand in the Volume adjustment box (its note, its faders, Back to the plain shape)
            add ("volume-area-drawn", [this, edit]
            {
                if (auto* e = app.project.findEdit (edit); e != nullptr && e->sampleRate > 0.0 && app.project.tracks.size() >= 2)
                {
                    const auto len = e->lengthSamples();
                    e->areas.clear();
                    VolumeArea a; a.id = juce::Uuid(); a.from = len * 3 / 10; a.to = len * 7 / 10; a.fadeIn = a.fadeOut = 0.5;
                    a.setDb (app.project.tracks[0].id, -12.0f); a.setDb (app.project.tracks[1].id, -12.0f);
                    a.makeDrawn (e->sampleRate);
                    a.movePoint (app.project.tracks[0].id, 1, a.from + (a.to - a.from) / 4, -6.0f);
                    e->areas.push_back (a);
                    showVolumeArea (app, edit, a.id);
                }
            });
            // 4.2.25: the points of a volume change - a -12 dB change over the first two tracks, its corners shown on each track's level line and worked
            // on as a hand would: one track's corner dragged, the same with Alt (both tracks), a click on the line (EditTimeline::checkPoints; in the log)
            add ("editwindow-points", [this, edit]
            {
                if (app.showEdit) app.showEdit (edit);
                juce::Timer::callAfterDelay (700, [] { if (auto* w = findEditWindow()) w->checkStep ("points"); });
            });
            add ("takelist", [this]
            {
                if (app.project.takeWindows.empty() || ! app.showTakeList) return;
                auto& w = *app.project.takeWindows.front();
                w.name = "Harbour Lights";
                for (auto& g : w.groups) if (g.number == 2) { g.barIn = 3; g.barOut = 60; }
                app.showTakeList (juce::File (__FILE__).getParentDirectory().getParentDirectory().getParentDirectory().getChildFile ("tests/data/take_list_sample.pdf"));
            });
            // 4.3.0 (the immersive mix: docs/IMMERSIVE.md) - LAST, because it leaves the first edit with an immersive mix. The mix is made
            // (7.1.4) and its mixer opened: the Stereo | Immersive keys, the encoder bus with its "heard as" box; then the room view with the
            // tracks placed about the room, some in the bed; the 3D panner of the first track's output; and the stereo mix loaded again -
            // each step says in the log what the project holds ("check: immersive ...").
            add ("immersive-mixer", [this, edit]
            {
                if (auto* m0 = app.project.mixerOfEdit (edit))        // (the edit's mixer needs a main output to make the encoder bus of: an Ext Bus, the first or a new one)
                {
                    juce::Uuid ext = juce::Uuid::null();
                    for (auto& b : app.project.buses) if (b.external && ext.isNull()) ext = b.id;
                    if (ext.isNull()) { ext = app.project.addBus ("Main", true).id; app.project.syncMixers(); app.project.structureChanged(); }
                    if (auto* st = m0->busFor (ext)) { st->isMain.set (true); if (st->outFirst.load() < 0) st->outFirst.store (0); }
                }
                bool ok = false;
                const auto said = app.generateImmersiveMix (edit, BusFormat::S714, &ok);
                juce::Logger::writeToLog ("check: immersive - made: " + juce::String (ok ? "yes" : "NO") + " - " + said);
                if (auto* m = app.project.mixerOfEdit (edit))
                {
                    int i = 0;
                    for (auto& t : app.project.tracks)
                    {
                        auto* st = m->stripFor (t.id);
                        st->outOn.set (true); st->outDest = juce::Uuid::null();
                        st->outSend.panFollow.set (false);
                        st->outSend.panX.set (-0.8f + 0.4f * (float) (i % 5)); st->outSend.panY.set (1.0f - 0.55f * (float) (i % 4)); st->outSend.panZ.set (0.3f * (float) (i % 4));
                        st->outSend.panSpread.set (i % 4 == 1 ? 0.35f : 0.0f); st->outSend.bed.set (i % 3 == 2);
                        ++i;
                    }
                    app.engine.rebuildPlan();
                    auto* enc = app.project.encoderBus (*m);
                    juce::Logger::writeToLog ("check: immersive - the mixer holds its immersive mix: " + juce::String (m->immersive ? "yes" : "NO") + "; encoder bus: "
                                              + (enc != nullptr ? app.project.nodeName (enc->busId) + ", " + surround::name (app.project.busFormat (*m, enc->busId)) + ", heard as "
                                                                    + immersive::monitorName (app.project.busFormat (*m, enc->busId), immersive::monitorCode (app.project.busFormat (*m, enc->busId), enc->monitor.load()))
                                                                : juce::String ("NONE")) + "; sources feeding it: " + juce::String ((int) app.project.encoderSources (*m).size()));
                    if (app.showMixer) app.showMixer (m->id);
                }
            });
            add ("immersive-room", [this, edit]
            {
                if (auto* m = app.project.mixerOfEdit (edit)) if (app.showMixer) app.showMixer (m->id);
                juce::Timer::callAfterDelay (500, [] { if (auto* c = findMixerWindow()) c->showRoomView(); });
            }, {}, false, 3500);
            add ("immersive-panner", [this, edit]
            {
                auto* m = app.project.mixerOfEdit (edit);
                auto* enc = m != nullptr ? app.project.encoderBus (*m) : nullptr;
                if (enc == nullptr || app.project.tracks.empty()) { juce::Logger::writeToLog ("check: immersive - panner: no encoder bus"); return; }
                const auto& t = app.project.tracks.front();
                auto* st = m->stripFor (t.id);
                st->outSend.panX.set (-0.45f); st->outSend.panY.set (0.3f); st->outSend.panZ.set (0.6f); st->outSend.panSpread.set (0.2f); st->outSend.bed.set (false);
                ImmersivePannerOptions po; po.intoEncoder = true; po.sourceName = t.name;
                auto p = std::make_unique<ImmersivePanner> (st->outSend, app.project.busFormat (*m, enc->busId), t.channelCount(),
                                                            [st] { return std::array<float, 3> { st->pan.get(), st->panL.get(), st->panR.get() }; }, [] {}, std::function<bool()>(), std::move (po));
                juce::DialogWindow::LaunchOptions o;                 // (in the program it is a call-out box on the strip's round key: a window here, so there is a picture of it)
                o.dialogTitle = "The 3D panner";
                o.content.setOwned (p.release());
                o.dialogBackgroundColour = theme::row;
                o.escapeKeyTriggersCloseButton = true; o.useNativeTitleBar = true; o.resizable = false;
                td::fit::launchAsync (o);
            });
            // 4.4.0 (build 2): the page of Dolby's settings in the room view (one layout's trims set by hand, the bed's modes changed), and the mix
            // heard on headphones - the encoder strip's box says so, and the log what the engine was asked for
            add ("immersive-dolby", [this, edit]
            {
                auto* m = app.project.mixerOfEdit (edit);
                if (m == nullptr || app.project.encoderBus (*m) == nullptr) { juce::Logger::writeToLog ("check: immersive - Dolby settings: no encoder bus"); return; }
                m->dolby.downmix51 = immersive::Down51ProLogicIIx;
                auto& t = m->dolby.trims[immersive::Trim51]; t.manual = true; t.surroundDb = -3.0f; t.heightDb = -6.0f; t.listener = 0.25f;
                m->dolby.bedModes[0] = binaural::Near; m->dolby.bedModes[1] = binaural::Near; m->dolby.bedModes[2] = binaural::Near; m->dolby.bedModes[8] = binaural::Far; m->dolby.bedModes[9] = binaural::Far;
                if (! app.project.tracks.empty()) m->stripFor (app.project.tracks.front().id)->outSend.binMode.store (binaural::Near);
                app.engine.rebuildPlan();
                if (app.showMixer) app.showMixer (m->id);
                juce::Timer::callAfterDelay (500, []
                {
                    if (auto* c = findMixerWindow()) c->showRoomView();
                    std::function<RoomView* (juce::Component*)> find = [&find] (juce::Component* c) -> RoomView*
                    {
                        if (c == nullptr) return nullptr;
                        if (auto* r = dynamic_cast<RoomView*> (c)) return r;
                        for (auto* k : c->getChildren()) if (auto* r = find (k)) return r;
                        return nullptr;
                    };
                    RoomView* room = nullptr;
                    for (int i = 0; i < juce::Desktop::getInstance().getNumComponents() && room == nullptr; ++i) room = find (juce::Desktop::getInstance().getComponent (i));
                    if (room != nullptr) room->showPage (true);
                    juce::Logger::writeToLog ("check: immersive - the page of Dolby's settings: " + juce::String (room != nullptr && room->showingSettings() ? "shown" : "NOT FOUND"));
                });
            }, {}, false, 3500);
            add ("immersive-phones", [this, edit]
            {
                auto* m = app.project.mixerOfEdit (edit);
                auto* enc = m != nullptr ? app.project.encoderBus (*m) : nullptr;
                if (enc == nullptr) { juce::Logger::writeToLog ("check: immersive - headphones: no encoder bus"); return; }
                enc->monitor.store (immersive::kMonitorBinaural);
                app.engine.rebuildPlan();
                const auto room = app.project.busFormat (*m, enc->busId);
                juce::Logger::writeToLog ("check: immersive - heard as " + immersive::monitorName (room, immersive::monitorCode (room, enc->monitor.load()))
                                          + "; in the saved project as \"binaural\": " + (juce::JSON::toString (app.project.toVar(), true).removeCharacters (" ").contains ("\"monitor\":\"binaural\"") ? "yes" : "NO"));
                if (app.showMixer) app.showMixer (m->id);
            });
            // 4.9.0: the Atmos tab's pre-flight list, of a project with an immersive mix (an object given a size, so the list has a note of it)
            add ("atmos-preflight", [this, edit]
            {
                if (auto* m = app.project.mixerOfEdit (edit)) if (! app.project.tracks.empty()) m->stripFor (app.project.tracks.front().id)->outSend.panSpread.set (0.5f);
                if (app.showMastering) app.showMastering();
            }, { "Atmos", "Pre-flight list..." });
            add ("immersive-back", [this, edit]
            {
                bool ok = false;
                const auto said = app.setImmersive (edit, false, &ok);
                auto* m = app.project.mixerOfEdit (edit);
                juce::Logger::writeToLog ("check: immersive - stereo mix loaded again: " + juce::String (ok && m != nullptr && ! m->immersive && app.project.encoderBus (*m) == nullptr ? "yes" : "NO")
                                          + "; the immersive one rests: " + juce::String (app.project.hasImmersiveMix (edit) ? "yes" : "NO") + " - " + said);
                if (m != nullptr && app.showMixer) app.showMixer (m->id);
            });
        }
        begin();
    }

private:
    AppContext& app;
    /** 3.72.0: every lane above the tracks folded (LaneFold.h) in the window with this id, for when it opens next (fold false: none). */
    void foldAll (const juce::Uuid& windowId, bool fold = true)
    {
        if (auto* st = app.props.getUserSettings())
        {
            if (fold) st->setValue ("laneFolds_" + windowId.toString(), "markers,feedback,guide,tuning,video,pieces,changes,comments:1,comments:2,comments:3");
            else st->removeValue ("laneFolds_" + windowId.toString());
        }
    }
    /** 3.79.0: the lanes of the window with this id at heights of their own (LaneFold.h: Folds::height), the tuning line shown at +-100 c, for
        when it opens next (tall false: the usual heights). */
    void tallLanes (const juce::Uuid& windowId, bool tall = true)
    {
        if (auto* st = app.props.getUserSettings())
        {
            if (tall) st->setValue ("laneHeights_" + windowId.toString(), "tuning=120,video=130,guide=100");
            else st->removeValue ("laneHeights_" + windowId.toString());
        }
        if (tall) { app.tuningSet.scale = 100; app.tuningShow = true; }     // (the scale stays for the picture: the next scene puts it back)
    }
    static SpecEditComponent* findIn (juce::Component& c)
    {
        if (auto* s = dynamic_cast<SpecEditComponent*> (&c)) return s;
        for (auto* ch : c.getChildren()) if (auto* s = findIn (*ch)) return s;
        return nullptr;
    }
    static SpecEditComponent* findSpecEdit()
    {
        for (auto* w : windowsNow()) if (auto* s = findIn (*w)) return s;
        return nullptr;
    }
    static MixerComponent* findMixerWindow()
    {
        std::function<MixerComponent* (juce::Component&)> in = [&] (juce::Component& c) -> MixerComponent*
        {
            if (auto* e = dynamic_cast<MixerComponent*> (&c)) return e;
            for (auto* k : c.getChildren()) if (auto* e = in (*k)) return e;
            return nullptr;
        };
        for (auto* w : windowsNow()) if (auto* e = in (*w)) return e;
        return nullptr;
    }
    static TrimComponent* findTrim()
    {
        std::function<TrimComponent* (juce::Component&)> in = [&] (juce::Component& c) -> TrimComponent*
        {
            if (auto* e = dynamic_cast<TrimComponent*> (&c)) return e;
            for (auto* k : c.getChildren()) if (auto* e = in (*k)) return e;
            return nullptr;
        };
        for (auto* w : windowsNow()) if (auto* e = in (*w)) return e;
        return nullptr;
    }
    static EditWindowComponent* findEditWindow()
    {
        std::function<EditWindowComponent* (juce::Component&)> in = [&] (juce::Component& c) -> EditWindowComponent*
        {
            if (auto* e = dynamic_cast<EditWindowComponent*> (&c)) return e;
            for (auto* k : c.getChildren()) if (auto* e = in (*k)) return e;
            return nullptr;
        };
        for (auto* w : windowsNow()) if (auto* e = in (*w)) return e;
        return nullptr;
    }
    static TakeWindowComponent* findTakeWindow()
    {
        std::function<TakeWindowComponent* (juce::Component&)> in = [&] (juce::Component& c) -> TakeWindowComponent*
        {
            if (auto* e = dynamic_cast<TakeWindowComponent*> (&c)) return e;
            for (auto* k : c.getChildren()) if (auto* e = in (*k)) return e;
            return nullptr;
        };
        for (auto* w : windowsNow()) if (auto* e = in (*w)) return e;
        return nullptr;
    }
    static VersionsComponent* findVersionsWindow()
    {
        std::function<VersionsComponent* (juce::Component&)> in = [&] (juce::Component& c) -> VersionsComponent*
        {
            if (auto* e = dynamic_cast<VersionsComponent*> (&c)) return e;
            for (auto* k : c.getChildren()) if (auto* e = in (*k)) return e;
            return nullptr;
        };
        for (auto* w : windowsNow()) if (auto* e = in (*w)) return e;
        return nullptr;
    }
    static fixtools::RepairDialog* findRepair()
    {
        std::function<fixtools::RepairDialog* (juce::Component&)> in = [&] (juce::Component& c) -> fixtools::RepairDialog*
        {
            if (auto* e = dynamic_cast<fixtools::RepairDialog*> (&c)) return e;
            for (auto* k : c.getChildren()) if (auto* e = in (*k)) return e;
            return nullptr;
        };
        for (auto* w : windowsNow()) if (auto* e = in (*w)) return e;
        return nullptr;
    }
    static fixtools::JobDialogBase* findJobDialog()                      // (4.2.21: any of the job windows - Noise mode's class is not in a header)
    {
        std::function<fixtools::JobDialogBase* (juce::Component&)> in = [&] (juce::Component& c) -> fixtools::JobDialogBase*
        {
            if (auto* e = dynamic_cast<fixtools::JobDialogBase*> (&c)) return e;
            for (auto* k : c.getChildren()) if (auto* e = in (*k)) return e;
            return nullptr;
        };
        for (auto* w : windowsNow()) if (auto* e = in (*w)) return e;
        return nullptr;
    }
    static rehar::ReHarmoniserEditor* findReharmoniser()
    {
        std::function<rehar::ReHarmoniserEditor* (juce::Component&)> in = [&] (juce::Component& c) -> rehar::ReHarmoniserEditor*
        {
            if (auto* e = dynamic_cast<rehar::ReHarmoniserEditor*> (&c)) return e;
            for (auto* k : c.getChildren()) if (auto* e = in (*k)) return e;
            return nullptr;
        };
        for (auto* w : windowsNow()) if (auto* e = in (*w)) return e;
        return nullptr;
    }
    /** 3.74.0: the piece's render (made by the scene before) filled with a sound to measure - notes that swell and die away, different on the
        two sides, with a few clipped crests - so the Spectrogram Editing window is looked at with figures and meters in it, whatever the
        project's own mixer lets through. */
    void soundInRender (const juce::Uuid& edit)
    {
        const auto dir = MasterRenders::folderFor (app.project);
        for (auto& f : dir.findChildFiles (juce::File::findFiles, false, edit.toString() + "-*.wav"))
        {
            juce::AudioFormatManager fm; fm.registerBasicFormats();
            double rate = 48000.0; juce::int64 frames = 48000 * 20;
            { std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f)); if (r != nullptr) { rate = r->sampleRate; frames = r->lengthInSamples; } }
            juce::AudioBuffer<float> b (2, (int) frames);
            juce::Random rnd (7);
            for (int i = 0; i < (int) frames; ++i)
            {
                const double t = (double) i / rate, note = std::floor (t / 1.7), in = t - note * 1.7;
                const double hz = 110.0 * std::pow (2.0, std::fmod (note * 7.0, 24.0) / 12.0), env = std::exp (-in * 1.4) * (0.25 + 0.75 * std::abs (std::sin (t * 0.23)));
                const double l = env * (0.8 * std::sin (6.283185307 * hz * t) + 0.25 * std::sin (6.283185307 * hz * 3.01 * t) + 0.04 * (rnd.nextDouble() - 0.5));
                const double r = env * (0.7 * std::sin (6.283185307 * hz * t + 0.9) + 0.3 * std::sin (6.283185307 * hz * 2.0 * t) + 0.04 * (rnd.nextDouble() - 0.5));
                b.setSample (0, i, (float) juce::jlimit (-1.0, 1.0, l * 1.25)); b.setSample (1, i, (float) juce::jlimit (-1.0, 1.0, r * 1.1));
            }
            f.deleteFile();
            if (auto out = f.createOutputStream())
                if (std::unique_ptr<juce::AudioFormatWriter> w { juce::WavAudioFormat().createWriterFor (out.release(), rate, 2, 32, {}, 0) })
                    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
    }
    /** 3.72.0: the edit frozen as Edit 1, with a listener's comment on it, and compared with (once). */
    void freezeOnce (const juce::Uuid& edit)
    {
        auto* e = app.project.findEdit (edit);
        if (e == nullptr || ! e->versions.empty()) return;
        FeedbackNote n; n.key = "fit-check-1"; n.who = "Fit check"; n.text = "A comment"; n.bar = "bar 3"; n.seconds = 4.0;
        e->feedback.push_back (n);
        e->showFeedback = true;
        e->compareWith = editversions::freeze (*e, {});
        app.project.refreshCommentsCopy (*e);
    }
    /** Marks 1 and 2 on a part of the edit's first piece (the tools work on the marked part). */
    /** 3.84.0: two joins as an offline fix leaves them - the edit's longest piece cut a third and two thirds along, the middle named as a fix
        names it - and the edit's "fx" key lit or not. */
    void fxJoins (const juce::Uuid& edit, bool show)
    {
        auto* e = app.project.findEdit (edit);
        if (e == nullptr || e->regions.empty()) return;
        bool has = false;
        for (int k = 1; k < (int) e->regions.size(); ++k) has = has || (e->isFixJoin (k) && ! e->isSnipJoin (k));
        if (! has)
        {
            int i = 0;
            for (int k = 1; k < (int) e->regions.size(); ++k) if (e->regions[(size_t) k].length() > e->regions[(size_t) i].length()) i = k;
            const auto len = e->regions[(size_t) i].length();
            if (e->splitRegion (i, len * 2 / 3) == i + 1 && e->splitRegion (i, len / 3) == i + 1)
            {
                auto& a = e->regions[(size_t) i]; auto& b = e->regions[(size_t) i + 1]; auto& c = e->regions[(size_t) i + 2];
                a.fixOut = b.fixIn = b.fixOut = c.fixIn = true;
                b.takeName << " (ReTouch)";
            }
        }
        e->showFxJoins = show;
    }
    /** 4.2.28: a plug-in saved on another computer - the search for its file in folders laid out as VST3 folders are (a vendor's folder, a
        bundle with a file of the same name inside it), and what a project is told of one that is not installed, and of one of another kind. */
    void pluginsElsewhere()
    {
        auto note = [] (const juce::String& what, bool ok, const juce::String& detail)
        { juce::Logger::writeToLog ("check: plug-ins elsewhere - " + what + ": " + detail + (ok ? " - as it should be" : " - WRONG")); };
        auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("fit-vst3"); root.deleteRecursively();
        const auto bundle = root.getChildFile ("Vendor").getChildFile ("Check Reverb.vst3");
        bundle.getChildFile ("Contents").getChildFile ("x86_64-win").createDirectory();
        bundle.getChildFile ("Contents").getChildFile ("x86_64-win").getChildFile ("Check Reverb.vst3").create();
        root.getChildFile ("Other.vst3").createDirectory();
        const juce::String saved = "C:\\Program Files\\Common Files\\VST3\\Check Reverb.vst3";
        const auto got = PluginHost::findPluginFile ({ root }, saved);
        note ("found in a vendor's folder", got == bundle.getFullPathName(), got.isEmpty() ? juce::String ("not found") : got.fromFirstOccurrenceOf (root.getFullPathName(), false, false));
        const auto left = PluginHost::findPluginFile ({ root }, saved, juce::StringArray (bundle.getFullPathName()));
        note ("one on the ignored list", left.isEmpty(), left.isEmpty() ? juce::String ("left alone") : "found " + left);
        note ("the file name from a Windows path", PluginHost::savedFileName (saved) == "Check Reverb.vst3", PluginHost::savedFileName (saved));
        auto factory = app.plugins.makeFactory ([] { return 48000.0; }, [] { return 512; });
        auto describe = [] (const juce::String& format, const juce::String& file)
        {
            juce::PluginDescription d; d.name = "Check Missing"; d.pluginFormatName = format; d.fileOrIdentifier = file; d.uniqueId = 12345;
            auto x = d.createXml(); return x != nullptr ? x->toString() : juce::String();
        };
        auto p1 = factory (describe ("VST3", root.getChildFile ("gone").getChildFile ("Check Missing.vst3").getFullPathName()), {});
        note ("one that is not installed", p1 == nullptr && app.plugins.lastFactoryError.startsWith ("it is not installed on this computer"), app.plugins.lastFactoryError.upToFirstOccurrenceOf (":", false, false));
        auto p2 = factory (describe ("AudioUnit", "AudioUnit:Effects/aufx,chck,demo"), {});
        note ("one of another kind", p2 == nullptr && app.plugins.lastFactoryError.contains ("AudioUnit kind"), app.plugins.lastFactoryError);
        root.deleteRecursively();
    }
    /** 4.2.26: an Edit's mixer that is "asleep" (MixerState::asleep: read with its plug-ins kept as saved, not started) is woken by the window of
        its edit opening, and - put to sleep again each time - by what a click in that window asks for, and by its own window opening. What is looked at: the plug-in is started once each time, with the
        settings that were saved, and the mixer is awake. The plug-in is a stand-in the project's factory is given for the length of the check
        (there are no plug-ins on the machine that runs it), and the slot is emptied again at the end. */
    void lazyMixerScene (const juce::Uuid& edit)
    {
        struct StandIn : InsertProcessor
        {
            explicit StandIn (juce::String s) : state (std::move (s)) {}
            void prepare (double, int, int) override {}
            void process (juce::AudioBuffer<float>&) override {}
            juce::String getName() const override { return "Stand-in"; }
            juce::String getDescription() const override { return "<PLUGIN name=\"Stand-in\" format=\"fit-check-stand-in\"/>"; }
            juce::String getStateBase64() const override { return state; }
            juce::String state;
        };
        auto note = [] (const juce::String& what, bool ok, const juce::String& detail)
        { juce::Logger::writeToLog ("check: lazy mixer - " + what + ": " + detail + (ok ? " - as it should be" : " - WRONG")); };
        auto* m = app.project.mixerOfEdit (edit);
        if (m == nullptr || m->stripPool.empty()) { note ("the edit's own mixer", false, "there is none, or it has no strips"); return; }
        const auto mixerId = m->id;
        const bool closed = findEditWindow() == nullptr && findMixerWindow() == nullptr;
        note ("before", closed, closed ? "the edit's window and its mixer's are closed" : "one of them is still open (the check needs both closed)");
        auto started = std::make_shared<juce::StringArray>();
        const auto real = app.project.insertFactory;
        app.project.insertFactory = [real, started] (const juce::String& desc, const juce::String& state) -> std::unique_ptr<InsertProcessor>
        {
            if (desc.contains ("fit-check-stand-in")) { started->add (state); return std::make_unique<StandIn> (state); }
            return real ? real (desc, state) : nullptr;
        };
        auto sleep = [this, edit] (const juce::String& state)
        {
            auto* mx = app.project.mixerOfEdit (edit); if (mx == nullptr || mx->stripPool.empty()) return;
            auto& s = mx->stripPool.front()->slots[0];
            s.clear (48000.0, 512);
            s.savedDescription = "<PLUGIN name=\"Stand-in\" format=\"fit-check-stand-in\"/>"; s.savedState = state; s.savedName = "Stand-in";
            mx->asleep = true;
        };
        auto awake = [this, edit, started] (int count, const juce::String& state)
        {
            auto* mx = app.project.mixerOfEdit (edit); if (mx == nullptr || mx->stripPool.empty()) return false;
            auto& s = mx->stripPool.front()->slots[0];
            return ! mx->asleep && s.isLoaded() && s.savedDescription.isEmpty() && started->size() == count && (*started)[count - 1] == state;
        };
        sleep ("first settings");
        const int waiting = app.project.waitingPlugins (*m);
        note ("the mixer put to sleep", waiting == 1 && m->asleep && started->isEmpty(), juce::String (waiting) + " plug-in waiting, " + juce::String (started->size()) + " started");
        if (app.showEdit) app.showEdit (edit);
        juce::Timer::callAfterDelay (500, [this, edit, mixerId, started, real, sleep, awake, note]
        {
            const bool one = awake (1, "first settings");
            note ("its edit's window opened", one, one ? juce::String ("the plug-in was started, with the settings it was saved with; the mixer is awake")
                                                       : juce::String (started->size()) + " started (" + started->joinIntoString (", ") + ")");
            sleep ("second settings");
            if (auto* w = findEditWindow()) w->checkStep ("wake-click");
            const bool two = awake (2, "second settings");
            note ("asleep again, and a click in the edit's window", two, two ? juce::String ("the plug-in was started again, with the settings it was saved with")
                                                                                 : juce::String (started->size()) + " started (" + started->joinIntoString (", ") + ")");
            sleep ("third settings");
            if (app.showMixer) app.showMixer (mixerId);
            juce::Timer::callAfterDelay (500, [this, edit, started, real, awake, note]
            {
                const bool three = awake (3, "third settings");
                note ("asleep again, and its own window opened", three, three ? juce::String ("the plug-in was started again, with the settings it was saved with")
                                                                                  : juce::String (started->size()) + " started (" + started->joinIntoString (", ") + ")");
                if (auto* mx = app.project.mixerOfEdit (edit); mx != nullptr && ! mx->stripPool.empty()) mx->stripPool.front()->slots[0].clear (48000.0, 512);     // (as it was)
                app.project.insertFactory = real;
                app.engine.rebuildPlan(); app.project.structure.sendChangeMessage();
            });
        });
    }
    /** 4.2.26: an overdub in the edit, clicked with no marks 1 / 2 set, and a tool's button pressed (EditWindowComponent::checkOverdubTool).
        'write' (ReTouch): then a fix and Write back in the window that opened (RepairDialog: "fix-write"), and what became of the overdub. */
    void overdubToolScene (const juce::Uuid& edit, const juce::String& tool, bool write)
    {
        auto note = [] (const juce::String& what, bool ok, const juce::String& detail)
        { juce::Logger::writeToLog ("check: overdub tools - " + what + ": " + detail + (ok ? " - as it should be" : " - WRONG")); };
        struct Was { juce::Uuid id; EditRegion clip; juce::String mainSig; juce::StringArray mainFiles; };
        auto was = std::make_shared<Was>();
        auto filesOf = [] (const std::vector<EditRegion>& v) { juce::StringArray a; for (auto& r : v) for (auto& f : r.files) a.add (f.file.getFullPathName()); return a; };
        if (auto* e = app.project.findEdit (edit); e != nullptr && ! e->regions.empty() && e->sampleRate > 0.0)
        {
            const auto sr = (juce::int64) e->sampleRate;
            size_t longest = 0;
            for (size_t i = 1; i < e->regions.size(); ++i) if (e->regions[i].length() > e->regions[longest].length()) longest = i;
            auto r = e->regions[longest];
            r.id = juce::Uuid(); r.gains.clear(); r.fixIn = r.fixOut = r.snipIn = r.snipOut = false; r.normaliseIn = false; r.waiting = {};
            r.srcIn += sr; r.srcOut = juce::jmin (r.srcOut, r.srcIn + 3 * sr);
            e->overdubs.clear();
            if (r.srcOut > r.srcIn) e->addOverdub (r, 6 * sr);
            e->fixIn = e->fixOut = -1.0; e->fixTracks.clear();
            if (! e->overdubs.empty()) { was->id = e->overdubs.front().id; was->clip = e->overdubs.front(); }
            was->mainSig = fixtools::regionsSignature (e->regions); was->mainFiles = filesOf (e->regions);
        }
        if (was->id.isNull()) { note ("an overdub to click", false, "none could be made"); return; }
        if (tool == "pitch") overdubLayerCheck (edit, was->id);
        if (app.showEdit) app.showEdit (edit);
        juce::Timer::callAfterDelay (300, [tool, note] { if (auto* w = findEditWindow()) w->checkStep ("overdub-tool:" + tool); else note ("the edit window", false, "it is not open"); });
        if (! write) return;
        juce::Timer::callAfterDelay (1700, [this, edit, was, note, filesOf]
        {
            auto* c = findRepair();
            note ("ReTouch pressed", c != nullptr, c != nullptr ? "the ReTouch window opened on the overdub" : "no ReTouch window opened");
            if (c == nullptr) return;
            c->checkStep ("fix-write");
            whenRepairGone (0, [this, edit, was, note, filesOf] (bool gone)
            {
                note ("a fix, then Write back", gone, gone ? "the window wrote and closed" : "the window is still open");
                auto* e = app.project.findEdit (edit);
                if (! gone || e == nullptr) return;
                const bool one = e->overdubs.size() == 1 && e->overdubs.front().id == was->id;
                note ("the overdub afterwards", one, one ? "one clip still, the same one" : juce::String ((int) e->overdubs.size()) + " clips");
                if (! one) return;
                const auto& now = e->overdubs.front(); const auto& old = was->clip;
                const bool place = now.startSample == old.startSample && now.srcIn == old.srcIn && now.srcOut == old.srcOut
                                   && now.inStart == old.inStart && now.inEnd == old.inEnd && now.outStart == old.outStart && now.outEnd == old.outEnd && ! now.fixIn && ! now.fixOut;
                note ("its place, length and fades", place, place ? "as they were" : "changed");
                int swapped = 0, there = 0;
                for (size_t k = 0; k < now.files.size() && k < old.files.size(); ++k)
                    if (now.files[k].file != old.files[k].file) { ++swapped; if (now.files[k].file.existsAsFile()) ++there; }
                const bool files = swapped == (int) now.files.size() && there == swapped && swapped > 0;
                note ("its audio", files, juce::String (swapped) + " of " + juce::String ((int) now.files.size()) + " tracks on corrected files, " + juce::String (there) + " of them on the disk");
                const bool mainSame = fixtools::regionsSignature (e->regions) == was->mainSig && filesOf (e->regions) == was->mainFiles;
                note ("the pieces under it", mainSame, mainSame ? "not touched" : "changed");
                juce::Timer::callAfterDelay (400, [this, edit, was, note]      // (the fix's undo knows the edit as it stands once the write has finished: one turn later)
                {
                    fixtools::undoLastFix (app);
                    auto* e2 = app.project.findEdit (edit);
                    bool back = e2 != nullptr && e2->overdubs.size() == 1 && e2->overdubs.front().id == was->id && e2->overdubs.front().files.size() == was->clip.files.size();
                    if (back) for (size_t k = 0; k < was->clip.files.size(); ++k) back = back && e2->overdubs.front().files[k].file == was->clip.files[k].file;
                    note ("Undo fix", back, back ? "the overdub plays its own files again" : "it does not");
                });
            });
        });
    }
    /** 4.2.26: what Pitch process does to an overdub - the same calls its window makes (prepRegionJob, runRegionJob, PieceLayer::applyJobs), made
        here because the check cannot set a value in that window and press Process: the overdub whole, with a second of extra audio processed
        at each end ("Process extra") - one clip still, where it was, on new files, the pieces under it untouched; then put back. And a job for
        the middle of the overdub only, which would leave three clips free to move apart - refused, the overdub as it was. */
    void overdubLayerCheck (const juce::Uuid& edit, const juce::Uuid& od)
    {
        using namespace fixtools;
        auto note = [] (const juce::String& what, bool ok, const juce::String& detail)
        { juce::Logger::writeToLog ("check: overdub tools - " + what + ": " + detail + (ok ? " - as it should be" : " - WRONG")); };
        auto* e = app.project.findEdit (edit);
        if (e == nullptr || e->sampleRate <= 0.0) return;
        const PieceLayer layer { od };
        juce::int64 from = 0, to = 0;
        const bool ranged = layer.range (*e, from, to);
        const auto base = layer.pieces (*e);
        const bool whole = ranged && base.size() == 1 && from == base.front().startSample && to == base.front().endSample() && layer.tracks (*e).empty() && layer.whyNot (*e).isEmpty();
        note ("what a tool is given of the overdub", whole, whole ? juce::String ("the one clip, from its first sample to its last, every track") : juce::String ((int) base.size()) + " pieces");
        if (base.size() != 1) return;
        const auto r = base.front();
        const auto sr = (juce::int64) e->sampleRate;
        const auto folder = app.project.audioFolder().getChildFile ("Fixes");
        const auto mainSig = regionsSignature (e->regions);
        auto make = [&] (juce::int64 a, juce::int64 b, juce::int64 pad, std::vector<RegionJob>& jobs) -> juce::String
        {
            FixSpec spec; spec.kind = FixSpec::Kind::Pitch; spec.cents = 20.0;
            RegionJob rj;
            if (! prepRegionJob (folder, r, rj, a, b, a - pad, b + pad, a - pad, b + pad, spec)) return "no files";
            jobs.push_back (std::move (rj));
            td::AudioJob job;
            return runRegionJob (jobs.back(), job, 0.0f, 1.0f);
        };
        auto sameFiles = [] (const EditRegion& x, const EditRegion& y)
        { if (x.files.size() != y.files.size()) return false; for (size_t k = 0; k < x.files.size(); ++k) if (x.files[k].file != y.files[k].file) return false; return true; };
        auto forget = [] (std::vector<RegionJob>& jobs) { for (auto& j : jobs) for (auto& res : j.results) res.file.deleteFile(); jobs.clear(); };
        {
            std::vector<RegionJob> jobs;
            const auto err = make (r.srcIn, r.srcOut, sr, jobs);
            const bool applied = err.isEmpty() && layer.applyJobs (*e, base, jobs, "pitch +20c");
            const auto now = layer.pieces (*e);
            int swapped = 0; if (now.size() == 1) for (size_t k = 0; k < now.front().files.size() && k < r.files.size(); ++k) if (now.front().files[k].file != r.files[k].file && now.front().files[k].file.existsAsFile()) ++swapped;
            const bool ok = applied && e->overdubs.size() == 1 && now.size() == 1 && now.front().id == od && now.front().startSample == r.startSample && now.front().srcIn == r.srcIn
                            && now.front().srcOut == r.srcOut && ! now.front().fixIn && ! now.front().fixOut && swapped == (int) r.files.size() && swapped > 0
                            && regionsSignature (e->regions) == mainSig;
            note ("its pitch changed, with a second extra at each end", ok, ok ? juce::String ("one clip still, where it was, on ") + juce::String (swapped) + " new files; the pieces under it untouched"
                                                                              : (err.isNotEmpty() ? err : (applied ? juce::String ("not as it should be afterwards") : "refused: " + td::gApplyWhy)));
            const bool back = layer.put (*e, base) && layer.pieces (*e).size() == 1 && sameFiles (layer.pieces (*e).front(), r);
            note ("put back", back, back ? "the overdub plays its own files again" : "it does not");
            forget (jobs);
        }
        {
            std::vector<RegionJob> jobs;
            const auto err = make (r.srcIn + sr / 2, r.srcOut - sr / 2, 0, jobs);
            const bool refused = err.isEmpty() && ! layer.applyJobs (*e, base, jobs, "pitch +20c");
            const auto now = layer.pieces (*e);
            const bool untouched = e->overdubs.size() == 1 && now.size() == 1 && sameFiles (now.front(), r) && now.front().srcIn == r.srcIn && now.front().srcOut == r.srcOut
                                   && regionsSignature (e->regions) == mainSig;
            note ("a job for the middle of the overdub only", refused && untouched, err.isNotEmpty() ? err : (refused ? "refused (" + td::gApplyWhy + "), the overdub as it was" : juce::String ("not refused")));
            forget (jobs);
        }
        app.project.changed();
    }
    void whenRepairGone (int tries, std::function<void (bool)> then)
    {
        juce::Timer::callAfterDelay (150, [this, tries, then]
        {
            if (findRepair() == nullptr) then (true);
            else if (tries > 45) then (false);
            else whenRepairGone (tries + 1, then);
        });
    }
    /** 4.2.34: Open in a linked program, all the way. The part between the marks goes out (one file per track, with handles, in a new folder of
        Processing Media; the piece waits for it); the files are then written again where they are, the same length - as the program does when it
        saves; the watcher brings them in by itself (each track plays a COPY, in the Fixes folder, and follows its file for later saves); Ctrl + Z
        takes that out again (the piece waits once more); a second save comes in as a second copy. Then everything is put back as it was and
        the files made here are deleted. The "program" is /bin/true: it is started with the files and ends at once. */
    void linkedProgramScene (const juce::Uuid& edit)
    {
        auto note = [] (const juce::String& what, bool ok, const juce::String& detail)
        { juce::Logger::writeToLog ("check: linked program - " + what + ": " + detail + (ok ? " - as it should be" : " - WRONG")); };
        const juce::File program ("/bin/true");
        auto* e = app.project.findEdit (edit);
        if (e == nullptr || e->regions.empty() || e->sampleRate <= 0.0 || ! program.existsAsFile()) { note ("a piece and a program to send it to", false, "not there"); return; }
        struct St { std::vector<EditRegion> was; std::vector<juce::File> out, copies; juce::File folder; juce::int64 frames = 0; int tracks = 0; };
        auto st = std::make_shared<St>();
        st->was = e->regions;
        size_t longest = 0;
        for (size_t i = 1; i < e->regions.size(); ++i) if (e->regions[i].length() > e->regions[longest].length()) longest = i;
        const auto& r = e->regions[longest];
        st->tracks = (int) r.files.size();
        e->fixTracks.clear();
        e->fixIn = (double) r.startSample / e->sampleRate + 1.0;
        e->fixOut = juce::jmin (e->fixIn + 1.5, (double) r.endSample() / e->sampleRate - 0.5);
        if (auto* ps = app.props.getUserSettings()) ps->setValue ("extExplained_checkprogram", true);       // (the once-only explanation box is not what is checked)
        rxlink::sendToProgram (app, edit, { "Check program", program }, nullptr);
        auto waitingPiece = [this, edit] () -> EditRegion*
        {
            if (auto* e2 = app.project.findEdit (edit)) for (auto& x : e2->regions) if (x.waiting.active() && x.waiting.rx) return &x;
            return nullptr;
        };
        // "saved in the program": every file written again where it is, the same length and format, with other sound in it
        auto saveThere = [st] (float level)
        {
            juce::AudioFormatManager fm; fm.registerBasicFormats();
            bool ok = ! st->out.empty();
            for (auto& f : st->out)
            {
                int ch = 0; juce::int64 n = 0; double sr = 0.0; bool fl = false;
                { std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (f)); if (rd == nullptr) { ok = false; continue; } ch = (int) rd->numChannels; n = rd->lengthInSamples; sr = rd->sampleRate; fl = rd->usesFloatingPointData; }
                ok = audioops::writeWav (f, std::vector<std::vector<float>> ((size_t) ch, std::vector<float> ((size_t) n, level)), sr, fl) && ok;
            }
            return ok;
        };
        auto closeBoxes = [] { for (int i = juce::ModalComponentManager::getInstance()->getNumModalComponents(); --i >= 0;) if (auto* c = juce::ModalComponentManager::getInstance()->getModalComponent (i)) c->exitModalState (0); };
        auto putBack = [this, edit, st]
        {
            if (auto* e2 = app.project.findEdit (edit)) { e2->regions = st->was; e2->fixIn = e2->fixOut = -1.0; app.project.changed(); }
            for (auto& c : st->copies) c.deleteFile();
            if (st->folder != juce::File() && st->folder.getParentDirectory() == app.project.processingFolder()) st->folder.deleteRecursively();
        };
        juce::Timer::callAfterDelay (3000, [this, edit, st, note, waitingPiece, saveThere, closeBoxes, putBack]
        {
            closeBoxes();
            auto* w = waitingPiece();
            const bool sent = w != nullptr && (int) w->waiting.files.size() == st->tracks && w->waiting.fileLen > w->waiting.to - w->waiting.from;
            int there = 0; if (w != nullptr) for (auto& f : w->waiting.files) if (f.existsAsFile()) ++there;
            note ("the part sent out", sent && there == st->tracks, w == nullptr ? juce::String ("no piece is waiting")
                      : juce::String (there) + " of " + juce::String (st->tracks) + " files written, with " + juce::String ((double) (w->waiting.fileLen - (w->waiting.to - w->waiting.from)) / w->sampleRate, 1) + " s of handle in all; the piece waits and plays as it was");
            if (! sent) { putBack(); return; }
            st->out = w->waiting.files; st->folder = st->out.front().getParentDirectory(); st->frames = w->waiting.fileLen;
            const auto rid = w->id;
            const bool saved = saveThere (0.25f);
            juce::Timer::callAfterDelay (4500, [this, edit, st, note, waitingPiece, saveThere, putBack, rid, saved]
            {
                auto* e2 = app.project.findEdit (edit);
                const int i = e2 != nullptr ? e2->indexOf (rid) : -1;
                if (i < 0) { note ("the save brought in", false, "the piece has gone"); putBack(); return; }
                auto& p = e2->regions[(size_t) i];
                int inFixes = 0, follow = 0, remembered = 0, right = 0;
                juce::AudioFormatManager fm; fm.registerBasicFormats();
                for (auto& f : p.files)
                {
                    if (f.file.existsAsFile() && f.file.getParentDirectory().getFileName() == "Fixes" && f.file.getFileName().contains ("(saved 1)")) { ++inFixes; st->copies.push_back (f.file); }
                    if (std::find (st->out.begin(), st->out.end(), f.rxFrom) != st->out.end()) ++follow;
                    if (f.before.size() == 1) ++remembered;
                    std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (f.file));
                    std::vector<std::vector<float>> g; if (rd != nullptr && rd->lengthInSamples == st->frames) audioops::readRange (*rd, st->frames / 2, 16, g);
                    if (! g.empty() && std::abs (g[0][0] - 0.25f) < 1.0e-4f) ++right;
                }
                const bool in = saved && ! p.waiting.active() && inFixes == st->tracks && follow == st->tracks && remembered == st->tracks && right == st->tracks;
                note ("the save brought in by the watcher", in, juce::String (inFixes) + " of " + juce::String (st->tracks) + " tracks play a copy in the Fixes folder, " + juce::String (right) + " with the saved sound, "
                          + juce::String (follow) + " follow their file for later saves, " + juce::String (remembered) + " remember what they played before; the piece " + (p.waiting.active() ? "STILL waits" : "no longer waits"));
                if (! in) { putBack(); return; }
                const bool undone = app.project.undo();
                auto* w2 = waitingPiece();
                const bool back = undone && w2 != nullptr && (int) w2->waiting.files.size() == st->tracks;
                note ("Ctrl + Z", back, back ? "the save is out of the edit again: the piece waits once more, on its original audio" : "the piece does not wait again");
                if (! back) { putBack(); return; }
                const bool saved2 = saveThere (-0.125f);
                juce::Timer::callAfterDelay (4500, [this, edit, st, note, putBack, rid, saved2]
                {
                    auto* e3 = app.project.findEdit (edit);
                    const int k = e3 != nullptr ? e3->indexOf (rid) : -1;
                    int second = 0, right2 = 0;
                    juce::AudioFormatManager fm2; fm2.registerBasicFormats();
                    if (k >= 0)
                        for (auto& f : e3->regions[(size_t) k].files)
                        {
                            if (f.file.existsAsFile() && f.file.getFileName().contains ("(saved 2)")) { ++second; st->copies.push_back (f.file); }
                            std::unique_ptr<juce::AudioFormatReader> rd (fm2.createReaderFor (f.file));
                            std::vector<std::vector<float>> g; if (rd != nullptr && rd->lengthInSamples == st->frames) audioops::readRange (*rd, st->frames / 2, 16, g);
                            if (! g.empty() && std::abs (g[0][0] + 0.125f) < 1.0e-4f) ++right2;
                        }
                    const bool again = saved2 && k >= 0 && ! e3->regions[(size_t) k].waiting.active() && second == st->tracks && right2 == st->tracks;
                    note ("a second save", again, juce::String (second) + " of " + juce::String (st->tracks) + " tracks play a second copy of their own, " + juce::String (right2) + " with the newer sound");
                    int firstStill = 0; for (auto& c : st->copies) if (c.getFileName().contains ("(saved 1)") && c.existsAsFile()) ++firstStill;
                    note ("the first save's copies", firstStill == st->tracks, juce::String (firstStill) + " of " + juce::String (st->tracks) + " still on the disk (each save is a file of its own)");
                    putBack();
                });
            });
        });
    }
    /** 4.2.39: the soak. Every two seconds a second of changes, five of them 200 ms apart (a volume change on a piece of the edit, the bars of a
        take, the level of an automation point - whichever the project has), then a second of quiet, in which the history makes its step; every
        seventh time Ctrl+Z and Ctrl+Y instead. For each change: how long the windows took to follow it (from the change to the message loop being
        free again). Every 15 s a line in the log - the memory in use, the history's depth, the changes' times - and at the end the verdict: the
        memory in the last line against the one half way (by then the history is full, 30 steps: what grows after that is not coming back), and
        the changes' times in the last third against the middle third. */
    static int soakSeconds() { return juce::jlimit (30, 3600, juce::SystemStats::getEnvironmentVariable ("FIT_SOAK_SECONDS", "180").getIntValue()); }
    struct Soak : juce::Timer
    {
        Soak (AppContext& a, juce::Uuid t, juce::Uuid e, int secs) : app (a), take (t), edit (e), seconds (secs) {}
        struct Period { double at = 0, heapMb = 0, rssMb = 0, meanMs = 0, maxMs = 0; int changes = 0, depth = 0; };
        AppContext& app; juce::Uuid take, edit; int seconds;
        double t0 = juce::Time::getMillisecondCounterHiRes(); int tick = 0, changes = 0, undos = 0;
        std::mt19937 rng { 4239 };
        std::vector<Period> periods;
        std::shared_ptr<std::vector<double>> times = std::make_shared<std::vector<double>>();
        static double heapMb() { const auto mi = mallinfo2(); return (double) (mi.uordblks + mi.hblkhd) / (1024.0 * 1024.0); }
        static double rssMb()
        {
            long size = 0, resident = 0;
            if (FILE* f = std::fopen ("/proc/self/statm", "r")) { if (std::fscanf (f, "%ld %ld", &size, &resident) != 2) resident = 0; std::fclose (f); }
            return (double) resident * (double) sysconf (_SC_PAGESIZE) / (1024.0 * 1024.0);
        }
        void change()
        {
            auto& P = app.project; auto* e = P.findEdit (edit); auto* w = P.findTakeWindow (take);
            const double t = juce::Time::getMillisecondCounterHiRes();
            bool did = false;
            for (int tries = 0; tries < 3 && ! did; ++tries)
            {
                const int kind = (changes + tries) % 3;
                if (kind == 0 && e != nullptr && ! e->regions.empty())
                {
                    auto& r = e->regions[rng() % e->regions.size()];
                    GainChange c; c.at = r.length() / 3; c.ramp = 0.2; c.db.assign (r.files.size(), (float) (rng() % 60) * 0.1f - 3.0f);
                    r.gains.assign (1, c); did = true;
                }
                else if (kind == 1 && w != nullptr && ! w->groups.empty())
                {
                    auto& g = w->groups[rng() % w->groups.size()];
                    g.barIn = 1 + (int) (rng() % 200); g.barOut = g.barIn + (int) (rng() % 12); did = true;
                }
                else if (kind == 2 && e != nullptr && ! e->lanes.empty())
                {
                    auto& lane = e->lanes[rng() % e->lanes.size()];
                    if (! lane.pts.empty()) { lane.pts[rng() % lane.pts.size()].value = lane.clampValue ((float) (rng() % 120) * 0.1f - 9.0f); did = true; }
                }
            }
            if (! did) return;
            P.changed(); ++changes;
            juce::MessageManager::callAsync ([ts = times, t] { ts->push_back (juce::Time::getMillisecondCounterHiRes() - t); });
        }
        void sample()
        {
            Period p; p.at = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0; p.heapMb = heapMb(); p.rssMb = rssMb(); p.changes = (int) times->size(); p.depth = app.project.undoDepth();
            for (double d : *times) { p.meanMs += d; p.maxMs = juce::jmax (p.maxMs, d); }
            if (! times->empty()) p.meanMs /= (double) times->size();
            times->clear(); periods.push_back (p);
            juce::Logger::writeToLog ("soak: " + juce::String (p.at, 0) + " s - " + juce::String (changes) + " changes and " + juce::String (undos) + " times Ctrl+Z / Ctrl+Y so far, the history "
                                      + juce::String (p.depth) + " deep; memory in use " + juce::String (p.heapMb, 1) + " MB (" + juce::String (p.rssMb, 0) + " MB held); the windows followed a change in "
                                      + juce::String (p.meanMs, 1) + " ms on average, " + juce::String (p.maxMs, 1) + " ms the longest (" + juce::String (p.changes) + " changes)");
        }
        void timerCallback() override
        {
            const double el = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
            if (el >= (double) seconds) { stopTimer(); sample(); verdict(); return; }
            const int phase = tick % 10, burst = tick / 10; ++tick;
            if (phase < 5)
            {
                if (burst % 7 == 6) { if (phase == 0) { app.undoStep(); ++undos; } else if (phase == 2) app.redoStep(); }
                else change();
            }
            if (tick % 75 == 0) sample();
        }
        void verdict()
        {
            const size_t n = periods.size();
            if (n < 6) { juce::Logger::writeToLog ("check: soak - too short to say (" + juce::String ((int) n) + " lines): run it for 90 s or more - WRONG"); return; }
            const auto& half = periods[n / 2]; const auto& last = periods.back();
            auto meanOf = [this] (size_t a, size_t b) { double s = 0.0; int c = 0; for (size_t i = a; i < b; ++i) if (periods[i].changes > 0) { s += periods[i].meanMs; ++c; } return c > 0 ? s / c : 0.0; };
            const double mid = meanOf (n / 3, 2 * n / 3), end = meanOf (2 * n / 3, n), grew = last.heapMb - half.heapMb;
            const bool memOk = grew < juce::jmax (4.0, 0.04 * half.heapMb), timeOk = end <= 1.5 * mid + 1.0, worked = changes > 20 && last.depth >= 10;
            juce::Logger::writeToLog ("check: soak - " + juce::String (seconds) + " s of changes with a take window, an edit window and a mixer open (" + juce::String (changes) + " changes, "
                                      + juce::String (undos) + " times Ctrl+Z and Ctrl+Y, the history " + juce::String (last.depth) + " deep): the memory in use went from " + juce::String (half.heapMb, 1)
                                      + " MB half way to " + juce::String (last.heapMb, 1) + " MB at the end (" + juce::String (grew, 1) + " MB); the windows followed a change in " + juce::String (mid, 1)
                                      + " ms in the middle third and " + juce::String (end, 1) + " ms in the last - " + (memOk && timeOk && worked ? "as it should be" : "WRONG"));
        }
    };
    std::unique_ptr<Soak> soak;
    void soakScene (const juce::Uuid& take, const juce::Uuid& edit, const juce::Uuid& mixer)
    {
        if (app.showTakeWindow) app.showTakeWindow (take);
        if (app.showEdit) app.showEdit (edit);
        if (app.showMixer) app.showMixer (mixer);
        soak = std::make_unique<Soak> (app, take, edit, soakSeconds());
        juce::Timer::callAfterDelay (3000, [this] { if (soak != nullptr) { soak->t0 = juce::Time::getMillisecondCounterHiRes(); soak->startTimer (200); } });
    }
    void mark (const juce::Uuid& edit)
    {
        if (auto* e = app.project.findEdit (edit); e != nullptr && ! e->regions.empty() && e->sampleRate > 0.0)
        {
            const auto& r = e->regions.front();
            e->fixIn = (double) r.startSample / e->sampleRate + 1.0;
            e->fixOut = juce::jmin (e->fixIn + 3.0, (double) r.endSample() / e->sampleRate - 0.1);
        }
    }
};
} // namespace td::fitcheck
