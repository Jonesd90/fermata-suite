# fermata:Live - version history

fermata:Live is the live-concert recorder that goes with fermata (see `docs/LIVE-BRIEF.md`). Version numbers are MAJOR.MINOR.PATCH. The number is set in one place, the first lines of `src/live/Live.cmake`, and appears in the window's title and in the properties of `fermata-Live.exe`.

- **PATCH** (0.1.1, 0.1.2 ...): bug fixes and small tweaks only.
- **MINOR** (0.2.0, 0.3.0 ...): a new feature or a visible change.
- **MAJOR** (1.0.0 ...): the first version for real concerts, and later large changes in how the program works.

A line that starts with **Shared:** is a change to the code fermata shares (see `COMPATIBILITY.md`), so fermata's next build mentions it too.

## 0.10.85
Built 31 December 2026 (the conversation for both programs), with fermata 4.14.0. Nothing of fermata:Live's own changed.

- **Shared:** `src/core/Retime.h` and `src/core/Retime.cpp` (fermata's ReTimEr can hand back to the original take one sample after
  mark 2). fermata:Live has no ReTimEr.
- The tests: the core tests pass.

## 0.10.84
Built 31 December 2026 (the conversation for both programs), with fermata 4.13.1. Nothing of fermata:Live's own changed.

- **Shared:** `src/core/SpacePresses.h`, `src/core/KeyWatch.h` and `src/core/CoreReservation.cpp` (fermata's Space key: the press its
  watcher answered is no longer carried out a second time). fermata:Live has no key watcher and uses none of it.
- The tests: the core tests pass; the Windows-only code compiles against the stand-in headers.

## 0.10.83
Built 31 December 2026 (the conversation for both programs), with fermata 4.13.0. Nothing of fermata:Live's own changed.

- **Shared:** `src/core/TakeMatch.h` has new inline functions for fermata's Find other versions (a marked part looked for with ten
  seconds of the music either side). fermata:Live calls none of them.
- The tests: the core tests pass. The compatibility check and fermata:Live's own check were not run for this build (last run on
  0.10.81).

## 0.10.82
Built 31 December 2026 (the conversation for both programs), with fermata 4.12.0. Nothing of fermata:Live's own changed.

- **Shared:** `src/core/Edit.h` (`EditDef::trimEdgeToFade` at the start of an edit: the first piece grows back to a fade put before
  it, and the edit moves later) and `src/core/TrimCopy.h` (which part of a fade a press takes hold of). Both are for fermata's Trim
  window; fermata:Live has none and calls neither.
- The tests: the core tests pass. The compatibility check and fermata:Live's own check were not run for this build (last run on
  0.10.81).

## 0.10.81
Built 31 December 2026 (the conversation for both programs), with fermata 4.11.0. Nothing of fermata:Live's own changed.

- **Shared:** the audio engine (`src/core/AudioEngine.h` / `.cpp`) now measures the time between the driver's calls and counts the
  calls that come late and the blocks that take over 60 % of their time, for fermata's log and its new CPU cores monitor.
  fermata:Live does not read them; what it adds to the device's callback is one clock comparison and a few atomic counters.
- **Shared:** `src/core/CoreReservation.h` (a role held by hand: `coreRoleHeld`, `coresWhyHeld`, `CoresWhy::held`),
  `src/core/Workers.h` and `src/core/SpectralPicture.h` (the spectrogram pictures counted and timed), `src/ui/FitLayout.h` (a
  dialog lets the mouse through to a window marked for it; fermata:Live marks none). Nothing of these is used by fermata:Live.
- The tests: the compatibility check and fermata:Live's own check pass.

## 0.10.80
Built 31 December 2026 (the conversation for both programs), with fermata 4.10.2. Nothing of fermata:Live's own changed.

- **Shared:** `drawFermataLogo` (`src/ui/Uikit.h`) has one more, optional argument, used only for fermata's new icon of a saved
  project; fermata:Live draws its logo exactly as before.
- The tests: the compatibility check and fermata:Live's own check pass.

## 0.10.79
Built 30 December 2026 (the conversation for both programs), with fermata 4.10.1. **A test of the recorder that could fail by timing
alone now cannot. Nothing in the program changed.**

Asked for on 30 December 2026, after the address checker's run of the recorder's tests failed once (five checks, all in "a dropped
drive is not taken on again while its old writer is still inside the drive") and passed three times over: "please try the test
again and try to fix the failure or [at least] understand it better so it can be tripped reliably so we can then fix it".

- **What it was.** The section breaks the backup drive (every write refused, an index write held for 5 s), waits up to 5 s for the
  drive to be dropped, then makes the drive well again and expects "not answering yet" from taking it on. It broke the drive the
  moment the first chunk's end was counted - but the writer then still had an index write of its own to make before any sound: the
  new chunk's (always), and the closed chunk's before it when the drive was a few milliseconds slow at that moment. Each was held for
  the 5 s. So the refusal of sound that drops the drive came 4.8 s into the 5 s wait at best - a margin of 0.2 s that every passing
  run had lived on - and 10 s in at worst. When it came after the wait, the drive had already been made well again: nothing was ever
  refused, the drive was never dropped, and the five checks failed exactly as seen.
- **Tripped every time:** with the test's drive made 20 ms slow to say how much room it has at the end of a chunk (a copy of the
  section, on the machine this is built on), the old section fails 5 of 5 runs with the same five lines.
- **The mend (the test only, `tests/live_recorder_test.cpp`).** The drive is broken once its writer is settled inside the second
  chunk - the first closed, the second opened and listed, sound of it written - so the next thing the writer asks of the drive is a
  write of sound. That is refused, the drive is dropped at once, and the one call that hangs is the drop's own index write: what the
  section always said it was testing. It now takes 5 s instead of 10.
- **Not a fault of the recorder.** A drive whose index write hangs keeps that drive's writer waiting (its sound stays in the buffer
  and, past the buffer, is noted as a gap); the other drives and the take go on. That is as designed and is what the section's
  second half checks. One thing the test's make-believe drive can do that a real one cannot: refuse a file's header and then take
  its sound - a real file that has refused a write refuses every later one, so the drive is dropped at the next write.
- The tests: the recorder's tests pass three times running in the plain build; under the address checker five times (0 reports, 0
  failures - twice of them with three busy loops beside it), under the thread checker (0 reports) and in the realtime build (0
  reports). The compatibility check and fermata:Live's own check pass.

## 0.10.78
Built 30 December 2026 (the conversation for both programs), with fermata 4.10.0. Nothing of fermata:Live's own changed.

- **Shared:** the code that keeps CPU cores for the audio has roles (recording, playing, editing) and counts what background work
  is running (`src/core/CoreReservation.*`, `src/core/Workers.h`). fermata:Live does not keep cores and is not told a role: it
  runs exactly as before.
- **Shared:** a late block of the audio engine records what else of the program's was at work beside it
  (`src/core/AudioEngine.*`); fermata:Live does not use that engine's device callback.
- The tests: the compatibility check and fermata:Live's own check pass. The core tests (shared code) all pass, also under the
  address checker (0 reports) and the realtime check (0 reports). `tool-checks live` was not run.

## 0.10.77
Built 30 December 2026 (the conversation for both programs), with fermata 4.9.0. Nothing of fermata:Live's own changed.

- **Shared:** the LFE speaker of an immersive mix is low-passed while it is heard, as its Dolby Atmos file's LFE is when fermata
  writes it (the tick box and frequency of fermata's Atmos tab, 120 Hz unless changed; `src/core/AudioEngine.*`,
  `src/core/Immersive.h`). A project with an immersive mix that is opened in fermata:Live plays its LFE through that filter too.
- **Shared:** the plug-ins on an immersive mix's encoder bus are asked for their side-chain input and given the bus's own sound on
  it (`src/core/Mixer.h`, `src/ui/PluginHost.cpp`), so that fermata can put them into a Dolby Atmos file. A plug-in on any other
  bus or track runs exactly as before.
- **Shared:** in a render that takes an immersive mix's feeds (fermata's Atmos export only) the engine runs copies of the encoder
  bus's plug-ins over the feeds; fermata:Live makes no such render.
- The tests: the compatibility check and fermata:Live's own check pass. The core tests (shared code) all pass, also under the
  address checker (0 reports) and the realtime check (0 reports). `tool-checks live` was not run.

## 0.10.76
Built 30 December 2026 (the conversation for both programs), with fermata 4.8.0. Nothing of fermata:Live's own changed.

- **Shared:** a playback session can be an A/B player - finished files back to back, sent from one to another without stopping
  (`src/core/Playback.h` / `.cpp`). Only fermata's Levels page starts one; a session of fermata:Live's plays exactly as before (the
  new code is a branch of its own).
- **Shared:** a piece of the Exports list has a level of its own (`levelDb`, in a project file's `"mastering"`). fermata:Live does not
  use it and keeps it when it saves a project.
- **Shared:** the loudness meter keeps its 100 ms figures (`src/core/Loudness.h`); the HotKeys list has the Levels page's keys.
- The tests: the compatibility check and fermata:Live's own check pass. The core tests (shared code) all pass, also under the
  address checker (0 reports) and the realtime check (0 reports). `tool-checks live` was not run.

## 0.10.75
Built 30 December 2026 (the conversation for both programs), with fermata 4.7.0. Nothing of fermata:Live's own changed.

- **Shared:** the import planner can sort a session's takes into pieces (`src/core/ImportPlan.h` / `.cpp`). fermata:Live imports
  nothing: built in, not used.
- The tests: the compatibility check passes; the core tests (shared code) all pass. fermata:Live's own check was not run on
  this build (nothing of its own changed).

## 0.10.74
Built 30 December 2026 (the conversation for both programs), with fermata 4.6.0. Nothing of fermata:Live's own changed, and no shared
code: fermata's build is three changes in its own edit, Trim and Find-other-versions windows.

## 0.10.73
Built 30 December 2026 (the conversation for both programs), with fermata 4.5.1. Nothing of fermata:Live's own changed.

- **Shared:** the audio engine keeps, for a block of the device that took longer than it lasts, where its time went - the mixers, the
  wait for a helper thread, the slowest plug-in (`src/core/AudioEngine.cpp`, `Mixer.h`, `MixerWorkers.h`). fermata writes it into its
  log; fermata:Live does not read it. Nothing is allocated or locked on the audio thread for it, and the sound is not changed.
- The tests: fermata:Live's check passes; its tool checks report nothing; the compatibility check passes; the syntax of
  fermata:Live's windows is clean; the core tests (shared code) all pass, plain, under the address checker and under the real-time
  check.

## 0.10.72
Built 30 December 2026 (the conversation for both programs), with fermata 4.5.0. Nothing of fermata:Live's own changed: this build has the
shared code of the immersive mix's third build (the Dolby Atmos file: docs/IMMERSIVE.md).

- **Shared:** the mastering settings of a project gained optional keys (a piece's silence before and after and its level in the Atmos
  file; what the Atmos tab writes and how) (`src/core/MasterDef.h` / `.cpp`). fermata:Live keeps them when it saves and uses none.
- **Shared:** an offline render can capture what feeds an immersive mix's encoder bus (`src/core/AudioEngine.cpp`, `Bounce.cpp`,
  `MasterRender.cpp`, `MasterExport.cpp`, `AdmWriter.cpp`, `Project.cpp`, new `src/core/DolbyMetadata.h`). fermata:Live's own bounce
  never asks for it, and the recorder and its mixer are not touched: built in, not used.
- The tests: fermata:Live's check passes; its tool checks (the recorder under the thread checker and the real-time check)
  report nothing; the compatibility check passes; the syntax of fermata:Live's windows is clean; the core tests (shared code) all
  pass, plain, under the address checker and under the real-time check; the long session passes.

## 0.10.71
Built 29 December 2026 (the conversation for both programs), with fermata 4.4.0. Nothing of fermata:Live's own changed: this build has the
shared code of the immersive mix's second build (headphones and Dolby's settings: docs/IMMERSIVE.md), so that a project keeps those
settings through fermata:Live.

- **Shared:** a mixer that holds an immersive mix may carry Dolby's settings (`dolby`), an output or send into its encoder bus a binaural
  render mode (`binaural`), and the encoder bus may be heard on headphones (`monitor: "binaural"`) (`src/core/Mixer.h`, `Immersive.h`,
  `Project.cpp`). fermata:Live keeps them when it saves and uses none of them.
- **Shared:** the engine can render an encoder bus for headphones (`src/core/AudioEngine.cpp`, new `src/core/Binaural.h`). fermata:Live's
  own mixer is stereo and holds no immersive mix: built in, not used.
