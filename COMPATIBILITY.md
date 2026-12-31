# fermata and fermata:Live: the compatibility contract

This repository builds **two programs from one shared core**:

| Program | Its own code (only its own work changes this) | Its version number is set in |
|---|---|---|
| **fermata**, the studio recording and editing program | `src/Main.cpp`, `src/ui/`, `src/reharmoniser/` | `CMakeLists.txt` (`FERMATA_VERSION`), history in `CHANGELOG.md` |
| **fermata:Live**, the live-concert recorder (file name `fermata-Live.exe`) | `src/live/` | `src/live/Live.cmake` (`FERMATA_LIVE_VERSION`), history in `LIVE-CHANGELOG.md` |
| **shared**, built into both | see [Shared code](#shared-code) below | `src/core/Compat.h` (the contract's numbers) |

The two programs are worked on together (one conversation for both, since 6 November 2026) but built and released separately, each with its own version. They must always be able to open each other's projects. This file
lists what they share and the rules that keep them compatible. **Read it before changing anything shared.**
`tests/compat_test.cpp` checks the numbers in the box below against the code, so the two cannot drift apart without the check failing.

## The numbers

These lines are checked by `tests/compat_test.cpp`. Keep each line's wording exactly as it is and change only the values, together with the code
they name (`src/core/Compat.h`, `Project::kProjectRates` in `src/core/Project.h`).

```text
Contract version: 3
Project file: "Fermata project", version 1
Sample rates (Hz): 44100 48000 96000 192000
Live session index: "fermata:Live session", version 1
```

## Shared code

Everything listed here is built into BOTH programs, so a change to any of it changes both.

- `src/core/`: every file in it. That covers the project file and its takes, windows and mixers; the audio engine, playback and recording; the
  preamps; ReTouch's, Denoise's and De-click's processing; the workers and CPU core reservation; the control port (`RemoteHub.h`, which the
  recorder process also listens on); and the crash reports. Its `.cpp` files are listed once, in `cmake/SharedCore.cmake`.
- `cmake/SharedCore.cmake`: that list, plus the JUCE settings and Windows audio drivers (ASIO, WASAPI) that both programs are built with.
- `src/reharmoniser/third_party/pocketfft_hdronly.h`: the FFT the shared denoiser uses (`src/core/DenoiseFft.cpp`), and (fermata 3.37.0) the spectral
  pictures' and the ReTouch fixes' (`dsp::FastFFT`, in the same file).
- `src/core/DeHum.h` (fermata 3.44.0, fermata:Live 0.7.0): the De-Hummer - the hum finder and remover behind the De-hum tab of the shared ReTouch window
  (`FixSpec::Kind::Dehum` in `src/core/AudioOps.h`). Header-only; it uses the shared denoiser's FFT. No file format: a de-hum is a fix like the others.
- `third_party/signalsmith-stretch/`: the time-stretcher the shared ReTimEr code uses (`src/core/Retime.cpp`).
- `tests/compat_test.cpp`, `tools/compat-check.sh`, `COMPATIBILITY.md`, `CLAUDE.md`: the check, and the rules themselves.
- **fermata's look** (contract 3: fermata:Live's windows are drawn with it). These files stay in fermata's folder, unchanged, and are shared from
  there: `src/ui/Uikit.h`, `src/ui/FermataLookAndFeel.h`, `src/ui/FontData.cpp`, `src/ui/FontData2.cpp`, `src/ui/WaveColor.h`, `src/ui/WaveStore.h`,
  `src/ui/WaveThumb.h`, `src/ui/WinOwner.h`, `src/ui/WinOwner.cpp`, `src/ui/MixerLook.h`, `src/ui/DeskLook.h`, `src/ui/ValueEntry.h`,
  `src/ui/WaveDraw.h`, `src/ui/MarkerStrip.h`, `src/ui/TimeReadout.h`, `src/ui/TalkbackGlow.h`, `src/ui/BusyWindow.h`, `src/ui/ThemeSwitch.h` (fermata:Live
  0.9.0: the switching between the UI styles, the desk's colours and light and dark - fermata:Live offers the same choice). Each of them may include only
  the others in this list and `src/core` (never `AppContext.h` or any other file of fermata's windows), and fermata:Live includes nothing else from
  `src/ui`. The check enforces both. A change to one of them changes how both programs look: build and look at both.
- **fermata's closing log and closing safety net** (fermata 3.15.0 / 3.17.0; shared from fermata:Live 0.3.1, which uses them in its window, its
  recorder and its Fixer): `src/ui/ClosingLog.h`. It stays in fermata's folder, unchanged, under the same rules as the look files above. A change to
  it changes how both programs close. (Its safety net's log lines name "Fermata" in fermata:Live's logs too.)
- **fermata's ReTouch window** (fermata 3.35.0; shared from fermata:Live 0.4.0, whose Fixer opens it - the Primary has none): `src/ui/SpectralWindow.h`.
  The spectral picture with its selection tools (Rectangle, Time, Brush, feathering) and harmonics, and the window round it (ReTouch, Gain,
  De-click, Denoise, Consonants). It stays in fermata's folder under the same rules as the look files above (it includes only them and `src/core`).
  From fermata 3.52.0 it includes `src/ui/BusyLabel.h` (the stall watch's label, header only), which is shared with it under the same rules.
  It knows neither program: each hands it a `RepairContext` - how to read the audio, make the fixes, play them and keep them (fermata: new files
  in the take or edit; the Fixer: a fix version). A change to it changes both programs' ReTouch: build and try both.

- **The keys** (fermata 3.69.0, fermata:Live 0.10.16): `src/ui/KeyMap.h` (the keys that can be changed: what a key press becomes where the
  keyboard is, and the key file both programs read - `Documents\Fermata\Hot keys in use.fermatakeys`), `src/ui/HotKeysLines.h` (every key of
  both programs - fermata's list and fermata:Live's - with what it does: the standard keys) and `src/ui/HotKeysWindow.h` (the HotKeys window,
  each program showing its own list). They stay in fermata's folder under the same rules as the look files above (they include only them and
  `src/core`). Each program knows both lists, so each keeps the other's keys when it saves the file. A change to a window's keys in either
  program is a change to its line in HotKeysLines.h.
- **Windows that fit the screen** (fermata 3.71.0, fermata:Live 0.10.18): `src/ui/FitLayout.h`. A window's contents that would be squashed get a
  scroll bar instead (`WindowFit`, in `ToolWindow` - `src/ui/Uikit.h` - and in every dialog and window of both programs), a page's rows close up
  their gaps first (`fit::stack`), and no window is bigger than its screen (`fit::keepOnScreen`). It stays in fermata's folder under the same rules
  as the look files above (it includes only JUCE). A change to it changes how every window of both programs fits: build and look at both
  (`tools/fit-check.sh` looks at fermata's windows on small screens).
A file from one program's own folder joins this list as soon as the other program uses it (as fermata's look did in contract 3). From then on it is
shared, and the rules below apply to it.

## The rules

1. **Share, never copy.** When fermata:Live needs something fermata has, it uses fermata's file and that file joins the shared list. A copy would
   drift apart from the original without anyone noticing.
2. **Shared code uses only shared code.** Nothing in `src/core` includes or calls a program's own code (`src/ui`, `src/live`, `src/Main.cpp`,
   Re-HarmoniSer's own files), because the other program does not have it. The check enforces this. A program hands the shared code what it needs
   through the shared code's own interfaces (`std::function` hooks, abstract classes), as fermata already does with its plug-in hosting.
3. **One project file, read and written only by the shared code.** Each program rebuilds the project file from what it understands when it saves,
   and anything it does not understand is dropped. So everything either program keeps in a project must be in the shared model and in its loading
   and saving in `src/core/Project.cpp`, never in a program's own code. This includes fermata:Live's takes, flags, Fixer replies and fix versions.
   Otherwise the other program would silently lose them the first time it saved.
4. **The project file only grows.** Keys are added and never renamed, removed or given a new meaning. A key that is missing means its old default,
   so an older project still opens. That is why its version is still 1. A change that cannot follow this rule raises the project file's version (in
   `src/core/Compat.h` and the box above), and both programs must then read both versions.
5. **One list of sample rates.** Both programs offer `Project::kProjectRates` and nothing else. The number of channels at each rate comes from the
   audio driver and is never written into the code.
6. **A change to shared code keeps both programs building and the checks passing**: `tools/compat-check.sh`, `tools/sandbox-check.sh`, and the
   syntax checks of both programs' windows (see `CLAUDE.md`). The GitHub build builds both programs and runs the compatibility check on every upload.
7. **Numbers change on purpose.** A new shared file format, or a change to one, gets its name and number in `src/core/Compat.h` and a line in the
   box above, raises the contract version, and gets a check in `tests/compat_test.cpp` showing that the other program reads it. The check fails
   until all of these agree.
8. **Each program keeps its own version and history.** fermata's version is in `CMakeLists.txt` and its history in `CHANGELOG.md`. fermata:Live's
   version is in `src/live/Live.cmake` and its history in `LIVE-CHANGELOG.md`. A change to shared code goes in the history of the program whose
   work it was, under a line that starts **Shared:**, so the other program's next build knows to mention it.

## The files the programs share

