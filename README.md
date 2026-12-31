# Fermata

Recording, taking and editing for classical music, on Windows. Fermata records every armed input to its own file, keeps every take, and lets you assemble, trim, repair, bounce and master the result in one program (ASIO audio, VST3 plug-ins).

## Installing

Fermata is a single program: `Fermata.exe`. Put it anywhere (a folder on your desktop is fine) and double-click it. The first time, Windows may say it "protected your PC" because the program is not signed: click **More info**, then **Run anyway**.

## Starting

When Fermata starts it asks where to keep your project: **New project...** (choose a drive or folder and give the project a name), **Open an existing project...**, or **Open the last project**.

Fermata makes one folder with the name you give, and everything for the project lives inside it:

- the project file (`.fermata`)
- **Recorded Media**: every recorded audio file
- **_Bounced Media**: files bounced from the Take and Edit windows (the underscore keeps it at the top in File Explorer; a project from before 4.1.0 has "Bounced Media" until fermata is let to rename it)
  - **Mastered Audio**: files made in the Mastering window

Copying that one folder to another drive or computer is a complete copy of the project. **Project > Save as...** saves under a new name; **Project > Create copy of entire project...** makes a checked copy of everything (for example onto an external drive) and stays in the project you are in.

If the program or the computer stops during a recording, nothing recorded is lost: when you open the project again the recordings are put right and appear as takes.

## First set-up

1. **Audio settings**: choose the ASIO driver and your device, set the sample rate, press Apply.
2. **Project Designer**: name your inputs and outputs, add tracks (mono, stereo, surround) and choose the input of each. Sound reaches the outputs through an **Ext bus**: add one, send your tracks to it, and choose its driver outputs on its strip in the mixer.

## Keeping CPU cores for the audio (Project > CPU cores...)
The CPU cores window shows what is going on - the role the program is in, which cores are the audio's, how busy every processor is, the audio engine's load and its late blocks, and what background work Fermata itself is running - and holds the settings.

**The roles.** What the program is doing decides who has which cores:
1. **Recording** (a track is armed, or Rec mode is on - your choice; Pre; always while a take records): the capture and the monitor mix have their own cores; pictures, mends and exports have half of the others (changeable).
2. **Playing** (anything plays, nothing armed - an edit, Noise mode, the Exports window): the mix has its own cores, so that it does not drop out; everything else is for the pictures, mends and exports (changeable).
3. **Editing** (nothing plays, nothing armed): nothing is kept - every processor but one works on the pictures, mends and exports.