- The tests: fermata:Live's check passes (first run); the compatibility check passes; the syntax of fermata:Live's windows
  is clean; the core tests (shared code) all pass, plain, under the address checker and under the real-time check.

## 0.10.70
Built 29 December 2026 (the conversation for both programs), with fermata 4.3.0. Nothing of fermata:Live's own changed: this build has the
shared code of fermata's immersive mix (docs/IMMERSIVE.md), so that a project keeps one through fermata:Live.

- **Shared:** an Edit's mixer in a project may now hold a second mix, the immersive one, beside its stereo mix, with automation of its own
  (`src/core/Project.cpp`, `Mixer.h`, `Edit.h`). fermata:Live reads and plays the stereo mix as it always did - it is written where a mix
  always was - and **keeps the immersive one when it saves**. A fermata:Live from before this build would drop it on saving: use this
  build or a later one on a project that has an immersive mix.
- **Shared:** a bus can have a format of its own in a mixer that holds an immersive mix, and such a mix's main output can be a surround bus
  (`src/core/AudioEngine.cpp`, new `src/core/Immersive.h`). fermata:Live's own mixer is stereo and holds no immersive mix: built in, not
  used.
- **Shared:** four new kinds of automation lane - the position of a channel's 3D panner (`src/core/Automation.h`, `Playback.cpp`).
  fermata:Live has no edits: built in, not called.
- The tests: fermata:Live's check passes (its second run: on the first, one timing test of the recorder's drives failed - see fermata's
  4.3.0 entry); the compatibility check passes; the syntax of fermata:Live's windows is clean; the core tests (shared code) all
  pass, plain and under the address checker.

## 0.10.69
Built 24 December 2026 (the conversation for both programs), with fermata 4.2.40: the ninth and last part of the check of the whole of
both programs - clean-up. Nothing fermata:Live does has changed; code that nothing used is out, and two things that were written twice
are written once.

- **One big time display.** The black box with the large time in it was written out in the Primary's take window and again, the same
  but for its name, in the Fixer's. It is in one place now (`src/live/LiveTakeView.h`) and both windows use it. The time text beside
  it in the Fixer uses the take view's own routine instead of a copy of it.
- **Taken out - nothing asked for them:** where a session's fine waveform ends (kept up to date with every block, never asked for) and how coarse
  its overview is (`PeakStore.h`); the playback stream's rate and its count of drop-outs, which every credit packet filled in and nobody read
  (`StreamClient.h`, `Player.h`); the port of the link to the recorder (`RecorderLink.h`); the text of the last mix command
  (`RecorderService.h`); a field of the second seat's key strokes (`SecondSeat.h`); a file name no file had (`Main.cpp`); and ten
  one-line questions - is the link connected, is the stream server listening, is the raw reader open and what are its channels and
  rate, a session's rate, is a take still recording, a station's track by its id, a caption's new text (`RecorderLink.h`,
  `Player.h`, `StreamServer.h`, `ChunkTimeline.h`, `StationModel.h`, `LiveDesk.h`). The values behind them are all still used where
  they are needed; only the unused way of asking went.
- **Seen and left:** a merged take's event is read by the same dozen lines in the Primary and in the recorder window. No test
  reaches either, so they were not touched; one shared routine with a test of its own would be a change for another day.
- **Shared:** Ctrl+Z and Ctrl+Y share one body in the core (`src/core/Project.cpp`), and a mark the Trim window used in fermata
  4.2.19 and nothing has set since 4.2.24 is out. fermata:Live has no edits: built in, not called.
- **Shared:** small routines nothing called are out of `src/core/Edit.h`, `MasterRender.h`, `Shuttle.h`, `BarMarks.h`,
  `CoreReservation.h`, `RateBridge.h`, `MasterDef.h`, `WaveStats.h` and `AudioFormats.h`. None was used by fermata:Live.
- The tests: fermata:Live's recorder tests pass as before, and under the memory, thread and audio-thread checkers with 0 reports. Its 13
  windows and dialogs were photographed in 0.10.68 and in this build: all 13 pictures are the same to the dot. The Fixer's window is
  not one of them: its time display was compared as code.

## 0.10.68
Built 23 December 2026 (the conversation for both programs), with fermata 4.2.39: the eighth part of the check of the whole of both
programs (snappiness and a long session). Nothing of fermata:Live's own changed, and its own windows were not measured in this part.

- **Shared:** an edit that comes back on Ctrl+Z or Ctrl+Y makes its two look-up lists (a file gone since, a track deleted since) only
  when something asks for them, and asks the disk once for each file (`src/core/Project.cpp`). fermata:Live has no edits: the code is
  built in and not called.
- **Shared:** an automation point finds its piece in a sorted list (`src/core/Edit.h`); the number that says whether an edit's
  automation has changed is made a word at a time (`src/core/Automation.h`); the reading of volume changes from before fermata 3.50.0
  lives in the core now (`src/core/VolumeAreas.h`). As above: built in, not called.
- The tests: fermata:Live's recorder tests, run against the changed core, pass as before.

## 0.10.67
Built 23 December 2026 (the conversation for both programs), with fermata 4.2.38: the seventh part of the check of the whole of both
programs (files and messages from outside).

- **A playback station's samples are made safe as they arrive.** A station (the Primary's or the Fixer's window) sends its own mix to
  the recorder, which adds it to the outputs. A sample that is no number at all - what a fault in a station's mix can produce - was
  passed to the audio device as it came; it is silence now. The samples are also copied out of the network packet one pair at a
  time (they were read where they lay, which is not where a number may be read from on every machine). The recording was never in
  reach of any of this: a station's audio only ever goes to the outputs.
- **A station's name** is read through the same careful reader as every other text from outside (`td::textFromBytes`).
- The tests: a station that sends "not a number" and infinity in three samples of four - nothing but numbers comes out, the fourth
  sample and the other channel are heard exactly as sent.
- **Shared:** `src/ui/KeyMap.h` - a hot keys file is read through `td::textFromFile` (one saved in the Windows code page keeps its
  characters). `src/core/Project.cpp`, `src/core/TextBytes.h` - fermata's import of a mixer or window file from another project;
  fermata:Live calls neither.

## 0.10.66
Built 23 December 2026 (the conversation for both programs), with fermata 4.2.37: the sixth part of the check of the whole of both
programs (mastering, bouncing and exports). Nothing of fermata:Live's own code was changed.

- **Shared:** `src/core/Bounce.cpp` - a bounce with "normalise" on that cannot read back what it has just written removes the final
  file it had begun as well as its working file. fermata:Live's own bounce does not normalise, so nothing it does is changed.
- **Shared:** `src/core/MasterExport.cpp`, `src/core/Ddp.cpp`, `src/core/ReviewPage.cpp` - fermata's exports (a cancelled export's
  files, the DDP set, the listening copy). fermata:Live is built with them and calls none of them.

## 0.10.65
Built 23 December 2026 (the conversation for both programs), with fermata 4.2.36: the fifth part of the check of the whole of both
programs (the mixers and routing). Nothing of fermata:Live's own code was changed.

- **Shared:** `src/core/Project.cpp` - a send or an output that would make the routing go round in a circle is refused whichever of
  the two closes the circle (the check used to look at sends alone); a VCA with no strip in a mixer is not soloed there. fermata:Live
  builds its mixer itself and uses neither.
- **Shared:** `src/core/Edit.h` - the start and the end of an edit always have a fade, after every change. fermata:Live's own code
  makes no edits.
- **Shared:** the core tests for both.

## 0.10.64
Built 22 December 2026 (the conversation for both programs), with fermata 4.2.35: the fourth part of the check of the whole of both
programs (edit operations and undo). Nothing of fermata:Live's own code was changed.

- **Shared:** `src/core/Edit.h` - a join between two halves of two different snips is a numbered edit, not a snip; and the joins of an
  edit are settled until nothing moves, in the same change. fermata:Live's own code makes no edits, so a concert recorded with it is as
  before.
- **Shared:** the core tests - the undo of every saved value of a take window and an edit, and 5,000 random edit operations with undo
  and redo all the way back and forward.

## 0.10.63
Built 22 December 2026 (the conversation for both programs), with fermata 4.2.34: the third part of the check of the whole of both
programs (files that leave fermata and come back). Nothing of fermata:Live's own code was changed.

- **Shared:** `src/core/AudioOps.h` - a background job (`AudioJob`) can say what takes its new files away again when it ended well but
  its result is not used (`addTidy`). fermata:Live's fixer runs its jobs through the same class and adds none, so it behaves as before.
- **Shared:** `src/core/AudioOps.cpp` (`spliceFile`, `fixTakeFiles`), `src/core/StereoJoin.h`, `src/core/ImportPlan.cpp`,
  `src/core/RxWatch.h` - what was changed in them is fermata's re-link, take fixes, stereo join, import and linked-program watcher;
  fermata:Live uses none of those functions (what it does use of `AudioOps.cpp` - the fixes themselves - is unchanged).

## 0.10.62
Built 22 December 2026 (the conversation for both programs), with fermata 4.2.33: the second part of the check of the whole of both
programs (recording and saving in fermata). Nothing of fermata:Live's own code was changed; its recorder is an area of its own, later
in the plan.