| File | What it is | Written and read by |
|---|---|---|
| `<project>.fermata` | the project file (JSON), `"format": "Fermata project"` | `src/core/Project.cpp` |
| `Take Windows/*.fmtake`, `Edit Windows/*.fmedit`, `Mixer Windows/*.fmmix` | each take window, edit and mixer, in a file of its own | `src/core/Project.cpp` |
| `Recorded Media/*.wav` | the recordings: one WAV (BWF) per track per take | `src/core/TakeWriter.h`, `src/core/AudioEngine.cpp` |
| `Recorded Media/<window>/Live Chunks/<session>/` | a live recording as fermata:Live writes it (contract 2): `session.json`, the index (`"format": "fermata:Live session"`), and the chunk files `<track>.c000012.wav`, 30 seconds each, complete BWF WAVs | `src/live/SessionIndex.h`, `src/live/DriveWriter.cpp` - written and read by fermata:Live only |

**The Live Chunks folder (contract 2).** fermata:Live records every session in chunks, in a `Live Chunks` folder inside the take window's
folder (and in the same place on each backup drive, under a folder named after the project). After Stop it merges a take's chunks into ordinary
take files in the take window's folder - named and tagged exactly as fermata records them (`005 - First half - Main pair.wav`, 24-bit BWF with
the time of day and the "<window> / <take> / <track>" description) - checks them sample for sample against the chunks, and puts the take into the
project with the shared `Project` code (`src/live/TakeRegister.h`): a take group with its files, length, time, and a marker per gap. So fermata
opens a live recording as its own, with nothing to read in the index. fermata must leave a `Live Chunks` folder alone: it holds recordings not yet
merged (fermata:Live merges them when it next opens the project), and the chunks of merged takes go by themselves. "Create copy of entire project"
copies it like everything else, which is fine.

**Flags, replies and fix versions (contract 3).** They live in the project file, read and written by the shared code, so fermata keeps them:
- **A flag** is a take window marker (`Marker` in `src/core/Markers.h`) with `flag` set, the Primary's `note`, the time it was pinned
  (`pinnedAt`) and the Fixer's `replies` (text, who, when). Its `name` is `flagName (note, replies)` - "Flag: horn crack bar 34 | Fixer: fixed" - so
  fermata shows it as an ordinary marker. An ordinary marker is saved exactly as before (the new keys are only written for a flag).
- **A note** (fermata:Live 0.5.0, still contract 3) is a take window marker with `liveNote` set: a station's own jotting, its text in `note`, who
  wrote it (`by`, the name the station was given) and its station (`station`: "Primary" or "Fixer"), and `pinnedAt`. Its `name` is
  `noteName (text, by)` - "Note (Sam): the cello's chair creaks" - so fermata shows it as an ordinary marker. A flag also keeps `by` and `station`
  from 0.5.0. The keys are written only when set, so an older flag and an ordinary marker are saved exactly as before.
- **A fix version** is an entry of the take window's `fixVersions` (`FixVersion` in `src/core/Takes.h`): the take, the span it replaces (the
  take's samples), one file per track holding the fixed span, what was done, the flag it answers, the version it retries, and its `state`
  (0 waiting for review, 1 approved, 2 not used). The recording itself is never changed. **fermata's part, still to be built:** a review that goes
  through the versions one at a time, plays each against the original, and sets `state` (approve, or ask the Fixer for another attempt); an
  approved version is put into an edit the way fermata puts any fix in. Until then fermata keeps the versions as they are.
- fermata:Live's recorder also keeps the flags and versions of a session in its index (`flags`, `fixes`), so nothing is lost if the Primary's
  window is closed while the Fixer works; the Primary's window puts them into the project.
- **Reading a project another program writes**: `Project::readOnlyLoads` (off unless a program sets it) makes `Project::load` mend nothing on
  disk - a file it cannot read is read from its `.bak`, but neither is moved or copied (`filesync::readJsonWithBackup`'s `repair`). fermata:Live's
  Fixer sets it: a read that fell between the Primary's two renames of a save would otherwise put the previous save back. fermata does not set it.

- **The automatic backup** (fermata 3.91.0, still contract 3): fermata's automatic saves go into the folder `Automatic backup` inside the project
  folder (`Project::prepareBackupSave`): the project file and the window files, at the same paths from there, written by the same writer. The
  project's own files are then written only by a save the person asks for. fermata:Live does not write a backup - it saves the project itself,
  as it always did - and nothing reads the folder but fermata's offer after a start that follows no proper close (`Project::backupIsNewer`,
  `putBackupInPlace`).

- **Tempo maps** (fermata 4.0.0, fermata:Live 0.10.30, still contract 3): a project may have a folder `Tempo maps` holding `<name>.fmtempo`
  files (JSON, `"format": "Fermata tempo map"`, `"version": 1`; `TempoMapDef` in `src/core/TempoMap.h`), and a take window's file may have the
  key `tempoClick` (`TempoClickDef`: which map, from which bar to which, the click's sound, level and outputs). Both are new and optional: a
  project without them reads as before, and an older fermata ignores them. fermata:Live does not use the maps; it reads `tempoClick` with the
  take window and writes it back unchanged.

- **The bounce folder's name and the free insert point** (fermata 4.1.0, fermata:Live 0.10.31, still contract 3): a project's bounce folder is
  `_Bounced Media` (it was `Bounced Media`). Both programs use `Project::bouncedFolder()`, which gives the old folder for a project that has it
  and has not been renamed; only fermata renames (it asks). Paths saved as inside `Bounced Media` are read as inside `_Bounced Media` once the
  old folder is gone and the new one is there. An edit's file may have `insertSample` (a sample position; absent = the insert point is at
  `insertIndex`, as before): fermata:Live keeps it. An older fermata ignores `insertSample` and looks for bounces in `Bounced Media` (it makes
  that folder again, empty, beside the renamed one: harmless).

- **Bar marks** (fermata 4.2.11, fermata:Live 0.10.41, still contract 3; `src/core/BarMarks.h`): a take in a take window's file and an edit
  (in its `.fmedit` file, and each of its frozen versions) may have `barMarks`, a list of `{ "id", "t": seconds, "bar": number, "repeat":
  which time through (only when set) }` - on a take, seconds from its start; on an edit, seconds on its timeline. Optional; fermata:Live
  reads and keeps them (it has no bars lane); an older fermata or fermata:Live ignores them and drops them when it saves that window. A take
  being recorded keeps them in its take-notes file too.

- **Where the music is** (fermata 4.2.0, fermata:Live 0.10.32, still contract 3): a take in a take window's file may have `music`
  (`{ "state": 1 or 2, "in": samples, "out": samples, "hand": true }` - 1: the music is [in, out) of the take, 2: none in it; absent: not looked
  at yet) and the window `findMusic`. Both optional; fermata:Live keeps them; an older fermata ignores them (and drops them when it saves that
  window - the finder then looks again). A project may have a folder `Complete Session Takes` of exported files: nothing reads it.

## Still to decide

- **A project open in two programs at once.** Nothing stops fermata and fermata:Live from opening the same project together today, and their saves
  would overwrite each other. A project lock in the shared code, which both programs respect, is still to be added (fermata:Live's Primary window
  build is the natural place). Until then: open a project in one program at a time.
- **The program's name in recorded files.** fermata:Live's own recorder writes "fermata:Live <version>" as the software and "Fermata" as the BWF
  originator (as fermata does, so re-linking reads the files the same way). The shared audio engine is not used for recording by fermata:Live.

## History

- **Contract 1** (fermata 3.30.2, fermata:Live 0.1.0): the repository holds both programs. The shared core is `src/core` as it was in fermata
  3.30.1, with nothing in it changed. Added: `src/core/Compat.h`, this file, the check, and the frame of fermata:Live.
- **Contract 2** (fermata 3.30.2, fermata:Live 0.2.0): the live session index and the Live Chunks folder (above). `src/core/Compat.h` names the
  index's format; nothing else in the shared core changed.