**The monitor** (Project > CPU cores monitor, or "The monitor" in the CPU cores window): a small see-through window that stays in front of everything - Noise mode and the other fix tools too - with the role that is in use lit, a bar for every processor (the audio's marked), the audio's load and peak, the late blocks, late driver calls and near-late blocks of the last minute, and what background work is running. Its keys **Auto, 1 REC, 2 PLAY, 3 EDIT** hold a role by hand: Auto lets the program choose (as above); 1 forces the recording profile whether or not anything is armed; 2 keeps the audio's cores while nothing plays; 3 gives every core to the pictures, mends and exports. A recording is never taken away: while a take records or a track is armed it is role 1, whatever is held. Drag it anywhere; right-click for how see-through it is. The CPU cores window itself stays open beside the other windows.

For recording on a laptop or a busy PC, and for a mix that must not drop out while the fix tools work. Tick one or two CPU cores and Fermata keeps its audio (the driver's audio callback and the mixer helpers) on those cores only, and the rest of Fermata on the others; the disk writer and the playback reader work seconds ahead and stay on the other cores. With "Ask other programs to stay off these cores" ticked it also asks the other programs to stay off them (what Process Lasso does) - all the time, whichever role Fermata is in. That stops ordinary programs from taking the processor away in the middle of a take. It is off until you switch it on, and closing Fermata puts everything back (after a crash, the next start does).

What it cannot do: Windows' own driver work (DPCs and interrupts from the network, USB, graphics or Wi-Fi) runs on whichever core the driver chose. So pick the QUIETEST cores: "Find the quietest cores" measures for three seconds how much interrupt work each core does and ticks the best. Do it with the audio interface connected and the PC otherwise idle. Close the programs you do not need, and switch off Wi-Fi and Bluetooth during a recording on a laptop.

On a CPU with big (fast) and small (slow) cores - Intel Core Ultra, 12th generation and later - at most half of the big cores are kept for the audio, whatever is ticked (a laptop with two big cores keeps one), and the small cores are never picked: the rest of the PC needs the big ones. On a laptop the "other programs" box is best left off.
Windows' own driver work (DPCs) cannot be moved by any program: if you still get clicks, run LatencyMon to see which driver is the cause.

## Recording

Arm the inputs you want (ARM next to each input), open a **Take Window** (one per piece), and press **R** (or REC). **Space** stops. Each armed track makes its own file, named like `005 - Symphony 2 - violin.wav` (with BWF metadata: the piece, take and track, and the time of day of its first sample).

**Pitch pipe** and **Click** (on the menu bar) play to the outputs you tick - the stage speakers, the performers' headphones, or only your control-room speakers - and are never recorded. The pitch pipe plays single notes or held chords on any reference A in seven tunings (equal, just, Pythagorean, meantone, Werckmeister III, Vallotti, Kirnberger III) built on the key you choose, a chord pure major or pure minor if wanted; the click runs on its own (start / stop by hand, not with Play or Record) with an accented first beat, five sounds (a soft pitchless "fum" and a little drum kit among them) and, if wanted, a very quiet hi-hat on every quaver. The pitch pipe's keyboard shows two octaves and its Tone slider sets how soft the reed is.

**Spot mics lined up with the main pair** (**Align**, in the take and edit windows). Mark the tracks Main, Spot, Distance or Not used, record the run-through and press Analyse: each spot is delayed by exactly as much as it hears its instrument earlier than the main pair, in every mixer (the files are not changed), with the pans taken into account. Every piece keeps its own measurements; an edit can be measured in post.

**Take sheet** (take window, or the Project menu for every take window): every take with its time, length, bars, markers and problems, as a PDF and a CSV in the project's Take Sheets folder.

## Editing

In a Take Window, click the ruler to place the playhead, mark the part you want with **1** and **2**, and send it to an **Edit Window** with **3** (added after the last piece) or **4** (placed at the edit's playhead); **5** clears the marks. In the Edit Window drag pieces, open a join with **T** to trim and crossfade it, and use **Spectral Repair**, **De-Click**, **Pitch** and **Pitch curve** on marked parts. Everything is undoable with **Ctrl+Z** / **Ctrl+Y**.

**Spectral Repair and De-Click.** Mark a part (keys **1** and **2**) and open either window: all tracks are shown as one spectrogram. In Spectral Repair draw a box round a noise and drag its edges or corners to adjust it; the dotted areas beside it show which surrounding sound the repair learns from (shared out by the *Before <-> After* slider). De-Click is the same window, but it finds and mends clicks (a box limits the search to a stretch of time). To tidy a doubled or messy consonant to one, choose the method *Attenuate a stray consonant* and draw the box round the early or late copy only (from about 2 kHz up): every track is matched to the side away from the main consonant, so the stray copy comes right down and the main one stays. To make one spot louder or quieter (a resonance, a ring), draw the box round it and press **G**: a slider from silence to +18 dB changes just that box.

**ReTimEr.** To slow a passage down or speed it up without changing its pitch: click a piece (it is retimed evenly, with 20 s of its take either side so its edit points can still be trimmed), or mark the part with **1** and **2** (with a ramp into the new speed and one back out), and press **ReTimEr**. Set the new length as a time or a percentage, listen to the original and the retimed version, then **Write back to clip**. Every track is stretched together, so the microphones stay in time with each other; everything after the part moves along. With marks, **Back to the original take straight after mark 2** (ticked from the start) keeps the new audio to the part itself: one sample after mark 2 the edit crossfades back to the original take, through a crossfade whose length and shape (linear, or equal power) you set. Unticked, the retimed take runs on at the normal speed to the end of its piece when that is within 30 seconds. **Undo fix** or **Ctrl+Z** takes it off.

**Export for Processing.** To correct audio in other software (e.g. iZotope RX): mark the part, press **Export for Processing...**, and name the job. The part of every track is saved in the recorded format to *Processing Media/<name>* in the project folder. In Fermata the part shows as *Waiting for corrected audio* (the original still plays). Open the files in the other program, fix them and save **over the same files** (same length, sample rate and channels; Fermata keeps nothing open). Then right-click the block and choose **Re-link corrected audio**; the waveform is redrawn. In a Take Window the corrected part is written into new copies of the take's files (the old ones stay on disk). In an edit the corrected files are copied into the project's *Recorded Media/Fixes* folder and the piece plays the copies, so the job's folder in *Processing Media* is not needed afterwards.

## Bouncing and mastering

**Bounce Out...** (Take and Edit windows) renders faster than real time through the mixer you choose and writes 24-bit WAV files. The **Mastering** window builds the programme (PQ, DDP, exports); its output goes into Bounced Media / Mastered Audio by default.

## Useful keys

| Key | What it does |
| --- | --- |
| R / Space | Record / stop (play in a window) |
| 1, 2 | Mark the edit IN / OUT |
| 3 / 4 | Send the marked part to the end of the edit / to its playhead |
| 5 | Clear the edit marks |
| M | Open / close the processing mixer |
| Ctrl+B | Open / close the meter bridge |
| B (take window) | The bars and notes box of the take clicked last |
| C | Centre the window on the playhead |
| P | Put the 1 / 2 flags round the whole selected take (sample-exact) |
| D | Mark a take as a dud |
| L | Loop (the circular-arrows button) |
| Home / End | Go to the start / end |
| Left / Right arrows | Zoom out / in (around the playhead) |
| Up / Down arrows | Make the tracks smaller / bigger |
| Ctrl+Z / Ctrl+Y | Undo / redo |
| Ctrl+A | Select every take (take window) |
| F1 | Snip at the playhead (edit window): an unnumbered join ("sn") to roll a moment out in the Trim window |
| Ctrl+Shift + drag | Move the selected takes' clips on a track onto another track (take window) |

## If something goes wrong

Fermata keeps a log in `Documents\Fermata\fermata-log.txt`. Send that file with a description of what happened. If the program ever seems to freeze for a moment, the log has a line starting "Stall watch" saying how long, what it was doing and how busy Fermata and the PC were.

**If Fermata gets stuck or will not close.** The log says where: opening a project logs each step ("Opening: ..."), closing does too ("Closing: ..."), and after 5 seconds stuck it lists where every part of Fermata is (keep Fermata.pdb next to Fermata.exe so it can give function names). If closing has not finished 15 seconds after the project was saved, Fermata ends itself; nothing unsaved is lost.

**Crash reports.** If Fermata crashes, or gets stuck for 15 seconds or more, it saves a crash report (a `.dmp` file of a few megabytes) in `Documents\Fermata\Crash reports`. The next time it starts it says so once. Send the newest report together with fermata-log.txt: with the matching `Fermata.pdb` (keep it next to Fermata.exe, as it comes in the build) it shows exactly where the program was. Only the newest five are kept, and nothing is ever sent anywhere by Fermata itself. **Help > Show the crash reports** finds them; **Help > About Fermata > Copy** copies the version, the PC and the audio device for a message.

**Missing audio files.** When a project opens and some of its audio files cannot be found, Fermata lists them and offers to look for them in a folder (also later: Takes or Edits menu > Find missing audio files...). For files you deleted on purpose, **Ignore missing files permanently** (then Confirm) stops it asking; **Project > Look for the ignored missing files again** undoes that. A part exported for processing and never brought back is still waiting for its files: right-click its "Waiting for corrected audio" block in the take window (and in the edit window) and choose *Stop waiting: keep the original audio*.

**Help menu.** The Fermata manual (the PDF: put it next to Fermata.exe with "manual" in its name, or show Fermata where it is the first time), HotKeys (every key, and changing them: click a key, press the new one; Save keys as... / Load keys... for your own set, used by fermata:Live too), the log file, the crash reports and About Fermata.

**Display Organiser:** a picture of your screen: pick a shape, click each part to choose its window (any take window, edit or mixer of the project: a closed one is opened), drag the lines to change the split, press Arrange. Layouts can be saved with the project; the program's own (Recording, Editing ...) take the windows you used last.
**Fades:** the start and end of an edit (and of each take) fade for 25 ms by default; drag the top corners to change it.
**The start of an edit:** the opening fade always begins at exactly 0:00 - move the fade or the first piece and the whole edit moves with it, once you let go; a fade dragged before the first piece makes the piece begin there too (it takes in the audio before it, as far as the take has any). To begin later, tick **Leave space before the first edit** (right of the edit window's information line) and type the seconds.
**Bounce Out:** *Between marks 1 and 2* uses the 1 and 2 flags. P puts them round a selected take (take window) or the selected pieces (edit window).

**Gain and Fader automation.** In the Edit Window, the automation lane menu has both: *Gain* changes the level going INTO the mixer strip (before the inserts and the fader), *Fader* changes it after the inserts. Use Gain to even out a level before a compressor, and Fader for the final balance.

**Choosing tracks (Alt + drag).** Dragging over the audio marks 1 and 2 on every track. Hold **Alt** while you drag and only the track(s) the mouse covers are marked (start on one track and drag up or down to include more). Pitch, Pitch curve, Spectral Repair, De-Click, Export for Processing and the volume change below then act on just those tracks. **5** clears the marks and the track choice.

**Moving clips onto another track (Ctrl + Shift + drag).** In a Take Window, select the takes (**Ctrl+A** for all of them, or Alt + drag), hold **Ctrl + Shift** and drag one of their clips up or down onto another track: the clips those takes have on that track go onto the other track and stay where they are in time (the pieces of edits made from them go along). For an import that put everything on new tracks with a word in front of the names ("VivienneSPOT1" instead of "SPOT1"), right-click the track's name: *Move its clips onto SPOT1*, or *Move the clips of all ... tracks named like this*, which does them all at once (numbers at the end of the names are ignored: "Rorate Caeli SPOT4 19 18" goes onto SPOT4) and then offers to delete the emptied tracks. **Ctrl+Z** puts the clips back. To avoid this when importing, tick **One set of tracks** in the import window: each file then goes on the track named in its file name.

**Visual guide track (edit window).** Right-click a track's clip in a take window - for example the ORTF or omni pair of the run-through you recorded first - and choose *Use as edit window visual guide track*: that clip (the part between 1 and 2, if they are set in that take) appears in a grey **GUIDE** lane above the edit's tracks. Drag it sideways to line it up with the edit (it can start before 0:00) and compare the gaps between the phrases. Its **S** button makes Space play only the guide; the **Guide** button at the top of the edit window shows or hides it; right-click it to move its start to 0:00 or the playhead, or to remove it. It never plays with the edit and is never bounced.

**Volume change between the marks.** Right-click on the audio with marks 1 and 2 set and choose *Volume change between the marks...*: each marked track gets a fader from +30 dB (top) through 0 (no change) to -inf (bottom). The level glides to the new value over the fade length at the start and glides back to where it was at the end. The old *Volume change from here on* is still there.

**Colour:** in the colour panel, the strip under the swatches slides smoothly through every hue.
