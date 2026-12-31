#pragma once
#include "KeyMap.h"
#include "HotKeysLines.h"
#include <vector>

namespace td::help
{
/** 4.2.15 - the pages of the help window (HelpWindow.h: F12), and which page belongs to what the user is using. Apart from the window so that it
    can be tested without one (tests/keymap_test.cpp): every section of fermata's key list (HotKeysLines.h) must be on a page, and every page's
    sections must exist - a section renamed there would otherwise leave a page empty without anyone noticing. */
struct Page
{
    const char* id;
    const char* title;
    const char* about;                       // what it is for; paragraphs parted by "\n"
    std::vector<const char*> sections;       // the sections of HotKeysLines.h it shows, in this order
};

inline const std::vector<Page>& pages()
{
    static const std::vector<Page> v
    {
        { "main", "Main window",
          "The main window is where a project starts and where everything else is opened from: the project and its folder, the audio device, the preamps, and the "
          "buttons for the take windows, the edit windows, the mixers and the mastering.\n"
          "A window you minimise does not go to the taskbar: it waits as a title bar along the bottom of the main window; click it to bring it back.",
          { "Main window", "Project Designer", "Project sample rate box" } },
        { "everywhere", "Keys that work in every window",
          "These keys work whichever window is in front, except while you are typing in a box.\n"
          "Every key can be changed: Help > HotKeys, or the HotKeys button below.",
          { "Everywhere", "Boxes for typing a value", "Messages and questions" } },
        { "take", "Take window",
          "A take window is where you record, and where you choose what goes into the edit. Each recording is a take; the takes lie left to right in the order they were recorded.\n"
          "To use part of a take: put mark 1 where it starts and mark 2 where it ends, then send it to the edit: To edit puts it at the edit's INSERT flag, To head at the "
          "edit's playhead, over what is there (with Shift it is inserted).\n"
          "The lanes above the takes hold the markers, the bar numbers and the tuning. With Used switched on, a light green overlay shows the music that is already in the edit, "
          "in every take that has it.\n"
          "Hold Ctrl, Alt or Shift: a box at the top right of the takes says what the mouse does with those keys.",
          { "Take window", "Take window: with the mouse", "Take window: a take's bars and notes box", "Take chart", "Take and edit windows: markers and the clock" } },
        { "edit", "Edit window",
          "The edit window holds the pieces sent from the takes, joined one after another with crossfades. This is the piece as it will be heard.\n"
          "Double-click a piece, or a join's numbered flag, to open that join in the Trim window. Put marks 1 and 2 round a part to work on just that part with the tools: ReTouch, Pitch, ReHarmoniSer, "
          "ReTimEr, and Find other versions (every other take of the same music, to audition in its place - the marks may run across edit points and fixes; Make it fit and Match pitch bring a version to the marked part's tempo and pitch, and Prepare makes that audio ahead of listening). To work on an overdub instead, click it with no marks set and press ReTouch, "
          "Pitch or ReHarmoniSer: the tool opens on that overdub, from its first sound to its last.\n"
          "A volume change (right-click a piece) shows its points on each track's level line: drag one to move that track's level or timing, Alt + drag to move it on every track of the change, "
          "click the line for a new point, right-click a point to remove it. Each point says its amount beside it. Right-click inside a change: Change clip gain amount opens its box; "
          "while the box's Play plays, what you change in it is heard at once.\n"
          "Every edit has a mixer of its own. Its plug-ins are started the first time the edit is opened or played, not when the project opens.\n"
          "Hold Ctrl, Alt or Shift: a box at the top right of the tracks says what the mouse does with those keys.\n"
          "Automation: a track's row can show its gain, fader, pan, any of its plug-ins' controls, or a send to any bus - one at Off too: drawing on it "
          "turns that send up and down.",
          { "Edit window", "Edit window: with the mouse", "Take and edit windows: markers and the clock" } },
        { "trim", "Trim window",
          "The Trim window shows one join of the edit: the take going out (A) on top, the take coming in (B) underneath, and the two fades between them.\n"
          "Drag a fade's ends to change it, or drag a take to slide the music under the join. The two boxes at the top right show each fade's length: double-click one "
          "and type the milliseconds you want. F2 auditions the join.\n"
          "Nothing you do here is in the edit until you press Write Back To Clip (Enter): the window works on its own copy of the edit. Close it instead and the fade is "
          "as it was. Ctrl + Z and Ctrl + Y undo and redo what you adjusted here. While the Trim window is open, the edit window is locked.\n"
          "Play out stream until edit and Play in stream from edit play one take by itself, up to the edit point or from it. Hold the Shuttle dial and turn it to play "
          "forwards or backwards at any speed, from an eighth of normal speed to four times; let go and it stops.",
          { "Trim window" } },
        { "mixer", "Mixer",
          "A mixer has a strip for every audio track, Int Bus, Ext Bus and VCA. An Int Bus gathers strips inside the mixer; an Ext Bus is how the sound leaves it, to a "
          "pair of the audio device's outputs.\n"
          "Click a strip's name to select it (Shift + click: every strip in between; Ctrl + click: one more or one less). While Shift + Alt are held, what you change on "
          "one selected strip changes on all of them: fader, pan, M, S, sends, inserts.\n"
          "Drag a strip by its coloured bar to the left or right edge to pin it there: pinned strips stay in sight while the rest scroll. A bus or a VCA can also be "
          "dragged to another place among the strips. The METERS strip stands right after the Main strip, wherever that is.\n"
          "Keys pressed in a mixer go on to the take or edit window you used last, so Space still plays.\n"
          "When a project opens, only the processing mixer and the cue mixers start their plug-ins. An edit's mixer starts its plug-ins the first time its edit or its own "
          "window is opened, or the edit is played - never while a take is recording: then they start at your next click in that window, or when you play the edit, "
          "once the take has stopped.",
          { "Mixer" } },
        { "repair", "Spectral Repair: ReTouch, DeClick and Denoise",
          "The repair window shows the marked part as a spectrogram: time left to right, pitch bottom to top, loudness as brightness. Select the sound you want gone - "
          "a cough, a chair, a click - and repair it; nothing in the edit changes until you write it back to the clip.\n"
          "Play band (F) plays only the pitch range of the box, to hear what is in it. On the Consonants tab, Change its level makes the consonant in the box quieter or louder "
          "on every track without touching the rest of the box.",
          { "ReTouch, DeClick & Denoise (Spectral Repair)", "Spectral Repair and Noise mode: with the mouse" } },
        { "noise", "Noise mode",
          "Noise mode puts the whole edit into one spectral window, with gain, ReTouch, the background denoiser and DeClick together. Everything stays inside the window "
          "until you write it back.\n"
          "Play band (F) plays only the pitch range of the box. On the Consonants tab, Change its level makes the consonant in the box quieter or louder on every track.",
          { "Noise mode", "Spectral Repair and Noise mode: with the mouse" } },
        { "pitch", "Pitch",
          "The Pitch tool retunes the marked part of the edit.",
          { "Pitch" } },
        { "reharmoniser", "ReHarmoniSer",
          "ReHarmoniSer corrects single notes or voices that are out of tune inside the marked part, on every microphone alike. Only Write back to clip changes the edit; "
          "the corrected sound is exactly as long as the original.",
          { "ReHarmoniSer" } },
        { "retimer", "ReTimEr",
          "ReTimEr makes the marked part (or a whole piece) slower or faster without changing its pitch, on all the tracks together.\n"
          "With marks 1 and 2, and \"Back to the original take straight after mark 2\" ticked, the new audio is only the part between the marks: one sample after mark 2 "
          "the edit crossfades back to the original take (set the crossfade's length and its shape beside the box). Not ticked, the retimed take runs on at the normal "
          "speed to the end of its piece when that is near.",
          { "ReTimEr" } },
        { "mastering", "Exports and Spectrogram Editing",
          "The Exports window (called Mastering until 3.76.0) is where the finished pieces leave fermata: the masters, the DDP for a CD, the listening copies. "
          "Its Levels page shows every piece's loudness and true peak side by side, gives each piece a level of its own, and plays the previews with no gap between them: "
          "click from piece to piece while it plays to compare their loudness.\n"
          "Spectrogram Editing shows one rendered piece: its waveform, its spectrogram and its figures.\n"
          "In the Figures tab, click a figure to go to it: True peak and Sample peak go to that peak, Max. and Min. RMS to that loudest or quietest window; Possibly "
          "clipped samples marks every stretch that has any in red.",
          { "Mastering" } },
        { "pipe", "Pitch pipe, Click and Media",
          "The pitch pipe plays reference notes and chords in the tuning and pitch you choose; Keyboard sound plays them as a piano. The click plays a metronome. "
          "Both go to the outputs you choose in their own window.",
          { "Pitch pipe, Click and Media" } },
        { "takedisplay", "Take Display",
          "The Take Display is the large take number and clock for a second screen, for the people in the room.",
          { "Take Display" } },
        { "organiser", "Display Organiser",
          "The Display Organiser arranges fermata's windows on the main window's screen, and keeps layouts to come back to.",
          { "Display Organiser" } },
        { "plugin", "Plug-in windows",
          "A plug-in's own window belongs to the plug-in: while you work in it, the keys are its own.",
          { "Plug-in windows" } },
    };
    return v;
}

inline int indexOfPage (const juce::String& id)
{
    const auto& p = pages();
    for (int i = 0; i < (int) p.size(); ++i) if (id == p[(size_t) i].id) return i;
    return -1;
}
/** The page that shows a section of HotKeysLines.h (the list of keys a window uses); empty when none does. */
inline juce::String pageForSection (const juce::String& section)
{
    if (section.isEmpty()) return {};
    for (auto& p : pages())
        if (! p.sections.empty() && section == p.sections.front()) return p.id;        // (a page is first of all its first section's)
    for (auto& p : pages())
        for (auto* s : p.sections) if (section == s) return p.id;
    return {};
}
/** The page for a window by the name Main.cpp keeps it under ("take:<id>", "mixer:<id>", "pitchpipe" ...). "main" for one it does not know. */
inline juce::String pageForWindow (const juce::String& key)
{
    struct Known { const char* start; const char* page; };
    static const Known known[] {
        { "take:", "take" }, { "takelist", "take" }, { "tempomap:", "take" }, { "smartorganiser", "take" }, { "align", "take" }, { "takeversions:", "edit" },
        { "edit:", "edit" }, { "trim:", "trim" }, { "mixer:", "mixer" }, { "scope:", "mixer" }, { "bridge", "mixer" }, { "surface", "mixer" },
        { "mastering", "mastering" }, { "specedit", "mastering" }, { "pitchpipe", "pipe" }, { "click", "pipe" }, { "media", "pipe" },
        { "takedisplay", "takedisplay" }, { "organiser", "organiser" }, { "hotkeys", "everywhere" }, { "design", "main" }, { "video:", "edit" }, { "score:", "take" } };
    for (auto& k : known) if (key.startsWith (k.start)) return k.page;
    return "main";
}
/** The page for the window the keyboard is in: 'focused' is the component that has the keyboard (or nullptr), 'windowKey' the name of the window
    in front. The list of keys the component uses decides (so a tool open inside the edit window gets its own page); else the window's name. */
inline juce::String pageFor (juce::Component* focused, const juce::String& windowKey)
{
    for (auto* c = focused; c != nullptr; c = c->getParentComponent())
        if (const auto s = c->getProperties()[keymap::KeyMap::kSectionProperty].toString(); s.isNotEmpty())
            if (const auto p = pageForSection (s); p.isNotEmpty()) return p;
    return pageForWindow (windowKey);
}

/** The lines of one page, section by section. */
inline std::vector<const hotkeys::Line*> linesOf (const Page& p, const char* section)
{
    std::vector<const hotkeys::Line*> v;
    juce::ignoreUnused (p);
    for (auto& l : hotkeys::fermataLines()) if (juce::String (l.section) == section) v.push_back (&l);
    return v;
}

} // namespace td::help