- **Shared:** `src/core/FileSync.h` - a file that is there and not empty but reads as nothing (held for a moment by a virus scanner
  or a cloud folder's program) is asked for again, twice, before it is taken as damaged and the save before it is used
  (`filesync::readTextPatiently`, in `readJsonWithBackup`).
- **Shared:** `src/core/WavRepair.h` - `wavrepair::checkFinished`: a sound file that has just been finished is looked at once more
  (whole, header put right, cut short, unreadable). fermata's engine uses it at the end of every take; fermata:Live's writer checks
  each of its chunks itself, as before.
- **Shared:** `src/core/AudioEngine.cpp/.h`, `src/core/Project.cpp` - fermata's take finisher and its "Open the backup"; not used by
  fermata:Live.
- **Shared:** `tests/core_test.cpp` is split into 265 functions so the memory and thread checks can compile it again;
  `tools/tool-checks.sh` is as it was before 0.10.61.

## 0.10.61
Built 21 December 2026 (the conversation for both programs), with fermata 4.2.32: the first part of a check of the whole of both
programs. In fermata:Live's own code one small function nothing called was taken out (SecondSeat.cpp); nothing it does has changed.

- **Shared:** `src/core/Edit.h` - a join is an "fx" join only while both of its pieces carry the fix's mark and are the same take;
  with another take on one side it is a numbered edit point (`isFixJoin`, `settleFixJoins`). Asked for in fermata's edit window;
  nothing of fermata:Live's own was changed for it.
- **Shared:** `src/core/Mtc.h` - a MIDI timecode port that is asked for and is not there is looked for once in two seconds, not at
  every asking (`mtc::PortRetry`).
- **Shared:** `src/ui/DeskLook.h` - the figures of the meter scale (the dB marks beside the meters, in both programs) were read from
  a list that was no longer promised to exist; they are now two lists that last. What is drawn is the same.
- **Shared:** `src/ui/HotKeysLines.h` - fermata's line for "Save this window", which has not existed since 3.91.0, is now its line
  for Go back to the last save (fermata's key list only).
- **Shared:** `src/core/KeyWatch.h` (the watcher can rest; fermata's only), `src/core/Retime.cpp` and `src/core/StereoJoin.h` (ids
  that mean "none" are null), and six functions that neither program called, taken out (COMPATIBILITY.md names them).

## 0.10.60
Built 21 December 2026 (the conversation for both programs), with fermata 4.2.31. Nothing of fermata:Live's own changed.

- **Shared:** `src/core/TakeMatch.h`, `.cpp` - the pitch between two performances (`pitchPrintOf`, `pitchOffset`) and `mixRange`;
  `src/core/Retime.h`, `.cpp` - a pitch line through the stretcher (`PitchLine`, the cents of `makeFitPlan`). For fermata's Find other
  versions (Match pitch); fermata:Live calls none of it, and what it does with take matching and the stretcher is as before.
- **Shared:** `src/core/Edit.h` - `EditDef::commitJoin`: a join made by an offline fix whose crossfade was moved off its mark is
  committed like any other (the pieces' edges on the middle of the crossfade, the sound unchanged). Asked for in fermata's edit and Trim
  windows; nothing of fermata:Live's own was changed for it.

## 0.10.59
Built 20 December 2026 (the conversation for both programs), with fermata 4.2.30. Nothing of fermata:Live's own changed.

- **Shared:** `src/core/Playback.h`, `.cpp` - `segmentsForMatching`, `mixForMatching`: an edit's pieces mixed to one channel for take
  matching (fermata's Find other versions across edit points). New functions only; fermata:Live never calls them. Nothing new is saved.

## 0.10.58
Built 20 December 2026 (the conversation for both programs), with fermata 4.2.29. Nothing of fermata:Live's own changed.

- **Shared:** `src/core/Playback.h`, `.cpp` - `AreaFix`, `areaFixFor`, `PlaybackSession::setAreaFix`: a volume change of an edit altered
  while it plays is heard at once (fermata's Volume adjustment box). `src/core/AudioEngine.h` - `AudioEngine::setAreaFix`. fermata:Live
  never calls them, so what it plays is as before. Nothing new is saved.

## 0.10.57
Built 20 December 2026 (the conversation for both programs), with fermata 4.2.28. Nothing of fermata:Live's own changed.

- **Shared:** `src/ui/SpectralWindow.h` - the De-hum tab of the repair window (the Fixer's too) is only as tall as the other tabs until it
  has hums to list. `src/core/Project.cpp` - `Project::mixerToVar` saves a send at Off that an Edit's automation lane with points drives (with
  its own settings); a send at Off that nothing drives is still left out. `src/core/Playback.cpp` - `automationPlanFor` makes such a
  send, at Off, if it is missing (only to a bus or a track that exists, never to itself). Nothing new is saved: a send at Off was
  already written for one that holds plug-ins.

## 0.10.56
Built 19 December 2026 (the conversation for both programs), with fermata 4.2.27. Nothing of fermata:Live's own changed.

- **Shared:** `src/core/AudioOps.h`, `.cpp` - `PieceResult::sourceStartsLater` / `sourceEndsSooner`, set by `fixPiece` when the source
  file holds less than was asked for. `src/core/EditFix.h` - `applyRegionJob` takes a repaired file that stops where its source does
  (an edit's fix in fermata), and words its refusals for people. `src/ui/SpectralWindow.h` - `RepairContext::whyNotApplied`, optional:
  the Fixer sets none, so its message is as it was. Nothing new is saved.

## 0.10.55
Built 19 December 2026 (the conversation for both programs), with fermata 4.2.26. Nothing of fermata:Live's own changed.

- **Shared:** `src/core/Mixer.h` - `MixerState::asleep`: a mixer read with its plug-ins kept as saved and not started. `src/core/Project.h`,
  `.cpp` - `Project::lazyEditMixers`, which a program switches on to have an Edit's mixer read that way (fermata does, to open big
  projects sooner; fermata:Live does not, so every mixer it reads starts its plug-ins as before), `waitingPlugins`, `wakeMixer`; a mix
  applied to a sleeping mixer starts nothing; `pluginsMissingFrom` counts what a sleeping mixer keeps as saved. Nothing new is saved.
  `src/ui/SpectralWindow.h` - one more step for the off-screen window check (`"fix-write"`), never used by a program.

## 0.10.54
Built 18 December 2026 (the conversation for both programs), with fermata 4.2.25.

- **The Fixer's Consonants tab has "In the box" and Change its level**: the consonant in the box so many dB quieter or louder on
  every track - only the consonant, not the vowel under it or the rest of the box. It comes with the window fermata:Live shares with
  fermata (below); a fix like the Fixer's others. (Copying consonants is still fermata's.)
- **Shared:** `src/ui/SpectralWindow.h` - the Consonants tab's level controls (above); the Play band button and `RepairContext::band`,
  which the Fixer leaves empty, so it has no such button (its player is its own, not fermata's engine). `src/core/SpectralRepair.h`,
  `src/core/AudioOps.cpp`, `src/core/Consonants.h` - the consonant put back at a level (`RepairParams::consonantKeep`, `levelSpec`).
  `src/core/PlayBand.h` (new) and `src/core/AudioEngine.h`, `.cpp` - a play heard through a band (`setNextPlayBand`; never applied while
  anything records, and only where it is asked for: fermata:Live never asks). `src/core/Edit.h`, `src/core/Project.cpp`,
  `src/core/EditVersions.h`, `src/core/Retime.cpp` - a volume change of an edit can have points drawn by hand (`"shapes"` inside an
  entry of `"volumeAreas"`, written only for one). fermata:Live makes no edits: its recorder and its player are as they were.

## 0.10.53
Built 18 December 2026 (the conversation for both programs), with fermata 4.2.24. Nothing of fermata:Live's own changed.

- **Shared:** `src/core/Playback.h`, `.cpp` and `src/core/AudioEngine.h` - a play from memory at any speed, forwards or backwards
  (fermata's shuttle dial: `ShuttleAudio`, `PlaybackSession::setShuttle`, `AudioEngine::setShuttleSpeed`); `src/core/Project.h`,
  `.cpp` - `Project::writeBackEdit` (fermata's Trim window writes its copy of an edit back), and the list of what an undo keeps as a
  function of its own; `src/core/StripOrder.h` - a main Ext Bus can be moved among a mixer's strips; `src/core/TrimCopy.h` and
  `src/core/Shuttle.h` (new); `src/core/MasterDef.h`, `.cpp` and `src/core/MasterExport.h`, `.cpp` - the listening copy with all the
  pieces in it can have a name of the user's own (`"formName"` in the project's export settings, written only when there is one).
  fermata:Live starts no shuttle and writes back no copy: its recorder and its player are as they were.

## 0.10.52
Built 18 December 2026 (the conversation for both programs), with fermata 4.2.23. Nothing of fermata:Live's own changed.

- **Shared:** `src/core/AudioEngine.h`, `.cpp` - a quick stop of what plays that any thread may ask for (`askQuickStop`; refused while
  a take records, and ignored by the audio thread then); `src/core/SpacePresses.h`, `src/core/KeyWatch.h` (new) and the watcher's
  Windows calls in `src/core/CoreReservation.cpp` - fermata's Space, watched from a thread of its own; `src/ui/WaveColor.h` - a file's
  size is asked of the disk at most once in ten seconds, not at every redraw. fermata:Live starts no watcher and never asks for a
  quick stop: its recorder is as it was.

## 0.10.51
Built 16 December 2026 (the conversation for both programs), with fermata 4.2.21.

- **The Fixer's ReTouch window has a Channels button** (it is fermata's window): which of its tracks make the picture - untick some and
  the picture is made and redrawn sooner. Every track is still heard, and a fix still goes to every track. The Fixer keeps no choice:
  every track is in the picture each time the window opens.
- **Shared:** `src/core/PictureChannels.h` (new) - the channels in a picture window's picture; `src/core/SpectralRepair.h` - the picture
  of some of the tracks (`spectrogram`'s `use`); `src/ui/SpectralWindow.h` - `RepairContext::pictureOff` / `keepPictureOff`, the
  list (`PictureChannelsPanel`), `JobDialogBase::checkStep`.

## 0.10.50
Built 15 December 2026 (the conversation for both programs), with fermata 4.2.20. Nothing of fermata:Live's own changed.

- **Shared:** `src/core/Edit.h` - a join whose fades meet across a space between its two pieces is committed like any other; a take put
  into an edit is joined with equal-power fades on both sides; `src/core/Retime.cpp` - the ReTimEr carries markers, bar marks, comment
  flags and volume areas with their music; `src/core/CoreReservation.h`, `.cpp`, `src/core/Workers.h` - Pre holds the cores kept for
  fermata's audio, and why they are held is known. fermata:Live has no edits and keeps no cores.

## 0.10.49
Built 15 December 2026 (the conversation for both programs), with fermata 4.2.19. Nothing of fermata:Live's own changed.

- **Shared:** `src/core/Edit.h` - `EditDef::trimOverdub` (the start or the end of an overdub trimmed in fermata's edit window);
  `src/core/Project.h`, `.cpp` - a change can be told to the windows without being a step of the undo history (`changedNoStep`, for
  fermata's trim editor), and undo / redo make a step of such changes first. fermata:Live has no overdubs and no trim editor, and
  nothing in it calls the new function.

## 0.10.48
Built 15 December 2026 (the conversation for both programs), with fermata 4.2.18. Nothing of fermata:Live's own changed.

- **Shared:** `src/core/CoreReservation.h`, `.cpp` - the cores kept for fermata's audio can be kept only while they are needed
  (`CoreReservationSettings::when`, `CoreReservation::setNeeded`); fermata:Live keeps none, and nobody tells it otherwise.
  `src/core/Workers.h` - offline work on up to 32 threads (it was 16), its helper threads a step below normal priority, and timing lines
  for the log; `src/core/SpectralRepair.h` - fermata's ReTouch picture on several threads; `src/core/AudioOps.cpp` - a timing line.

## 0.10.47
Built 14 December 2026 (the conversation for both programs), with fermata 4.2.17. Nothing of fermata:Live's own changed.

- **Shared:** `src/core/Edit.h`, `src/core/EditVersions.h`, `src/core/Playback.cpp`, `src/core/Project.cpp` - fermata's long fades (the
  fade at the end or the start of an edit, across its joins: a volume area with `fade` set) and a volume change made from its full-level
  part with the fades outside it. fermata:Live makes neither, so nothing it records or plays changes.

## 0.10.46
Built 14 December 2026 (the conversation for both programs), with fermata 4.2.16. Nothing of fermata:Live's own changed.
- **Shared:** `src/core/Edit.h` - a piece put in place of a marked part (fermata's Find other versions) is joined with equal-power fades
  on both sides of both joins; `src/core/Retime.h`, `src/core/Retime.cpp` - two functions for fermata's Find other versions (a version made to fit the
  marked part's length) and one more setting of a retime request, which leaves a request that does not give it exactly as it was.
  fermata:Live does not use the ReTimEr.
- To test: fermata:Live opens, records and plays as before.

## 0.10.45
Built 9 December 2026 (the conversation for both programs), with fermata 4.2.15. Nothing of fermata:Live's own changed.
- **Shared:** `src/ui/HotKeysLines.h` - two more lines in fermata's sections of the list of keys (F12 for its help window; selecting an Int
  Bus in its mixer). fermata:Live's HotKeys window does not show those sections.
- To test: fermata:Live opens, records and plays as before; its HotKeys window is as it was.

## 0.10.44
Built 9 December 2026 (the conversation for both programs), with fermata 4.2.14. Nothing of fermata:Live's own changed.
- **Shared:** `src/core/Edit.h` - `EditDef::setFadeLength` (new: a fade given a length, for fermata's trim editor); `src/core/Mixer.h`,
  `src/core/Project.cpp` - a mixer's pinned strips (fermata's mixer window: strips kept in sight at its left or right) are saved with the
  mixer and read back; a project that has none is written exactly as before; `src/ui/HotKeysLines.h` - lines for fermata's trim window and
  mixer in the list of keys. fermata:Live uses none of it; a project with pinned strips opens in it as any other.
- To test: fermata:Live opens, records and plays as before.

## 0.10.43
Built 8 December 2026 (the conversation for both programs), with fermata 4.2.13. Nothing of fermata:Live's own changed.
- **Shared:** `src/core/PitchPipe.h` (fermata's pitch pipe: its keyboard sound is a worked-out piano note; the click's hi-hat may be up to
  20 dB above the beat), `src/core/Project.h`, `src/core/Project.cpp` (a new project's click sound is "Click"; the hi-hat's level is read up
  to +20), `src/core/TempoMap.h` (the same range), `src/core/WaveStats.h` (where the loudest and quietest windows and the clipped samples
  are), `src/ui/SpectralWindow.h` (the spectrogram can mark stretches of time: `setTimeSpans`; nothing is marked unless asked).
  fermata:Live has no pitch pipe, click or figures window, so nothing in it looks or sounds different.
- To test: fermata:Live opens, records and plays as before; its ReTouch window (the Fixer) shows its spectrogram as before.

## 0.10.42
Built 8 December 2026 (the conversation for both programs), with fermata 4.2.12. Nothing of fermata:Live's own changed.
- **Shared:** `src/core/TakeMatch.h`, `src/core/TakeMatch.cpp` - the search for a passage in a take (`findVersions`) takes an optional tempo
  range, for fermata's "already used" overlay; with none given it is 0.8 to 1.25 as before. fermata:Live does not use the search.
- To test: fermata:Live opens, records and plays as before.

## 0.10.41
Built 8 December 2026 (the conversation for both programs), with fermata 4.2.11. Nothing of fermata:Live's own changed.
- **Shared:** bar marks (fermata's new bars lane; `src/core/BarMarks.h`, and in `Takes.h`, `Edit.h`, `EditVersions.h`, `Project.cpp`): a take
  and an edit may have a list `barMarks` in the project's files. fermata:Live reads them and writes them back as they were; it shows none.
  `src/ui/HotKeysLines.h` has fermata's new lines (key 9 in its take and edit windows).
- To test: fermata:Live opens, records and plays as before; a project with bar marks made in fermata still has them after fermata:Live saved it.

## 0.10.40
Built 7 December 2026 (the conversation for both programs), with fermata 4.2.10. Nothing of fermata:Live's own changed.
- **Shared:** `src/core/Project.h`, `src/core/Project.cpp` - the undo history: a take window's marks 1 / 2 (fermata's keys 1 and 2) are part
  of undo and redo, as steps of their own that are not counted among the 30. fermata:Live sets no such marks; its undo works as before.
- To test: fermata:Live opens, records and plays as before; Ctrl+Z and Ctrl+Y as before.

## 0.10.39
Built 7 December 2026 (the conversation for both programs), with fermata 4.2.9. Nothing of fermata:Live's own changed.
- **Shared:** `src/ui/Uikit.h` - a new key picture (`Icon::Used`, for fermata's take window), added at the end of the list.
- To test: fermata:Live opens, records and plays as before.

## 0.10.38
Built 7 December 2026 (the conversation for both programs), with fermata 4.2.8.
- **Waveforms are drawn faster** (4 to 40 times, the wider the more): the outline's little rectangles were handed to the drawing in a way that
  compared each with every other. The picture is the same, pixel for pixel.
- **Shared:** `src/ui/WaveDraw.h` (the above), `src/ui/WaveThumb.h` and `src/ui/WaveStore.h` (fermata fetches and writes its outlines in the
  background: `loadInBackground`, `writer`, the pool's quick readers, `loadThumbnailInBackground`, `saveThumbnailInBackground`; the saver writes
  in the background). fermata:Live's take view loads its outlines as before.
- To test: fermata:Live opens, records and plays as before; its waveforms look the same.

## 0.10.37
Built 7 December 2026 (the conversation for both programs), with fermata 4.2.6. Nothing of fermata:Live's own changed.
- **Shared:** `src/core/MusicFind.h` - `analyseFiles` asks a function whether to wait (it took a flag). fermata:Live does not use the finder.
- To test: fermata:Live opens, records and plays as before.

## 0.10.36
Built 7 December 2026 (the conversation for both programs), with fermata 4.2.4. Nothing of fermata:Live's own changed.
- **Shared:** `src/core/MusicFind.h` - fermata's music finder brings 48 / 96 / 192 kHz tracks down to 16 kHz with a filter of its own (Decimator),
  and `analyseFiles` can be made to wait (pause). fermata:Live does not use the finder.
- To test: fermata:Live opens, records and plays as before.

## 0.10.35
Built 7 December 2026 (the conversation for both programs), with fermata 4.2.3. Nothing of fermata:Live's own changed.
- **Shared:** `src/core/Project.cpp` - a project whose files are found in its own folder but not where they were saved (it was moved or copied)
  is marked as changed when it is read, and its next save writes every window file again with the files' places as they are now. Before, every
  opening of such a project asked the disc about every file.
- To test: a project copied to another folder opens in fermata:Live with its own recordings, and after a save opens as quickly as any other.

## 0.10.34
Built 7 December 2026 (the conversation for both programs), with fermata 4.2.2. Nothing of fermata:Live's own changed.
- **Shared:** `src/core/Edit.h` - EditDef::commitJoin no longer moves the edges of two pieces that overlap by more than their crossfade (a layer,
  not a join); every other join as before. `src/core/Aaf.h/.cpp` - AafPiece::overdubs and aafLayers (fermata's AAF import; fermata:Live does not use
  them).
- To test: an edit made in fermata, trimmed in its Trim window, opens and plays in fermata:Live as before.

## 0.10.33
Built 6 December 2026 (the conversation for both programs), with fermata 4.2.1. Nothing of fermata:Live's own changed.
- **Shared:** `src/ui/Uikit.h` - the small drawn toggles (fermata:Live's take window uses LoopButton) can have a name written under their
  picture (`setWords`); fermata:Live gives them none, so they look as before. `buttonNamesShown()` is the switch fermata's picture buttons
  used through IconButton::showNames(). Four new pictures in `Icon`, added at the end.
- To test: fermata:Live's take window's loop button looks and works as before.

## 0.10.32
Built 6 December 2026 (the conversation for both programs), with fermata 4.2.0. Nothing of fermata:Live's own changed.
- **Shared:** fermata's music finder and Complete Session Takes export are in the shared core: `src/core/MusicFind.h` and
  `src/core/SessionTakes.h` (new, header only; fermata:Live uses neither), `TakeGroup::musicState / musicIn / musicOut / musicByHand` and
  `TakeWindowDef::findMusic` in `src/core/Takes.h`, saved in the take window's file as each take's `music` and the window's `findMusic` (only
  when set). fermata:Live reads them and writes them back unchanged.
- **Shared:** `grid::flow` (src/ui/Uikit.h) takes one more argument, with a default that leaves every use as it was; the picture buttons'
  names (`IconButton`) are drawn in buttons 30 high or more (34). fermata:Live's buttons have no names in them, so nothing shows there.
- To test: a project whose takes have had their music found in fermata still has it after fermata:Live has opened and saved that project.

## 0.10.31
Built 6 December 2026 (the conversation for both programs), with fermata 4.1.0. Nothing of fermata:Live's own changed but one line of text.
- **Shared:** the bounce folder is **"_Bounced Media"** (`Project::bouncedFolder()`), so that it is first in File Explorer: fermata:Live's Bounce
  out writes there in a new project. A project that has "Bounced Media" goes on using it until fermata renames it (fermata asks when it opens
  the project; fermata:Live does not ask and does not rename). After the rename, what the project's files say is in "Bounced Media" is found in
  "_Bounced Media" when they are read - in both programs.
- **Shared:** `EditDef` gained `insertSample` (fermata's INSERT flag can be anywhere, not only on a join), saved with the edit only when set;
  `EditDef::insertRegion` leaves the insert point at the end of the piece put in (it went back to the end of the edit); `Project::moveTracks`
  is new (fermata's Project designer). fermata:Live has no edit window: it reads `insertSample` and writes it back unchanged.
- To test: Bounce out in a new project writes into "_Bounced Media"; in a project recorded before, into its "Bounced Media" as before.

## 0.10.30
Built 6 December 2026 (the conversation for both programs), with fermata 4.0.0. Nothing of fermata:Live's own changed.
- **Shared:** fermata's tempo map click is in the shared core: `src/core/TempoMap.h` (new: the map, its file, a take window's settings for it),
  `MapClick` and its place in `AuxSounds` in `src/core/PitchPipe.h` (silent until it is started; fermata:Live never starts it),
  `TakeWindowDef::tempoClick` in `src/core/Takes.h` and `Project::tempoMapsFolder()`. A take window's file gained the key `tempoClick`, written
  only when it is set: fermata:Live reads it and writes it back unchanged.
- **Shared:** `src/core/Project.h/.cpp` has three new functions fermata uses after a crash (`backupTakeWindows`, `takesOnlyInBackup`,
  `adoptBackupTakes`), and `recoverTakeNotes` keeps a take's notes file while a newer backup is waiting to be asked about. fermata:Live writes
  no backup, so none of it runs there.
- To test: a recording made in fermata:Live opens in fermata as before, and a project whose take window has a tempo map in fermata still has
  it after fermata:Live has opened and saved that project.

## 0.10.29
Built 4 December 2026 (the conversation for both programs), with fermata 3.91.0. Nothing of fermata:Live's own changed.
- **Shared:** the project's saving code (`src/core/Project.h/.cpp`) can now write a save into a backup folder (`prepareBackupSave`; a save
  job carries `pathsFrom` and `backup`; the "unsaved" marks also set `backupDirty`). fermata uses it for its automatic saves. fermata:Live
  never calls it: it saves the project itself, when it always did. To test: a recording made in fermata:Live opens in fermata as before.

## 0.10.28
Built 4 December 2026 (the conversation for both programs), with fermata 3.90.0. Nothing of fermata:Live's own changed.
- **Shared:** the Display Organiser's list of the program's own layouts (`LayoutDef::builtIns`, `src/core/ScreenLayout.h`) has one more,
  "Edit above take". fermata:Live has no edit windows, so nothing changes in what it does; it is rebuilt with the shared code.

## 0.10.27
Built 30 November 2026 (the conversation for both programs), with fermata 3.84.0. Nothing of fermata:Live's own changed.
- **Shared:** an edit carries one more view setting, `EditDef::showFxJoins` (fermata's edit window: show or hide the joins offline
  fixes made), saved with the edit as `"showFxJoins": false` only when it is off. fermata:Live reads and writes it through the shared
  code and never looks at it.

## 0.10.26
Built 29 November 2026 (the conversation for both programs), with fermata 3.83.0. Nothing of fermata:Live's own changed.
- **Shared:** a project can ask its renders to give plug-ins time before anything is rendered through them (`MasteringDef::prepareOn`
  / `prepareSeconds`, saved as `"prepare"` / `"prepareSeconds"` in the project's mastering settings only when set; the wait is in
  `Bouncer::render`). fermata:Live hosts no plug-ins, so its own bounces never wait; it reads and writes the two keys through the
  shared code and never looks at them.

## 0.10.25
Built 29 November 2026 (the conversation for both programs), with fermata 3.82.0. Nothing of fermata:Live's own changed.
- **Shared:** the mixer of every Edit is also written as a mixer file of its own in the project's Mixer Windows folder, listed in the
  project file under a new key (`"editMixerFiles"`); the Edit's file still holds its mixer and that is still what is read. A project
  without them gets them when it is opened (never by the Fixer, which opens read-only). fermata:Live reads and writes this through
  the shared code and never looks at it. `Project::mixerSheet` writes a mixer out in words; an offline render logs it.

## 0.10.24
Built 29 November 2026 (the conversation for both programs), with fermata 3.81.1. Nothing of fermata:Live's own changed, and fermata:Live
renders nothing through plug-ins: a rebuild, to stay in step.
- **Shared:** an offline render (`src/core/Bounce.cpp`) checks itself against plug-ins that are not ready when it begins - it waits for
  one that gives no sound, runs the start of each piece again once it is rendered and renders the piece again if a plug-in did not do the
  same twice - and writes what each plug-in did into the log. An insert slot can count what its plug-in does (`src/core/Mixer.h`:
  `RenderSums`, `InsertSlot::countRender`); only a render's copy of a project ever does.

## 0.10.23
Built 29 November 2026 (the conversation for both programs), with fermata 3.81.0. Nothing of fermata:Live's own changed.
- **Shared:** the ReTouch window - the Fixer's - has a **Redo** key beside Undo (`src/ui/SpectralWindow.h`): it puts back the fix that
  Undo took off last, as many times as Undo was pressed, until a new fix is made.

## 0.10.22
Built 28 November 2026 (the conversation for both programs), with fermata 3.78.0. Nothing of fermata:Live's own changed.
- **Shared:** two leftovers of past bug hunts are out of the shared code (asked for as a tidy-up): the take matching's hidden switch that
  printed its figures (`src/core/TakeMatch.cpp`), and the line the ReTouch window - the Fixer's too - wrote to the log after every play,
  counting the screen refreshes that came late (`src/ui/SpectralWindow.h`). Nothing a user sees or does is different.

## 0.10.21
Built 28 November 2026 (the conversation for both programs), with fermata 3.76.0: a rebuild with the shared core.
- **Shared:** every offline fix now remembers what the piece played before it (`RegionFile::before`, saved in the project as `"before"`),
  for fermata's "Revert to the original audio" and its list of gain boxes (`"specGains"` in an edit). fermata:Live makes no such fixes of
  its own, but it reads and writes the same project file: a project with these in it opens and saves here with them kept. The ReTouch
  window's picture (`src/ui/SpectralWindow.h`) can be given several boxes by the program (`selectBoxes`); what fermata:Live uses of it is
  unchanged. The top row here is as it was (fermata's has changed: Audio settings is in its Project menu, and it has Exports).
  To test: open a concert project, record a short take, save, open it in fermata.

## 0.10.20
Built 28 November 2026 (the conversation for both programs), with fermata 3.75.0: a rebuild with the shared spectrogram picture.
- **Shared:** `src/ui/SpectralWindow.h` - the spectrogram picture (`SpectrogramView`, the ReTouch window's) can show marked moments
  (`setTimeMarks`), take a box from the program (`selectBox`) and be zoomed to a span (`showSpan`), for fermata's Spectrogram Editing window.
  Nothing fermata:Live uses is changed: the ReTouch window draws and works as before (to test: open it once, draw a box, a gain).

## 0.10.19
Built 27 November 2026 (the conversation for both programs), with fermata 3.73.0: fermata's softer corners.
- **Softer corners** (asked for in fermata, whose look fermata:Live shares): text boxes, lists, tick boxes, sliders, scroll bars, tabs, the
  meters' wells, the input strips and their displays, the take view's take heads, clips and selection, the mixer's keys and lists - rounded by
  4 pixels, as the time readout. Rows and lanes that sit edge to edge stay square.
- **Shared:** `src/ui/Uikit.h`, `src/ui/FermataLookAndFeel.h`, `src/ui/MixerLook.h`, `src/ui/DeskLook.h`, `src/ui/MarkerStrip.h` (the corners).
- Checked here: builds and links on Linux with no warnings; fermata:Live's small-screen check on the 1536 x 816 screen, its pictures looked at.
  Not checked: the Windows build (GitHub).

## 0.10.18
Built 26 November 2026 (the conversation for both programs), with fermata 3.71.0: the same fitting in fermata:Live (a laptop at a concert is a
small screen too).
- **Every window and dialog fits its screen**: contents that would be squashed get a scroll bar (down, across or both), no window is bigger than
  its screen. The Primary's main window, its take window and mixer, and the Fixer's window look after a small size themselves and are left as
  they are; Audio settings, Preamps, the Project Designer, Bounce out, the log, HotKeys, the recorder test bench and the ReTouch window fit.
- The Preamps window's "Remove selected" has room for its words (the two boxes beside it a little narrower).
- **Shared:** `src/ui/FitLayout.h` (new: the fitting, both programs - listed in COMPATIBILITY.md); `src/ui/Uikit.h` (ToolWindow fits its contents;
  a picture button's name is not measured as text); `src/ui/SpectralWindow.h` (the ReTouch window: wider Bands, Multi-resolution and Bass detail
  boxes, its hint and status lines may be cut on a narrow window); `src/ui/HotKeysWindow.h` (quicker to resize).
- Checked here: builds and links on Linux with no warnings; fermata:Live's own small-screen check (`tools/fit-check/LiveFitCheck.h`: the main
  window and each window its menu opens) on the same four screens: nothing squashed, nothing scrolls. Not checked: the Fixer's windows on a small
  screen, the Windows build (GitHub).

## 0.10.17
Built 26 November 2026 (the conversation for both programs), with fermata 3.70.0: the same on fermata:Live's input strips (the rehearsal before
a concert is where the gains are set).
- **A full-length meter on every input strip** of the Primary's main window, its scale beside it; the strips 84 -> 112 pixels wide, the
  preamp controls beside the meter; the REC / PRE lamp at the bottom of the column.
- **HEADROOM** under it: the highest peak since the last reset (the recorder's meter peaks), as headroom below 0 dBFS or as the peak in dBFS
  (right-click; remembered in fermata:Live's settings). Click it: reset that input; **RESET PEAKS** beside DRIVER INPUTS: every input.
- **Shared:** `src/ui/DeskLook.h` gained `desk::PeakHold` (the headroom display, both programs); `src/ui/HotKeysLines.h` - a line for it in each
  program's list.
- Checked here: builds and links on Linux with no warnings; on the Linux build's screen (a trial-only copy giving inputs 1-4 preamps) the
  strips with their meters, lamps, HEADROOM and RESET PEAKS. Not checked: real audio; the Windows build (GitHub).

## 0.10.16
Built 26 November 2026 (the conversation for both programs), with fermata 3.69.0: the keys can be changed.
- **HotKeys** (Help menu; in the Fixer, the Look... menu): every key of fermata:Live, and changing them - the Primary's take window (and its
  main window and mixer, whose keys go on to it), the Fixer (and its mixer and second-seat windows) and the ReTouch window. As in fermata: click
  a key, press the new one, Use this key; Save keys as... / Load keys... / Back to the standard keys. The Fixer's second seat's keyboard
  follows the keys in use too.
- **The same file as fermata** (asked for: "look for the same file that fermata uses and just work it in the same way"): Documents > Fermata >
  Hot keys in use.fermatakeys. A file saved in either program loads in the other; each keeps the other's keys when it saves.
- **Shared:** `src/ui/KeyMap.h`, `src/ui/HotKeysLines.h` (new) and `src/ui/HotKeysWindow.h` are shared files now; `src/ui/SpectralWindow.h`
  marks the ReTouch window's keys as its list's.
- Checked here: fermata:Live builds and links on Linux with no warnings; its HotKeys window opened with its own list; the key map's test and
  the compatibility check passed. Not checked: the Windows build (GitHub), the Fixer's window on screen.

## 0.10.15
Built 25 and 26 November 2026 (the conversation for both programs), beside fermata 3.68.0 (video in the edit window). Nothing of
fermata:Live's own changed.
- **Shared:** an edit can hold video clips (`src/core/Edit.h`: `EditVideo`, `EditDef::videos`, `showVideo`; `src/core/Project.cpp`: the
  edit's `"video"`, `"videoSound"` and `"showVideo"` keys, and undo). fermata:Live makes no edits with video and shows none; it reads and
  writes the keys like the others, so a project it opens keeps fermata's video. `src/core/VideoSync.h` is new (lining a clip up; fermata
  and the tests only).
- **Shared:** playback can carry one more track than the project has - the camera's sound of an edit's video (`src/core/Playback.h` /
  `Playback.cpp`: `PlaySegment::cameraRate`, `PlaybackSession::monitorTrack`, `cameraSoundSegments`) - which the audio engine adds to the
  outputs after the mixers (`src/core/AudioEngine.cpp`). Only fermata's play of an edit with video makes such a track; a play without one
  is as it was. fermata:Live's recorder is its own code and is untouched.
- **Shared:** a tool window that fills a screen by itself (`ToolWindow::isKiosk` in `src/ui/Uikit.h`, for fermata's video picture) has no
  wooden sides or corner buttons meanwhile. No window of fermata:Live does that.
- Checked here: fermata:Live builds and links on Linux with no warnings; the compatibility check passed. Not checked: the Windows build
  (GitHub).

## 0.10.14
Built 25 November 2026 (the conversation for both programs), with Claude Fable, beside fermata 3.67.0 (the pass with Fable over what was built
on Opus since 3.55.0). Nothing of fermata:Live's own changed.
- **Shared:** the audio engine's MIDI timecode (`src/core/Mtc.h`, `Ltc.h` / `Ltc.cpp`, `AudioEngine.h` / `AudioEngine.cpp`): its timing and
  the handing of messages between two threads, for fermata's LTC IN / LTC OUT as MIDI. fermata:Live does not use MIDI timecode and its
  recorder is its own code, so nothing it does changes; it is rebuilt because the code is in it. One line of `Project.cpp` (which files
  count as recorded here when missing audio is looked for).
- Checked here: fermata:Live builds and links on Linux with no warnings; the compatibility check, the recorder's tests and the tool checks
  (address, thread, realtime) passed. Not checked: the Windows build (GitHub).

## 0.10.13
Built 25 November 2026 (the conversation for both programs), with Claude Fable. The Windows build of 0.10.11 and 0.10.12 stopped: fermata:Live
did not compile there (fermata itself did), so there has been no fermata-Live.exe since 0.10.10. This is the mend.
- **fermata:Live builds on Windows again.** Two lines of the Colours button's right-click menu (0.10.11, in the Primary's take window and the
  Fixer's window) used `this` in the capture of a lambda inside another lambda. Microsoft's compiler (14.52, Visual Studio 18 - GitHub's Windows
  machines now use it) takes that `this` for the outer lambda and stops with "cannot convert from 'const <lambda> *' to
  'juce::Component::SafePointer<juce::Component>'"; GCC, which the checks here use, accepts it. The value is now made in the outer lambda's
  body. Nothing the program does has changed.
- `tools/check-windows-code.sh` now looks for that shape in every source file (it found these two lines and no others), so the checks here
  notice the next one.
- Checked here: both files compile and fermata:Live links on Linux; the Windows-code check fails on the old lines and passes on the new.
  **Not checked: the Windows build itself** - only GitHub can say. If it stops again, the lines with `error` in the Build step are what is needed.

## 0.10.12
Built 24 November 2026 (the conversation for both programs), with Claude Opus. No change to fermata:Live's own code: what the shared folder
gained for fermata 3.66.0 (which pages of a score's PDF are an edit's).
- **Shared (fermata 3.66.0):** an edit remembers which pages of its score are its own (`EditDef::scoreFirstPage` / `scoreLastPage`,
  `src/core/Edit.h`); the project file gains `"scoreFirstPage"` / `"scoreLastPage"` on an edit that has them set, and nothing for the others
  (`src/core/Project.cpp`). fermata:Live has no score window; a project it saves keeps the keys as they are. Rebuild and check that a
  concert's project opens and saves as before.

## 0.10.11
Built 23 November 2026 (the conversation for both programs), with Claude Opus. Asked for on 23 November: "fermata:Live should have the coloured
waveform display too", and the same knock weighting as fermata 3.61.0.
- **The Fixer has the coloured waveforms.** The Fixer now has a Colours button too, beside Look... on its status line. It shows the same
  coloured waveforms as the Primary's Colours button (there since 0.5.0): a take still recording is coloured from the session's chunks on
  the drive when the session is on this computer, and a finished one from its files. Each station remembers its own setting.
- **How readily a knock is drawn black.** Right-click Colours (Primary or Fixer): Normal (as before), Light, Medium or Strong. It is the same
  as fermata 3.61.0's: a stronger weighting catches a quieter knock under the music (a sudden rise of sound below 100 Hz; a sustained bass
  note keeps its colour), measured the same wherever the knock falls in its tenth of a second. Choosing a weighting switches the colours on.
  Each station remembers its own.
- **Shared (fermata 3.61.0):** `knockweight` and each block's share below 100 Hz in `src/ui/WaveColor.h` (a colour file saved before is worked
  out once more); `AudioEngine::LiveFeed::low`; `RainbowButton::onMenu` in `src/ui/Uikit.h` (fermata's button only); the listening copy page
  and `MasterJobSpec::editorName` (fermata's Mastering window only). The recorder is unchanged.
- Checked here: fermata:Live builds on Linux (trial only); the knock weighting is fermata's code and was tested there (fermata 3.61.0).
  Not tried on screen: the Fixer's Colours button and its colours (a Primary and a Fixer recording a session could not be run here) - please
  try both stations.

## 0.10.10
Built 23 November 2026 (the conversation for both programs), with Claude Opus. No change to fermata:Live's own code: what the shared folder
gained for fermata 3.60.0 (snap for the edit window's automation, stereo-linked preamps).
- **Shared (fermata 3.60.0):** an automation lane remembers whether its snap is on (`AutoLane::snap`, `src/core/Automation.h`, on unless
  switched off); the project file gains `"snap": false` on a lane that has it off, and nothing for the others (`src/core/Project.cpp`).
  fermata:Live writes no automation, so its projects are unchanged. Stereo-linked preamps (`Project::preampLinks`, set up in fermata's
  main window): `setPreamp` sets both inputs of a pair, so a pair saved in a project is honoured by fermata:Live's strips as well; the
  project file gains `"preampLinks"` only when there are pairs. `desk::DeskScale::fine` (`src/ui/DeskLook.h`) is off unless set, and
  fermata:Live does not set it. Rebuild and check that its preamp strips and a concert's project are unchanged.

## 0.10.9
Built 23 November 2026 (the conversation for both programs), with Claude Opus. No change to fermata:Live's own code: what the shared folder
gained for fermata 3.59.0 (its take window colours a take while it records).
- **Shared (fermata 3.59.0):** `AudioEngine` can hand the sound of each track it records to a colouring thread (`LiveFeed`,
  `setLiveFeeds`, `getLiveFeed`, `liveFeeds`); nothing is made unless `setLiveFeeds (true)` is called, which fermata:Live never does - its
  live colours come from the recorder's chunks as before (`LiveColours`). The engine's live waveform keeps in time with its file after an
  outsize block from the device. `WaveColorCache::put` (`src/ui/WaveColor.h`) takes colours worked out elsewhere for a file; fermata:Live
  does not use it. Rebuild and check that recording and the coloured waveforms are unchanged.

## 0.10.8
Built 23 November 2026 (the conversation for both programs), with Claude Opus. No change to the recorder and none to fermata:Live's own
code: what the shared folder gained.
- **Shared (fermata 3.58.0):** the shared engine now solos an Int Bus by playing the tracks that feed it only into it (their own outputs
  and other sends are silent; `AudioEngine`); a soloed track is as before, and fermata:Live's mixer has no bus solo of its own. A mixer in the project file can carry `"stripPlaces"` (fermata's buses
  and VCAs moved among the strips; `MixerState::stripPlaces`, new `src/core/StripOrder.h`, `Project::forgetStrips`), kept as it is when
  fermata:Live saves; its own mixer window still shows the strips in the usual order. The ReTouch jobs' progress bar (`src/ui/SpectralWindow.h`)
  shows moving stripes and the seconds while a long step gives no progress (the Fixer's ReTouch too). The waveform colouring
  (`src/ui/WaveColor.h`) takes the newest request first and runs at a low priority (fermata:Live keeps one worker). Rebuild and check that
  recording, the Fixer's ReTouch and the coloured waveforms are unchanged.

## 0.10.7
Built 22 November 2026 (the conversation for both programs), with Claude Opus. No change to the recorder and none to fermata:Live's own
code: what the shared folder gained.
- **Shared (fermata 3.57.0):** a track in the project file can carry the mics remembered for it (`mics`, `micsL`, `micsR`) and the project the
  take window last imported into (`lastImportWindow`) - kept as they are when fermata:Live saves a project; the import code can write a stereo
  file from one side, and names a joined L / R pair "... L-R" when a file of its own has its name; new `src/core/TrackLayout.h` and more in `src/core/StereoJoin.h` (fermata only). Rebuild and check that recording is
  unchanged.

## 0.10.6
Built 20 November 2026 (the conversation for both programs), with Claude Opus. No change to the recorder and none to fermata:Live's own
code: what the shared folder gained.
- **Shared (fermata 3.56.0):** timecode as MIDI. New `src/core/Mtc.h`; the shared engine can make LTC from MIDI timecode on an input of its
  own (number 256) and send MIDI timecode; `src/core/Ltc.h/.cpp` gained small helpers; the project file gained `ltcInPort` and
  `ltcOutPort`. fermata:Live opens no MIDI timecode port: a project set in fermata to take its LTC from MIDI records silence on its LTC
  track in fermata:Live. Rebuild and check that recording is unchanged.

## 0.10.5
Built 12 November 2026 (the conversation for both programs), with Claude Fable. No change to the recorder and none to fermata:Live's own
code: what the shared folder gained.
- **Shared (fermata 3.55.0):** `src/core/ScoreBars.h` grew (scanned pages, the printed bar numbers, the paper above a system), and
  three files are new beside it: `src/core/ScoreDigits.h`, `src/core/ScoreDigitShapes.inc` (made by `tools/make_digit_shapes.py`)
  and `src/core/PdfWrite.h`. All are headers that only fermata's score window includes: nothing of them is built into the recorder.

## 0.10.4
Built 11 November 2026 (the conversation for both programs), with Claude Fable. No change to the recorder and none to fermata:Live's own
code: what the shared code brings.
- **Shared (fermata 3.54.0):** `Project::stashMixer` / `dropMixerStash` (an edit's working mixer kept in
  `Recovery/mixer-<id>.json` while fermata has an older version's settings in it). fermata:Live never writes or reads one.
- **Shared (fermata 3.54.0):** a new header in the shared folder, `src/core/ScoreBars.h` (the bars of a score's pages and the takes'
  brackets on them). fermata:Live does not include it, so nothing of it is built into the recorder.

## 0.10.3
Built 11 November 2026 (the conversation for both programs), with Claude Fable.
- **Windows stays awake while the recorder runs.** An ASIO driver does not keep Windows awake by itself, so with a power plan that
  allows sleep a concert that nobody touched the mouse during could end with the computer asleep. While a session is recording, and
  while a take is being merged, the recorder asks Windows not to sleep and not to switch the screen off (its log says when).
- **Shared (fermata 3.53.0):** the listening page shows a comment ticked done at full strength with a tick; a reply's version number
  follows when a freeze is undone and is put right when a project opens (`editversions::settleMadeIn`).
- **Shared (fermata 3.53.0):** the engine's take events, the silence for a stopped device and the take-notes file are in the shared
  code for fermata's own recording; fermata:Live's recorder is its own and is not changed by them.

## 0.10.2
Built 10 November 2026 (the conversation for both programs), with Claude Fable. No change to the recorder and none to fermata:Live's own
code: what the shared code brings.
- **Shared (fermata 3.52.0): the ReTouch picture's playhead.** In the Fixer's ReTouch window the picture redraws only the strip the
  playhead is in when the line moves (it redrew the whole picture), and the log names the picture when its drawing takes long.
- **Shared (fermata 3.52.0): comments and versions.** The listening copy's page shows each round of comments on two lines (the
  listeners', the editor's replies) with a tab for each version; a listening copy can be made of an older, frozen version of an edit
  (the project file may carry `"formVersion"` on a Mastering piece); any frozen version can be removed; the safety copy of imported
  comments follows a freeze. fermata:Live reads and writes these through the shared code and never looks at them.

## 0.10.1
Built 10 November 2026 (the conversation for both programs), with Claude Fable. No change to the recorder and none to fermata:Live's own
code: what the shared code brings.
- **Shared (fermata 3.51.0): any number of windows can be pinned.** The pin next to the sun / moon in the corner of the take window, the
  mixer, the second seat and the other windows used to belong to one window at a time - pinning another unpinned the first. Now each
  window keeps its own pin, and all the pinned ones stay in front of fermata:Live's other windows (`src/ui/Uikit.h`).
- **Shared (fermata 3.51.0): the comments' new fields and an edit's score.** A project in which fermata has written replies to listeners'
  comments, or given an edit a score (a PDF in the project's new "PDFs" folder), keeps all of that when fermata:Live saves it (the shared
  code reads and writes it); fermata:Live does not show comments or scores, so nothing else changes here. A copy of the whole project
  takes the PDFs folder with it, like every file in the project's folder.
- Looked at here: fermata:Live built for Linux and started on a virtual screen; the pins themselves were tried in fermata (two windows
  pinned at once, both staying in front), which uses the same code. The recorder's tests and the compatibility check pass. Not run on
  Windows.

## 0.10.0
Built 10 November 2026 (the conversation for both programs), with Claude Fable. No change to the recorder. The type of the Fermata style
UI, and what the shared code brings.
- **The Fermata style UI is in Inter throughout** (decided on 10 November 2026, from the typeface boards, which were drawn on this
  program's take window). Ordinary text is Inter Medium - a step heavier than it was - and the displays are in Inter too: the project,
  rate, disk and recorder displays of the main window, the take length and playhead clocks of the take window and the Fixer, the
  drivers' names. Their figures are all one width, so a running clock does not shiver. They were in the system's console typeface. The
  Manuscript UI is as it was. The log and the report keep the console typeface (they line up in columns).
- **Shared (fermata 3.49.0): the ReTouch window's tab keys.** In the Fixer's ReTouch window R, G, D, N and H did their work the moment
  they were pressed, whichever tab was open. Now a key pressed from another tab only opens its tab; pressed with its tab already open it
  does the tab's work.
- **Shared (fermata 3.50.0): volume areas.** A project fermata has given volume areas keeps them when fermata:Live saves it (the shared
  code reads and writes them); fermata:Live does not show or play edits, so nothing else changes here.
- **Shared (fermata 3.50.0): a muted send's ring pulses red and a send's band is green** in the mixer's look (`src/ui/MixerLook.h`);
  fermata:Live's own mixer has no send dials, so there is nothing to see of it here.
- Looked at here: fermata:Live built for Linux and run on a virtual screen in the Fermata style UI - the main window's displays and
  the take window's clocks in Inter. The recorder's tests and the compatibility check pass. Not run on Windows.

## 0.9.0
Built 10 November 2026 (the conversation for both programs), with Claude Fable. Asked for on 10 November 2026: "give the same 'fermata' style UI
option to fermata:Live".
- **fermata's looks, in fermata:Live.** The Primary's Project menu has **UI style** - the Fermata style UI (the blue-grey desk) or the
  Manuscript UI (midnight blue and gilt, the Renaissance serif) - and the row of **colour themes** (the desk in blue, red, orange, yellow,
  green or purple), exactly as fermata's Project menu has them. Every open window changes at once.
- **The sun / moon key works.** It has been in the corner of every fermata:Live window from the start (the windows are fermata's), with
  nothing behind it: it now switches the light and the dark look, as in fermata.
- **The Fixer has the same choice**, behind a "Look..." key at the right end of its status line.
- Each station remembers its own look - the Primary in its settings, the Fixer in its own - and starts in it next time. They are separate
  programs, often on two screens for two people, so one may be the blue desk and the other the Manuscript UI. fermata's own choice stays
  fermata's: the two programs do not share settings.
- The M and S keys beside the track names (take window, Fixer) are written in the look's own ink: in the Manuscript UI their dark letters
  could not be seen on its navy keys.
- **Shared:** `src/ui/ThemeSwitch.h` - fermata's code for switching looks - is now one of the look files both programs use (added to the list
  in `COMPATIBILITY.md`; the file itself is unchanged, and so is fermata).
- Looked at here: fermata:Live was built for Linux and run on a virtual screen - both styles, a desk colour, light and dark, in the
  Primary's main window, take window and mixer and in the Fixer, and that the choice is remembered. Not run on Windows.

## 0.8.0
Built 10 November 2026 (the conversation for both programs), with Claude Fable. fermata:Live's windows - the Primary's, the Fixer's, the second
seat - read in the fourth code sweep (they had never been in one; the list is in `docs/SWEEP-4-FINDINGS.md`), and two things asked for on
10 November 2026: the first two below.
- **A flag can be taken away** (asked for). Primary's take window: the flag's note row - it opens when a flag is pinned, and on a double-click
  on a flag - has a "Remove flag" key. A flag pinned by mistake used to stay for good: the Fixer had been told of it, and it went into the
  project as a marker. Removed, it goes from the Fixer's list and from the project too.
- **A part too long for "Try it" is refused in plain words** (asked for). Fixer: P chooses a whole take on every track, and Try it (or the
  ReTouch window) then needs all of it in memory - an hour on 16 tracks does not fit, and all it said was "Something went wrong while
  processing". It now says how long the part is, on how many tracks, about how much memory that would need and how much the PC has, and
  about how long a part works on those tracks. (The sum is a careful one: half the PC's memory at most.)
- **A new project can no longer take the place of an earlier concert's.** A new project given the name of one already in that place wrote an
  empty project over the first one's project file (the recordings stayed on the disk; the project that listed them was gone). It is refused
  now, with the reason, before anything is written.
- **The second seat cannot let go without saying so.** "Start the second seat" pressed while a Learn was still waiting for its key started the
  seat - and its first key then answered the Learn, which switched the driver off: the panel still said ON, but the Fixer's keyboard typed
  into whichever window was in front (the Primary's). Starting the seat now ends a Learn that is waiting.
- **"Kept as fix version" is only said when the recorder is there to keep it.** With the recorder not answering, the Fixer wrote the fix's
  files and said it was kept; the recorder that came back refused it. Nothing is written then, and the fix stays to be kept when it is back.
- **Project Designer:** with a timecode track in the project (one made in fermata) the rows were made again about once a second - a name
  being typed lost the keyboard; and after opening another project with as many tracks, the old project's names could be written over the
  new one's tracks.
- **A level typed into a mixer strip** (both stations): the box closed by itself within half a second, and "-inf" or a slip of the keys was
  read as 0 dB - the fader jumped up. The box stays while you type; "-inf" closes the fader; what is no number changes nothing.
- A new project that could not be saved (a full or read-only drive) no longer stays open as an empty project in which a session could be
  started. On the second seat, a laptop-type (PS/2) keyboard's arrows are no longer Shift + arrow while Num Lock is on. Bounce out's list
  keeps the take chosen when a new take arrives. The report gives no time of day to a fix version whose take has gone.
- Clean-up: three small functions nothing called are out (`PeakStore.h`, `StationModel.h`, `SecondSeat.h`).
- **Shared:** fermata 3.47.0 changed `src/core/Edit.h`, `EditVersions.h`, `Project.h` and `Project.cpp` (edit operations, undo, a bar-number
  limit), and took unused functions out of `Ravenna.h/.cpp`, `AdmWriter.h` and `Surround.h` (see `CHANGELOG.md`). fermata:Live's own code
  calls none of the changed parts. No file format changes.

## 0.7.1
Built 9 November 2026 (the conversation for both programs), with Claude Fable. The recorder read line by line in the fourth code sweep (the whole
list is in `docs/SWEEP-4-FINDINGS.md`). The recording path itself - the audio into the buffer, each drive's own writer out of it - had nothing to
put right; what was found is round it. Nothing here changes how the program is used.
- **What is noted while a session closes reaches the drives.** A flag or a note pinned, or a take marked as merged, while the recorder was
  waiting for the drives to finish (a moment normally, minutes on a slow drive) was kept in memory only and written to no drive: gone if the
  recorder then closed, and the take merged a second time at the next start. It now reaches every drive's index.
- **The last word to a drive's index cannot be lost**, and two written at the same moment after a session (the merge, a station's note) can no
  longer leave the older one on the disk. The last write of a session is tried again when something holds the file for a moment.
- **A dropped drive is taken on again only once its old writer has let go of it.** Taken on while the old writer was still waiting for a
  failing disk to answer, the recorder's status and commands waited with it (the audio and the other drives never did), and the old writer
  could then mark the drive as dropped over the new one. The key now says "That drive is not answering yet ... try again in a moment".
- **One drive's error cannot end the recorder.** An error inside one drive's writer (running out of memory, say) now drops that one drive - the
  audio and the other drives go on; one in the waveform for the stations stops the waveform only; one in the recorder's timer skips that round.
- **The merge looks only at its own take's files.** It measured every chunk recorded before the take's end - thousands in a long session - and
  could ask about the chunk a drive was still writing.
- **Shared:** fermata 3.46.1's sweep changed `src/core/AudioEngine.cpp`, `BackupCopier.h`, `Project.h/.cpp`, `Ravenna.cpp`, `MasterExport.cpp`,
  `RxWatch.h`, `StereoJoin.h`, `AudioOps.cpp`, `ImportPlan.cpp`, `Aaf.cpp` (see `CHANGELOG.md`). fermata:Live's own code calls none of the changed
  parts. No file format changes.

## 0.7.0
Built 9 November 2026 (the conversation for both programs), with Claude Fable.
- **De-hum in the Fixer** (asked for on 9 November 2026). The Fixer's fix list has "De-hum: find the hums in the part and take them out": Try looks
  through the chosen part of the take (every track) for tones that never change - the mains, a buzz and its harmonics, a whistle - and takes out
  every one that stands 15 dB or more above the room, each through its own narrow notch that follows the hum's level; the slider is Soft <-> Hard
  (6 dB off, gently, to 40 dB - all of it; 30 to start). What it found is said as the try plays ("De-hum (30 dB off): Buzz at 30.18 Hz: 16
  harmonics, 211 - 1479 Hz (28 dB above the room), 1439.0 Hz (25 dB...)"); nothing found: it says so and does nothing. Save it as a version as any
  other try. The Fixer's ReTouch window (the shared one) has the full De-hum tab too: key H lists the hums for you to tick, untick and retune.
- **Shared:** fermata 3.44.0's De-Hummer - `src/core/DeHum.h` (new), `FixSpec::Kind::Dehum` (`src/core/AudioOps.h/.cpp`) and the ReTouch window's
  De-hum tab (`src/ui/SpectralWindow.h`; Harmonics moved from H to Shift+H). fermata:Live's own changes are in `FixerWindow.cpp` only. No file
  format changes.

## 0.6.0
**The second seat** (asked for on 6 November 2026: two people working fermata:Live on one PC, each with a mouse and keyboard of their own - the
user chose the driver way, option 3 of the five set out). Built in the fermata:Live conversation. The mixers, which were to be 0.6.0, are now 0.7.0.
- **The Fixer's own keyboard and mouse.** With the Fixer on the same PC as the Primary, a USB keyboard and mouse can be the Fixer's: its mouse
  moves an orange pointer of its own, with the Fixer's name, kept on the Fixer's screen, and works only the Fixer's windows (clicks, drags with
  Shift / Ctrl / Alt, the wheel, the mixer, the ReTouch window); its keyboard types only into the Fixer - into what its mouse last clicked (the
  reply box, a note, the name box), else the Fixer's keys (Space, N, M, P, the arrows). The Primary's mouse and keyboard carry on as normal and
  are never touched, and the PC's keyboard stays with the Primary's window.
- **Second seat...** (top right of the Fixer's window) opens its panel: Learn the Fixer's keyboard (press a key on it) and mouse (click with it),
  the pointer's speed, **Start the second seat** / **Let go**. It is remembered: the next time the Fixer opens, the seat starts by itself. The
  button says **Seat: ON** in orange while it is on.
- **Giving them back**: Esc five times quickly on the Fixer's keyboard, Let go (either mouse can click it), or closing the Fixer. The PC's only
  keyboard or only mouse is refused, and the seat never starts with one of its chosen devices missing (nor guesses between two of the same model).
- **Drop-down lists** clicked with the seat's mouse open as the seat's own list (an orange edge): click an item, or press, drag and let go on one;
  the wheel, Up / Down, Enter and Esc work it. (fermata's own menus follow the ordinary mouse only.)
- A chosen device that goes while the seat is on (unplugged) makes the seat let go at once, with a message (otherwise it would be an ordinary
  keyboard again, typing into whichever window is in front). Learn takes any key, the arrows too.
- It needs the free **Interception** driver installed on the PC (and `interception.dll` beside `fermata-Live.exe`): `docs/LIVE-SECOND-SEAT.md`
  says how, and its licence (free for non-commercial use; the author offers commercial licences). Without the driver, the panel says so and
  nothing else changes. Windows only.
- **M in the Fixer's mixer** closes it again (with either keyboard): the keys the mixer has no use for go on to the Fixer's window, as from the
  Primary's mixer. It did nothing before.
- Shared: only the check tools - `tools/check-windows-code.sh` also compiles the second seat's Windows code, and `tools/win-stubs/windows.h` has
  the Windows calls it makes. No code built into fermata changed: fermata needs no rebuild.

## 0.5.0
**The timeline and notes** (the first half of the changes asked for on 6 November 2026; the mixers come next, in 0.7.0). Built in the fermata:Live conversation.
- **Time of day** (a switch in the Primary's take window, and one in the Fixer's): the timeline becomes the clock. Every take sits at the time it was recorded, with the gaps between takes; the clock runs along the timeline all the time (a blue NOW line), and REC just switches the recording on and off at that moment. Past midnight it runs on into the next day, with the date (DD/MM/YYYY) shown once at each midnight. A take whose pre-take reached back over the end of the one before cuts that one short where it starts (it is the same recording, heard once). Off: fermata's timeline, the takes one after another from 00:00:00.000, as before. It only changes what fermata:Live shows - the project, and fermata, are as before. The take's time comes from the session's clock, or from the time stamp in its files (the BWF time reference fermata and fermata:Live write).
- **The flag point**: while a take records, the playhead is no longer used (it is not drawn). Click the flag band where there is no flag to choose a moment that has passed - a yellow marker - and Enter (a flag) or N (a note) pins there, with its text; it goes back to NOW once pinned. A click on the tracks goes back to NOW too (and the view follows the recording again). A flag at the flag point reaches the Fixer like any other.
- **When nothing records** the playhead is there to audition the takes, as before: click to put it anywhere.
- **Zoom as in fermata**: Left and Right zoom out and in round the playhead (the flag point when one is chosen; now, while recording), which goes to the middle of the screen (SADiE's way); near the start it cannot go further left. Up and Down make every track smaller and bigger (the same way round as fermata - it was the other way). C puts the playhead in the middle without zooming; . and , make the waveforms bigger and smaller (+ and - still do). Ctrl + the mouse wheel still zooms round the mouse. Fit shows every take (on the clock from the first one, not from midnight), with room after the live end while a take records.
- **Scroll bars** along the bottom (and down the right for the tracks), covering everything recorded. Scrolling away while recording switches Follow off; the Follow button, or a click on the tracks, brings it back.
- **Marks 1 and 2 with P** (for Bounce out): drag over a part and press P, and marks 1 and 2 go round it; click a take's header (the strip with its number) and press P, and they go round the whole take. 5 takes them away. In the Fixer, P with a take's header clicked makes all of that take (every track) the part to fix.
- **Notes (N)** - markers are gone (they were fermata's plain numbered markers: no text, and the Fixer never saw them). Each station has its own notes: N pins one at the moment (the flag point, or the playhead when nothing records) and a box opens at the side of the window to write in, as much as you like - it is kept as you type; Done or Esc closes it, Delete note takes it away, and a note left empty goes by itself. A note shows in the NOTES row at the top of the timeline (click it to open it again). The Primary never sees the Fixer's notes and the Fixer never sees the Primary's. They travel through the recorder exactly as flags do (kept on every drive), and go into the project as markers once their take is there, so fermata shows them ("Note (Sam): the cello's chair creaks"). The project's own plain markers (the gaps of a recording) show in the same row, grey.
- **The report** (Report... in the Primary's take window): a PDF in the project's Reports folder - every take of the piece with a line showing where each note, flag, gap and fix version is, then the list at their places (time of day and time in the take), who wrote each (both stations' notes), the Fixer's replies and the fix versions.
- **Names**: the Primary's name (Project menu > Your name) and the Fixer's (a box in its window) go on flags, notes, replies and fix versions - "by David", and the Fixer's flag list says "FLAGS FROM DAVID".
- **Coloured waveforms** on the Primary (the Colours switch): fermata's WaveColour - the colour says how high the sound is, how vivid how tonal, black a thump below 100 Hz. A take still recording is coloured as it goes (worked out from the drive in the window's own program, never in the recorder), a finished one from its files, the same as fermata colours it.
- **M** opens and closes the station's mixer (from the take window, or from the mixer itself).
- **The Fixer's drag** now chooses every track recorded in the take, for ReTouch; **Alt + drag** chooses only the tracks you drag over (what a drag did until now).
- Shared: a take window marker can be a note (`src/core/Markers.h`: `liveNote`, `by`, `station`; `noteName`), saved and read by `src/core/Project.cpp` only when set - an ordinary marker and an older flag are saved exactly as before (still contract 3; `tests/compat_test.cpp` checks it). fermata's WaveColour analysis of one block moved into `WaveColorCache::BlockAnalyser` (`src/ui/WaveColor.h`, a shared look file) so fermata:Live colours its live waveforms the same way; fermata colours exactly as before. fermata needs a rebuild and test (it is in the same zip).

## 0.4.0
**fermata's own ReTouch window, in the Fixer** (the Fixer only - the Primary has none). Drag over the tracks on the Fixer's timeline as before, then press **ReTouch window...** (beside the fix's menu): the part you chose, and 2 seconds either side, opens in fermata's ReTouch window, all the chosen tracks as one picture.
- **Everything fermata's window has**: ReTouch (all three methods), Gain, De-click, Denoise, harmonics, the Rectangle / Time / Brush selections with feathering, L C R, the spectrogram settings, Show before / Show fixed, Undo - the same window and the same processing as fermata's, not a copy of it.
- **Listening**: Space or Play plays what is in view through the Fixer's own mixer and output pair, and stops at the right edge of the picture (Loop goes round); "Listen to" chooses the fixed sound or the original. The playhead moves on the picture and on the Fixer's clock. Playing switches Follow Primary off, as Try it does.
- **Keep as a fix version** (the window's green button) keeps every fix made in the window as one new fix version of the take, for fermata's review: one file per track holding the part that changed, and the versions list shows it ("ReTouch window: ReTouch x2, De-click"). The recording and the project are never changed. The note for the review, Tell the Primary and the flag chosen in the Fixer's window go with it, as with Keep as a fix version there. With no session running it says so and the fixes stay in the window to be kept once the Primary has started it.
- **A click** in the picture (no drag) puts the playhead there and takes the selection away; Shift or Alt + click keeps it, as does a click on the time ruler (as in fermata 3.35.0).
- **Closing the window** with fixes not kept asks first. Its size and place are remembered.
- **Consonants**: the consonants kept with the project can be pasted; copying one (which keeps it with the project) is done in fermata, since the Fixer never writes the project.
- **Room tone for Denoise**: a room-tone box drawn in the window (key L), or the project's room tone if it has one.
- Shared: fermata's ReTouch window (`src/ui/SpectralWindow.h`, moved there from fermata's own files; built for fermata 3.35.0) and a fix version's flag and earlier attempt starting as none (`src/core/Takes.h`: a version that answered no flag was put into the project pointing at a flag, and an earlier attempt, that never existed); also, from fermata 3.35.0's own work, the edit's glue (`src/core/Edit.h`) and three icons (`src/ui/Uikit.h`), which fermata:Live does not use - fermata needs a rebuild and test (it is in the same zip).

## 0.3.2
- **A polarity key (Ø) on the mixer's strips**, beside M and S: inverts every channel of the track in what you hear live, in playback and in Bounce out (the recording is never changed). It is the same setting as on fermata's mixer strips (the project's processing mixer), so fermata shows it too. The Fixer's own mixer does not have it yet.
- The pretend "Test signal" device no longer says it has more channels than its 16 inputs and 2 outputs when asked for more.
- Shared: the strips' polarity (`src/core/Mixer.h`, `src/core/AudioEngine.cpp`, `src/core/Project.cpp`), built for fermata 3.31.0 - fermata needs a rebuild and test (it is in the same zip).

## 0.3.1
Closing fermata:Live lets go of everything, and it can no longer stay behind after it has closed. Tried here on the "Test signal" device (Linux); the real test is on Windows with your MAD driver.
- **Why it hung on to things.** Until now, closing fermata:Live left its recorder (`fermata-Live.exe --recorder`, in Task Manager) running whenever the pre-take was on - and after any take it always is. That recorder kept the audio device (so fermata could not open the MAD driver) and went on writing to the drives until fermata:Live was opened again. A merge still running at close left it for good.
- **Closing asks, when something is still running.** With the pre-take on, or a take still being merged: **Close everything** (the session ends and the audio device is let go at once; fermata:Live waits until the merge has finished and the take is in the project, then closes), **Keep the pre-take running** (only the window closes - the recorder goes on and is found again next time) or **Cancel**. With nothing running it closes at once, and the recorder with it. A take recording is asked about as before: the recording goes on.
- **Waiting for the merge**: a box shows the take being merged and how far it is. **Close now** (or closing the box) closes at once: the recorder finishes the merge by itself and then closes, and the take goes into the project the next time fermata:Live opens. If Windows is shut down meanwhile, fermata:Live keeps the PC from shutting down until the merge is done ("Shut down anyway" still ends it).
- **A take whose merge was cut short** - the PC shut down, or the recorder stopped, while it merged - is merged again the next time fermata:Live opens the project, and put in. (Until now such a take was left out of the project for good once its session had ended; its audio was only in the chunks.)
- **A recorder left on its own closes itself**: if no fermata:Live window has been there for a minute and nothing is recording, merging or running (the window crashed, say), it lets go of the audio device and closes. With the pre-take or a take running it never does.
- **fermata's closing log**: when any of fermata:Live's three programs (the window, the recorder, the Fixer) closes, each step goes into its log with the time it took, and the last line says "Closing: finished cleanly in 0.3 s".
- **fermata's closing safety net**: once nothing can be lost (the project saved; in the recorder, the session ended and its drives finished), if closing has not finished 15 seconds later - or the program is still running 20 seconds after it finished - where every part of it is goes into its log and it ends itself. So a driver that hangs as the device is closed, or anything else that sticks, can no longer keep fermata-Live.exe running. (Those emergency lines say "Fermata": they are fermata's own.) The device let go at once by Close everything has a guard of its own: a driver that has not let go of it 20 seconds later ends the recorder the same way.
- Shared: fermata's `src/ui/ClosingLog.h` (its closing log and safety net, 3.15.0 / 3.17.0) is now used by fermata:Live too, unchanged, and is listed as shared in `COMPATIBILITY.md`. fermata's code and build are unchanged; from now on a change to that file changes how both programs close.

## 0.3.0
The working demo: the Primary and the Fixer stations around the 0.2.0 recorder, in fermata's look. Tried end to end here on the "Test signal" device (Linux); the real test is on Windows with your MAD driver.
- **The main window** (fermata's desk look): the menu bar (Project, Audio settings, Preamps, Project Designer, Take Window, Mixer, Bounce out, Fixer, Help), the status squares (Talkback, Pre-take, REC, Drives, Merge), the take counter, the project and piece, the rate, the disk space left (and how many hours that is), the recorder's state; every driver input as a desk strip (name, meter, preamp gain where a Merging device controls it, TALK); the driver outputs along the bottom with what feeds them, their meters and TB.
- **The take window** (fermata's take window, reduced): REC starts the session and the take at once (or Pre-take in the main window starts writing first); the take grows live on the timeline from the recorder's waveform; STOP TAKE asks first, then the take is merged and put into the project and drawn from its files. ARM per track, markers (M), playback through the processing mixer, marks 1 and 2 (keys 1 and 2) for Bounce out. The R key never stops a take.
- **Flags**: Enter pins a flag at the moment you heard it and opens a box for its note (Enter saves it). The Fixer sees it at once; its replies appear under the flag. When the take is in the project, each flag becomes a marker of the take window - with its note and the replies - so fermata shows it.
- **The Fixer** (Fixer menu, or `fermata-Live.exe --fixer`): a program of its own, so it can be closed or crash without touching the recording. Its take window follows a few seconds behind what is on the disk (Follow Primary; untick it to move about), with its own mixer and outputs. Click a flag to reply. **ReTouch**: drag over the tracks to choose a part, pick a fix (De-click, Repair, Denoise, Gain - fermata's own), **Try it** to hear it in place (switch between fixed and original), then **Keep as a fix version**: new files beside the recording, which is never changed. The version goes into the project with its take, for fermata's review.
- **The mixer** (Mixer menu): the project's processing mixer - levels, pans, mute and solo, the output pair, and meters on every track and on the main output. It is what you hear live and what Bounce out uses. The Fixer has a mixer of its own.
- **Bounce out**: a take, whole or between marks 1 and 2, through the processing mixer to a stereo 24-bit WAV in Bounced Media. It says if the mix clipped.
- **After a crash or a power cut**: when fermata:Live starts and finds that the last session was cut off with a take not yet in the project, it offers to carry it on. A take that was recording goes on if the stop was short (the time it missed is marked as a gap), or ends where its audio stops and is put into the project after a longer one. REC or Pre-take carry such a session on too, so nothing recorded in it is left out.
- **Your audio interface is listed**: until now (0.2.0 too) the recorder offered only "Test signal" on Windows - the pretend device was added before
  JUCE made its list of drivers, and JUCE makes that list only while it is empty. ASIO and Windows Audio are there now, with Test signal beside them.
- **fermata:Live never changes the audio device by itself.** The recorder opens the device you choose in Audio settings, and only that; a device
  plugged in or pulled out is noted in the log, and the one in use stays. (Through JUCE's device manager, a device that left its driver's list was
  closed and another one opened in its place, without asking - in the middle of a session too.)
- **NO AUDIO, at once**: if the session gets no audio for 2 seconds (the driver stopped or restarted the device, gives nothing, or runs it at another
  rate), the main window and the take window say NO AUDIO - NOT RECORDING in red while it lasts, and the log says what to do. When the audio is back
  a flag marks the place on the take, with how long it was missing: in the Fixer, and in fermata as a marker. A device that its driver starts again
  at a rate other than the session's is never recorded into the session.
- **Talkback** (the Talkback square or numpad +): the inputs marked TALK to the outputs marked TB while it is open.
- **Audio settings, Preamps, Project Designer** in their own windows. Windows fit the screen they open on.
- **A take merged after the session ended** still gets its flags and fix versions into the project (they come with the merge's result), and one that finished merging while fermata:Live was closed is put into the project the next time it opens.
- **Closing fermata:Live** always lets the recorder go (and with it the audio device), unless it records, merges or has a session on, as before.
- A session that cannot be carried on (for whatever reason) no longer stops you recording: a new session starts, and the old one is left on the disk as it was. REC pressed twice while a session starts is taken once. A session that has ended is not carried on if the recorder later has to be started again.
- After a crash, chunks the session index had not listed yet (its writes had been failing) are found and taken in; a take that was recording ends where the furthest drive got, never earlier.
- Open device is greyed out while the session is on (it would have ended the pre-take). The log window keeps scrolling past 400 lines.
- The recorder and the Fixer are started without any of the window's open files or network connections handed on to them.
- The "Test signal" device is quieter (-24 dBFS a tone), so its 16 tones added up in the mixer do not clip.
- Shared: the compatibility contract is now 3: flags on markers (`src/core/Markers.h`) and fix versions in take windows (`src/core/Takes.h`), saved and read by `src/core/Project.cpp`. fermata shows a flag as an ordinary marker and keeps the new fields when it saves; files without them load as before.
- Shared: 17 of fermata's look files in `src/ui` (listed in `COMPATIBILITY.md`) are now built into fermata:Live too, unchanged; the compatibility check makes sure they use nothing but shared code.
- Shared: the GitHub build (`.github/workflows/build-windows.yml`, now in the zip) uses the versions of GitHub's actions that run on Node 24 (checkout v5, upload-artifact v6), so its Node 20 warning goes. It builds and checks exactly as before.
- Shared: `Project::readOnlyLoads` (`src/core/Project.h/.cpp`, `src/core/FileSync.h`): a program that only reads a project can load it without mending anything on the disk. The Fixer sets it; fermata does not, and loads exactly as before.

## 0.2.0
The recorder core: the part of fermata:Live that must never lose a recording. Built and checked on fake audio here (sample for sample, with drives made to fail, stall and die mid-chunk), and then run end to end on the "Test signal" device; the real test is on your MAD driver.
- **The recorder is a process of its own.** `fermata-Live.exe` starts `fermata-Live.exe --recorder` beside it and talks to it. The recorder runs at high priority and does nothing but take in audio and write it; the window can be closed (or crash) and the recording goes on, and the window finds the recorder again when it starts. Closing the window while a take records leaves the recorder running on purpose.
- **Chunks of 30 seconds**, one complete 24-bit BWF file per track per chunk (with the time of day in it), on every drive at once; an index (`session.json`) beside them lists the timeline. A session starts writing as soon as it is started - that is the pre-take, up to 5 minutes on disk - and **Record only notes where the take begins** (up to the pre-take before the moment you pressed it); Stop notes its end. Neither touches the audio or the drives.
- **A memory buffer of 30 - 60 seconds** per drive: a drive may stall that long before anything is lost. A drive that falls further behind gets a gap (noted with its time of day, silence in the merged take) and carries on; a drive that refuses a write, or runs out of room, is dropped with a warning while the others continue. If every drive stalls, the audio that was lost becomes a timed gap marker on the take in fermata. Nothing but a failed audio write drops a drive: a session index that cannot be written for a moment (a virus scanner, OneDrive) is simply tried again.
- **After Stop the take is merged** from the primary drive's chunks into fermata's own take files (named and tagged exactly as fermata records them), each checked back sample for sample against its chunks before it is given its name; chunks are only ever deleted once their take has passed that check and they are older than the pre-take. The merge runs in the background, waits while a take records, and carries on from the last finished track if it was interrupted. Backup drives keep their chunks; "Merge last take from backup" merges them on demand.
- **The take goes into the project** (a fermata project, chosen or made in the window) as fermata would have recorded it: a take in the take window, with its files, and a marker for every gap. Open the project in fermata and the take is there.
- **A session that was cut off** (the recorder or the PC stopped) is carried on with "Carry on last session": the timeline continues from the time of day, the take that was recording keeps recording, the cut-off chunk is mended, and the stretch missed is a gap.
- **"Test signal"**, a pretend 16-input device beside the real drivers, so the whole chain can be tried without an audio interface.
- **The window** is a test bench, not the final look: project, device, drives, pre-take and buffer length, Record and Stop, meters, each drive's state, the merge, and a log. If the recorder process dies, the window starts a new one, opens the device again and carries the session on by itself. While a take records, nothing the window (or anything else on the control port) sends can end it: Stop first.
- Two reviewers read the recorder core before this was built; everything serious they found is fixed (the list is in docs/LIVE-DEVELOPMENT-NOTES.md).
- Shared: `src/core/Compat.h` names the live session index (contract 2). Nothing else in the shared core changed; fermata's behaviour is unchanged.

## 0.1.0
The first build: the program's frame, built from fermata's shared core in the same GitHub build as fermata.
- `fermata-Live.exe` opens one window, titled "fermata:Live 0.1.0". It shows the sample rates the program will offer (44.1, 48, 96 and 192 kHz, read from fermata's own list) and the version of the compatibility contract it was built with. It does not record yet.
- Only one copy runs at a time.
- Its icon is fermata's with the dot in red. This is a placeholder until a real one is chosen.
