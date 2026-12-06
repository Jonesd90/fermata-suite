# fermata - the take and edit windows' buttons, in full

Until fermata 4.1.0 each picture button's tooltip explained everything the button does. From 4.1.0 the tooltip is the button's name, its key and
one short sentence, and the full explanations are kept here, word for word as they were, to be worked into the manual.
`src/ui/TakeWindow.cpp` and `src/ui/EditWindow.cpp` hold the short texts (the `setWords` lines at the end of each window's constructor).

## Take window

### Arm all
- In the button: **Arm all**
- Tooltip now: Arm all: arms every track of this window.
- In full (the tooltip until 4.1.0): Arm every track of this window for recording (you can also click ARM on a track's name)

### Arm none
- In the button: **Arm none**
- Tooltip now: Arm none: disarms every track.
- In full (the tooltip until 4.1.0): Disarm every track

### Record [R]
- (its tooltip is as it was)
- In full (the tooltip until 4.1.0): (it had only its name)

### Play / Stop [Space]
- In the button: **Play**
- Tooltip now: Play / Stop [Space]: plays from the playhead, or stops.
- In full (the tooltip until 4.1.0): (it had only its name)

### Return to start [Home]
- In the button: **Start**
- Tooltip now: Return to start [Home]: goes to the start of the window.
- In full (the tooltip until 4.1.0): Go to the start of the window [Home]. While playing, play carries on from there.

### Rewind 5 seconds
- In the button: **-5 s**
- Tooltip now: Rewind: back 5 seconds.
- In full (the tooltip until 4.1.0): Back 5 seconds

### Forward 5 seconds
- In the button: **+5 s**
- Tooltip now: Forward: on 5 seconds.
- In full (the tooltip until 4.1.0): Forward 5 seconds

### Go to the end [End]
- In the button: **End**
- Tooltip now: Go to the end [End]: goes to the end of the last take.
- In full (the tooltip until 4.1.0): Go to the end of the last take [End]. You can play on beyond it: the silence after the takes plays too.

### Bounce Out
- In the button: **Bounce**
- Tooltip now: Bounce Out: makes a master file of the marked take through the processing mixer.
- In full (the tooltip until 4.1.0): Make a master file of the marked take (or the marked part of it) through the processing mixer

### Pitch & Pitch curve
- In the button: **Pitch**
- Tooltip now: Pitch: corrects the pitch of the part between marks 1 and 2.
- In full (the tooltip until 4.1.0): Two tabs. Pitch curve: draw a line of pitch against time over the part marked with mark 1 and mark 2 (+100 cents at the top, -100 at the bottom), for a note that drifts flat or sharp; audition it, then accept or revert. Pitch process: shifts the marked part on every track of the take by semitones and / or cents.

### ReTouch, DeClick & Denoise
- In the button: **ReTouch**
- Tooltip now: ReTouch, DeClick & Denoise: repairs noises in the marked part, on a spectrogram.
- In full (the tooltip until 4.1.0): Shows the marked part (Mark 1 / Mark 2) of all tracks as one spectrogram; draw a box round a noise (drag its edges to adjust it) and rebuild it from the clean sound next to it (ReTouch), take the background noise out of it with the room tone (Denoise), or use De-click to find and mend clicks

### Undo fix
- In the button: **Undo fix**
- Tooltip now: Undo fix: undoes the last pitch correction, repair or export for processing.
- In full (the tooltip until 4.1.0): Undo the last pitch correction, repair, de-click, denoise or export for processing (the original audio files were never touched)

### Mark 1 [1]
- In the button: **Mark 1**
- Tooltip now: Mark 1 [1]: marks where the part to use starts, at the playhead.
- In full (the tooltip until 4.1.0): (it had only its name)

### Mark 2 [2]
- In the button: **Mark 2**
- Tooltip now: Mark 2 [2]: marks where the part to use ends, at the playhead.
- In full (the tooltip until 4.1.0): (it had only its name)

### To edit [3]
- In the button: **To edit**
- Tooltip now: To edit [3]: sends the marked part to the edit, at its INSERT flag.
- In full (the tooltip until 4.1.0): (it had only its name)

### To playhead [4]
- In the button: **To head**
- Tooltip now: To playhead [4]: puts the marked part at the edit's playhead, over what is there (Shift: inserts it).
- In full (the tooltip until 4.1.0): Puts the marked part at the edit window's playhead and REPLACES the same length of what is there: the rest of the edit does not move. Shift + click (or Shift + 4) INSERTS it instead: what is there is cut in two and everything after it moves later.

### Edit window
- In the button: **Edit win**
- Tooltip now: Edit window: opens the edit this take window sends to.
- In full (the tooltip until 4.1.0): (it had only its name)

### Import takes
- In the button: **Import**
- Tooltip now: Import takes: brings in takes recorded in another program.
- In full (the tooltip until 4.1.0): Bring in the takes of a session recorded in another program (multichannel / polyphonic WAV, or one mono / stereo file per track). You can also drag the files, or their folder, onto this window.

### Export for Processing
- In the button: **Export**
- Tooltip now: Export for Processing: sends the marked part out to other software, such as RX.
- In full (the tooltip until 4.1.0): Export for Processing: sends the marked part (Mark 1 / Mark 2, all tracks) to the Processing Media folder to be corrected in other software (e.g. iZotope RX). Re-link it afterwards with a right-click on the 'Waiting for corrected audio' block

### Search for bar
- In the button: **Find bar**
- Tooltip now: Search for bar: frames every take that contains the bar you type.
- In full (the tooltip until 4.1.0): Search for bar: type a bar number and every take here that contains it (from its IN Bar to its OUT Bar, set by right-clicking a take) is framed in blue-green, so you can see which takes have that bar. Click again to clear. The bar-coverage map under the head shows every bar at once: click a bar there.

### Align spot mics
- In the button: **Align**
- Tooltip now: Align spot mics: measures and sets each spot mic's delay against the main pair.
- In full (the tooltip until 4.1.0): Align spot mics: after a run-through, measure how much earlier each spot mic hears the music than the main pair, and delay it to line up (every mixer; the files are not changed). Uses this take window's take between marks 1 and 2, or the whole take under the playhead.

### Take sheet
- In the button: **Sheet**
- Tooltip now: Take sheet: every take of this window as a PDF and a CSV.
- In full (the tooltip until 4.1.0): Take sheet: every take of this window with its time, length, bars, markers and duds, as a PDF to print or send (and a CSV for a spreadsheet)

### Overdub
- In the button: **Overdub**
- Tooltip now: Overdub: pieces sent to the edit are laid over what is already there.
- In full (the tooltip until 4.1.0): Pieces sent to the edit are laid OVER it and play together with what is already there

### Markers
- In the button: **Markers**
- Tooltip now: Markers: shows or hides your markers.
- In full (the tooltip until 4.1.0): Show or hide your own markers (the flags on the top line). Right-click that line to add one.

### Session export
- In the button: **Session**
- Tooltip now: Session export: the music of every take here, through a mixer, as files for someone to audition.
- In full (new in 4.2.0): Opens the Exports window on its Full Session Export page for this take window, and switches the music finder on for the window: fermata looks at each take between takes (never while recording) and finds where its music starts and ends - by pitched sound and breaths, not by loudness - and the take window greys the rest of each take. Drag an edge of the music to put it right, or right-click a take > Music. The export writes every take that has music (DUDs too), from a few seconds before its music to a few seconds after, through the mixer chosen, all with one gain so the loudest peak of them all is at the level asked for, into the project's Complete Session Takes folder.

## Edit window

### Play / Stop [Space]
- In the button: **Play**
- Tooltip now: Play / Stop [Space]: plays from the playhead, or stops.
- In full (the tooltip until 4.1.0): (it had only its name)

### Return to start [Home]
- In the button: **Start**
- Tooltip now: Return to start [Home]: goes to the start of the edit.
- In full (the tooltip until 4.1.0): Go to the start of the edit [Home]. While playing, play carries on from there.

### Rewind 5 seconds
- In the button: **-5 s**
- Tooltip now: Rewind: back 5 seconds.
- In full (the tooltip until 4.1.0): Back 5 seconds

### Forward 5 seconds
- In the button: **+5 s**
- Tooltip now: Forward: on 5 seconds.
- In full (the tooltip until 4.1.0): Forward 5 seconds

### Go to the end [End]
- In the button: **End**
- Tooltip now: Go to the end [End]: goes to the end of the last piece.
- In full (the tooltip until 4.1.0): Go to the end of the last piece [End]. You can play on beyond it: the silence after the audio plays too.

### Trim Window [T]
- In the button: **Trim**
- Tooltip now: Trim Window [T]: opens the selected join in the trim window.
- In full (the tooltip until 4.1.0): (it had only its name)

### Snip at the playhead [F1]
- In the button: **Snip**
- Tooltip now: Snip [F1]: cuts the piece at the playhead.
- In full (the tooltip until 4.1.0): (it had only its name)

### Glue mode [F3]: click a snip to glue it back together
- In the button: **Glue**
- Tooltip now: Glue [F3]: click a snip to join it back together.
- In full (the tooltip until 4.1.0): (it had only its name)

### Delete piece
- In the button: **Delete**
- Tooltip now: Delete piece: removes the selected piece.
- In full (the tooltip until 4.1.0): (it had only its name)

### Move earlier
- In the button: **Earlier**
- Tooltip now: Move earlier: moves the selected piece one place earlier.
- In full (the tooltip until 4.1.0): (it had only its name)

### Move later
- In the button: **Later**
- Tooltip now: Move later: moves the selected piece one place later.
- In full (the tooltip until 4.1.0): (it had only its name)

### Bounce Out
- In the button: **Bounce**
- Tooltip now: Bounce Out: makes a master file of this edit through its mixer.
- In full (the tooltip until 4.1.0): Make a master file of this edit through its own mixer (or another mixer)

### Export for video edit
- In the button: **Video**
- Tooltip now: Export for video edit: the mix, the timecode and a check file for the picture editor.
- In full (the tooltip until 4.1.0): Export for video edit: the stereo mix of this edit, the takes' timecode as audio with no fades, and a check file with both - three files of exactly the same length for the picture editor

### Export AAF
- In the button: **AAF**
- Tooltip now: Export AAF: this edit as an AAF for Pro Tools, Resolve or Pyramix.
- In full (the tooltip until 4.1.0): Export AAF: this edit as an AAF for Pro Tools, Resolve or Pyramix - the pieces of every track with their crossfades, the takes' files linked by their paths, and each file's source timecode from the LTC track

### Edit Mixer
- In the button: **Mixer**
- Tooltip now: Edit Mixer: opens the mixer this edit plays through.
- In full (the tooltip until 4.1.0): Opens the mixer of this edit. The edit always plays through it (and is bounced through it), so each piece can have its own mix. It started as a copy of the processing mixer

### Automation
- In the button: **Autom.**
- Tooltip now: Automation: shows the rows for drawing fader, pan, send and plug-in moves.
- In full (the tooltip until 4.1.0): Automation: shows the automation rows - draw fader, pan, gain, send and plug-in moves on every track, Int Bus, Ext Bus and VCA (the buses and VCAs are listed under the tracks). Click to add a point, drag to move it, right-click / Shift-click / Ctrl-click to delete (hold Alt while dragging for fine moves). The label on the left of a row chooses what it shows; the + box adds another row under a track or bus and the - box takes one away. What is drawn plays (and is part of Bounce Out) whether the rows are shown or not. The points stay on the same music when the edit changes. Restart playback to hear changes.

### Pitch & Pitch curve
- In the button: **Pitch**
- Tooltip now: Pitch: corrects the pitch between marks 1 and 2.
- In full (the tooltip until 4.1.0): Two tabs. Pitch curve: draw a line of pitch against time between marks 1 and 2 (+100 cents at the top, -100 at the bottom), for a note that drifts flat or sharp; audition it, then accept or revert. Pitch process: shifts the audio between the marks by semitones and / or cents (it can also process extra audio at each end, up to 9 s, so the edit points can be moved outward later).

### ReTouch, DeClick & Denoise [Enter]
- In the button: **ReTouch**
- Tooltip now: ReTouch, DeClick & Denoise [Enter]: repairs noises between marks 1 and 2, on a spectrogram.
- In full (the tooltip until 4.1.0): Shows the audio between marks 1 and 2 of all tracks as one spectrogram. Draw a box round a noise (drag its edges to adjust it) and rebuild it from the clean sound next to it (ReTouch), turn it up or down (Gain), take the background noise out of it with the room tone (Denoise), or use De-click to find and mend clicks. Key: Enter, with marks 1 and 2 set.

### ReHarmoniSer [H]
- In the button: **ReHarm**
- Tooltip now: ReHarmoniSer [H]: retunes single notes between marks 1 and 2.
- In full (the tooltip until 4.1.0): ReHarmoniSer: retunes single out-of-tune notes in the audio between marks 1 and 2 of all tracks, every track in exactly the same way; check it by ear, then Write back to clip

### ReTimEr
- In the button: **ReTimEr**
- Tooltip now: ReTimEr: slows down or speeds up the music without changing its pitch.
- In full (the tooltip until 4.1.0): ReTimEr: slows down or speeds up the music without changing its pitch, on every track together - the piece you clicked (evenly, with 20 s of its take either side so its edit points can still be trimmed), or the part between marks 1 and 2 (with a ramp into the new speed and one back out). Everything after it moves along. Listen to it, then Write back to clip.

### Undo fix
- In the button: **Undo fix**
- Tooltip now: Undo fix: undoes the last pitch correction, repair, ReTimEr or export for processing.
- In full (the tooltip until 4.1.0): Undo the last pitch correction, repair, de-click, denoise, ReTimEr or export for processing (the original audio files were never touched)

### Tracks
- In the button: **Tracks**
- Tooltip now: Tracks: adds, removes and orders the tracks of this edit.
- In full (the tooltip until 4.1.0): The tracks (audio rows) of THIS edit: add one, remove one, or show every project track again. Drag a track's name up or down to change the order. Each track has its own mixer strip.

### Feedback
- In the button: **Feedback**
- Tooltip now: Feedback: imports listeners' comments and shows them as flags.
- In full (the tooltip until 4.1.0): Comments from listeners: import the file they sent back (or a marker list exported from a review website) and see their comments as flags along the top of this timeline (click a flag to read it, tick it off, or write a reply: your replies go out in the next listening copy, where the listeners see the conversation). The file they send back ends in .fmnotes; a file with all the pieces puts each piece's comments on its own edit. Make the listening copy in Exports, on the Listening copy tab.

### Next goes at end
- In the button: **To end**
- Tooltip now: Next goes at end: moves the INSERT flag to the end of the edit.
- In full (the tooltip until 4.1.0): (it had only its name)

### Export for Processing
- In the button: **Export**
- Tooltip now: Export for Processing: sends the part between marks 1 and 2 out to other software.
- In full (the tooltip until 4.1.0): Export for Processing: the part between marks 1 and 2 (every track, or the ones chosen with Ctrl + Alt + drag), out to other software. A menu: Create files to edit (to the Processing Media folder; re-link them afterwards with a right-click on the 'Waiting for corrected audio' block), or Open in a program you have linked (iZotope RX, Melodyne ...): it opens with 2 seconds extra each side, and each file saved there comes back into the edit by itself, replacing only the marked part (Ctrl+Z takes it out). Add a program... links another one

### Multitrack import
- In the button: **Import**
- Tooltip now: Multitrack import: brings a multitrack recording into this edit.
- In full (the tooltip until 4.1.0): Bring a multitrack recording (a multichannel / polyphonic WAV, or one mono / stereo file per track) into THIS edit, e.g. an already edited programme to mix. You can also drag the files onto this window. Each track goes on its own row.

### Align spot mics
- In the button: **Align**
- Tooltip now: Align spot mics: measures and sets each spot mic's delay against the main pair.
- In full (the tooltip until 4.1.0): Align spot mics: measure how much earlier each spot mic hears the music than the main pair, on this edit (between marks 1 and 2, or all of it), and delay it to line up - in every mixer; the files are not changed. Useful in post when there was no time in the session.

### Room tone
- In the button: **Room**
- Tooltip now: Room tone: tells fermata which part of the recording is only the room.
- In full (the tooltip until 4.1.0): Room tone: tells Fermata which part of the recording holds nothing but the room, on every track - a take marked as the room tone in a take window (right-click the take), or marks 1 - 2 of this edit. Every track's noise is learned from it once and kept with the project; the ReTouch and Noise mode windows then denoise any box you draw with it.

### Noise mode
- In the button: **Noise**
- Tooltip now: Noise mode: the whole edit in one spectral window, with the repair tools to hand.
- In full (the tooltip until 4.1.0): Noise mode: the whole edit in one spectral window (built once at several zoom levels) with Gain, ReTouch, De-click and the denoiser all to hand while it plays. Each fix goes into the edit at once and the next works on the result; Undo takes one off; Write back to clip keeps them (the window stays open); Finished closes it. No marks needed.

### Slip Left
- In the button: **Slip L**
- Tooltip now: Slip Left: the pieces before the one you slide move with it.
- In full (the tooltip until 4.1.0): When you slide a piece, every piece BEFORE it slides with it (off: they stay where they are).

### Slip Right
- In the button: **Slip R**
- Tooltip now: Slip Right: the pieces after the one you slide move with it.
- In full (the tooltip until 4.1.0): When you slide a piece, every piece AFTER it slides with it (off: they stay where they are).

### Shuffle
- In the button: **Shuffle**
- Tooltip now: Shuffle: drag a piece by its banner to swap it with its neighbour.
- In full (the tooltip until 4.1.0): Shuffle on: drag a piece by its top banner and it stays put while its outline follows the mouse; once the outline is more than half-way across the piece next to it, the two swap places (their joins get the standard crossfade, nothing else moves). Keep dragging to pass more pieces. The Slip buttons are not used. Off: a piece goes wherever you drop it, leaving silence if you want.

### Insert flag
- In the button: **INSERT**
- Tooltip now: Insert flag: shows or hides the INSERT flag.
- In full (the tooltip until 4.1.0): Show or hide the INSERT flag (where the next take will be placed). Hide it while you are only working on fades.

### Markers
- In the button: **Markers**
- Tooltip now: Markers: shows or hides your markers.
- In full (the tooltip until 4.1.0): Show or hide your own markers (the amber flags on the top line). Right-click that line to add one.

### Feedback markers
- In the button: **Comments**
- Tooltip now: Feedback markers: shows or hides the listeners' comments.
- In full (the tooltip until 4.1.0): Show or hide the comments: this edit's flags on the line under the markers, and the lane of every frozen version's comments above the timeline (one colour for each person, a gold ring where you have written).

### Visual guide (show / hide)
- In the button: **Guide**
- Tooltip now: Visual guide: shows or hides the guide take above the tracks.
- In full (the tooltip until 4.1.0): Shows or hides the visual guide: a take (or part of one) of one track, shown above the tracks to line the edit's timing up against - for example the run-through recorded at the start of the session. Set it in a take window: right-click a track's clip > Use as edit window visual guide track. Drag the guide sideways to line it up; its S plays it on its own. It never plays with the edit and is never bounced.