- **Contract 3** (fermata 3.30.2, fermata:Live 0.3.0): flags (with notes and replies) on take window markers, fix versions in take windows (above),
  and fermata's look shared with fermata:Live (the `src/ui` files listed under Shared code). fermata's own behaviour is unchanged: an ordinary marker
  and a take window without fix versions are saved byte for byte as before.
  - Still contract 3 (fermata 3.35.0, fermata:Live 0.4.0): fermata's ReTouch window (`src/ui/SpectralWindow.h`) joined the shared files, for the
    Fixer. No file format changed, so the number stays.
  - Still contract 3 (fermata 3.39.0): surround Int and Ext Buses (`docs/SURROUND.md`). The project file gained keys, none changed: a bus's
    `"format"` ("9.1.6" ...; missing = stereo, as every bus was), a send's `"surroundPan"` and an output's `"outSurroundPan"` (missing = the
    defaults), an Ext Bus's `"hpFirst"` (missing = -1). fermata:Live reads and writes them through the shared code and never looks at them: its own
    mixer only uses a project's first mixer's main Ext Bus, which is always stereo (a surround Ext Bus is never a main output). The shared engine
    runs a stereo project exactly as before.
  - Still contract 3 (fermata:Live 0.5.0): notes on take window markers (`liveNote`, `by`, `station`; above). The project file gained keys, none
    changed, written only when set. fermata keeps them when it saves (through `src/core/Project.cpp`) and shows a note as an ordinary marker.
    fermata's WaveColour analysis of one block became `WaveColorCache::BlockAnalyser` (`src/ui/WaveColor.h`), unchanged in what it gives, so
    fermata:Live colours its live waveforms the same way.
  - Still contract 3 (fermata 3.40.0): the post-fader slot. The project file gained keys, none changed: the project's `"postFaderSlots"` (true;
    missing = off) and a strip's or bus's `"postSlot"` (a list of one slot, as `"slots"`; missing = empty). Both are written only when used, so a
    project that does not use them is saved as before, and the `"slots"` list still holds the four slots before the fader (an older version reads a
    project with a post-fader plug-in as one without it). The shared engine runs a project without the switch exactly as before; fermata:Live has no
    switch for it.
  - Still contract 3 (fermata 3.40.0): the Atmos tab. The mastering settings gained one key, `"atmos"` (the ticked buses, the LFE low-pass and its
    frequency, dither, the folder), written only once something differs from the defaults, and `"view"` can now be 3 (an older fermata clamps it
    to its own tabs). New shared file `src/core/AdmWriter.h / .cpp`, in `cmake/SharedCore.cmake`, used by fermata's Mastering window only.
  - Still contract 3 (fermata 3.42.0): edit versions ("Edit 1", "Edit 2" ...). An edit (in its `.fmedit` file) gained keys, none changed, written
    only when used: `"versions"` (a list of the frozen earlier versions, each `{number, subheading, frozenAt, laneShown, edit, mixer}` - `edit` a
    whole edit in the same shape as the edit itself, with no versions of its own; `mixer` a mixer snapshot), `"subheading"` and `"compareWith"`.
    Missing = no versions: the edit is Edit 1, as every edit was. A program from before reads such an edit as it is (the live version) and would
    drop the frozen ones if it saved it; fermata:Live carries them through unchanged (`src/core/Project.cpp`) and shows nothing of them. The
    listening copy's page and its notes file gained `"version"` (missing = not said: the comments go to the live version). New shared header
    `src/core/EditVersions.h` (freezing, comparing, putting back; header only), used by fermata's windows only.
  - Still contract 3 (fermata 3.50.0, fermata:Live 0.10.0): volume areas (`VolumeArea`, `src/core/Edit.h`; `src/core/VolumeAreas.h`). The project
    file gained a key, none changed: an edit's `"volumeAreas"` (missing = none), written only when the edit has one. fermata:Live reads and
    writes it through the shared code and never looks at it. The shared player multiplies an edit's areas into what it plays
    (`segmentsForEdit`); an edit without areas plays exactly as before. An older fermata does not read the key: it plays such an edit
    without its areas and drops them when it saves. Also shared from here on: Inter Medium in `src/ui/FontData.cpp` and
    `theme::figureFont` in `src/ui/Uikit.h` (the Fermata style UI's type, in both programs).
  - Still contract 3 (fermata 3.51.0, fermata:Live 0.10.1): the conversation with the listeners and an edit's score. The project file
    gained keys, none changed, each written only when it is set: on a comment (an edit's `"feedback"` list, and each frozen version's)
    `"editor"` (the editor's own note), `"replyTo"` (the key of the comment it answers) and `"madeIn"` (the version that was being made
    when the editor wrote it); on an edit `"score"` (the NAME of a PDF in the project's new `PDFs` folder - `Project::pdfsFolder`,
    `addScore`), `"scoreTop"` and `"scoreZoom"` (where its window was looking: a view, not part of undo). fermata:Live reads and writes
    them through the shared code and never looks at them. The listening copy's page gained `"history"` on a piece (`reviewpage::PastLane`;
    new shared header `src/core/ReviewHistory.h`, header only), written only when there are comments, and a note in the notes file that
    comes back may have `"re"` (what it answers). An older fermata reads such a project, ignores those keys and drops them when it
    saves - the replies then become ordinary comments, and the edit loses its score (the PDF stays in the folder). The page's source,
    `tools/review_page.html`, is the truth for `src/core/ReviewPageTemplate.inc` again (three lines of 3.42.0 had been made in the
    template only). Also shared from here on: `Pins` in `src/ui/Uikit.h` - any number of windows pinned, in both programs.
  - Still contract 3 (fermata 3.52.0, fermata:Live 0.10.2): the comments workflow and a listening copy of any version. The project file
    gained one key, written only when it is set: `"formVersion"` on a Mastering piece (the frozen version its listening copy is made of;
    absent = the newest). An older fermata ignores it and drops it when it saves. Nothing else in the file changed: `"madeIn"` is still
    written, but the listening copy now shows a reply in the lane of the comment it answers (`reviewpage::historyFor`). The comments'
    safety copy (`comments.json` in the project's comments folder) now follows a freeze (`Project::refreshCommentsCopy`), and on opening
    a project a listener's comment that is on a frozen version AND on the live edit is taken off the live edit (the repair for projects
    saved by fermata 3.51.0; fermata:Live opens such a project the same way). New in the shared code: `BounceSettings::overrides` (a
    frozen version rendered in the render's own copy of the project), `editversions::removeVersion`, `src/ui/BusyLabel.h`,
    `ProcessWindows` in `src/ui/Uikit.h`. The listening copy's page changed (two lines for each version, tabs); its `"history"` and the
    notes file that comes back did not.
  - Still contract 3 (fermata 3.53.0, fermata:Live 0.10.3): recording reliability. Nothing in the project file changed. New beside it:
    `<project folder>/Recovery/take-<id>.json`, what was written on a take while it recorded (`Project::saveTakeNotes`), read back by
    `Project::load` only for a take saved with length 0 and removed otherwise - either program opening the project does the same. New
    in the shared code: `CoreReservation::keepAwake` (both programs call it, each from its own message thread),
    `AudioEngine::RecEvent` / `takeRecEvents` / `noteLateBlock` and the silence for a stopped device (`TakeWriter::addSilence`), and
    `crashreport::closingFinished` / `closingHasFinished`. A take a stopped device left silence in is an ordinary take to both programs.
    Also: `"madeIn"` of a reply is never above the edit's live version number - brought down when a freeze is undone and when a project
    is read (`editversions::settleMadeIn`), so a project either program opens may be marked changed for that once.
  - Still contract 3 (fermata 3.54.0, fermata:Live 0.10.4): look and listen. Nothing in the project file changed (`"laneShown"` of a
    frozen version is still written; fermata no longer uses it). New beside the project: `<project folder>/Recovery/mixer-<mixer id>.json`,
    an edit's working mixer while fermata has an older version's settings in that mixer (`Project::stashMixer`). Only fermata's window
    code reads it back (`AppContext::restoreStashedMixers`, when a project opens); fermata:Live leaves it alone.
    Also new beside the project, and fermata's alone: `PDFs/<the PDF's name>.bars.json`, the bars fermata found on a score's pages and
    what the user put right (new header `src/core/ScoreBars.h`, header only, included by fermata's score window and the core tests;
    fermata:Live does not build it). It is made again from the PDF if it is missing, so a program that does not copy it loses only the
    corrections made by hand. The takes' bars the brackets are drawn from are the same `"barIn"` / `"barOut"` as before.
  - Still contract 3 (fermata 3.55.0, fermata:Live 0.10.5): nothing in the project file changed. `PDFs/<name>.bars.json` is now made
    by finder 2 (`"finder": 2`; one made by finder 1 is thrown away and made again) and gained, per page, `"reads"` (the numbers seen
    printed), per system `"above"` (the paper above it, packed), and `"looks"`, `"markScale"` and `"useReads"`. Still fermata's alone.
    New in the shared folder, all header-only and included only by fermata's score window and the core tests: `src/core/ScoreDigits.h`,
    `src/core/ScoreDigitShapes.inc` (generated by `tools/make_digit_shapes.py`; do not edit by hand) and `src/core/PdfWrite.h`.
    A PDF the user saves from the score window ("... - takes marked.pdf") is an ordinary file wherever they put it; nothing reads it back.
  - Still contract 3 (fermata 3.56.0, fermata:Live 0.10.6): timecode as MIDI (MTC). New in the shared folder: `src/core/Mtc.h` (header-only:
    reading MIDI timecode, making LTC that follows it, sending MIDI timecode). The shared engine (`src/core/AudioEngine.h/.cpp`) gained an
    input number of its own, `AudioEngine::kLtcFromMidi` (the last of the 256), whose audio is the LTC it makes from MIDI timecode while a
    MIDI port is open for it, and can send its LTC generator's time as MIDI timecode on a port. `src/core/Ltc.h/.cpp`: the generator says where
    it is (`positionSeconds`, `formatCode`), and the timecode numbers both ways (`timecodeFields`, `frameIndexOf`). The project file gained two
    keys, none changed, written only when set: `"ltcInPort"` and `"ltcOutPort"` (MIDI port names); with `"ltcInPort"` set, `"ltcInput"` is
    255 and the LTC track's input is 255. fermata:Live opens no MIDI timecode port, so in it that LTC track records silence; nothing else in
    fermata:Live changes. A project that never chose a MIDI port is saved byte for byte as before.
  - Still contract 3 (fermata 3.57.0, fermata:Live 0.10.7): an import laid out like a take window. The project file gained, on a track,
    `"mics"`, `"micsL"` and `"micsR"` (the mics remembered for it, joined by "|"; written only when there are some) and, at the top,
    `"lastImportWindow"` (the take window last imported into); none changed. `TrackDef` has `mics`, `micsLeft`, `micsRight`; `Project` has
    `lastImportWindow`. `ImportPart` has `kOneSide` / `sourceRight` (a stereo track of which a take has only one side: `copyImportFiles`
    writes silence on the other); `joinStereoPairs` / `stereoPairCandidates` name a pair "<name> L-R" when a file of its own already has the
    pair's name (a Decca tree's centre). New header `src/core/TrackLayout.h` (fermata's import and take window only); `src/core/StereoJoin.h` gained
    `writeJobs`, `planInto` and `applyInto` (fermata only). Nothing in fermata:Live uses them; its projects keep the new keys as they are.
  - Still contract 3 (fermata 3.58.0, fermata:Live 0.10.8): the strips' order in a mixer window, a bus solo, two shared UI files. A mixer in
    the project file gained `"stripPlaces"` (a list of `{ "strip", "after" }`: an Int Bus, an Ext Bus that is not a main output, or a VCA
    shown right after another strip, "after" left out = first; written only when there are some); nothing changed. `MixerState` has
    `StripPlace` / `stripPlaces` (message thread only, never read by the audio thread); new header `src/core/StripOrder.h` (the order, a move,
    back to the usual place, and `forget` for strips that go); `Project::forgetStrips`, called by `removeTrack`, `removeEmptyTracks`,
    `removeBus` and `removeVca`; `StereoJoin` moves a place after one of the two mono tracks onto the stereo track. fermata:Live keeps the
    key as it is and shows its strips in the usual order. `AudioEngine`: a strip that feeds a soloed channel plays only the sends and output
    that lead to it (`Node::soloSelf`, `soloAfter`); a soloed track or anything after a soloed channel plays as before. `src/ui/SpectralWindow.h`:
    `JobDialogBase`'s bar shows the moving stripes and the seconds while a job's progress has not moved for a second. `src/ui/WaveColor.h`:
    `WaveColorCache` keeps a queue (newest first), can run up to four workers (`setWorkers`, fermata only; one by default), each with its own
    format manager, at low priority, and waits while `holdOff` says so (fermata: while recording).
  - Still contract 3 (fermata 3.59.0, fermata:Live 0.10.9): WaveColour while recording. Nothing in the project file changed.
    `AudioEngine::LiveFeed`: per recorded track, the mean of its first two channels in a ring of about 1.5 s (`std::atomic<float>`, written by
    the audio thread - by the message thread at Stop, once the audio thread has left the take - read by one other thread, which can tell when
    it fell behind: `begun` / `count` and fences, as a seqlock), with the colours worked out from it under its own lock and `ended` /
    `fileDone`. Made only after `setLiveFeeds (true)` (fermata, while WaveColour is on); fermata:Live never calls it. `RecTrack::feed` is fed
    wherever the take's file and live waveform are (`deliverFromRing`, the direct path, the silence for a device that was away); the direct
    path's outsize block (written to the file as silence) now gives the live waveform and the feed that silence too. `WaveColorCache::put`
    (`src/ui/WaveColor.h`): colours for a file worked out elsewhere, kept and saved as its own (fermata only).
  - Still contract 3 (fermata 3.60.0, fermata:Live 0.10.10): automation snap. `AutoLane::snap` (on by default). The project file (an edit's
    automation lane) gains `"snap": false` only on a lane with snap off; a lane without the key has it on, so older files read as before and an
    older fermata ignores the key. The undo hash changes only for a lane with snap off. Stereo-linked preamps: `Project::preampLinks` (pairs of
    driver inputs, left and right), saved as `"preampLinks": [ { "left", "right" } ]` only when there are any (an older program ignores it);
    `setPreamp` on an input of a pair sets the other the same (fermata:Live's strips call it too, so a pair made in fermata is honoured there);
    `adoptPreamp` (what the hardware reports) is not copied. `desk::DeskScale::fine` (`src/ui/DeskLook.h`): more marks on a tall scale, off unless
    set (fermata's input strip with no preamp controls); fermata:Live does not set it.
  - Still contract 3 (fermata 3.61.0, fermata:Live 0.10.11): the knock weighting. Nothing in the project file changed. `src/ui/WaveColor.h`:
    `knockweight` (a weighting 0 - 3 each program sets from its own settings, read when drawing: `shownAt (argb, levels, lows, k)`); every
    block's share of sound below 100 Hz (`WaveColorData::low`, `BlockAnalyser::colour (..., lowShare, before)` - `before`, the half block before
    the block, lets a knock at a block's edge be measured fully; each program's live colours pass it), written as one byte a block at the END of a `.fwcol`
    colour file - an older program reads the colours and levels and stops there; a file without the shares is worked out again by the new one.
    `AudioEngine::LiveFeed::low` (fermata's colours while recording). `src/ui/Uikit.h`: `RainbowButton::onMenu` (right-click) and its dots.
    The listening copy (`src/core/ReviewPage*`): `Spec::editor`, written into the page as `"editor"` when given; `MasterJobSpec::editorName`.
    Notes returned from a page (`.fmnotes`) are unchanged.
  - Still contract 3 (fermata 3.62.0; fermata:Live unchanged at 0.10.11): `src/core/AudioGather.h` is new - "Import source tracks to project
    folders" (the audio a project plays from outside its folder, copied in, checked, and the project pointed at the copies). Header only and
    included by fermata only, so fermata:Live's build is unchanged. Nothing in the project file changed: the copies are ordinary paths inside
    the folder, saved as before.
  - Still contract 3 (fermata 3.66.0, fermata:Live 0.10.12): an edit's pages of its score. `EditDef::scoreFirstPage` / `scoreLastPage` (counted
    from 1; 0 = from the first page / to the last). An edit in the project file gains `"scoreFirstPage"` and `"scoreLastPage"` only when they
    are set (inside the score's keys, so only for an edit with a score); an edit without them reads as before (the whole PDF), and an older
    program ignores them. They are view keys (`kEditViewKeys`: saved, never undone; an undo keeps the live edit's). `Project::addScore` sets
    them back to 0 when the edit gets another PDF. fermata:Live has no score window and no edits of its own; it reads and writes the keys
    like the others. Nothing else changed.
  - Still contract 3 (fermata 3.67.0, fermata:Live 0.10.14): the pass with Fable over the MIDI timecode. Nothing in the project file changed
    (the offset of MIDI timecode is a setting of the computer, kept by fermata in its own settings). `src/core/Mtc.h`: `mtc::BlockClock`
    (the blocks' steadied clock); `MtcReader::read (Ref&)` (the audio thread's read: false = not read this time, the caller keeps what it
    had - `ref()` is for the message thread and the tests); a release fence in both seqlock writers; the 24 / 23.976 decision takes eight
    messages in a row; `MtcChase::fill (..., offset)` trims the generator's speed and counts the times it was set (`timesSet`); `LtcCompare`
    (the LTC on an audio input against a generator, for measuring the offset); `MtcInput` / `MtcOutput`: `isOpen()` is an atomic flag,
    `closeIfGone()`. `LtcGenerator::setSpeed` (`Ltc.h`; 1 after `start` / `startExact`, and then every bit is as long as before).
    `AudioEngine`: `setDeviceLatencies` (called by `audioDeviceAboutToStart`; 0 without a device), `setLtcMidiInOffset`,
    `setLtcCompareInput` / `ltcCompareResult`, `closeLtcMidiPortsThatAreGone`. fermata:Live calls none of them. `Project.cpp`
    (`relinkAudio`): a take file counts as recorded here only when it has neither of its two original names.
  - Still contract 3 (fermata 3.68.0, fermata:Live 0.10.15): video in the edit. `EditVideo` (`src/core/Edit.h`) and `EditDef::videos`,
    `showVideo`. An edit in the project file gains `"video"` (its clips: id, file / rel, start, length, fps, width, height, locked only when
    false, synced, and "sound" - the camera's sound, a WAV in the project's "Video Sound" folder, with "channels" so a project copy takes it)
    only when it has clips, `"videoSound"` (each clip's sound on / level: a view key, never undone) only when one is set, and `"showVideo":
    false` only when the lane is hidden. An edit without them reads as before, and an older program ignores them (and drops them when it
    saves). Part of undo: the clips. `src/core/VideoSync.h` is new (lining a clip up: header only, included by fermata and the tests, so
    fermata:Live's build is unchanged). fermata:Live shows no video; it reads and writes the keys like the others.
    The clip's "sound" may also hold "ltc" (the channel of the camera's sound that carries timecode; absent: none). Playback gained a track
    beyond the project's own for that sound (`PlaySegment::cameraRate` / `cameraSkip`, `PlaybackSession::monitorTrack` / `monitorGain`,
    `cameraSoundSegments`, and in the engine `playMixerLatency`, `heardDelaySeconds`, `setPlaybackMonitorGain`): only a play that asks for
    it has one, so every other play - and all of fermata:Live - is as before; it reaches no mixer and so no bounce or export.
    `ToolWindow` (`src/ui/Uikit.h`) knows when it is JUCE's kiosk window (`isKiosk`): no window of fermata:Live is.
  - Still contract 3 (fermata 3.69.0, fermata:Live 0.10.16): the keys can be changed. Nothing in the project file changed: the keys are the
    computer's, in a file of their own both programs read and write (`Documents\Fermata\Hot keys in use.fermatakeys`, JSON: `"fermataHotKeys": 1`,
    `"name"`, and `"keys"` - one entry for each key that is not the standard one: `"section"` (a list of HotKeysLines.h), `"default"` (its standard
    key, as the list writes it), `"key"` (the key that does it now, "" for none)). An entry a program does not know (a later program's window) is
    kept when it saves. New shared files: `src/ui/KeyMap.h`, `src/ui/HotKeysLines.h`; `src/ui/HotKeysWindow.h` joined them (fermata:Live shows it).
    `src/ui/SpectralWindow.h` marks the ReTouch window's keys as its list's (`KeyMap::setSection`).
  - Still contract 3 (fermata 3.70.0, fermata:Live 0.10.17): `desk::PeakHold` in `src/ui/DeskLook.h` - the HEADROOM display of both programs'
    input strips (the peak held since a reset; each program keeps its own peaks: fermata's AppContext, fermata:Live's StationModel). Nothing in
    a project file changed.
  - Still contract 3 (fermata 3.71.0, fermata:Live 0.10.18): `src/ui/FitLayout.h` joins the shared files (windows that fit the screen: a scroll
    bar instead of squashed controls, no window bigger than its screen); `ToolWindow` (`src/ui/Uikit.h`) and the ReTouch window's own window in
    each program fit their contents. Nothing in a project file changed.
  - Still contract 3 (fermata 3.76.0, fermata:Live 0.10.21): two things more in a project file, both written only when there is something to
    write, both read as "none" when missing - so a project made before reads as it did, and an older program reads a new one as it always
    did (it does not know them, and a project it then saves has lost them: the fixes themselves stay, only their memory goes).
    In a piece's file (an edit's `regions` / `overdubs` > `files`): `"before"` - what that track of the piece played before each offline
    change swapped a file in, oldest first: `"file"` (a path, as the file's own), `"channels"`, `"fileStart"` (when not 0), `"name"` (the
    piece's name then). In an edit: `"specGains"` - the Mastering window's gain boxes: `"id"`, `"when"`, `"gainDb"`, `"at"`, `"shaped"`,
    `"boxes"` (`t0 t1 f0 f1`), `"tracks"`, `"files"`. Shared code: `RegionFile::before` / `swapIn`, `EditDef::revertToOriginal`,
    `takeOffFiles`, `healFixJoin`, `mergePieces` (glueSnip's body), `EditDef::SpecGain` (`src/core/Edit.h`); `applyRegionJob` remembers
    (`src/core/EditFix.h`); `Project::originalFileOf`. `SpectrogramView::selectBoxes` / `selectedBoxes` (`src/ui/SpectralWindow.h`).
  - Still contract 3 (fermata 3.82.0, fermata:Live 0.10.25): a mixer file for the mixer of every Edit. Nothing that was written
    changed: an Edit's `.fmedit` still holds its mixer under `"mixer"`, and that is still the copy that is read. New beside it:
    `Mixer Windows/<the Edit's name>.fmmix`, the same mixer as an ordinary mixer file (`"format": "Fermata mixer"`, `"mixer"`, `"tracks"`,
    `"buses"` - what `Project::importMixerFile` reads), written by the same save, after the Edits' files. New in the project file:
    `"editMixerFiles": [ { "id", "name", "file", "print", "edit" } ]` (the mixer's id, its file, the mixer's fingerprint when the file was
    written, its Edit's id), only when there are Edits. **They are NOT in `"mixerFiles"`**: a program reads every file in that list as one
    more mixer, so an older one would have each Edit's mixer twice. An older program does not know the new key: it opens the project as
    it always did, drops the key when it saves and leaves the files where they are; the newer one, opening the project after that, takes
    each file back under its name when it holds that mixer (`Project::refreshWindowFileHashes`) and writes it again. A project without the
    files gets them when it is opened (`Project::writeEditMixerFiles`: only those files, never the project file, never when
    `readOnlyLoads` - fermata:Live's Fixer). Also shared: `Project::mixerSheet` (a mixer in words, for the log).
  - Still contract 3 (fermata 3.83.0, fermata:Live 0.10.26): in the project file's `"mastering"`, `"prepare": true` (only when ticked) and
    `"prepareSeconds"` (only when not 5): "Give plug-ins time to prepare" (`MasteringDef::prepareOn` / `prepareSeconds`; the shared
    `Bouncer` waits that long after starting its copy's plug-ins before it renders through them). Missing = off, so a project made
    before reads as it did; an older program ignores the keys and drops them when it saves. fermata:Live reads and writes them through
    the shared code and never looks at them.
  - Still contract 3 (fermata 3.84.0, fermata:Live 0.10.27): in an edit, `"showFxJoins": false` (only when off) - fermata's edit window
    hides the joins offline fixes made (`EditDef::showFxJoins`, `isHiddenJoin`). A view key like `"showMarkers"`: in `kEditViewKeys`
    (saved, never an undo step). Missing = shown, as before; an older program ignores it and drops it when it saves.
  - Still contract 3 (fermata 4.2.21, fermata:Live 0.10.51): three keys more in a project file's `"windowBounds"` (a map of window
    key to text, which every version reads and writes whole, so an older program keeps them as they are): `"picturechannels:off"` - the
    ids of the tracks left out of the ReTouch and Noise mode pictures; `"seemixer:hidden"` and `"seemixer:alone"` - the ReHarmoniSer's
    See mixer (a track's id, a colon, the channel's number). Missing = every channel in the picture, as before. Shared code:
    `src/core/PictureChannels.h` (new: `pictureChannels`, `pictureChannelsText`, `picchan::merged`); `SpectralRepair::spectrogram`'s
    `use` (`src/core/SpectralRepair.h`); in `src/ui/SpectralWindow.h` `RepairContext::pictureOff` / `keepPictureOff` (a program that
    keeps no choice leaves both empty - fermata:Live's Fixer does), `PictureChannelsPanel`, and `JobDialogBase::checkStep`.
  - Still contract 3 (fermata 4.2.23, fermata:Live 0.10.52): one more kind of key in a project file's `"windowBounds"`,
    `"wavecolour:<window id>"` = `"1"` - that take or edit window shows its waveforms in colour (missing: it does not). Shared code:
    `AudioEngine::askQuickStop` / `quickStopPending` / `playedForMs` (`src/core/AudioEngine.h`, `.cpp`: any thread may ask what plays to
    fall silent; refused while a take records); `src/core/SpacePresses.h` and `src/core/KeyWatch.h` (new), with `keywatch::tick`,
    `messageTick` and `keyIsDown` defined in `src/core/CoreReservation.cpp`; `WaveColorCache::sizeOf` (`src/ui/WaveColor.h`).
    fermata:Live uses none of the new calls.
  - Still contract 3 (fermata 4.2.24, fermata:Live 0.10.53): one new key in a project file, in `"mastering"`'s export settings beside
    `"formSingle"`: `"formName"` - the user's own name for the one listening copy with all the pieces in it (`MasteringDef` `vm.formName`;
    `listeningCopyFileBase` in `src/core/MasterExport.h` makes the file's name of it). Written only when there is one, so a project
    without it is written - and hashed for the history - exactly as before; missing = the file is named after the album or the project,
    as it always was. An older program ignores the key and drops it when it saves. Shared code besides: `ShuttleAudio` and
    `PlaybackSession::setShuttle` / `setShuttleSpeed` / `isShuttle` (`src/core/Playback.h`, `.cpp`: a session that plays its stretch from
    memory at any speed, forwards or backwards - a session without it is exactly as it was); `AudioEngine::isShuttling` /
    `setShuttleSpeed` (`src/core/AudioEngine.h`); `Project::writeBackEdit` (`src/core/Project.h`, `.cpp`), with the list of what an undo
    keeps moved into `keepOutsideUndo` (the same lines, now called from two places); `src/core/TrimCopy.h` and `src/core/Shuttle.h` (new,
    headers only); in `src/core/StripOrder.h` an Ext Bus that is a mixer's main output is `movable` - a project in which one was given a
    place (`stripPlaces`) while it was not main, and then made main, now shows it at that place (it showed it at its usual place).
    fermata:Live uses none of the new calls.
  - Still contract 3 (fermata 4.2.25, fermata:Live 0.10.54): one new key in a project file, inside an entry of an edit's
    `"volumeAreas"`: `"shapes"` - a volume change DRAWN BY HAND: for each of its tracks (`"track"`) its `"points"`, each `"at"` (samples
    on the edit's timeline), `"db"` and `"key"` (which point it is: the same number on every track for a point the tracks got together).
    Written only for a drawn change, so an edit without one is written - and hashed for the history - exactly as before. The entry's
    `"from"`, `"to"`, `"fadeIn"`, `"fadeOut"` and `"tracks"` are still written beside it (the span of the points, the fades the change
    last had as a plain one, the level each track's points reach): a program from before reads those, plays that plain shape, and drops
    the points when it saves. Shared code: `VolumeArea::Point`, `shapes`, `makeDrawn`, `pointsOf`, `addPoint`, `addPointAll`,
    `movePoint`, `removePoint`, `makePlain`, `mapPoints`, `fit`, `tidy`, `AreaGain::pts` / `shift` (`src/core/Edit.h`; `touches`,
    `setDb`, `isEmpty`, `gainFor` and `EditDef::areaGainAt` / `rippleAfter` know a drawn change); `Riders` (`src/core/EditVersions.h`)
    and `retime` (`src/core/Retime.cpp`) carry each point with its music. Nothing saved: `RepairParams::consonantKeep`
    (`src/core/SpectralRepair.h`), honoured by `audioops::applyFix` (`src/core/AudioOps.cpp`), with `consonants::levelSpec`, `levelGain`,
    `levelText` (`src/core/Consonants.h`); `src/core/PlayBand.h` (new, header only) and `AudioEngine::setNextPlayBand`,
    `changePlayBand`, `playBandOn` (`src/core/AudioEngine.h`, `.cpp`: applied to the outputs only for the play that asked, never while a
    take records); in `src/ui/SpectralWindow.h` `RepairContext::band` (null: no Play band button - fermata:Live's Fixer leaves it so),
    and the Consonants tab's "In the box" level, which every program that shows the window gets.
  - Still contract 3 (fermata 4.2.26, fermata:Live 0.10.55): nothing new is saved or read. `MixerState::asleep` (`src/core/Mixer.h`) and
    `Project::lazyEditMixers` (`src/core/Project.h`; false unless a program sets it - fermata does, fermata:Live does not): with it on,
    `Project::fromVar` reads an Edit's mixer with its plug-ins kept as saved (`InsertSlot::savedDescription` / `savedState`, the way a
    plug-in that could not be started has always been kept) and starts none; `Project::wakeMixer` starts them later, at the engine's
    rate. A sleeping mixer is written by `toVar` exactly as it was read, so a project opened and saved by fermata 4.2.26 without its
    edits being used is the same file an older fermata, or fermata:Live, wrote and reads. `Project::applyMix` into a sleeping mixer
    starts nothing; `Project::pluginsMissingFrom` counts a sleeping mixer's saved plug-ins as expected of a render. A render copy
    (`cloneForRender`) is never read asleep. `src/ui/SpectralWindow.h`: `RepairDialog::checkStep ("fix-write")`, for tools/fit-check only.
  - Still contract 3 (fermata 4.2.27, fermata:Live 0.10.56): nothing new is saved or read. `audioops::PieceResult` has two more members
    (`sourceStartsLater`, `sourceEndsSooner`, false unless `fixPiece` sets them), which `applyRegionJob` (`src/core/EditFix.h`) reads: a
    repaired file that stops where its source file does is taken (silence beyond it, as before the fix). `RepairContext` (`src/ui/SpectralWindow.h`)
    has `whyNotApplied`, optional; a program that leaves it empty gets the window's old message.
  - Still contract 3 (fermata 4.2.28, fermata:Live 0.10.57): nothing new is saved or read. `Project::mixerToVar` now also writes a send
    whose level is Off when an Edit's automation lane with points drives it (the same entry, `"gainDb": -100`, that has always been written
    for a send at Off holding plug-ins, and that every version reads as a send at Off). `automationPlanFor` (`src/core/Playback.cpp`) makes
    such a send in the mixer, at Off, when it is missing. A plug-in's saved description keeps its file's path; fermata 4.2.28 may write a
    different path (where it found the plug-in on this computer) - a path, as before.
    `src/ui/SpectralWindow.h`: `HumPanel::rowsWanted` (layout only).
  - Still contract 3 (fermata 4.2.29, fermata:Live 0.10.58): nothing new is saved or read. `src/core/Playback.h`, `.cpp`: `AreaFix`,
    `areaFixFor` and `PlaybackSession::setAreaFix` - a volume change of an Edit altered while it plays, put right in what the session
    hands over (`pull`, after the ring is read; not the shuttle); `src/core/AudioEngine.h`: `AudioEngine::setAreaFix`. A session no
    program gives a fix plays exactly as before (one pointer looked at per block). fermata's Volume adjustment box calls it; fermata:Live
    does not.
  - Still contract 3 (fermata 4.2.30, fermata:Live 0.10.59): nothing new is saved or read. `src/core/Playback.h`, `.cpp`:
    `segmentsForMatching` and `mixForMatching` - an Edit's pieces on chosen tracks mixed to one channel for take matching (fermata's Find
    other versions). New functions only; nothing that plays or records changed.
  - Still contract 3 (fermata 4.2.31, fermata:Live 0.10.60): nothing new is saved or read. `src/core/TakeMatch.h`, `.cpp`: `PitchPrint`,
    `pitchPrintOf`, `PitchOffset`, `pitchOffset` and `mixRange` - new; `analyseRange` reads through `mixRange` and gives what it gave.
    `src/core/Retime.h`, `.cpp`: `PitchLine`, `Stream::pitch`, `Request::cents0 / cents1 / word`, three more arguments with defaults on
    `makeFitPlan`, one each on `applyFit` and `stretch`; `stretch` without a pitch line runs the same steps as before (`stretchCore`).
    Only fermata's Find other versions gives a pitch.
    `src/core/Edit.h`: `EditDef::commitJoin` now also commits a join made by an offline fix when its crossfade has been moved off its
    mark (the pieces' edges go to the middle of the crossfade; the sound is the same). A project saved by 4.2.31 and opened by an
    older fermata reads the same and plays the same; an older project opened by 4.2.31 has such joins committed as it loads.
  - Still contract 3 (fermata 4.2.32, fermata:Live 0.10.61): nothing in the project file changed. `src/core/Edit.h`: a join is a fix
    join only while BOTH of its pieces carry the fix's mark (`isFixJoin`: `fixIn && fixOut`, was either) and they are the same take
    (`sameTakeFamily`, `takeFamilyName`); `settleFixJoins()`, run with `commitAllJoins()`, takes the marks off any other join, which is
    then an ordinary, numbered one. A project saved by 4.2.32 and opened by an older fermata reads and plays the same (such a join is
    simply an edit point there too); an older project opened by 4.2.32 has such joins settled as it loads. The whole-program check, in
    shared files: `src/core/Mtc.h` - `mtc::PortRetry` (a MIDI port that is not there is looked for once in two seconds);
    `src/core/KeyWatch.h` - `KeyWatch::active`, `waitFor` (the watcher rests while its owner says a press could do nothing; fermata
    only - fermata:Live has no watcher); `src/core/Retime.cpp`, `src/core/StereoJoin.h` - ids that mean "none" are null;
    `src/ui/DeskLook.h` - the meter scale's marks are two lasting lists; `src/ui/HotKeysLines.h` - the line for "Save this window"
    (gone since 3.91.0) is now the line for Go back to the last save; taken out, used by neither program:
    `AudioEngine::ltcMidiInOffset`, `PlaybackSession::getShuttleSpeed`, `Turn::toLevel` (`ScoreBars.h`), `aafwrite::auidBytes (String)`,
    `WaveColorCache::sizeQuestionsAsked`, `wavestore::loadThumbnail`; `src/ui/FermataLookAndFeel.h` - one line with two equal branches.
    `tools/tool-checks.sh`: the test programs of the address and thread checks are compiled at -O0 -g1.
  - Still contract 3 (fermata 4.2.33, fermata:Live 0.10.62): nothing in the project file changed. The whole-program check, part 2
    (recording and saving), in shared files: `src/core/WavRepair.h` - `wavrepair::checkFinished` (a finished take's file is looked at
    once more: whole, header put right, cut short, or unreadable); `src/core/AudioEngine.cpp/.h` - the finisher calls it for every
    track of a take (`Finishing::endNote`, `Finishing::rate`); a file that is short or unreadable is reported through the existing
    "stopped taking data while it was finished" path. `src/core/FileSync.h` - `filesync::readTextPatiently`: a file that is there, is
    not empty and reads as nothing is asked for again (three tries, 150 ms apart) before `readJsonWithBackup` takes it as damaged;
    fermata:Live reads its own files through the same function. `src/core/Project.cpp` - `Project::putBackupInPlace` reads and checks
    the whole backup before it writes anything. `tests/core_test.cpp` is split into 265 functions (`TEST_PART`); `tools/tool-checks.sh`
    is as it was before 4.2.32 again.
  - Still contract 3 (fermata 4.2.34, fermata:Live 0.10.63): nothing in the project file changed. The whole-program check, part 3 (files
    that leave fermata and come back), in shared files: `src/core/AudioOps.h` - `AudioJob::addTidy`: a job says what takes its new files
    away again, and that runs when the job ended well but its result is not used (a Cancel after the work's last look, a window that
    has gone, a newer start). A job that adds none - fermata:Live's fixer among them - behaves exactly as before.
    `src/core/AudioOps.cpp` - `audioops::spliceFile` refuses a corrected file that is not whole or changes while it is read, and writes
    in the source's own format (float stays float); `audioops::fixTakeFiles` adds its tidy. `src/core/StereoJoin.h` (`writeJobs`),
    `src/core/ImportPlan.cpp` (`copyImportFiles`) add theirs. `src/core/RxWatch.h` forgets the failed-read count of a file no longer
    watched (fermata only: fermata:Live has no watcher).
  - Still contract 3 (fermata 4.2.35, fermata:Live 0.10.64): the fourth part of the whole-program check (edit operations and undo).
    No file format and no saved value changed. `src/core/Edit.h` - `EditDef::settleFixJoins` takes the snip marks off a join between
    two different takes (as it does for fix joins since 4.2.32), and `EditDef::commitAllJoins` goes over the joins until nothing moves
    (it made one pass; the rest happened at the next change). Both run inside `Project::changed()`; fermata:Live's own code
    makes no edits (nothing in `src/live` uses `EditDef`), so nothing it does comes out differently. `tests/core_test.cpp` - the undo
    of every saved value, and random edit operations with undo and redo all the way.
  - Still contract 3 (fermata 4.2.36, fermata:Live 0.10.65): the fifth part of the whole-program check (the mixers and routing), and
    an edit's ends. No file format and no saved value changed. `src/core/Edit.h` - `EditDef::commitAllJoins` ends with `hardenEnds()`
    (the two ends of an edit always have a fade, after every change). `src/core/Project.cpp` / `Project.h` - `routeLeadsTo`,
    `outputAllowed`; `sendAllowed` follows outputs as well as sends; `showVca (.., false)` lets go of that VCA's solo in the mixer, and
    a VCA read from a file is soloed only where it is shown. fermata:Live's own code makes no edits and asks none of the routing
    questions (nothing in `src/live` uses `EditDef`, `sendAllowed` or `showVca`); a project it has written is read by the same code as
    before, and the only difference a reader can meet is a VCA that was saved soloed in a mixer with no strip for it.
  - Still contract 3 (fermata 4.2.37, fermata:Live 0.10.66): the sixth part of the whole-program check (mastering, bouncing and
    exports). No file format and no saved value changed. Shared files touched: `src/core/Bounce.cpp` (a NORMALISED bounce that cannot
    go on removes the final file it had begun; fermata:Live's own bounce does not normalise, so it never comes there),
    `src/core/MasterExport.cpp`, `src/core/Ddp.cpp` / `Ddp.h` (`ddp::replaceSet`), `src/core/ReviewPage.cpp` (built into fermata:Live
    with the rest of the core; nothing of fermata:Live's calls them), and `tests/core_test.cpp`.
  - Still contract 3 (fermata 4.2.38, fermata:Live 0.10.67): the seventh part of the whole-program check (files and messages from
    outside). No file format and no saved value changed. Shared files touched: `src/core/TextBytes.h` (`td::textFromFile`),
    `src/core/Project.cpp` (`importMixerFile` and `importWindowFile` read through it and look at the file again after its ids are
    exchanged), `src/ui/KeyMap.h` (the hot keys file, which both programs load, read through it), `tests/core_test.cpp`,
    `tests/fuzz_readers.cpp` (target "files"). fermata:Live's own: `src/live/StreamServer.cpp`, `tests/live_recorder_test.cpp`.
  - Still contract 3 (fermata 4.2.39, fermata:Live 0.10.68): the eighth part of the whole-program check (snappiness and a long
    session). No file format and no saved value changed; what is worked out is worked out with less work, and comes out the same.
    Shared files touched: `src/core/Project.cpp` (`restorePiece`: an edit coming back on undo makes its two look-up lists only when
    asked), `src/core/Edit.h` (`EditDef::resolveAutomation` finds a point's piece in a sorted list), `src/core/Automation.h`
    (`lanesSignature`, a number kept in memory only, is made a word at a time), `src/core/VolumeAreas.h`
    (`volumeareas::loneChangesAsAreas`, moved here from fermata's edit window), and `tests/core_test.cpp`. All of it is about
    edits, which fermata:Live does not have: built into it with the rest of the core, called by nothing of its own.
  - Still contract 3 (fermata 4.2.40, fermata:Live 0.10.69): the ninth and last part of the check of the whole of both programs
    (clean-up). Code that nothing called was taken out and five pieces of code that stood twice stand once; no file format, no
    saved value, no message between the two programs and nothing either program does changed. Shared files touched:
    `src/core/Project.h` / `Project.cpp` (undo and redo share one body; the Trim window's unused "no step yet" mark of 4.2.19
    is out), `src/core/Edit.h`, `MasterRender.h` / `.cpp`, `Shuttle.h`, `BarMarks.h`, `CoreReservation.h` / `.cpp`,
    `RateBridge.h`, `MasterDef.h`, `WaveStats.h`, `AudioFormats.h`, `TrimCopy.h` (two comments), `ImportPlan.cpp` (one line
    split in two), and `tests/core_test.cpp`. One setting is no longer WRITTEN by fermata (`masterFolder`, which nothing read):
    an old settings file that has it is read as before and the value ignored, as it always was.
  - Still contract 3 (fermata 4.3.0, fermata:Live 0.10.70): **the immersive mix** (docs/IMMERSIVE.md) - an Edit's mixer may hold a second
    mix. New keys, all optional (rule 4: the file only grows; a project without them is as it always was):
    in a mixer (`Mixer Windows/*.fmmix`) `immersiveMix` (an object with `strips`, `busStates`, `vcaStates`: the mix that is not written
    at the top level) and `immersiveOn`; in a mixer's bus `mixFormat` and `monitor`; in a send's or an output's `surroundPan` /
    `outSurroundPan` the key `bed`; in an edit (`Edit Windows/*.fmedit`) `immersiveLanes` and `immersiveAutoBefore`; four new automation
    parameter names (`posx`, `posy`, `posz`, `possize`). **The stereo mix is always the one written where a mixer's mix and an edit's
    automation always were**, whichever is loaded - so fermata:Live, and a fermata from before 4.3.0, read the stereo mix exactly as
    before. fermata:Live 0.10.70 has the new code, so it keeps an immersive mix through a save (and never plays one: its own mixer is
    stereo). **A fermata or fermata:Live from before these versions that SAVES the project drops the immersive mix** (rule 3: a program
    cannot keep what it does not understand) - and would leave lanes with the new parameter names in the stereo set where they do nothing.
    Shared files touched: `src/core/Mixer.h`, `Edit.h`, `Automation.h`, `Project.h` / `.cpp`, `AudioEngine.h` / `.cpp`, `Playback.cpp`,
    `Bounce.h` / `.cpp`, `MasterRender.cpp`, `MasterExport.cpp`, `VideoExport.cpp`, new `src/core/Immersive.h`; `src/ui/SurroundUi.h`
    (fermata's own: the old panner is out); `tests/core_test.cpp`.
  - Still contract 3 (fermata 4.4.0, fermata:Live 0.10.71): **the immersive mix, build 2** - headphones and Dolby's settings. New keys,
    all optional and all written only when they differ from the defaults: in a mixer that has an immersive mix, `dolby` (an object:
    `downmix51`, `downmix20`, `trims` - by layout: `manual`, `surroundDb`, `heightDb`, `overhead`, `listener` - and `bedBinaural`, ten
    mode names); in a send's or an output's `surroundPan` / `outSurroundPan`, `binaural` (`off`, `near`, `far`; `mid` is not written);
    and a bus's `monitor` may now be `binaural`. A program from before these versions reads the project as before; if it SAVES it,
    `dolby` and `binaural` are dropped (rule 3), and fermata 4.3.0 reads `monitor: "binaural"` as a layout it does not know (it plays
    the room's own layout or stereo). **Heard differently from 4.3.0 on purpose**: an immersive mix heard as stereo, 5.1 or 5.1.4 now
    goes through Dolby's downmixes (Lo/Ro by default), where 4.3.0 panned straight into that layout - the mix itself is the same.
    Shared files touched: `src/core/Mixer.h`, `Immersive.h`, `Project.cpp`, `AudioEngine.h` / `.cpp`, new `src/core/Binaural.h`;
    `tests/core_test.cpp`.
  - Still contract 3 (fermata 4.5.0, fermata:Live 0.10.72): **the immersive mix, build 3** - the Dolby Atmos file. New keys, all
    optional, all in a project file's `"mastering"`: on a piece of the list `padBefore` and `padAfter` (seconds of silence, only when
    set) and `atmosGainDb` (only when not 0); in `"atmos"`: `source` (`"mix"` or `"buses"`), `writeDolby` (only when false), `limit`
    (only when true), `ceilingDbTp` (only when not -1), `stereoPreview` (only when true). A file with buses ticked and no `source` is
    3.40.0 - 4.4.0's and goes on writing those buses. fermata:Live reads none of them and keeps them when it saves (rule 3); an
    older fermata drops them when it saves and writes its Virtual Master without the silence. No engine value changed: the capture of
    what feeds the encoder bus exists only in an offline render that asks for it. Shared files touched: `src/core/AudioEngine.h` /
    `.cpp`, `Project.h` / `.cpp`, `Bounce.h` / `.cpp`, `MasterRender.h` / `.cpp`, `MasterDef.h` / `.cpp`, `MasterExport.h` / `.cpp`,
    `AdmWriter.h` / `.cpp`, new `src/core/DolbyMetadata.h`; `tests/core_test.cpp`.
  - Still contract 3 (fermata 4.5.1, fermata:Live 0.10.73): a late block of the audio device is kept with where its time went, for
    fermata's log. No file format and no saved value changed; the sound is not changed. Shared files touched: `src/core/Mixer.h`
    (`SlotTiming`, `InsertSlot::process` times its plug-in while a mixer is being timed), `src/core/MixerWorkers.h` (`lastWaitTicks`),
    `src/core/AudioEngine.h` / `.cpp` (`LateBlock`, `takeLateBlocks`, `describeLateBlock`); `tests/core_test.cpp`. fermata:Live's
    engine keeps the records too (32 at most) and nothing of fermata:Live reads them.
  - Still contract 3 (fermata 4.6.0, fermata:Live 0.10.74): nothing new is saved or read, and no shared code is touched: three changes
    in fermata's own windows (`src/ui/EditWindow.cpp`, `TrimWindow.cpp`, `VersionsWindow.h`).
  - Still contract 3 (fermata 4.7.0, fermata:Live 0.10.75): nothing new is saved or read. Shared files touched: `src/core/ImportPlan.h`
    / `.cpp` (`ImportSource::recorded`, `guessPieces`, `applyPieceGuess`) - built into fermata:Live with the rest of the core; nothing
    of fermata:Live's calls them (it imports nothing); `tests/core_test.cpp`.
  - Still contract 3 (fermata 4.8.0, fermata:Live 0.10.76): **a piece's own level, and a play that goes from piece to piece without
    stopping.** One new key, optional, in a project file's `"mastering"`: on a piece of the list `levelDb` (dB, only when not 0) - the
    piece's own level in every stereo file made of it. fermata:Live does not read it and keeps it when it saves (rule 3); an older
    fermata drops it when it saves and writes its files without it. A playback session has a third mode beside the ordinary play and
    the shuttle (`AbPlan`, `PlaybackSession::setAb`): only fermata's Levels page starts one, no other play goes through its code, and
    the engine is not changed. With a loudness target and one gain for the album, the album's loudness is now every piece's own
    400 ms blocks taken together (it was one meter fed the pieces end to end): hundredths of a LU on an album. Beside a preview render
    there may be a `.levels` file (its measured figures): nothing but fermata's Levels page reads it, and it is made again when
    missing. Shared files touched: `src/core/Playback.h` / `.cpp`, `Loudness.h` (`hopPowers`, `blockPowers`, `integratedOf`),
    `MasterDef.h` / `.cpp`, `MasterExport.h` / `.cpp`, `MasterRender.cpp`, new `src/core/MasterLevels.h`; `src/ui/HotKeysLines.h` (the
    Levels page's keys, in the "Mastering" list - fermata:Live knows them and keeps a change to them); `tests/core_test.cpp`.
  - Still contract 3 (fermata 4.9.0, fermata:Live 0.10.77): no new key in a project file, none changed. `"lfeHz"` in a project's
    `"mastering"` / `"atmos"` may now be 40 to 250 (it was 100 to 150): a program from before reads a value outside its own range as
    the nearest it knows (100 or 150), and writes that back if it saves. That setting, with `"lfeLowPass"` beside it, is now HEARD
    as well as written: the engine low-passes the LFE speaker of an immersive mix's encoder bus when it builds its plan
    (`immersive::LowPass4`), in both programs - a project with an immersive mix opened in fermata:Live plays its LFE through the
    same filter. An insert has a "key" (`InsertProcessor::setKeyed / hasKey / processKeyed / processesChannel`; `InsertSlot::setKeyed`):
    the plug-ins on an immersive mix's encoder bus are asked for their side-chain input and fed their own input on it (in both
    programs: a plug-in set to "external side chain" there now reacts to the bus instead of to silence); in a render with feeds the
    engine runs copies of them over the feeds ("the print" - fermata's Atmos export only; the copies are made in `prepare`).
    Shared files touched: `src/core/Mixer.h`, `Immersive.h`, `Project.cpp` (`applySlotLayouts`), `AudioEngine.h` / `.cpp`,
    `Bounce.cpp`, `MasterDef.h`, `MasterExport.h` / `.cpp` (`atmosPreflight`; a note of the Atmos export names its piece),
    `src/ui/PluginHost.cpp` (`Vst3Insert`); `tests/core_test.cpp`.
  - Still contract 3 (fermata 4.10.0, fermata:Live 0.10.78): nothing in a project file is new or changed. The CPU cores have roles
    (`CoreRole`: recording, playing, working - `src/core/CoreReservation.h`): `coresNeededWhy` has two more arguments (`playing`,
    `whilePlaying`, both false unless given - a caller from before gets what it got), `CoreReservationSettings` three more fields
    (`whilePlaying`, `workPlaying`, `workRecording`), and `workers::threadsFor` takes the role's share of the processors that are not
    the audio's. Only fermata tells the reservation its role (`AppContext::updateCoreHold`); fermata:Live uses `CoreReservation` for
    `keepAwake` alone, is always in the working role and shares nothing of this. The fence round the other programs now stands for
    as long as cores are chosen and "ask other programs" is ticked, in force or standing by. In the PROGRAM's settings file (not a
    project): `cpuReservePlaying`, `cpuWorkPlaying`, `cpuWorkRecording`, `cpuReserveRecBy` - an older fermata ignores them and keeps
    the cores as it always did. Shared files touched: `src/core/CoreReservation.h` / `.cpp`, `Workers.h` (`Busy`), `AudioEngine.h` /
    `.cpp` (`LateBlock`), `SpectralPicture.h`, `SpectralPyramid.h` (`addTracks`); `tests/core_test.cpp`.
  - Still contract 3 (fermata 4.10.1, fermata:Live 0.10.79): no program code changed in either. One section of
    `tests/live_recorder_test.cpp` (fermata:Live's recorder: a dropped drive taken on again) was made independent of timing.
  - Still contract 3 (fermata 4.10.2, fermata:Live 0.10.80): nothing in a project file, and no code the two programs' cores share,
    changed. fermata's icon for saved projects is new (`makeFermataFileIcon`, `makeFermataFileIco` in `src/ui/Uikit.h`; the file is
    now `fermata-project-icon.ico`); `drawFermataLogo` gained an optional argument that fermata:Live does not use.
  - Still contract 3 (fermata 4.11.0, fermata:Live 0.10.81): nothing in a project file changed. Shared code: `src/core/AudioEngine.h` /
    `.cpp` measure the time between the driver's calls and count late calls and blocks over 60 % of their time (`LateBlock::Kind`, `gap`,
    `prevBusy`; `LoadStats::slow`, `lateCalls`, `worstGap`; `recordBlock`) - a few more atomics in the device's callback, which
    fermata:Live does not read; `src/core/CoreReservation.h` has `CoresWhy::held` (added at the end), `kHoldNone`, `coreRoleHeld`,
    `coresWhyHeld`; `src/core/Workers.h` has `notePicture` / `takePictureStats` and `src/core/SpectralPicture.h` calls it; in
    `src/ui/FitLayout.h` a `FittedDialog` lets the mouse through to a window marked "worksBesideDialogs" (fermata:Live marks none).
    New in fermata's program settings, not in any project: `cpuMonitorOpen`, `cpuMonitorX`, `cpuMonitorY`, `cpuMonitorAlpha`.
  - Still contract 3 (fermata 4.12.0, fermata:Live 0.10.82): nothing in a project file changed. Shared code: in `src/core/Edit.h`,
    `EditDef::trimEdgeToFade` at the START of an edit lets the first piece grow back to a fade put earlier as far as its take has sound
    (it was: as far as there was timeline before it) and then, where the sound would begin too early, calls `anchorStart()`, so the edit
    begins where it must;
    `src/core/TrimCopy.h` has `FadePart`, `fadePartAt` and `endSlideRange`. Only fermata's Trim window calls any of it.
  - Still contract 3 (fermata 4.13.0, fermata:Live 0.10.83): nothing in a project file changed, nor the fingerprint files. Shared code:
    `src/core/TakeMatch.h` has `Ladder`, `Rung`, `ladderOf`, `findWithLadder`, `versionCostFor` and their figures - all inline, all
    new, used by fermata's Find other versions only; `findVersions` and `placePart` themselves are as they were.
  - Still contract 3 (fermata 4.13.1, fermata:Live 0.10.84): nothing in a project file changed. Shared code: `src/core/SpacePresses.h`
    (`ownMessage`, `ownPending`, `pollOwn`), `src/core/KeyWatch.h` and `src/core/CoreReservation.cpp` (`keywatch::keyMessagesWaiting`).
    fermata:Live has no key watcher and uses none of it.
  - Still contract 3 (fermata 4.14.0, fermata:Live 0.10.85): nothing in a project file changed (the ReTimEr's new pieces and joins are
    pieces and fix joins like any other). Shared code: `src/core/Retime.h` (`Request::backAtOnce`, `backFade`, `backEqualPower`,
    off unless asked for) and `src/core/Retime.cpp` (`makePlan`). New in fermata's program settings, not in any project:
    `retimer.backAtOnce`, `retimer.backFadeMs`, `retimer.backShape`. fermata:Live has no ReTimEr.
