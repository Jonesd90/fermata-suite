# Fermata - version history

Version numbers are MAJOR.MINOR.PATCH (for example 2.1.3). The number is set in one place, the first lines of `CMakeLists.txt`, and appears on the splash screen, in the first line of `fermata-log.txt` and in the properties of `Fermata.exe`.

- **PATCH** (2.0.1, 2.0.2 ...): bug fixes and small tweaks only.
- **MINOR** (2.1.0, 2.2.0 ...): a new feature or a visible change.
- **MAJOR** (3.0.0 ...): a large change in how the program works.

## 4.14.0
Built 31 December 2026 (the conversation for both programs; built with Claude Fable). **The ReTimEr with marks 1 and 2: the new audio is
only the part that changed speed - one sample after mark 2 the edit is on its way back to the original take.**

Asked for on 31 December 2026, with a video: "When I stretch this section of audio out a bit (between 1/2 markers) I THINK it should only
write back the audio as a new clip that covers the changed section, but instead it seems to rewrite from the 1 marker until the end of
the clip" - and, told why: "I want it to get back to the original signal as soon as possible" - "it stays in the new retimed clip until
1 sample after it is back at normal speed, then the crossfade begins back to the original ... SO the amount of NEW audio clip that is
used is the length of time that the clip is at a different speed, + 1 sample, + the length of the crossfade ... It would then be a
[linear] crossfade between the new (out stream) and the old (in stream) clips".

**How it was.** After mark 2 the speed is normal again - but the retimed sound is no longer the same waveform as the take (a stretch
that keeps the pitch takes the sound apart into its tones and puts it together again; each tone is left at another place in its
cycle, and nothing brings it back). So the ReTimEr avoided crossfading the two: when the piece ended within 30 seconds of mark 2 the
retimed take RAN ON at the normal speed to the piece's end - one new piece from mark 1 to there - and otherwise it handed back at the
quietest moment of the next three seconds, through an equal-power crossfade of 60 ms.

### Back to the original take straight after mark 2
A tick box in the ReTimEr, for a part between marks; **ticked from the start**, and remembered.
- **The new piece** runs from mark 1 to **one sample after mark 2** - where the speed is normal again, ramp or no ramp - and its
  crossfade follows. **Then the edit is on the original take again**, from that same sample of the take, moved along by what the
  part gained or lost; everything after it moves along as before.
- **The crossfade**: its length in milliseconds (5 to 500; 60 from the start) and its shape - **linear**, as asked for, or **equal
  power**. Both are remembered.
  - Which to use is for the ear: the two sides are the same notes and not the same waveform, so on a held note a linear crossfade
    can dip a little in its middle, and an equal-power one can swell a little where they do agree. Short and on a quiet or a
    moving moment, neither is heard.
- **The new audio that is made** is the part, the sample, the crossfade and a tenth of a second to trim into.
- **Where the piece ends before there is room** for the crossfade (and 60 ms clear of the piece's own fade), the retimed take runs
  on to the piece's end as before, and the orange note says so.
- **Not ticked:** exactly as before (the run-on within 30 seconds, the quietest moment otherwise).
- The orange note in the window says, after Make, where it hands back and how ("one sample after the speed is normal again, through
  a linear crossfade of 60 ms"). A whole piece (no marks) is not concerned.
- Changing the box, the length or the shape after Make makes the audio again at the next Play retimed or Write back.

### How it is built
- `src/core/Retime.h`: `Request::backAtOnce`, `backFade`, `backEqualPower`; `kBackFadeMin` / `kBackFadeMax`.
  `src/core/Retime.cpp`, `makePlan`: with `backAtOnce` the hand-back after mark 2 is tried whatever the distance to the piece's end,
  at `t1 + 1` (no quietest moment is looked for), with a crossfade of the asked length and shape; the two notes.
- `src/ui/RetimerWindow.cpp`: the tick box, the length, the shape (two rows under the ramps; the window is 60 pixels taller with
  marks); the settings `retimer.backAtOnce`, `retimer.backFadeMs`, `retimer.backShape`; they are part of what "made" means.
- `src/ui/HelpPages.h`, `README.md`: the ReTimEr's lines.

### The tests
In the core tests' plan section:
- **Asked for, a piece that ends 10 s after mark 2** (the case that ran on): five pieces now; the new one from mark 1 to one sample
  after mark 2 with a linear fade-out of the 40 ms asked for; then the take itself from that sample (its own take, its own files,
  its LTC), 0.8 s later than it was, to where it always ended; the new audio's end (the part, the sample, the crossfade, 0.1 s);
  the note; no quietest moment looked for.
- **With ramps**: the same place. **Equal power** when asked. **The length** kept within 5 and 500 ms.
- **No room** (the piece ends 150 ms after mark 2, 200 ms asked for): it runs on, and says why; with 20 ms it fits.
- **Not asked for**: as it always was. **A whole piece**: the setting changes nothing.

### Checked here
- The core tests: **all pass**, the new ones among them.
- `src/ui/RetimerWindow.cpp` and `src/ui/HelpPages.h` compiled by themselves: no errors.

**Not checked here, and why:**
- **By ear** - which is what this one is about. How a linear crossfade of 60 ms between the retimed sound and the take sounds on your
  held notes, nobody has heard yet. If it shows, try equal power, another length, or untick the box for that part.
- **The window** was compiled, not run or looked at: there is no off-screen scene for the ReTimEr. The two new rows were laid out
  by arithmetic (the row is 648 pixels wide; the controls take 454).
- Of the six pre-delivery checks, the Windows-code check was run on 4.13.1; the others were last run on 4.11.0, four builds ago;
  asked each time.

**The test to make first:** mark a few seconds inside a long piece, ReTimEr, 105 %, Make, Write back: the new piece should end just
after mark 2, with the original take after it. Then listen across that join on a held chord, linear and equal power.

## 4.13.1
Built 31 December 2026 (the conversation for both programs; built with Claude Fable). **One press of Space stopped the sound and then
started it again.**

Reported on 31 December 2026, with a video and the log: "Each time I was pressing the spacebar once there, the program simply paused
for a tiny moment and then resumed. Was I/my keyboard somehow double tapping or is there something else going on?"

**What the video shows.** In the edit window, six presses in about four seconds: each time the time display stops, for 0.17 to 0.2 s,
and then runs on from where it stopped. The seventh press stops it. (In four of the six the display also shows, for that moment, the
place the play had STARTED from, before it shows where it stopped.) The log of that session has two lines "Space stopped the sound at
once; the screen was busy for another 62 ms".

### The fault
Since 4.2.23 a thread of its own watches Space and silences what plays the moment the key goes down, so that a busy screen cannot
keep a stop waiting. The press still comes to its window afterwards, as a message - and has to be known for the press that was
already answered, and dropped. It was known **by its time**: a message whose time was at or before the watcher's reading (and 32 ms,
for the two clocks) was that press; a later one was a new press.

But the time on the message is not the time of the press. A window gets Space as a character message, and Windows makes that when
the key's message is taken from the queue - with the time of that moment. (A plug-in's window in front passes Space on from a timer of
its own, with the timer's time.) So whenever the main thread took more than those 32 ms to get to the press - 42 tracks being drawn
while they play is enough - the press that had just stopped the sound looked like a second press made later, and was carried out:
play. It was not the keyboard, and not a double tap.

### Now
- **The watcher's own press is known by its place in the queue, not by its time.** The first press of Space to come to a window after
  the watcher's stop IS the press the watcher answered, however late it comes: messages come in the order the keys were pressed,
  and the watcher only answers a press while something plays, so nothing older can still be on its way. It is dropped, once.
- **Should that message never come** (a plug-in's window in front, and a tap so short that its timer never saw the key down), it stops
  being waited for as soon as the stop is finished, the key is up and no key message waits in the queue, three looks running (the
  keyboard is looked at 60 times a second) - so the next real press is not taken for it.
- **The log says when it happened**: "the press of Space that stopped the sound came to its window N ms after the stop - it was not
  carried out a second time", for every press that the old rule would have got wrong.
- **The time display no longer jumps back for a moment after a stop.** The edit window's cursor followed the playhead to where the
  sound stopped only at the window's next tick; the display, and a Play pressed in that moment, went by where it had been. Both
  now ask first.

### How it is built
- `src/core/SpacePresses.h`: `ownMessage`, `ownPending`, `pollOwn`, `kOwnQuietLooks`; `watcherStopped` begins the wait.
- `src/core/KeyWatch.h`, `src/core/CoreReservation.cpp`: `keywatch::keyMessagesWaiting()` (Windows' `GetQueueStatus (QS_KEY)`: it
  only asks; elsewhere false). `tools/win-stubs/windows.h`: the stand-ins for it.
- `src/ui/AppContext.cpp`: `spacePressSkipped` asks `ownMessage` before it goes by the time; `pollTransportKeys` calls `pollOwn`;
  the program's own check (`checkQuickStopFinish`) has the late message in it.
- `src/ui/EditWindow.cpp`: `cursorToPlayhead` (the line that stood in the timeline's tick), called there, by the time display and
  by `togglePlay`.

### The tests
In the core tests, with the other tests of "one press is one action":
- the watcher's own press with a message 180 ms late: by its time a new press (what went wrong), by its place the watcher's own;
  dropped once only; the same when the stop is not finished yet; nothing of the kind when the watcher answered nothing;
- the message that never comes: waited for while the stop is unfinished, while the key is down, while a key message waits; not given
  up after two quiet looks, nor when a key message turns up in between; given up after three; waited for afresh at the next stop.

### Checked here
- The core tests: **all pass**, the new ones among them.
- The Windows-only code (the new `GetQueueStatus` call with it) compiled against the stand-in Windows headers: OK.
- `src/ui/AppContext.cpp` and `src/ui/EditWindow.cpp` compiled by themselves: no errors, no warnings.
- The video read frame by frame (272 frames, the time display of each) and laid beside the code: the six stops and restarts, the
  moment of the old cursor, and the seventh press are what the fault above gives.

**Not checked here, and why:**
- **The fault itself, and that it has gone.** It needs Windows, a real keyboard and a busy screen. What is tested is the rule; that
  Windows stamps the character message when it is made is from its documentation and from how the log and the video fit, not from a
  measurement here. The new log line will show it: if Space ever stops and starts again once more, send the log.
- `GetQueueStatus` is compiled against stand-in headers here, not run.
- The pre-delivery checks other than those named above were not run (the same as for 4.13.0, which is still asked about).

**The test to make first:** play an edit with all its tracks showing and stop it with Space, ten times: it should stop every time.
Then look in the log for "came to its window ... ms after the stop".

## 4.13.0
Built 31 December 2026 (the conversation for both programs; built with Claude Fable). **Find other versions: a short marked part is
looked for with ten seconds of the music either side of it, and the more music there is to go on, the more a version may differ.**

Asked for on 31 December 2026: "If I select a really short section, say 3-4 second and then right click 'find other versions' it often
doesn't match anything ... if I enlarge the find new version area to, say 10 seconds or even more, I often get many more possibilities
showing up. Can fermata be a bit more intelligent and look quite a lot either side of the selected area and use that to FIND the bit
that I DO want and then give me those options" - and: "if the user selects 3-4 seconds then fermata [should] always use 10 seconds
either side of it anyway to help match the takes. The tolerances could probably be a bit more forgiving then too".

**How it was.** A part shorter than eight seconds was made up to eight seconds in all - about two seconds either side of a part of four
- and a place in another take had to be alike to 0.15 (0 is the same sound) over those eight. And only the takes that have one of the
marked part's BARS were searched, each only round where those bars should be: a part of three or four seconds is a bar or two, and
which bars it is in is worked out from bars spread evenly over its take - a bar or two out, and the right takes were left out
altogether. A longer marked part had more bars, so more takes and a wider stretch of each.

### The ladder
A marked part shorter than twenty seconds is now looked for three ways, the widest first:
- **with ten seconds of the music either side** (a part of 3.5 s as 23.5 s of music) - which says WHICH place is the same music, far
  better than a few seconds can. The part itself is then placed inside it by its own sound, as before;
- **with four seconds either side** - only in a take where the widest found nothing;
- **with what it always had** (eight seconds in all).
A take need not HAVE ten seconds either side - a patch that begins two bars before the fix, a false start that breaks off, a part
marked near the start of its take - and all of what is looked for must be found, which is what the narrower two are for. A place
found by a wider one is not listed again by a narrower. So nothing that was found before is lost.
- Where the part's own take has less than ten seconds on a side (it was marked near the take's start or end), as much as there is.
- A part of twenty seconds and more is looked for as itself, as before.

### More forgiving, the more music there is
How unlike a place may be and still be listed as a version goes by how much music it was looked for with: **0.20 from twenty seconds,
0.17 from eleven, 0.15 below** (it was 0.15 for everything). Music that only resembles the part - another verse's opening - is like
it for a few seconds and then is not, so the longer the stretch, the further it lies from the real thing, and the more a real
version may differ (another tempo, another balance, a choir that has sunk) and still be told apart. This goes for long marked parts
too: one of twenty seconds and more is now listed up to 0.20.
- **These two figures are an estimate.** On the real takes the search was tuned on (3.7.0), right versions lay at 0.08 - 0.12 with
  6 - 7 % of them over 0.15, and look-alikes at 0.16 - 0.20 and more - with EIGHT seconds. What they are with twenty and more has
  not been measured; if wrong places turn up among the versions, or right ones are still missing, say so.
- What only the part on its own finds is listed as "possible (check by ear)", as before.

### The takes that are searched
- **By the bars of the part WITH its ten seconds either side**, and a take is searched when it has one of those bars **or one within
  two of them**. Each take is searched round where those bars should be - a wider stretch than before.
- The status line says "looked for with up to 10 s of the music either side"; the bars it names are those wider bars.

### In the take window too
"Other versions" of a part marked in the take window (4.2.7) goes by the same ladder and the same bars. The green "already used"
overlay is unchanged: it has its own leeway by the bars (4.2.12).

### How it is built
- `src/core/TakeMatch.h`: `kSideSeconds` 10, `kMidSideSeconds` 4, `kLongPartSeconds` 20, `kWideCost` 0.20, `kMidCost` 0.17,
  `versionCostFor`, `Rung`, `Ladder`, `ladderOf` (the rungs of a part of a fingerprint - a rung the same as a wider one is left
  out), `findWithLadder` (every rung's `findVersions`, each place placed with `placePart` and kept once).
- `src/ui/VersionsWindow.h`: `setLadder`; `makePassage` and `makeEditPassage` (a part over several takes is listened to as the
  edit plays it, now with ten seconds of the edit either side); `search`; `passageBars`; the status line.
- `src/ui/VersionSearch.h`: `searchTake` takes a ladder (the take window gives one, the overlay does not); `kBarsLeeway`.
  `src/ui/TakeVersions.h`: the ladder and the wider bars.

### The tests
In the core tests, a new section on made-up music (a piece of chords as fingerprints, takes of it played clean, slower, with a good
deal of something else in every frame, and other music):
- **The ladder itself**: the three rungs of a part of 3.5 s and their limits; a part a second from its take's start; a take of six
  seconds (one rung); parts of 12 and of 25 seconds; nothing for an empty part.
- **A clean take**: found once, by the widest rung, in the right place. **A take too unlike for the old search** (0.177 with eight
  seconds, the old limit 0.15: nothing, as it was): found with ten seconds either side - in the whole take and in a stretch of
  it. **8 % slower**: found, the part 8 % longer there.
- **A look-alike** - other music with the same eight seconds in it: listed when it is clean, as it always was; NOT listed when it is
  as unlike as the take above. The limit that forgives a real version of 24 s does not let eight seconds of resemblance through.
- **A patch take** that begins three seconds before the part: found by a narrower rung. **A false start, a pause, the whole
  passage**: both listed, the whole one once.
- **Other music, silence**: nothing. **A part of 25 s** in the unlike take: found now, not before; not in other music.
The overlay's own tests (`tests/usedparts_test.cpp`, which use the shared search without a ladder) pass unchanged.

### Checked here
- The core tests: **all pass**, the new section among them.
- The overlay's test program built and run by itself: 46 checks pass.
- The changed window files (`VersionsWindow.h`, `TakeVersions.h`, `VersionSearch.h`, `UsedParts.h`) compiled by themselves: no
  errors.

**Not checked here, and why:**
- **On real takes.** Everything above is made-up music. Whether your short parts now find their takes, and whether 0.20 lets a wrong
  place in, only your sessions say: this is the thing to try, and to report.
- **How long a search takes.** It does four to six times the work of before for each take. With bars entered each take is
  searched only round its bars, and that is small; a take window with no bars entered and many long takes will take noticeably
  longer than it did. Not timed here on anything like a real session.
- The Find other versions window itself was not run (no off-screen run: its layout did not change).
- Of the six pre-delivery checks none was run for this build before it was delivered; asked each time.

**The test to make first:** mark three or four seconds that used to find nothing, right-click, Find other versions: the status line
should say "looked for with up to 10 s of the music either side", and takes that have that music should be listed.

## 4.12.0
Built 31 December 2026 (the conversation for both programs; built with Claude Fable). **The Trim window at the start and at the end of
an edit: the fade's left part, right part and middle; the take slides under the end as well; and a fade put before 0:00 no longer
snaps back.**

Asked for on 31 December 2026, with two videos: "I think I may have asked for something I don't want before. SPECIFICALLY now, on a
crossfade that is at the END of an Edit window, with no audio coming after it. I want any mouse click and drag started from the left
side of the fade should move the start of the fade left or right, and any click and drag started on the right of the fade should move
the end left or right. A click and drag in the middle should move the whole thing left or right without changing the length and
finally, clicking on the actual audio stream [should] allow the user to move the audio clip relative to the fade ... sometimes fades out
can be REALLY quick and you have to really zoom in far to have enough space to differentiate between the left side of the fade and the
right side of the fade (it could only be a few pixels), so in that instance, can we make the area of click and drag a little wider than
just the fade area?" - and of the start: "It needs to work in exactly the same way. You can see that once I drag the fade to the
right, it updates the fade to the new position but then it WILL NOT let me move the fade to the left ... What should happen if I
[drag] the fade left, is it moves all the audio to the right. The fade still starts at 00:00:00.000".

**How it was.** Since 4.6.0 the fade at the start or the end of an edit was two handles one above the other: its lower half where it
begins, its upper half where it ends. There was no way to move the whole fade. At the start the take could be slid under the fade; at
the end it could not. And at the start, a fade whose beginning was dragged to the LEFT of the start line - or a take slid to the
right - went back when the mouse let go, the fade to 25 ms: see "The fault" below.

### The fade at the start and at the end of an edit: three parts
The same at both ends.
- **Its left part** moves where the fade begins. **Its right part** moves where it ends. **Its middle** moves the whole fade without
  changing its length (it stops where its take has no more sound, and where it would run into the piece's other fade).
- **A fade wide enough** is three thirds. **A narrow one** keeps a middle of ten pixels round its centre and fourteen pixels on each
  side of that - reaching outside the fade as far as it takes - so a fade a pixel wide is still three places to take hold of, without
  zooming in.
- **Which part the mouse is over is shown before the press**: the edge that would move is lit and named ("fade begins", "fade ends"),
  the whole fade is framed ("whole fade"), and beside the fade the lane says "slide the music under the fade". It stays lit while it
  is held.
- The join between two takes, in the middle of an edit, is as it was.

### The take slides under the end of the edit
- **Drag the take anywhere beside the fade** and the music moves under it: on the screen the fade stays where it is. The start has had
  this since 4.6.0.
- **Nothing on the timeline moves.** The clip keeps its place; it is the fade that is at another place in the music, and when the
  mouse lets go the piece ends where its fade ends. Write Back To Clip puts that into the edit.
- It stops where the take has no more sound after the fade, and where the fade-out would run into the piece's fade-in or the join
  before it - and says which.
- Zoomed in so far that the fade fills the window, there is no take beside it to take hold of: zoom out a step.

### The fault: a fade put before 0:00 went back
When the mouse lets go, the first piece is made to begin where its fade begins. For a fade put EARLIER that means the piece takes in
the sound before it from its take - and how much it took in was limited by how much TIMELINE there was before the piece: none, for
the first piece of an edit, which begins at 0:00. So nothing was taken in, the fade was left beginning before its piece, and the rule
that the two ends of an edit always have a proper fade took it for a left-over and put 25 ms there. The same happened to a take slid
to the right under the start. (The edit window has had the right rule since 3.16.0; the Trim window's own copy did not use it.)

Now, at the start:
- the first piece takes in the sound before it, **as far as its take has any**, and the fade keeps the shape it was given;
- **the whole edit moves later by as much** - every piece, the overdubs, markers, comment flags, bar marks, automation, marks 1 / 2
  and the playhead - so the fade still begins at 00:00:00.000 (or after the space left before the first edit, when that is ticked);
- in the Trim window the picture stays as it was dragged: it is the start line that comes to stand at the fade's beginning.
- Where the take has no more sound (a repaired piece is a short file), the fade begins with the piece and ends where it was put.

### How it is built
- `src/core/TrimCopy.h`: `FadePart`, `fadePartAt` (which part a press takes hold of, in pixels), `endSlideRange` (how far the take
  may slide under the end).
- `src/core/Edit.h`, `EditDef::trimEdgeToFade` at the start: the growth is limited by the take's sound before the piece (its files'
  beginning), not by the piece's place; a fade still before its piece then begins with it; `anchorStart()` moves the edit when
  its sound would begin too early.
- `src/ui/TrimWindow.cpp`: `hit` at the two ends; the drag of the take under the end; a whole fade at an end kept inside its
  limits; the part under the mouse (`hover`) lit and named; the cursor; the view going with the music when the first piece grew;
  the two hints in the empty lane.

### The tests
In the core tests, a new section:
- **The three parts**: a wide fade's thirds and the few pixels outside each edge; a fade two pixels wide (ten in the middle, fourteen
  each side, nothing beyond); thirty pixels; the edges given the other way round; and for every width from 0 to 200 pixels, that
  every pixel of the fade is one of the three and that they come in order from left to right.
- **The start**, on two pieces with an overdub, a marker and the playhead over the first: the fade's beginning put 0.4 s before 0:00
  (the piece 0.4 s longer at its front, the fade 0.7 s from 0:00, the second piece and everything over the first 0.4 s later, and
  still so after settling again); the whole fade 0.3 s earlier, with Slip right on and off; with a second of space before the first
  edit; a take with only 0.1 s before the music; a piece whose file begins 0.05 s before it; and a fade moved later, which is as it
  was.
- **The end**: how far the take may slide each way; slid 1.5 s to the right (the clip in its place, 1.5 s shorter at its end, the fade
  as long as it was); slid 2.5 s to the left (the piece grows to its fade); a take with 0.1 s after the piece; a fade that ends
  before its piece does.

### Checked here
- The core tests: **all pass**, the new section among them. (An older test - a piece with timeline before it that grows back to its
  fade - failed against the first version of the fix, which moved every edit to its beginning: the edit is now moved only when
  its sound would begin too early.)
- `src/ui/TrimWindow.cpp` compiled by itself: no errors, no warnings.

**Not checked here, and why:**
- **With the mouse.** The drags themselves - which part is caught, the cursor, the lit edge and its name, the picture standing still
  when the mouse lets go - are the window's own code, compiled here but not run: the rules they use are the tested ones. This is
  the thing to try.
- **By ear**: nothing was listened to.
- The six pre-delivery checks were not run ("No need to do the checks"): of them, `sandbox-check` and `tool-checks live` were last
  run on 4.11.0, one build ago; the compatibility check, fermata:Live's check and the Windows-code check on 4.11.0 as well. The
  off-screen run of the windows was not made (the Trim window's layout did not change).

**The test to make first:** open the Trim window on the first edit point, drag the fade's left part to the left of the start line
and let go: the fade should keep its length from 0:00 and the music should be later by as much. Then the last edit point: left part,
right part, middle, and the take beside the fade.

## 4.11.0
Built 31 December 2026 (the conversation for both programs; built with Claude Fable). **A small CPU cores monitor that floats over
everything - also over Noise mode - with keys to hold a role by hand; the CPU cores window no longer blocks the other windows; and the
log now sees a block that only came near, and a driver that called late.**

Asked for on 31 December 2026: "with the way that individual windows work in fermata, I can't actually load up the CPU page AND a noise
mode page at the same time ... I can't actually see what's going on with the CPU cores while the program's working - perhaps there [is]
a way to pop out a transparent (as small as is still useful) window that shows the state of the [CPU] cores and which of the three
roles is being used and a way to switch them" - "Would it not be good to be able to press 1? That's the REALLY key one, to force it
into record CPU profile" - and, with a log: "I do think something is *still* happening when noise mode [turns] the page ... Not a drop,
but almost like an OVERRUN, like the sound got faster for a tiny amount and then settled."

**How it was.** The CPU cores window of 4.10.0 was a dialog: while it was open nothing else in the program could be used, so it could
not be watched while anything played - and 4.10.0's own note said to watch it beside Noise mode. Noise mode and the other fix tools are
dialogs too, and hold every other window still. The roles were chosen by the program alone. And that log (4.10.1, three cores kept
for the audio) had no late block and no playback underrun in the whole session - yet twice a block took about 80 % of its time where
20 to 27 % was usual, and what was heard at the page turn left no trace: the log measured how long a block takes, not whether the
driver called for it on time, and said nothing about a block that only came near.

### The CPU cores monitor (Project > CPU cores monitor)
A window of about 390 by 100 pixels with no frame, in front of everything, a little see-through.
- **Auto, 1 REC, 2 PLAY, 3 EDIT.** The role the program is in is lit. **Auto** lets the program choose, as it does from the start
  (recording when a take records or a track is armed, playing when anything plays, else editing). **1, 2 or 3 holds that role** until
  Auto is pressed again - the held key is ringed, and so is the window:
  - **1** forces the recording profile: the audio's cores kept and the pictures and mends on their recording share, whether or not
    anything is armed.
  - **2** keeps the audio's cores even while nothing plays.
  - **3** gives every core to the pictures, mends and exports even while something plays.
  - **A recording is never taken away:** a take that records, an armed track or Pre is the recording role whatever is held.
  - A held role is not kept when the program closes: it always starts on Auto.
- **A bar for every processor**, showing how busy it is now; the audio's cores in the accent colour with a line under them.
- **The figures:** the audio's load and the highest block of the last ten seconds; in the last minute, the late blocks, the driver's
  late calls and the blocks that came near; how many processors are the audio's now; and what Fermata's own background work is
  doing, on how many threads. The first line turns orange when the last minute had a late block or a late call.
- **It works beside Noise mode and the other fix tools.** Their dialogs let its mouse through, and a click on it does not take the
  keyboard from them: Space still plays.
- Drag it anywhere by its ground. Right-click: how see-through (solid, 15, 30 or 45 %), the CPU cores window, close. Its place is
  remembered, and it comes back by itself when it was open the last time the program closed.

### The CPU cores window no longer blocks
Project > CPU cores is now a window like the program's others: it stays open beside the edit window, the mixer, the Exports window,
is remembered in its place, and has a key for the monitor. Beside a fix tool's dialog it can still be used (its mouse is let through
like the monitor's), though the dialog comes to the front when clicked: for watching while a fix tool works, the monitor is the one.

### The log sees more
- **Late calls.** The time between the driver's calls is measured. A call that comes more than half a block late is counted, and
  said: "Late call at ...: the driver called 17.3 ms after its call before, where 10.7 ms is due (6.6 ms late). The block before it
  took 2.1 ms." - with whether it was Fermata's own block that kept the driver, and what background work was running. At most one a
  second, six lines a minute.
- **Slow blocks.** A block that takes more than 60 % of its time without being late is counted, and said like a late block ("Slow
  block at ...: it took 8.6 ms of the 10.7 ms it lasts (80%) - not late, but near"), with the same account of the mixers, the
  plug-ins and the background work. At most one a second, four lines a minute.
- **The once-a-minute line** has three new figures: blocks over 60 %, the driver's late calls with the longest gap between two calls
  (100 % of a block is exactly on time), and the spectrogram pictures made in the minute - how many, on how many threads at most,
  how long the longest took. And the role, when one is held.
- **A held role is said**: a line when 1, 2 or 3 is pressed and when Auto returns, so that a log can be read against it.

### How it is built
- `src/ui/CpuCoresMonitor.h` (new): the monitor. `src/ui/CpuCoresPanel.h`: the window's Close and Monitor keys; the made-up cores
  for the off-screen check moved out of the class (`cpuPreviewCores`, `cpuCoresForUi`). `src/ui/FitLayout.h`: a dialog lets the
  mouse through to a window marked "worksBesideDialogs". `src/Main.cpp`: `showCpuCores`, `showCpuMonitor`, the monitor's life.
  `src/ui/MainWindow.cpp`: the menu.
- `src/core/CoreReservation.h`: `CoresWhy::held`, `kHoldNone`, `coreRoleHeld`, `coresWhyHeld`. `src/ui/AppContext.h` / `.cpp`:
  `heldRole`, `setHeldRole`; the counts the monitor shows; the new lines and their limits; the minute's line.
- `src/core/AudioEngine.h` / `.cpp`: `LateBlock::Kind` (`kLate`, `kSlow`, `kLateCall`), `gap`, `prevBusy`; `LoadStats::slow`,
  `lateCalls`, `worstGap`; `recordBlock`; the clock of the driver's calls, started afresh when a device starts.
- `src/core/Workers.h`: `notePicture`, `takePictureStats`. `src/core/SpectralPicture.h`: a picture counts and times itself.

### The tests
In the core tests:
- **A held role:** it is the role, for each of the three; recording is never taken away by a hold; nonsense is no hold; whether the
  cores are needed follows (held recording or playing: yes; held editing: given back, unless they are kept all the time); the
  work's share goes by the held role.
- **Through the engine:** the call after a block of 180 ms is a late call that says the block before it was late itself; a block of
  60 ms in 85 is a slow block, counted and said, and not a late one; a device kept waiting 200 ms between two quick blocks is a
  late call that says it was not Fermata's block; the counts and the longest gap agree with the records.
- **The lines** for a slow block and a late call, word for word. **The pictures made**: counted, the most threads and the longest
  kept, emptied when read.

### Checked here
- The core tests: **all pass**, the new ones among them.
- **The address and undefined-behaviour checker** over the core tests and the stress test: 0 reports.
- **The realtime check** (nothing in the engine's processing may allocate, lock, sleep or touch a file): 0 reports. What the
  device's callback gained - one clock comparison, a few atomic counters, a record into the queue the late blocks already use -
  is after the part that check watches, and is written to the same rule.
- The Windows-only code compiled against stand-in Windows headers; the compatibility check, fermata:Live's check and the key map's
  check: pass.
- The whole of fermata compiled for the off-screen check: 0 errors.
- **The monitor and the CPU cores window looked at off-screen** at 1920 x 1080, with twelve made-up cores and the longest lines the
  monitor can have: everything fits; its keys were pressed (2 PLAY held and ringed, then Auto). The first version's two lines of
  figures were too long for the window: shortened, the window made 20 pixels wider.
- **The complete off-screen run**: 244 windows, 0 problems.

**Not checked here, and why:**
- **Everything Windows does with the monitor.** That it stays in front of Noise mode, that it is see-through, that a click on it
  does not take the keyboard from the fix tool, that the fix tool's dialog lets its mouse through: these are Windows' and JUCE's
  windowing, which the machine this was built on does not have. The off-screen check shows the window and presses its keys; how
  it sits over Noise mode is the first thing to try.
- **Whether the new lines explain what was heard.** They measure the two things the log could not see. If the sound comes again
  and the log has neither a late call nor a slow block at that second, the cause is after Fermata has handed the sound over
  (the driver, the interface, the network to it) - and that, too, is then known.
- **Keeping cores, moving threads, the processors' bars**: as with 4.10.0, none of it runs on the build machine. The rule for a
  held role is tested; the Windows calls behind it are the ones already in use.
- **By ear**, and with your plug-ins: nothing was listened to.
- Of the six pre-delivery checks, `sandbox-check` (last run on 4.10.0, three builds ago) and `tool-checks live` (last run on
  4.10.1, two builds ago) were not run before this was delivered; asked each time. (Added with 4.12.0: both were then asked for and
  run on 4.11.0 as delivered - `sandbox-check` passed in every part, the Live recorder tests passed under all three checkers
  with 0 reports.) The fuzzer was not run.

**The test to make first:** Project > CPU cores monitor. Open Noise mode with the monitor over it, play through a dozen pages, and
press 1, 2, 3 and Auto while it plays: the lit key should follow, Space should still play and stop, and the monitor should stay in
front. Then send that session's log - it now has "Late call" and "Slow block" lines.

## 4.10.2
Built 31 December 2026 (the conversation for both programs; built with Claude Fable). **A new icon for saved projects: the fermata
mark in gold on a midnight-blue tile with a thin gold border.**

Asked for on 31 December 2026: "Can we change the project .ico file to something more [obvious]. Perhaps the fermata logo on a solid
blue colour with a thin gold border and the fermata logo in gold. Like in the Manuscript UI style".

**How it was.** A saved project (.fermata) had a sheet of paper with a folded corner, the logo small on it and three grey lines
underneath. In a list in Explorer, at 16 pixels, that is a pale rectangle like any other document. And the .ico held one picture, 256
pixels square, which Windows shrank for every other size.

### What is new
- **The picture:** the fermata mark in the Manuscript UI's bright gilt on a rounded tile of its midnight blue, a thin gilt border
  round the tile. The same colours whichever UI style the program is in (Windows shows this picture, not the program).
- **Drawn for every size:** the .ico now holds the icon at 16, 20, 24, 32, 40, 48, 64 and 256 pixels, each drawn at its own size -
  the border never thinner than a pixel, and in the small ones the arc a little fatter and the dot a little bigger, so that a list
  of projects shows a clear gold arc and dot on blue and not a blur.
- **Windows is told:** the icon file has a new name (`fermata-project-icon.ico`, beside the log; the old `fermata-project.ico` is
  removed), because Windows keeps the pictures of icons it has shown by the file's path and would have gone on showing the old one.
  It is written again by each new build, and Windows is told then too.
- The program's own icon (the window, the task bar, the .exe) is unchanged.

### How it is built
- `src/ui/Uikit.h`: `makeFermataFileIcon (size)` redrawn; `makeFermataFileIco()` builds the .ico (the small pictures as 32-bit
  bitmaps with their masks, the 256-pixel one as a PNG - the form every Windows reads); `drawFermataLogo` has one more, optional
  argument (`bold`) for the small pictures - every other place that draws the logo is as it was.
- `src/Main.cpp`: `writeProjectIcon` writes what `makeFermataFileIco` gives; `registerProjectFileType` uses the new file name, removes
  the old file, and tells Windows when the picture was written again.
- `tools/fit-check/FitCheckDriver.h`: the off-screen check writes the .ico beside its pictures, to be looked at.

### Checked here
- **The .ico itself, written by the program's own code** (by the off-screen check, and by a small helper on the build machine):
  read back with another program's icon reader - eight pictures, each of the size its entry says, the bitmaps of exactly the length
  their headers give, the corners clear and the rest solid. Every size was looked at, at its own size and enlarged, on a white and on
  a dark ground: the mark reads at 16 pixels. The first drawing did not (the arc was a pixel of blur at 16, and the first fattening
  was in pixels where it should have been in the logo's own measure - at 16 pixels the tile was solid gold); both put right.
- The whole of fermata compiled for the off-screen check: 0 errors. The complete off-screen run: 236 windows, 0 problems.
- The check for Windows (the Windows part of `Main.cpp` against stand-in headers), the compatibility check and fermata:Live's
  check: pass.

**Not checked here, and why:**
- **In Windows.** That Explorer shows the new picture at once, and at every size, can only be seen on your PC. If a folder still
  shows the old paper icon after 4.10.2 has been started once, it is Windows' icon cache: signing out and in again clears it.
- The core tests, the address checker and the other tool checks were not run again: nothing they cover changed. Of the six
  pre-delivery checks, three were run on this build (the compatibility check, fermata:Live's, the check for Windows) and every
  window's file was compiled; `sandbox-check` and `tool-checks live` were last run on 4.10.0 and 4.10.1, one and two builds ago.

## 4.10.1
Built 30 December 2026 (the conversation for both programs; built with Claude Fable). **Nothing in fermata changed.** The two
pre-delivery checks that 4.10.0 had not had were run on it: `sandbox-check` passed; in `tool-checks live` one section of
fermata:Live's recorder tests failed once under the address checker and passed three times over. It was the test, not the recorder:
it depended on a drive answering within a fifth of a second of a five-second wait. It is mended and the story is in
`LIVE-CHANGELOG.md` (0.10.79) and in the development notes.

### Checked here
- `sandbox-check` on 4.10.0: every part passed. `tool-checks live` with the mended test: the address checker (0 reports), the thread checker (0 reports)
  and the realtime build (0 reports) all pass; the address-checked tests four more times, twice beside three busy loops: pass.
- The mended section, and a copy of the old one, on a make-believe drive made slow on purpose: the old one fails every time (the
  same five lines as the one failure seen), the mended one passes with the drive 20 ms, 50 ms, 300 ms and a second slow, with four
  busy threads beside it, and at three speeds of feeding.

**Not checked here, and why:** nothing in the programs changed, so nothing else was run again (the core tests, the off-screen run
and the other checks are as 4.10.0 left them). Nothing could be run on Windows.

## 4.10.0
Built 30 December 2026 (the conversation for both programs; built with Claude Fable). **The CPU cores get roles - recording, playing,
editing - and a window of their own in the Project menu that shows what is going on. A mix that plays keeps its own cores, which Noise
mode's pictures can no longer take from it (the cause of the dropouts in the logs, as far as they show); the picture of the whole edit is built on many threads instead of one.**

Asked for on 30 December 2026, with four logs of dropouts while Noise mode played: "In this mode I'd NEVER be recording, the priority
is keeping the stereo monitoring feed clean, so it must have the resources it needs not to drop out [or] have late blocks. Then I need
the rest of the resources spent on processing the visuals. ... Can we put the 'CPU cores' button into its own menu item in Project and
have a few different options. Like when 'recording' the highest priority is making sure the audio is captured cleanly. When editing,
the mix doesn't get late blocks. Always trying to push windows background processes off or away from CPU usage. ... design the
hierarchy for the role being used ... in [its] own CPU Cores window showing what's going on and some basic functionality to adjust
settings".

**What the logs showed.** Eight late blocks in two minutes, every one the same: the block took 12 to 17 ms of its 10.7, nearly all
of it in the plug-ins, about half in one reverb that normally needs well under a millisecond. Around them the log says "Fermata using
25.0 cores, whole PC 100% busy". They began a minute after all 42 tracks were put into Noise mode's picture: the picture of each page
is made ahead while it plays, on one thread for each track in it, up to every processor of the PC less one - 9 threads with nine
tracks in the picture, 23 with 42, every 2.7 seconds. Those threads already ran a step below the rest of the program; with every
processor busy that was not enough. The cores could be kept for the audio only while a track was armed (or all the time), and on this
PC they were switched off.

### The roles
What the program is doing decides who has which cores. The program works the role out by itself, ten times a second.
1. **Recording** - a track is armed (or Rec mode is on: your choice, as before), Pre is on, or a take records. First the capture and
   the monitor mix, on their own cores; then the disk writer; then the windows. The pictures, mends and exports have **half** of the
   other cores (changeable). Take matching and the used-parts finder wait while Rec is on, as before.
2. **Playing** - anything plays and nothing of the above: an edit, a take, Noise mode, the Exports window. **New: the mix has its own
   cores while it plays** (and for three seconds after it stops, so that stop-and-start does not hand them to and fro). Everything
   else - **all** the other cores, changeable - is for the pictures, mends and exports.
3. **Editing** - nothing plays, nothing is armed. Nothing is kept: every processor but one works on the pictures, mends and exports,
   as you asked on 15 December. (A tick box keeps the cores here as well: "all the time", as before.)
- **Work already under way moves with the role.** A picture or a mend that began on every core while nothing played is taken off the
  audio's cores the moment something plays - Windows moves its threads; nothing is stopped.
- **Other programs are asked to stay off the audio's cores all the time** when that box is ticked - whichever role Fermata is in. (It
  was only while the cores were in force.)
- **Off is still off.** With "Keep CPU cores for Fermata's audio" unticked nothing is kept in any role and everything shares the PC,
  as now. **On this PC it is off: open Project > CPU cores and press "Find the quietest cores".**

### The CPU cores window (Project > CPU cores...)
It was a small box behind a key of Audio settings (the key is still there, and opens the same window).
- **What is going on**, four times a second: the role now, and why; how many processors are the audio's alone at this moment; the
  audio engine's load, the mixer's helper threads, and the late blocks of the last minute and since Fermata started (orange when the
  last minute had one); what the pictures, mends and exports may use now, and what of Fermata's own work is running on how many
  threads; the log's words about the latest late block.
- **The cores**: every core with its tick box (ticked: the audio's), and under it a bar for each of its processors showing how busy
  it is now - whatever is running on it, Fermata or not. "Find the quietest cores (3 s)" as before; it also switches the cores on.
- **The roles**, the one the program is in now lit, each with what comes first in it and its settings: what makes it the recording
  role; whether a playback keeps the cores; whether editing does; and for recording and playing, how much of the other cores the
  pictures, mends and exports may have (all, three quarters, half, a quarter).

### The late-block line says what it had for company
Every "Late block" line in the log now ends with what of Fermata's own work was running at that instant and on how many threads
("a spectrogram picture, on 17 threads", or "none"), how many processors were the audio's, and the role. The next log answers the
question these four could only point at.

### The picture of the whole edit, on many threads
Noise mode's picture of the whole edit was built on one thread, track after track: 220 seconds for 42 tracks of twelve minutes in the
log. It is now built on as many threads as the role allows - the edit is cut into stretches of time and each thread reads and
analyses its own stretch of every track. The picture is the same to the byte; "Fix timing" in the log says how many threads it had.

### How it is built
- `src/core/CoreReservation.h` / `.cpp`: `CoreRole`, `coreRoleNow`, `coreWorkShare`; `CoresWhy::playing` and the two new arguments of
  `coresNeededWhy`; `CoreReservationSettings::whilePlaying / workPlaying / workRecording`; `CoreReservation::setRole / role /
  workSharePercent / processorBusy / plannedAudioCores`; the fence round the other programs lives for as long as the plan stands
  and is left running when its cores have not changed.
- `src/core/Workers.h`: `threadsFor` takes the role's share; `workers::Busy`, `busyThreads`, `busyWhat` (what is at work, read from
  the audio thread without a lock); `forEach` counts its threads. `src/core/SpectralPicture.h`: a picture names itself.
- `src/core/AudioEngine.h` / `.cpp`: `LateBlock::workThreads / workWhat / keptProcessors / role`, and the sentence they make.
- `src/core/SpectralPyramid.h`: `addTracks`. `src/ui/FixToolsEdits.cpp`: Noise mode uses it.
- `src/ui/AppContext.h` / `.cpp`: `updateCoreHold` says the role and counts a playback as a reason (with the three seconds);
  `lateSession`, `lateLastMinute`, `lastLateLine` for the window.
- `src/ui/CpuCoresPanel.h`: the window, rewritten. `src/ui/MainWindow.cpp`: Project > CPU cores. `src/Main.cpp`: the saved choice.
- Saved with the program's own settings (not the project): `cpuReservePlaying`, `cpuWorkPlaying`, `cpuWorkRecording`, `cpuReserveRecBy`.

### The tests
A new section of the core tests:
- **Why the cores are needed:** a playback is a reason when the setting says so, never when it does not, and always after a reason to
  do with recording; a caller from before the roles gets what it always got.
- **The role:** recording before playing before editing, for each of the three ways the cores can be kept.
- **The share:** all of the other processors unless the cores are in force; then the role's own, never under a tenth.
- **The threads:** the studio PC (24 processors, 6 the audio's) gets 17, 12, 8 or 4; never none; never more than 32.
- **What is at work:** counted while it lives, named by the piece that has a name, nothing left behind; `forEach` counts itself.
- **The late block's line:** with and without company, with cores kept and without; a block without the new fields reads as before.
  And through the engine: a block made late on purpose, with a piece of work "running" beside it in the playing role, says so.
- **The picture of the whole edit:** four tracks of five minutes built side by side are byte for byte what track after track gives,
  on every level; it can be called off; no tracks is nothing to do.

### Checked here
- The core tests: **all pass** (the plain build), the new section among them.
- **The address and undefined-behaviour checker** over the core tests and the stress test: 0 reports.
- **The realtime check** (nothing in the engine's processing may allocate, lock, sleep or touch a file): 0 reports. (The late
  block's new fields are four atomic reads in the device's callback, after the part the check watches.)
- **The thread checker** over the picture of the whole edit built on six threads, three times over: 0 reports, and the picture the
  same each time as the one built on one thread.
- The Windows part of the cores' code compiled against stand-in Windows headers (the check for Windows); the compatibility check,
  fermata:Live's check and the key map's check: pass.
- The whole of fermata compiled for the off-screen check: 0 errors.
- **The CPU cores window looked at off-screen** at 1920 x 1080, switched off and switched on, with twelve made-up cores (the machine
  this was built on cannot keep cores, so the real window there has none to show): everything fits, nothing overlaps; the first
  version had the playing row's tick box cut short and a label under a list - both put right.
- **The complete off-screen run**: 236 windows, 0 problems.

**Not checked here, and why:**
- **Anything Windows does.** Keeping cores, moving threads when a playback starts and stops, the other programs kept off, the
  processors' bars: none of it can run on the machine this was built on. The parts that decide (the role, the shares, the thread
  counts) are tested; the Windows calls are the ones the CPU cores box has used since 2.0, called more often.
- **Whether it cures the dropouts.** The logs show that the late blocks came while every processor was busy with Noise mode's
  pictures; that giving the mix its own cores is enough is likely, not proven. If the next log still has late blocks while a picture
  is made, its lines will now say so, and the first thing to try is "Pictures, mends, exports: half of them" in the Playing row.
- **By ear**, and with your plug-ins: nothing was listened to.
- **How much faster the picture of the whole edit is** on your PC and your drive: here it was built on four threads from made-up
  sound, for sameness, not for speed.
- Of the six pre-delivery checks, `sandbox-check` and `tool-checks live` were not run (last run as a set on 4.5.1, five builds ago;
  asked each time). The fuzzer and the long session were not run.

**The test to make first:** Project > CPU cores, press **"Find the quietest cores (3 s)"** (the audio interface connected, nothing
else running) - that ticks three cores and switches the cores on. Then Noise mode with all 42 tracks in the picture, and play
through a dozen pages with the window open beside it: "Now: PLAYING", three cores marked the audio's, and "Late blocks: 0 in the last
minute". Whatever it shows, the log of that session is the one to send.

## 4.9.0
Built 30 December 2026 (the conversation for both programs; built with Claude Fable). **Dolby Atmos: the plug-ins on the encoder bus
now go into the file - an equaliser, a compressor or a limiter on that one bus works on every bed channel and every object; the LFE's
low-pass is heard as well as written; and a pre-flight list on the Atmos tab.**

Asked for on 30 December 2026: "The current workflow is to [put] 'nothing' on the master bus at all, as [you] say it wouldn't [affect]
the output ... Is there a way we could look into how [that] might be done so that a plugin (such as an EQ, or similar) might be
applied to all speakers? Or one attached to all objects and busses somehow?" - and: "We should definitely have a tick box and a user
changeable low pass filter on the LFE channel. It should be set to default at what Dolby asks for and load to the point by default
each time, but be changeable by the user if they like."

**How it was.** A Dolby Atmos file holds the 7.1.2 bed and each object's own sound; a player puts them into the room. The encoder bus
is the room: its plug-ins work on the speaker channels, which the file does not hold. So whatever was put on the encoder bus was heard
in fermata and was NOT in the file - the export said so, and the only safe advice was to leave that bus empty. The LFE's low-pass (the
Atmos tab's tick box) was put on the file only: what was heard in fermata had the LFE at full range.

### The encoder bus's plug-ins are in the file
Put a plug-in on the encoder bus of an immersive mix and export: the file's bed channels and objects have all been through it.
- **How.** While the file is rendered, fermata makes copies of each plug-in on the encoder bus (its own settings, and its
  automation as it moves) and sends the bed's channels and every object's own sound through them, at the same moment the bus itself
  goes through the plug-in you put there. A 7.1.4 bus carries eleven sounds at a time, so a mix of one bed and 32 objects uses four
  copies of each plug-in.
- **An equaliser** is in the file exactly as you hear it - as long as its bands are on all channels alike (a band on "the top
  speakers only" has no meaning for an object, which is not a speaker).
- **A compressor or a limiter** has to act on what the WHOLE mix does, not on each object alone. For that every copy is given the
  encoder bus's own sound on its **side-chain input**. So: **set the compressor or limiter on the encoder bus to its external side
  chain, with all its channels linked.** On the bus itself fermata feeds that side-chain input the bus's own sound, so "external"
  sounds exactly as "internal" would while you work - and in the file every bed channel and object is turned down by what the whole
  mix asked for, at the same moments. A plug-in left on its internal side chain (or one that has none) would treat each part of the
  file alone: the export's notes say which of your plug-ins has a side-chain input and which has not.
- **A look-ahead limiter or a linear-phase equaliser** (anything that reports a delay): the file stays as long as before and lines up
  to the sample; the copies' delay is made up as the bus's own is.
- **Not a reverb**, nor anything else that makes sound of its own: every copy would make it again. Reverb belongs on a surround
  Int Bus feeding the encoder bus, as now.
- **A plug-in that does not work on every channel of the bus** (a stereo-only one on a 7.1.4 bus) is heard but is NOT in the file;
  the export's box and the pre-flight list name it.
- Still not in the file, as before: a plug-in on an output or send INTO the encoder bus, and an object's Centre setting.

### The LFE's low-pass is heard
"Low-pass the LFE at ... Hz" on the Atmos tab is one setting for the project, ticked and at **120 Hz in every new project** (where
Dolby's own encoders cut the LFE off). It can now be set anywhere from **40 to 250 Hz** (it was 100 to 150); double-click the slider
for 120.
- **New: you hear it.** The same filter (fourth order, 24 dB an octave) is on the LFE speaker of every immersive mix while you
  listen and in every bounce, so the file's LFE is the one you heard. Untick it and both are full-range.
- A change is heard at once; while recording it waits (the mixer is never rebuilt during a recording).

### The pre-flight list
A new key at the bottom of the Atmos tab, **"Pre-flight list..."**: everything that can be said about the ticked pieces before
anything is rendered, marked ok / note / CHECK.
- For the export: the LFE's low-pass, the limiter, whether Dolby's settings go into the file.
- For each piece: whether it has an immersive mix; its sample rate; how many objects and channels against what a file holds (118
  objects, 128 channels); a note when there are more objects than a streaming service keeps apart (it merges everything into 12 to 16
  groups); an object whose size goes above 20 (by its panner or its automation); an object's Centre setting; a plug-in on an output
  into the encoder bus; **each plug-in on the encoder bus - in the file with a side-chain input, in the file without one, or not in
  the file**; trims automatic or set by hand; its length against its Virtual Master file.
- The CHECK lines are also shown in the notes on the tab itself, the piece named.
- Loudness and true peak need the sound: they are still measured by the export and shown in its box at the end.

### How it is built
- `src/core/Mixer.h`: `InsertProcessor::setKeyed / hasKey / processKeyed / processesChannel`; `InsertSlot::setKeyed / isKeyed`.
  `src/core/Project.cpp`: `applySlotLayouts` asks the plug-ins of an immersive mix's encoder bus for their side-chain inputs.
- `src/ui/PluginHost.cpp` (`Vst3Insert`): the side-chain input (the plug-in's second input bus) switched on when asked for, in the
  main input's layout, in stereo or in mono, whichever the plug-in takes; fed the plug-in's own input in playback and the key in a
  render.
- `src/core/AudioEngine.h` / `.cpp`: "the print" (`MixerPlan::PrintSlot`, `printSlot`, `offlinePrintNotes`) - the copies, the
  carriers, the key and its delay; the feeds' captures held back by the copies' delay; `lfeRoom`, the low-pass on the encoder bus's
  LFE. `src/core/Immersive.h`: `LowPass4`. `src/core/Bounce.cpp`: the notes about the encoder bus's plug-ins come from the engine.
- `src/core/MasterExport.h` / `.cpp`: `atmosPreflight`, `atmosPreflightText`; `atmosExportNotes` gives the list's Check lines for a
  file made from the immersive mix. `src/core/MasterDef.h`: the LFE frequency's limits.
- `src/ui/MasteringWindow.h` / `.cpp`: the key and its window; the LFE controls rebuild the engine's plan.
- `docs/IMMERSIVE.md`: "Built in 4.9.0", and the table of what is in the file.

### The tests
New parts at the end of the core tests' section on the Dolby Atmos file (test plug-ins made for it: one that halves everything, with
or without a delay; one that turns everything down by what the loudest channel of its side-chain input does; one that works on two
channels only; one that puts a tone into the LFE):
- **In the file:** with the halving plug-in on the encoder bus the bed's channels, the object and the surround bus's speaker in the
  file are all at half; the notes say it is in the file and has no side-chain input.
- **Aligned:** the same plug-in 480 samples late gives the same file, sample for sample (every channel, at the start, in the middle
  and at the end).
- **The key is the whole mix:** with the side-chain plug-in every part of the file gets ONE gain, and it is the gain the bus's
  loudest speaker asks for (x 0.5 or less), not what a part alone would get (x 0.67).
- **Two plug-ins:** the second one's key is the bus after the first; with the first one late, the file is again the same to the
  sample - the key is held back exactly as the feeds are.
- **Not every channel:** such a plug-in leaves the file as it was, and the notes say it is NOT in the file.
- **The low-pass:** the filter's own response (-3 dB at the corner, -24 dB an octave above, nothing at 1 kHz, all of 30 Hz), the same
  as the file's filter within 0.002 at four frequencies. Then a 1 kHz tone in the LFE of a surround bus: in a bounce of the encoder
  bus (the room) and in the file's LFE it is gone with the box ticked and at full level with it unticked; 30 Hz passes in both; at
  the corner the room and the file agree; the room follows the frequency set.
- **The pre-flight list:** the lines for objects and channels, a plug-in in the file with and without a side-chain input, one not in
  the file, the LFE on and off, Dolby's settings, the limiter, trims by hand, an object's Centre and its size (by its panner and by
  an automation lane), the ticked-buses source; the tab's notes are its Check lines with the piece named.

- **Two pieces in one export**, each through its own mixer, a plug-in on the second piece's encoder bus only: the first file is as
  it was, every channel of the second is through the plug-in, and the note names the right piece.
- **Two keyed plug-ins, one after the other:** the second is keyed by the bus as the first left it (a third of the level, not a half).

### Also put right
- **The notes in the box at the end of an Atmos export named a piece by its working file** ("mrtmp-" and a long number) since 4.5.0.
  They name the piece.

### Checked here
- The core tests: **all pass** (the plain build), the new parts among them.
- **The address and undefined-behaviour checker** over the core tests and the stress test: 0 reports.
- **The realtime check** (nothing in the audio device's callback may allocate, lock, sleep or touch a file), with the LFE's filter
  inside the callback: 0 reports.
- The compatibility check, fermata:Live's check, the check for Windows and the key map's check: pass.
- The whole of fermata compiled for the off-screen check, the plug-in host with its new side-chain code among it: 0 errors.
- **The Atmos tab and the pre-flight list looked at off-screen** at 1920 x 1080: the new key sits at the bottom left of the tab, the
  CHECK lines show in the tab's notes, and the list of a project with an immersive mix reads as it should (its objects and
  channels, two objects with a size, the trims, the lengths; the pieces without an immersive mix marked CHECK).
- **The complete off-screen run**: 232 windows, 0 problems.

Two mistakes of mine in the first version of this, found by reading it again and put right before it was sent:
- The copies of the plug-ins were made where the engine plans a render - which, for every piece after the first, is on the render's
  own thread. A plug-in must be started on the main thread. They are now made once, when the render is prepared, where the render's
  other plug-ins are started.
- For the same reason only the FIRST piece of an export of several would have had its plug-ins in its file. The copies are now made
  for every piece's mixer, and there is a test with two pieces.

**Not checked here, and why:**
- **With a real plug-in. This is the important one.** There is no VST3 plug-in on the machine this was built on. The engine's part
  (the copies, the carriers, the key, the delays) is tested with test plug-ins through the same interface; the part that talks to a
  real plug-in - switching its side-chain input on beside a 7.1.4 main input, and feeding it - compiles and is read through, and has
  never run. **So the first thing to do is the test below, with your own equaliser, compressor and limiter**, before any file made
  this way goes anywhere. If a plug-in will not take its side-chain input, it runs as it always did and the notes say "no
  side-chain input"; fermata's log has a line for every plug-in whose side-chain input was switched on.
- **By ear.** Nothing was listened to. That the LFE's filter is the file's filter is proven on tones; how 120 Hz sits under an organ
  is yours to judge.
- **Against Dolby's renderer or the Fiedler Mastering Console.** Whether a file made this way measures there as it does here is not
  known; the measured comparison is still to do.
- **An export of many pieces with many objects.** Every plug-in on an encoder bus is started several more times when the export
  begins (four times for a 7.1.4 mix of a bed and 32 objects, for every piece): how long that takes with your plug-ins, and how
  much memory, is not measured.
- Of the six pre-delivery checks, `sandbox-check` and `tool-checks live` were not run (they were last run as a set on 4.5.1, four
  builds ago; asked each time). The fuzzer, the thread checker and the long session were not run.
- Nothing could be run on Windows.

**The test to make first** (ten minutes): in a piece with an immersive mix, put your equaliser on the encoder bus with one obvious
band (a 12 dB cut at 1 kHz, on all channels), export the Atmos file and open it in the Mastering Console: every object and the bed
should have the cut. Then your limiter, set to its external side chain with all channels linked, pushed until it works: it should
sound in fermata as it does with the side chain internal, and the file's level should come down as the bus's did.

## 4.8.0
Built 30 December 2026 (the conversation for both programs; built with Claude Fable). **The Exports window's Levels page: every piece's
loudness side by side, a level of its own for each piece, and the previews played with no gap - from piece to piece without stopping.**

Asked for on 29 December 2026: "I am using the mastering section in earnest now and seeing the pitfalls ... I basically need a way of
being able to see all the tracks at once with their relative levels and being able to play them with no gaps between so I can hear the
loudness and A/B the differences to make the clear decisions about loudness. At the moment switching between them is a bit long. I think
also there should be a 'render all pieces now' button that does all of them instead of waiting till each one is selected."

**How it was.** One piece against another could be heard only by playing the disc on the DDP page - a click in its timeline stopped the
play and started it again - or by exporting and listening to the files. A piece's loudness and true peak were shown only in the report
after an export with a loudness target (and one piece at a time in Spectrogram Editing). And a piece had no level of its own in the
stereo files: its level was what its mixer gave and what "Set the level" made of that.

### The Levels page
A new tab in the Exports window, between DDP and Atmos. One row per piece:
- **As rendered**: its loudness (LUFS, the whole piece), its loudest three seconds and its true peak - measured once from the piece's
  preview and kept beside it, so the page is full at once the next time.
- **Own level**: a level for this piece alone, -24 to +12 dB in tenths. Drag it, type it, the - and + keys beside it, or Left / Right
  for the chosen piece (with Shift: half a dB). Double-click: back to 0.
- **In the files**: the gain the file gets in all, and the loudness, loudest three seconds and true peak it will have. The true peak
  turns orange when it is over the ceiling of a loudness setting (the export will ask what to do), red when it is over full scale.
- **A bar for every file on one scale**: its loudness, its loudest three seconds paler behind it, its true peak as a mark; the loudness
  of the whole album as a dotted line through all of them, and the loudness target as a green line when there is one.
- Under the rows: the files as one programme - loudness and highest true peak.

**"Shown and heard as"** (top of the page): the Virtual Master's files, the DDP, the listening copies - each has its own level setting,
on its own page - or no level setting at all. The page shows, and plays, the pieces as that kind of file will have them, and says the
setting in words.

### A piece's own level
It is in every stereo file of the piece - the Virtual Master's, the DDP's, the listening copies' - on top of what "Set the level" gives:
- **no level set**: the file is the render with its own level;
- **each file on its own** (per track): the file reaches the target, and then its own level is added - a piece at -2 ends 2 dB under the
  target. Above 0 it passes the target: the page shows that in orange or red;
- **one gain** (per album, the whole disc): the one gain is worked out with the levels in place - the pieces keep the balance you gave
  them and the album as a whole meets the target.

Changing it renders nothing again: it is a gain on the finished render. It is saved with the project and is part of Undo. It is not in
the Atmos file, which has its own level on the Atmos page.

### Play: no gap, and no stop between pieces
**Play** (Space) plays the previews one after another with no gap, each at the gain its file gets (never louder than full scale).
While it plays:
- **click a piece, or Up / Down**: the sound goes there **without stopping**. It crosses over in a fiftieth of a second, a few
  hundredths of a second after the click - no silence between, no click;
- **F** goes back to the piece you were on before: press it again and again to flip between two pieces;
- where a visit lands is chosen at the top: the piece's **loudest three seconds** (for comparing loudness), **the same time into
  it**, or its start;
- a level you change is **heard at once**.
The row being heard has a mark, the time into the piece and a line along its foot. Double-click a piece to play from it.

### The previews, and "render all pieces now"
The page uses the previews the DDP page uses, with the same light and the same keys at the top right: **Render previews** renders
every ticked piece that is out of date, in one go; **Render again** renders them all. (That is the "render all pieces now" key: it was
there, but only on the DDP page.) A piece whose preview is out of date is still shown and played from its last render, marked "out of
date" in orange - a change in a mixer does not stop you comparing.

### Also changed
- **The DDP page's Play** plays each track at its own level, as the disc will have it.
- **A loudness target with one gain for the album**: the album's loudness is now every piece's own 400 ms blocks taken together, each
  piece with its own level on it. Until now one meter was fed the pieces end to end, so a few of its blocks were made of the end of one
  piece and the start of the next - a join no file has. On an album the figure moves by hundredths of a LU at the most. Pieces at
  different sample rates are measured the same way (that was a length-weighted mean of their loudness).
- The loudness report says when a piece's own level is in its gain.
- HotKeys and the F12 help page of the Exports window have the page's keys.

### How it is built
- `src/core/Playback.h` / `.cpp`: `AbPlan` and the session's A/B mode (`setAb`, `runAb`, `pullAb`, `abRead`) - two rings; the reader
  fills the second from the place asked for while the first is heard, and the audio thread crosses over when it is ready. A mode of its
  own beside the ordinary play and the shuttle: no other play goes through any of it.
- `src/core/MasterLevels.h` (new): `PieceLevels`, `measurePieceLevels`, `shortTermMaxLufs`, `albumLufsOf`, the figures kept beside a
  render, `planLevels` (what every file comes to), `levelSettingOf`.
- `src/core/Loudness.h`: `hopPowers`, `blockPowers`, `integratedOf`. `src/core/MasterDef.h` / `.cpp`: `MasterItem::levelDb`, saved as
  "levelDb" only when it is not 0. `src/core/MasterExport.h` / `.cpp`: `MasterJobItem::levelDb`; the level in the peak gains and in
  `planLoudness`; the album from the pieces' blocks. `src/core/MasterRender.cpp`: a deleted edit's kept figures go with its renders.
- `src/ui/MasterLevelsPanel.h` (new): the page. `src/ui/MasteringWindow.h` / `.cpp`: the tab, view 5, the previews looked after on it
  as on the DDP page, an out-of-date render's file kept for it. `src/ui/AppContext.h` / `.cpp`: `playAb`; `RenderPlayItem::gain`.
- `src/ui/HotKeysLines.h`, `src/ui/HelpPages.h`: the page's keys and a line about it.

### The tests
Two new sections in the core tests, and a part in the engine's own section:
- **The Levels page**: a piece measured (the standard's own check: a tone at full scale on both sides reads 0.0 LUFS; the loudest three
  seconds found where they are; a piece shorter than that; silence); the album from the pieces' own blocks, with levels on them; the
  figures kept beside a render, and refused once the render is made again; what the files come to under every level setting with own
  levels of -2 and +1.5; **an export of three pieces under five level settings, each file measured and compared with what the page
  says** (peak, loudness and true peak within 0.03 to 0.05 dB, the album within 0.05 LU); the report names the level; the disc's and
  the listening copies' files carry it; saved only when set and kept inside its limits when read; a level does not make a preview
  out of date.
- **Gapless A/B**: from the start a 20 ms fade-in, then on into the next piece exact to the sample with no gap; a jump heard 21 ms
  after it was asked for (blocks of 512), the crossing exactly 20 ms with never a silent sample and equal power at its middle, the
  place right to the sample; a level changed gliding with no step bigger than the glide's own; a piece at its new level from its
  first sample; two jumps at once; to the end, and finished only then; begun in the middle of a piece; a jump before the first
  sound; an ordinary play untouched. Then **hammered from three threads** - one pulling as the driver does, one jumping and
  changing levels as the page does, the reader - with blocks of 1024 and of 64, the second with jumps asked for faster than they can
  be made ready: no gap, no sample out of range, no ring run dry.
- **Through the engine**: two files on an output pair, a jump from one into the other, a level changed - inside the device's
  callback, where the realtime check watches.

### Checked here
- The core tests: **all pass** (the plain build), the new parts among them.
- **The address and undefined-behaviour checker** over the core tests and the stress test: 0 reports.
- **The thread checker** over the A/B player hammered from three threads (blocks of 64, 256 and 1024; 764 jumps): 0 reports, no gap,
  no ring run dry. (A program on the bench; the same hammer is in the core tests.)
- **The realtime check** (nothing in the audio device's callback may allocate, lock, sleep or touch a file), with the A/B player
  inside the callback: 0 reports.
- The compatibility check, fermata:Live's check, the check for Windows and the key map's check: pass.
- The whole of fermata compiled for the off-screen check: 0 errors.
- **The Levels page looked at off-screen** at 1920 x 1080 and at 1360 wide, with three measured pieces and own levels on two of
  them: the figures add up (a peak brought to -1.0, then -1.5 of its own: -2.5), the piece pushed over full scale is red with its
  plus sign, the bars and the album's line are where the figures say.
- **The complete off-screen run**: 221 windows, 0 problems.

Two things the checks found, put right before this was sent:
- With jumps asked for faster than they could be made ready (the hammer does that on purpose) the reader never got back to the ring
  being heard, and it ran dry. It now tops that ring up first whenever it runs low - which also covers a drive that takes seconds
  to wake at the place jumped to.
- The page's figure for the album and the export's differed by 0.1 LU on three short test pieces (the joins, above): the export now
  measures the album the way the page does, and the test holds the two together.

**Not checked here, and why:**
- **By ear.** There is no sound here: that there is no gap, that the crossing is 20 ms and that a level glides are proven on the
  samples, not listened to. Whether 20 ms is the right crossing on music, and whether the loudest three seconds are where you want
  to land, is yours to judge.
- **On Windows, with your driver.** Worked out, not measured: with a 1024-sample buffer at 96 kHz a jump should be heard one or
  two buffers after the click (10 to 25 ms), then the 20 ms crossing.
- **A real album.** The test pieces are tones and steady values; the rules are the same for music, the figures are not proven on it.
- **The mouse and the Play key of the page.** The off-screen check draws the page with data but presses nothing and has no audio
  device. The player, the plan, the figures and the export are tested; the page's own clicks, drags and keys are not.
- Of the six pre-delivery checks, `sandbox-check` and `tool-checks live` were not run (asked on 30 December 2026 whether to run
  them; no answer yet). The fuzzer and the long session were not run. The full thread checker over all the core tests was not run
  (only over the A/B player).
- Nothing could be run on Windows.

## 4.7.0
Built 30 December 2026 (the conversation for both programs; built with Claude Fable). **A whole session recorded in another program,
brought in from the Project menu and sorted into pieces.**

Asked for on 29 December 2026: "In an ideal world, there would be an 'Import All Audio Files From 3rd Party Session' in the 'Project'
menu? It would intelligently see which, based on when they were recorded, naming policy and track lengths, be able to sort them into
different pieces and create Take Windows automatically for the user".

**How it was.** Takes were imported from a take window's Import key: a take window had to exist first, the folder's own files were
read but not the folders inside it, and the takes were parted into pieces only when the file names named the pieces.

### What is new
- **Project > "Import a session recorded in another program (all its audio files, into take windows)..."** Choose the session's
  folder. Every audio file in it **and in the folders inside it** is read (another program keeps its audio in a folder of the
  session's), and the import window opens. No take window is needed first: the import makes them.
- **The takes are sorted into pieces even when the file names do not name them**, by three plain signs:
  1. **a break**: a take that began 5 minutes or more after the one before it ended starts a new piece (the length of the break is
     yours to set in the window: 2 to 30 minutes, or never);
  2. **a take much longer than any take of the piece so far** (more than one and a half times the longest): a take cannot be longer
     than its piece;
  3. **other tracks**: fewer than half of its tracks are the piece's.
  The list in the window says why each piece begins where it does ("begins here: after a break of 14 minutes"), and changing the
  break shows the pieces again at once.
- **When a take was recorded** is read from the file itself where it says (a Broadcast Wave file's own date and time), else from
  when the file was last written. Files copied in one go all carry the copy's time: fermata sees that, says so, leaves the takes in
  the order of their names and uses only signs 2 and 3.
- **Each piece gets a take window of its own**, named after what is known: the piece the file names name, else the session's
  folder ("Evening session - piece 1", "... - piece 2"). Untick the box and every take goes into one take window named after the
  folder. When the file names do name several pieces, they are used as before.
- **From a take window's Import key** the same sorting is offered - unticked, since there you chose the window to import into.
- Everything else in the import window is as it was: how the names are read ("Recorded with"), stereo pairs, the track order,
  copying or linking the audio.

### What it cannot know
Two pieces recorded straight after each other, with no break between them, the same microphones and takes of like length, look like
one piece. Set a shorter break, or part them afterwards. The sorting is a first pass to save typing, not a judgement of the music.

### Also
- The import window's line about stereo pairs was cut off at its right-hand end: it is shorter.

### How it is built
- `src/core/ImportPlan.h` / `.cpp`: `ImportSource::recorded` (the bext date and time), `PieceGuess`, `guessPieces`, `applyPieceGuess`.
- `src/ui/FixTools.cpp` / `.h`: `importSession`, `importSessionFolder`; `ImportDialog`: `sessionName`, the break box, the sorted
  pieces in `setBase` and their reasons in the summary; folders inside the chosen one for a session.
- `src/ui/MainWindow.cpp`: the Project menu's line.

### The tests
One new section in the core tests ("4.7.0 an imported session sorted into pieces"): a session of eight takes in four pieces - parted
by a break, by a take three times as long as its piece, by other microphones - found the same from the files' own date and time and
from when they were last written, whatever order the plan had them in; a longer break set, and none; files copied in one go; one
piece, one take, none; a take missing one microphone stays with its piece; a Broadcast Wave file's date and time read from a file
written with them.

### Checked here
- The core tests: **all pass** (the plain build), the new section among them.
- The compatibility check: passes. The check for Windows: passes.
- The changed window files compile clean, and **the whole of fermata compiled** for the off-screen check: 0 errors.
- **The whole route run off-screen** (a new scene): a folder with a folder of six files inside it - two takes close together and a
  third a quarter of an hour later, named as Pyramix names them - given to the Project menu's import. The window opened with
  "Evening - piece 1" (takes 1 and 2) and "Evening - piece 2 (begins here: after a break of 14 minutes)", the break box and the
  tick box in place: 0 problems at 1920 x 1080. Its first run found two lines of the window cut off at the right (the new tick box,
  and the stereo-pairs line that had always been too long): both shortened.

**Not checked here, and why:**
- **A real session from another program**: the sorting is tested on made-up sessions. How well it parts YOUR sessions depends on
  how you record (the breaks you leave); the first real folder will show whether 5 minutes is the right break to start with.
- The import itself (copying the audio, making the take windows) is the code that has parted named pieces since 3.57: it was not
  run to the end here for a session, only up to the window.
- The address checker, fermata:Live's check and the full off-screen run were not run on this build; the six pre-delivery checks
  were not run as a set (last run two builds ago, on 4.5.1; asked, no answer yet).
- Nothing could be run on Windows.

## 4.6.0
Built 30 December 2026 (the conversation for both programs; built with Claude Fable). **Three things for editing: a stretch of a level
line lifted as one, the Trim window at the start of an edit, and the status line of Find other versions.**

### A stretch of a level line, up or down as one
Asked for on 29 December 2026, with a video: "a little tool that helps the user raise the level of the automation there, everything
between the two automation points that the mouse is between ... This would stop it so that the user had to adjust both automation points
before being able to audition it".

**How it was.** A level between two points could only be changed one point at a time: the first up, then the second up to meet it.

- **Hold Ctrl and drag the line between two points up or down**: both points move together by the same amount, so the stretch keeps
  its shape and can be heard straight away. The box at each of the two points shows its level as it moves. One undo step.
- **On a volume change** (the teal lines in the edit window): with the mouse on the line, between two points. The pointer becomes an
  up-and-down arrow there while Ctrl is held. **Ctrl + Alt: the same stretch on every track of the change** that has both points.
  Shift: fine steps, as for one point. Where the stretch ends at the change's first or last point (they have no level of their own),
  the other point moves alone.
- **On an automation row** (fader, pan, send, plug-in): anywhere in the row between two points. Alt: fine steps, as for one point. A
  point that is "off" stays off. Not on a switch or selector row (its points are positions, not levels).
- Ctrl on a point itself is unchanged (an automation point is deleted; on a volume change's point Ctrl + click still selects the
  piece), and the hint box that shows what the keys do names the new drag.

### The Trim window at the start of an edit
Asked for on 30 December 2026, with a video: "I also want to be able to move the audio clip relative to the first edit ... I am trying to
add more time between the fade and the beginning of the singing in this piece by dragging the audio region to the right but it doesn't let
me ... clicking on the bottom half of the fade allows the user to move the beginning of the fade left or right and clicking on the top half
of the fade should allow the user to change where end of the fade is. When the user hits Accept, fermata works out where the beginning of
the fade has been put relative to the audio clip and puts it all there at 00:00:00.000".

**How it was.** At the start of an edit only the fade could be taken hold of: a spot at each of its ends and the stretch between. A short
fade (25 ms) was one spot, and which end was caught was luck. Dragging the take itself did nothing.

- **Drag the take left or right and it slides under the start.** Dragged right, the music comes later after the fade: more of the take
  before it (the room, the breath) is heard. On the screen the fade stays where it is and the sound moves under it. It slides as far as
  the take has sound before the music, and says so when it stops.
- **The fade is two handles, however short it is**: its **lower half** moves where it begins, its **upper half** where it ends.
- **The take's sound before the start is drawn stronger** there (it was very faint), so what a slide brings in can be seen.
- **Write Back To Clip** works as it did: the piece is made to begin where its fade begins, and the edit begins at 0:00 with it;
  everything after moves by the same amount, so every later join stays as it is.
- **At the END of an edit** the fade-out has the same two halves (lower: where it begins; upper: where it ends). Sliding the take under
  the end is not in this build.

### Find other versions: the status line
The line that says what was found ("5 versions found, and 5 possible (check by ear); searched only around bars ...") sat beside the Stop
and Close keys and was cut off. It has a row of its own, the window's whole width and two lines deep. (This was the "3 known problems"
of the off-screen check since 4.2.40.)

### How it is built
- `src/ui/EditWindow.cpp`: `PointDrag::key2`, `beginStretchDrag`, `dragPointTo` (a volume change); `autoStretch` in
  `automationMouseDown` / `automationDrag` (an automation row); the hint box's lines; the pointer.
- `src/ui/TrimWindow.cpp`: `hit` (the two halves, the slide), `mouseDrag` (`Mode::SlipB` at the start), `drawLane` (`edge`).
- `src/ui/VersionsWindow.h`: the status row. `tools/fit-check/FitCheckDriver.h`: the scene `trim-start`.

### Checked here
- The two changed window files compile clean, and **the whole of fermata compiled** for the off-screen check: 0 errors.
- The check for Windows: passes.
- Off-screen, 1920 x 1080, the windows this build touches (the edit window, the Trim window at a join and - a new scene - at the
  start of the edit, Find other versions in its three scenes, the take window's other-versions list): **16 windows in two runs, 0 problems**. The
  three known problems of the earlier builds are gone: they were the status line. Pictures looked at: the status line in its own row;
  the Trim window at the start with the take's sound before the start visible and the new words in the empty upper lane.

**Not checked here, and why:**
- **The drags themselves were not driven**: the off-screen check opens and measures windows, it does not move a mouse. The stretch
  drag and the slide are checked by reading the code and by its compiling; what they do to the points and the fade is the same
  arithmetic the single-point drag and the fade's own drag use. Try them first on a copy of an edit.
- The audio tests, the compatibility check and fermata:Live's check were not run: no audio code and no shared code changed.
- The six pre-delivery checks were not run as a set (last run one build ago, on 4.5.1; asked, no answer yet).
- Nothing could be run on Windows.

## 4.5.1
Built 30 December 2026 (the conversation for both programs; built with Claude Fable). **A late block says in the log where its time
went.** When a block of audio takes longer than it lasts - a click or a dropout is likely - the log gets a line of its own for it:
when, where in the music, how long the mixers took, how long the audio thread waited for a helper thread, and which plug-in was the
slowest in that block, by name. Nothing else is changed.

Asked for on 29 December 2026: "almost EVERY single time the page turns with the music I get a digital click/dropout. It's not in the
music, it's in the processing as if I stop and replay it, it's gone. Please can we try to ensure this DOESN'T happen" - and, of this
report: "Build the late block thing too".

**How it was.** The log's line every minute counts the late blocks ("3 of 5627 blocks late") and the worst block ("peak 110.7%"). It
could not say what in such a block was slow, so a log from a session with clicks showed that the audio work itself overran - not the
drive (no playback underruns), not a lack of power (the PC about 10 % busy) - and no more than that.

### What is new
- **A line in the log for every late block** (at most ten a minute; more are counted on the minute's line), for example:
  `Late block at 21:14:03 (2:31.4 into the playback): it took 13.9 ms and lasts 10.7 ms. The mixers 13.1 ms - 2 side by side, the
  longest "Edit 1" 12.9 ms, the audio thread waiting 9.8 ms of that for a helper thread. Plug-ins 11.8 ms in all, the slowest "..." on
  Main (Edit 1) 9.9 ms. Fetching the playback 0.1 ms. -> Most of it is ONE PLUG-IN: ...`
- **Its last sentence says where most of the time went**, by plain rules: one plug-in (half of the block's time or more); the plug-ins
  together, none standing out; the mixers but not their plug-ins (fermata's own mixing, or the thread running a mixer was held up - its
  processor given to something else for a moment); fetching the playback's audio; or outside all of these (the audio thread itself was
  held up, or the work before the mixers).
- **The time in the music** (when something plays) and the time of day, so a click you heard can be found in the log.

### What it costs, and what it does not touch
- While the audio device runs, every plug-in's run is timed (two readings of the clock each), and every mixer's. Nothing is allocated,
  locked or written to a file on the audio thread: a late block is put into a small fixed list, and the log line is written from the
  main thread a moment later. The real-time check passes with it.
- **The sound is not changed by this**, and neither is a render, a bounce or an export: nothing is timed there.

### How it is built
- `src/core/Mixer.h`: `SlotTiming`, `currentSlotTiming()`; `InsertSlot::process` times its plug-in when a mixer is being timed.
- `src/core/MixerWorkers.h`: `lastWaitTicks()` - how long `run()` waited once the audio thread had no job of its own left.
- `src/core/AudioEngine.h` / `.cpp`: `LateBlock`, `takeLateBlocks`, `describeLateBlock`; `BlockTimes` filled by `process()` and
  `processMixer` inside the device's callback only (`timingBlock`).
- `src/ui/AppContext.cpp` (`tickLoad`): the lines, with the mixer's and the plug-in's names looked up by address (never followed).

### The tests
One new section in the core tests ("4.5.1 a late block says where its time went"):
- **The words of the line**, for each of the five endings (one plug-in; the plug-ins together; the mixers without their plug-ins;
  fetching the playback; outside all of these), with and without something playing, one mixer or several, a plug-in or a mixer that
  is not there any more.
- **A slot** counts its plug-in's time only while someone is counting, and says which slot was the slowest.
- **The helper threads**: with a helper kept busy three times as long as the audio thread, the wait measured is the difference; with no
  helper, or none allowed to take part, it is nothing.
- **Through the engine**: five blocks of the device, the third with a plug-in that takes two blocks' time - one late block comes back,
  naming that plug-in's slot and its mixer, with the plug-in's time inside the mixer's and the mixer's inside the block's; read once,
  it is gone; the minute's count agrees. The same slow plug-in in blocks that are NOT the device's (as a render runs them): nothing is
  timed and nothing kept. Forty late blocks between two readings: 32 kept, 8 counted.

### Checked here
**The six pre-delivery checks, in full** (asked for by this build touching the audio engine; all six pass): the compatibility
check; fermata:Live's check; the check for Windows; the tool checks of fermata:Live; the sandbox script; the syntax of all 50
files of the two programs' windows.
- The core tests: **all pass** (the plain build), and under the address and undefined-behaviour checkers: all pass, **0 reports**
  (with JUCE's empty-block copy on the list of its known quirks, as 4.5.0 promised). The stress test the same.
- **The real-time check** - the one that matters here, since this build adds work to the audio callback: the core tests and the
  stress test, **0 reports** (no allocation, lock, sleep or file inside the engine's block).
- **A long session** (2 simulated hours of takes, saves, meters and playbacks): passes, memory steady (48 takes, 125 automatic saves, none failed).

**Not checked here, and why:**
- **A real late block on a real audio device**: the lines can only be seen on your machine. The test makes late blocks with a test
  plug-in that keeps the block busy; the names of real plug-ins and mixers are looked up by the same code.
- What the timing itself costs on your machine: two readings of the clock per plug-in per block, far below a thousandth of a block.
- The off-screen check, the fuzz test and the key map were not run: no window, file reader or key changed (4.5.0's runs stand).
- Nothing could be run on Windows.

## 4.5.0
Built 30 December 2026 (the conversation for both programs; built with Claude Fable). **The immersive mix, the third of three builds:
the Dolby Atmos file.** The Atmos tab now writes each piece's immersive mix as Dolby's own tools would: one 7.1.2 bed and **real objects**
- each with its own sound and where it is, moving as its automation moves it - with Dolby's settings in the file, the loudness and true
peak of its 5.1 re-render measured, a level and a limiter of its own, and silence before and after that the Virtual Master's file shares.

Asked for on 29 December 2026: "can we export directly as an .ADM file for sending directly to Apple music etc?" And: "it would be good
if, in the 'Atmos' mastering TAB we could build a 5.1 preview of each track in the album and let the user define volume of each track,
perhaps apply some true peak limiting and the start stop position of each track. NB - when designing the order, positioning and timing
of each track it MUST be the EXACT same sample length of the stereo versions - this is an absolute MUST for atmos/stereo file delivery.
So, perhaps actually the 5.1 preview I mentioned should be a 2.0 (stereo) preview and timing and positioning changes affect both the
virtual master timings AND the Atmos exports. CD is totally separate so that doesn't need to be synced. Volume levels of the atmos and
stereo virtual masters don't need to be the same".

**How it was.** The Atmos tab (3.40.0) wrote the ticked surround BUSES, each as a bed plus fixed objects where its speakers are: nothing
in the file moved, nothing had a sound of its own, and Dolby's own settings were left for the Mastering Console to add.

### What is new
- **Made from: each piece's immersive mix** (the Atmos tab's new first choice). The file holds what feeds the mix's encoder bus:
  - **one 7.1.2 bed** (ten channels, always) - every source that is "in the bed", and the bed speakers of every surround bus;
  - **every object** - a mono source is one, a stereo source two (left and right) - as its **own channel of sound**, as it leaves its
    fader, with **where it is**: a new position in the file whenever its panner has moved (its 3D position lanes, its channel's pan),
    20 ms apart at the closest; its size as the object's size;
  - a surround bus's speakers that the bed has no place for (the wides, the top fronts and rears) as fixed objects, as before.
  The encoder bus's own fader and mute are in it. Its plug-ins are not, nor is a plug-in on an output into it (they work on the speaker
  channels), nor an object's Centre setting (Dolby's objects have none): the box at the end says so when there is one.
  "The ticked surround buses" is still there, as it was; a project that had buses ticked opens with that choice.
- **Dolby's settings in the file** (a tick box, on): the binaural render mode of every bed channel and object, the 5.1 and stereo
  downmixes, the trims and balances - the mix's Dolby page and the objects' own modes - in Dolby's own metadata chunk (dbmd).
- **The loudness and true peak of each file's 5.1 re-render**, measured as it is written and shown in the box at the end, with a
  warning when a file is louder than -18 LKFS or its true peak higher than -1 dBTP (what Apple and Dolby ask).
- **For the chosen piece** (choose it in the list): its **level in the Atmos file**, and **silence before** and **silence after**.
- **A true-peak limiter** (a tick box and a ceiling, -1.0 dBTP to start with): one gain for every channel of the file, worked out on
  the 5.1 re-render, so the re-render never passes the ceiling. The box says by how much it turned each piece down at most.
- **A stereo preview** (a tick box): beside each Atmos file, "... (Atmos stereo preview).wav" - the file's re-render brought down to
  stereo by the mix's own downmix settings, the same length to the sample.
- **The silence before and after is the Virtual Master's too**: the piece's stereo file (and its stems) gets the same number of samples
  of silence, so **the stereo file and the Atmos file of a piece are the same length to the sample**, whatever is set. Not the CD: the
  DDP keeps its own gaps, and a listening copy has none.

### What it is not, and what must be checked on your side
- **Dolby's metadata chunk is not published by Dolby.** fermata writes it from what is public: the chunk's frame and its Dolby Digital
  Plus part from EBU Tech 3285 Supplement 6, the two Atmos parts as the open-source MediaInfo reads them. A program that reads it as
  MediaInfo does finds every setting - **whether the Fiedler Mastering Console, Dolby's Renderer and Apple take it has not been tried**:
  nothing of theirs can be run here. If a file will not open there, untick "Write Dolby's settings" and export again (the file is then
  as 3.40.0's were, with real objects), and tell me what the program said.
- **The loudness is fermata's own measurement** of its own 5.1 re-render (BS.1770, the mix's 5.1 downmix, no trims). It should be
  close to Dolby's; the Mastering Console's figure is the one that counts.
- The limiter is a safety net for peaks, not a mastering limiter: it turns down for a few milliseconds and lets go over about 80 ms.
- 48 or 96 kHz only, 24-bit, as before. At most 118 objects and 128 channels: the export stops and says so if a mix has more.

### Also in this build
- **A plug-in's automation: the box of the point in your hand says the plug-in's own value.** Asked for on 29 December 2026: "it
  displays the value fine, then I click on the value and drag it and instead of showing me a figure in dB (I was editing gain value)
  it showed a decimal number (e.g. 0.501)". The small boxes beside the points asked the plug-in for its words ("+3.0 dB"); the bigger
  box of the point being dragged did not, and showed the setting as a number from 0 to 1. It asks the plug-in now, and the box grows
  to fit what the plug-in says. The same in the notice a lane's first point gives. (A plug-in that has no words for a setting still
  shows the number.)
- **The Noise window: making the picture no longer runs level with the playback.** Asked for on 29 December 2026: "almost EVERY
  single time the page turns with the music I get a digital click/dropout. It's not in the music, it's in the processing as if I stop
  and replay it, it's gone." When the page turns the window reads the next page from the render and works out its sharp picture on
  threads of its own - and those ran at the same priority as the rest of the program, where the fix tools' helpers have run one step
  below since 4.2.18 so that the playback comes first. They run one step below now: in the Noise window, in the ReTouch window, and
  wherever a sharp picture is made. **This is the likely cause, found by reading the code - not proven**: nothing can be heard here.
  If the clicks are still there: Picture... > untick "Sharp picture for what is in view" says whether the picture is the cause at all,
  and the log's "Timing (last 60 s)" lines say what was late (late blocks, driver xruns, or playback underruns).

### How it is built
- `src/core/DolbyMetadata.h` (new, no JUCE in its interface): `dbmd::build` / `dbmd::parse`.
- `src/core/AdmWriter.*`: `adm::Object` with its blocks; the `dbmd` chunk.
- `src/core/Project.*`: `Project::atmosLayout` - the one place that says which channel of the file is what.
- `src/core/AudioEngine.*`: the capture of what feeds the encoder bus, in an offline render that asks for it (`setOfflineFeeds`).
  Nothing of it exists while fermata plays or records.
- `src/core/Bounce.*`, `MasterRender.*`: the feeds file of a piece and its objects' moves.
- `src/core/MasterDef.*`, `MasterExport.*`: the new settings; `AtmosExportJob::executeFromMix`; the limiter (`atmoslimit`); the
  Virtual Master's silence.
- `src/ui/MasteringWindow.*`: the Atmos tab. `src/ui/EditWindow.cpp`: the dragged point's box.
- `src/core/SpectralPicture.h` (`picture::render`'s helpers), `src/ui/SpectralWindow.h` and `src/ui/SpecEditWindow.cpp` (the threads
  that ask for a sharp picture): `CoreReservation::lowerThisThread`.
- More: `docs/IMMERSIVE.md` ("Built in 4.5.0"), `docs/DEVELOPMENT-NOTES.md` (4.5.0).

### The tests
Two new sections in the core tests ("4.5.0 the immersive mix, build 3"):
- **Dolby's chunk**: every setting written comes back when the chunk is read (the tool and version, 24 frames a second, the two
  downmixes and phase 90, the trims of each layout with their balances, the binaural mode of every channel); its three segments have
  the sizes the chunk's rules give, each with its checksum, and a chunk with one byte changed is refused.
- **An ADM description with objects of their own**: the bed and the objects in the right tracks, an object's moves as blocks one
  after another with no gap, the first at 0; the limits (118 objects, a block outside the programme) refused with a reason.
- **The limiter**: on random peaks, never a gain above what a cell and its neighbours need; 1 where nothing is over the ceiling.
- **Where an object is in the 5.1 re-render**, by each of the four 5.1 downmixes.
- **The whole export of an immersive mix** - a mono spot as an object moving from the left wall to the right, a stereo pair in the
  bed, an ambience through a 7.1.4 Int Bus, the encoder bus at -6 dB: the file has 15 channels (the bed, the spot, the bus's four
  tops as fixed objects named for their speakers); **the samples in the file** are the pair on the bed's L and R at the level the
  faders give, the spot alone on its own channel at its fader's level (not panned), the ambience on its top speaker's channel and
  nowhere else; the spot's blocks in the description run from x = -1 to x = +1 in order; Dolby's chunk holds the mix's settings and
  the modes of all 15 channels; the loudness and true peak come back, and nothing was limited.
- **The same piece 12 dB up, with 0.25 s before and 0.5 s after, the limiter at -6 dBTP, a stereo preview and no Dolby chunk**: the
  file is longer by exactly 12,000 + 24,000 samples; it is silent there; the re-render's true peak is at the ceiling (within 0.05 dB)
  and the box says by how much it was turned down; bed and object got the same gain; the object's moves begin after the silence; the
  preview is stereo, 24-bit, **the same length to the sample**, silent in the silence; no chunk in the file.
- **The Virtual Master's file of that piece is the same length as its Atmos file, to the sample**, with the same silence; a listening
  copy has none.
- **Saved and read back**: the piece's level and silence and the tab's choices; a project file from 3.40.0 - 4.4.0 with buses ticked
  still writes those buses; the older Atmos tests (the ticked buses) pass unchanged with that choice.

### Checked here
**The six pre-delivery checks, in full** (last run on 4.2.40; all six pass):
1. The compatibility check: passes.
2. fermata:Live's check: passes.
3. The check for Windows: passes.
4. The tool checks of fermata:Live (its recorder under the thread checker and the real-time check): 0 reports.
5. The sandbox script (the small test programs): all pass.
6. The syntax of all 50 files of the two programs' windows: clean.

And the long ones:
- The core tests: **all pass** (the plain build), and under the address and undefined-behaviour checkers: all pass,
  **0 memory reports**. The undefined-behaviour checker said two things, both in the same line of JUCE's own code and not in fermata's
  (JUCE copies an empty block of bytes onto an empty one - nothing is copied, nothing can go wrong); that line is now on the check's list
  of JUCE's known quirks, and the run with it there is the next build's. The stress,
  time-format, remote-hub and both ReHarmoniSer test programs under the same checkers: 0 reports.
- **The real-time check** (nothing inside the engine's audio callback may allocate, lock, sleep or touch a file): 0 reports - the
  capture of the encoder bus's feeds is not in the callback at all.
- **A long session** (2 simulated hours: 44 takes, 116 automatic saves, 14,206 undo steps): passes, memory steady.
- The readers' fuzz test (13 targets, 60 s each, 4,440,798 inputs): nothing found. The key map: passes.
- Off-screen, 1920 x 1080: **214 windows, 3 problems - the same three as before** (the "Find other versions" status line). The first
  run found two more, both the Atmos tab's new limiter tick box (3 dots too narrow for its words): widened, and the mastering window's
  25 pictures run again - 0 problems. The Atmos tab's picture looked at: everything in view at 1360 x 736, nothing cut.
- The pictures against 4.4.0's: only the Atmos tab differs by this build; the rest by times, dates, the folder's name and background
  work caught at another moment.
- **One thing the checks found in themselves**: the compiler was killed for memory while building the core tests for the address
  checker (the test file has grown past what 8 GB allows with full debug information). The check script now builds the test programs
  with line numbers only (`tools/tool-checks.sh`); a report still names the function, file and line.

**Not checked here, and why:**
- **Nothing of Dolby's or Apple's could be run**: whether the Fiedler Mastering Console, Dolby's Renderer or Apple's delivery take the
  files - above all Dolby's metadata chunk - is for the first file you open there to say. The tick box "Write Dolby's settings into
  the file" leaves the chunk out if a tool refuses it.
- **Nothing was listened to**: the files' samples are checked against the mix's faders and panners, not by ear.
- The loudness and true-peak figures are fermata's own, of its own 5.1 re-render: not compared with Dolby's meter.
- A file over 4 GB (RF64) with objects was not written here (the 3.40.0 test of the RF64 path still passes; the objects change
  nothing in it).
- The clicks at the Noise window's page turns: the change is by reading the code and the log, not by hearing it (see above).
- Nothing could be run on Windows.

## 4.4.0
Built 29 December 2026 (the conversation for both programs; built with Claude Fable). **The immersive mix, the second of three builds:
headphones, and Dolby's own settings.** The mix can be heard on headphones through fermata's own binaural render; every object has its
binaural render mode (Off / Near / Mid / Far) and so has every channel of the bed; and the downmixes and trims of the Dolby Atmos Renderer
are there, kept with the mix and heard in the smaller layouts. The file with real objects, and these settings written into it, is the
next build (`docs/IMMERSIVE.md`).

Asked for on 29 December 2026: "We should also be able to switch between speaker sets, including headphones, binaural, stereo etc...
Could you research all of the settings that Dolby Atmos needs and try building a package for it." And: "Ultimately, I want this to match
AS CLOSELY the real thing, but I understand I will always need to import into the Fiedler Mastering Console to check".

**How it was (4.3.0).** The encoder bus could be heard in the room's layout, a smaller one, or stereo - a plain fold-down. There was no
headphone render, no binaural mode anywhere, and none of Dolby's downmix or trim settings.

### What is new
- **Heard as: Headphones (binaural)** - the last choice in the encoder bus's "heard as" box and in the room view. The room is heard on
  headphones: each of its speakers is a speaker round your head, heard through a model of a head (the far ear later and duller, a speaker
  behind a little duller, one overhead a little brighter), with a little room round it. It plays on the room's **left and right outputs**;
  the other speakers are silent meanwhile. It adds no delay.
  - The bus goes on mixing for the room underneath: its meters are still the room's speakers, and a bounce of it is still the room's mix.
  - The bus's own fader and mute work on the headphones; **plug-ins on the encoder bus are not heard on headphones** (they work on the
    speaker channels) - and will not be in the Dolby file either, which is made from what feeds the bus.
  - For the most detail on headphones make the room 9.1.6 (right-click the encoder bus's name): the headphone render has the room's
    speakers, no more.
- **An object's binaural render mode** - Off, Near, Mid, Far: a row of four keys in its panner ("On headphones"), and a click on the
  object in the room view's list. How far away it is heard on headphones: more of the room the farther; Off is no head at all - plain
  left and right. Mid is Dolby's default. It is heard at once on headphones (no click: the change is crossfaded), is saved with the
  mix, and goes into the file with the object in the next build. Dolby's renderer cannot automate it, so there is no lane for it.
- **Dolby settings** - a second page in the room view (the keys Room | Dolby settings):
  - **The bed's binaural render modes**, one for each of its ten channels (the LFE has none), with three starting points: All Mid, All
    Off, and "Near front, Mid sides, Far behind and above". Everything in the bed, and every surround bus that feeds the encoder bus, is
    heard through them, speaker by speaker.
  - **The downmixes.** To 5.1 and 5.1.x: Lo/Ro (Dolby's default), Dolby Pro Logic IIx, Direct render, Direct render with room balance.
    From 5.1 to stereo: Lo/Ro (default), Lt/Rt (Dolby Pro Logic II), the same with phase 90.
  - **The trims** of each layout that has them - 2.0 Direct, 5.1 and 2.0, 5.1.2, 5.1.4, 7.1: Automatic (default) or Manual, and by hand
    Surround (0 to -9 dB), Height (0 to -12 dB) and the two front / back balances (overhead, ear level).
- **What of that is heard here** (and it says so at the foot of the page):
  - the downmixes, when the mix is heard as 5.1, 5.1.4 or stereo. **Stereo and 5.1 now go Dolby's way**: an object is made for 7.1
    first, side and rear surrounds are added together for 5.1, and stereo is made from that 5.1 (so a sound in the surrounds is 3 dB
    down in stereo, where 4.3.0 put it on the left or right speaker at full level). "Direct render" is what 4.3.0 did in 5.1;
  - the Surround and Height trims set by hand, heard as 5.1, 5.1.4, 7.1 or stereo: an object by where it is (nothing at the front wall,
    all of the surround trim from the middle of the room back, the height trim overhead), a bed source and a surround bus by their
    speakers;
  - the bed's and the objects' binaural modes, heard as Headphones.
- **Not heard here, kept for the file**: Automatic trims (the Dolby renderer's own values, which Dolby does not publish - fermata
  applies none), the two front / back balances (their law is not published either), and the quarter-wave turn of "phase 90" (heard as
  the plain Lt/Rt).

### What it is not
- **fermata's headphone render is not Dolby's, and not Apple's.** Theirs are their makers' own - measured ears, their own rooms - and
  cannot be had. This one is a guide: where things are, and how Off / Near / Mid / Far differ from each other. What a mix sounds like
  on AirPods or through Dolby's renderer has to be checked there (the Fiedler Mastering Console, as now). Apple's Spatial Audio does not
  use the Near / Mid / Far settings at all; Dolby's own headphone render does.
- The trims by hand follow Dolby's published description (surround by depth, height by height, in between a mix of the two), not
  Dolby's code: close, not certified.

### How it is built
- `src/core/Binaural.h` (new, no JUCE): `binaural::Renderer` - per virtual speaker and distance a delay line (the far ear: Woodworth's
  path round a sphere), a one-pole head shadow per ear (Brown and Duda), a shelf for "behind" and a peak for "above"; per distance a
  room (six first echoes a side, a four-line tail). `prepare` allocates, `process` does not.
- `src/core/Immersive.h`: `DolbySettings` (`Trim`, the downmix choices, the bed's modes), `downmixMatrix`, `trimDb` / `trimGain`,
  `panPath` and `busPath` under the settings, `kMonitorBinaural`, `monitorCodes`, `binauralSpeakers`, `bedRoomModes`.
- `src/core/Mixer.h`: `SendState::binMode`, `MixerState::dolby`. `src/core/Project.cpp`: saved with the immersive mix (`dolby`, a
  send's `binaural`, a bus's `monitor: "binaural"`).
- `src/core/AudioEngine.*`: `Node::phones` (`Headphones`) - everything sent to the encoder bus is gathered once more by binaural mode
  beside the bus's own mix, rendered after the bus's fader, delayed like the speaker outputs, and played on the room's left and right
  outputs; `SendPlan::trim...`, `roomBalance`, `binObject`.
- `src/ui/ImmersiveUi.h`: the panner's "On headphones" row, `DolbySettingsPanel`, the room view's two pages and its list's click.
- `tools/fit-check`: two more scenes (the Dolby page, the mix heard on headphones).

### The tests
- **The settings and the sums** (`tests/core_test.cpp`, "4.4.0 the immersive mix, build 2"): Dolby's defaults; at the defaults every
  channel layout is folded exactly as 4.3.0 folded it; the Pro Logic IIx and Lt/Rt numbers; the trims by depth and height, and a
  speaker's own; which layouts have trims; what an object is panned in under each downmix; the monitor choices with headphones last;
  the bed's modes speaker by speaker in a 5.1, a 7.1.4 and a 9.1.6 room.
- **The headphone render**, at 44.1, 48, 96 and 192 kHz, at each distance: a speaker on the left is at least 9 dB louder in the left
  ear (and the mirror); the centre is the same in both ears within half a dB, and about as loud as it went in; the LFE is exactly alike
  in both ears; the room after the sound has stopped grows from Near to Mid to Far; a click reaches the nearer ear at once and the other
  between 0.5 and 0.75 ms later; Off comes out untouched; the same output whatever the block sizes; silence in gives silence out.
- **Through the engine** (a 7.1.4 room, 16 outputs): on headphones only the room's left and right outputs play; the bus's meters are
  still the room's; an object at the left wall is much louder in the left ear; Off is its plain stereo fold, sample for sample; the
  bus's fader and mute; Far differs from Mid; a bed source follows the bed's modes (all Off: plain left and right; its own mode means
  nothing there); a 7.1.4 Int Bus is heard the same way; back on the speakers as it was. Then Dolby's settings, speaker by speaker:
  Lo/Ro, Pro Logic IIx, Lt/Rt, Direct render, room balance; the trims by hand on an object as it moves (no new plan), on a bed source,
  on a surround bus, in stereo and in 7.1; automatic: none; the room's own layout: none.
- **Saved**: nothing written while everything is at Dolby's defaults; every setting, the object's mode and the headphones choice
  written with the immersive mix and read back exactly; the stereo mix knows none of it; the settings wait while the stereo mix is
  loaded; a render copy has them; removing the immersive mix removes them; a file with nonsense in those keys reads as the defaults.
- **Off-screen** (`tools/fit-check`): two new scenes after the four of 4.3.0 - the room window's page of Dolby's settings, and the
  panner with its "On headphones" row while the mix is heard as Headphones. The log says what the project holds.

### Checked here
- The core tests: **all pass** (the plain build), and under the address and undefined-behaviour checkers (the core tests and the
  stress test): all pass, **0 reports**.
- **The real-time check** (nothing inside the engine's audio callback may allocate, lock, sleep or touch a file - it matters here,
  because the headphone render runs in that callback): the core tests and the stress test, **0 reports**.
- The compatibility check: passes. fermata:Live's check: passes, first run (the timing test that failed once on 4.3.0 passed). The check
  for Windows: passes (one word was renamed before it ran: `far` in the head model, a word Windows' headers take away). The readers' fuzz
  test (13 targets, 60 s each, 3,183,914 inputs): nothing found. The syntax of all 50 files of the two programs' windows: clean. The whole
  of fermata compiled for the off-screen check: 0 errors.
- Off-screen, 1920 x 1080: **214 windows, 3 problems - the same three as 4.2.40 and 4.3.0** (the "Find other versions" status line).
  The new scenes: "the page of Dolby's settings: shown", "heard as Headphones (binaural); in the saved project as "binaural": yes";
  their pictures looked at (the page with the bed's ten boxes, the two downmixes and the trims; the panner's row of Off / Near / Mid /
  Far; the room's list saying "object - Mid"; the encoder strip's box saying Headphones).
- The pictures against 4.3.0's: the panner is 26 dots taller (its new row). Every other difference is a time of day, a date, the name
  of the folder the check ran in, or background work caught at another moment (the other-versions search, the De-hum picture) - nothing
  in a window this build touches.

**Not checked here, and why:**
- **Nothing could be listened to.** The headphone render is tested for what can be counted - which ear, how much, how late, how long
  the room rings - not for how convincing it sounds. It may well want its numbers changed after you have heard it: say what is wrong
  (too roomy, too dull behind, heights not above) and they are a line each in `Binaural.h`.
- Against Dolby's own renderer: nothing here could be compared with it. The downmix numbers are Dolby's published ones; the trims'
  law is from a published description of Dolby's renderer, not from Dolby.
- The carry-over of the headphone render from one mixer plan to the next (a fader moved, a send added while it plays) happens only
  with a real audio device running: the tests cannot reach it. It uses the same swap every bus's delay line has used since 3.39.0.
- The key map's test was not run (no key changed). The six pre-delivery checks were not run as a set: they are run in full on the
  last of the three builds (as agreed). Of the six, the compatibility check, fermata:Live's check, the check for Windows and the syntax
  of the windows were run here; the long session, the tool checks of fermata:Live and the sandbox script were not.

## 4.3.0
Built 29 December 2026 (the conversation for both programs; built with Claude Fable). **The immersive mix: fermata's own Dolby Atmos mixing,
the first of three builds.** This one is the mix itself: an edit gets a second mix beside its stereo one, with a surround main output, 3D
panners that can be automated, a monitor switch and a view of the room. The next two bring headphones (binaural) and Dolby's own settings,
then the file with real objects and the Atmos tab. The plan, and what each build holds, is in `docs/IMMERSIVE.md`.

Asked for on 29 December 2026: "At the moment I get to the point where I have edited everything through a stereo bus (or mixer) and it will be
this point, when the edit is finalised and the stereo mix is basically approved, that I then approach the Atmos mix ... a button ... 'Generate
Immersive Mixer'. Perhaps the best place for that is in the Edit Window's mixer ... This button basically creates a 'New' mixer for that Edit
window. It's fed by the same tracks as the stereo version but the main out becomes not a stereo bus, but surround bus ... I'd like the mono,
stereo or multichannel tracks I already have to get 3D panners, all automatable like their stereo/mono counterparts. I'd like this panner to
look really top rate and I'd also like there to be a sort of master visualiser on the master bus ... that shows where each of the tracks is
sat ... We should also be able to switch between speaker sets". And, of what goes into the Dolby file: "only strips that go to the BUS with
the encoder plugin on it (the ext bus usually) are part of the dolby file ... Initially, stereo busses will STAY as stereo busses when the
surround mixer is built/generated, but the user will be able to click a button on each bus and say 'Convert to surround bus'"; "each strip or
channel should be an object or a bed, not both."

**How it was.** A bus was stereo or surround for the whole project, in every mixer alike; a surround Ext Bus could never be a mixer's main
output; an edit had one mix. Mixing for Dolby Atmos meant surround buses for everyone and the Dolby Atmos Composer as a plug-in (3.39.0),
and the panner into a surround bus was a small top view with four sliders that no automation could move.

### What is new
- **Generate Immersive Mixer** - a key in the top bar of every edit's mixer. It asks for the room (5.1 to 9.1.6: the speakers the mix is
  made on) and makes the edit's **immersive mix** from its stereo mix: the same strips, levels, sends, plug-ins and automation. The mixer's
  main output becomes a surround bus of that format - the **encoder bus**. A stereo strip lands on left and right, a mono one where its pan
  has it, so the new mix starts out sounding like the stereo one, on the front speakers.
- **Stereo | Immersive** - once an edit has both, the key becomes a switch. The mixer holds one of the two mixes at a time; the other rests
  beside it, whole. **Nothing done to the immersive mix can change the stereo one**: the levels, the routing, every plug-in's settings and
  the automation are each mix's own. Switching starts the mixer's plug-ins again (it takes as long as opening the mixer does). Right-click
  the switch to remove the immersive mix.
- **Stereo deliverables are always the stereo mix.** The Virtual Master, the DDP, a listening copy and the sound for a video edit go
  through each edit's stereo mix whichever is loaded. A bounce (the Bounce window) is of what is loaded: what you hear.
- **What feeds the encoder bus is what the Dolby file will hold.** A strip whose output goes to it (Main, or the bus by name) is there on
  its own; a strip that goes through an Int Bus is part of that bus, and only the bus is there - a stereo bus as a stereo source, a 7.1.4
  bus as a 7.1.4.
- **Object or bed**, for each of those sources (a switch in its panner): an object is placed for whatever speakers are playing; a bed
  source is mixed into a 7.1.2 bed, as the file will have it - so it is heard as it will be.
- **The 3D panner** - on the round key of any output or send that goes into a surround bus (it replaces the old panner everywhere). Two
  views of the room, from above and from behind, each with the speakers lit by how much of the sound they get; drag the sound in either,
  or turn the wheel for height. Size, centre, width (a stereo source), and left-right following the channel's own pan or not.
- **Its position is automation**: in the edit window a row's menu has **3D position** - left-right, back-front, height, size - for tracks
  and Int Buses, drawn like any other lane. The dot in the panner and the ball in the room view move with it as it plays.
- **Heard as** - on the encoder bus's strip, where its Main out tick was: the room's own layout, any smaller one the room can play, or
  stereo. An object is placed for the layout chosen, as a player with those speakers would place it; a bed and a surround bus are folded
  down to it. The mix itself does not change.
- **The room view** (the Room key): the room in three dimensions - drag to turn it. Every source that feeds the encoder bus is there under
  its name and colour: objects as balls, bed sources as diamonds, a surround bus as rings on its speakers; each glows with its level, and
  the speakers light with what they are playing. Beside it the list of sources, and how many objects that makes of Dolby's 118.
- **Convert to surround bus** - right-click an Int Bus's name in an immersive mix. The bus becomes a surround bus in that mix alone (it
  stays stereo in the stereo mix and in every other mixer). Its plug-ins keep their settings and are started in the new layout; the status
  line names any that cannot run in it (those carry on in stereo, on the left and right of the bus).

### What it does not do yet
- Headphones (binaural), the binaural mode of each source, the trims and downmixes: the next build.
- The Atmos tab still writes its file from surround buses of the project, as 3.40.0 did. Objects with their moving positions, Dolby's own
  settings in the file, loudness and the tab's own levels and limiter: the build after.
- A frozen version of an edit is of its **stereo** mix (its levels, plug-ins and automation), whichever mix was loaded when it was
  frozen, and a version's mixer cannot be shown while the immersive mix is loaded: versions are for comparing stereo mixes.

### How it is built
- **One mixer, two mixes.** `MixerState::immersive` says which the mixer holds; `MixerState::restingMix` is the other, as data
  (`Project::wholeMix`: strips, buses with their outputs and formats, VCAs, plug-ins with their settings). `Project::generateImmersiveMix`,
  `setImmersive`, `removeImmersiveMix`. The edit's automation is swapped with it (`EditDef::lanes` / `restingLanes`).
- **A bus's format is the mixer's own** in an immersive mix (`BusState::fmt`, `Project::busFormat (mixer, id)`); the engine, the slot
  layouts and the mixer window all ask through that.
- **The engine**: an immersive mix's main output may be a surround bus; sources into it are panned for the layout that is heard
  (`BusState::monitor`, `src/core/Immersive.h`) and placed on the room's speakers; a bed source goes through a 7.1.2 bed. The talkback and
  a cue mixer that follows get the encoder bus's stereo fold.
- **In the files** the stereo mix is always where a mix always was, the immersive one beside it (`immersiveMix`, `immersiveLanes`), so an
  older fermata and fermata:Live read the stereo mix as before. **An older fermata that saves the project drops the immersive mix** - it
  cannot keep what it does not know (COMPATIBILITY.md).
- New: `src/core/Immersive.h`, `src/ui/ImmersiveUi.h`, `docs/IMMERSIVE.md`. The old panner (`SurroundPanner`) is gone.

### The tests
- **Part 1** (`tests/core_test.cpp`, "4.3.0 the immersive mix (part 1)"): which layouts each room can play and where each is heard in it;
  through the engine - an object, a bed source and a surround bus into the encoder bus, in the room's layout, in 5.1, in 7.1 and in
  stereo, every output checked; a second mixer of the same project keeps its stereo buses; the plug-in layouts each mixer asks for.
- **Part 2** ("part 2"): the immersive mix made from the stereo one; worked on (a level, a position, the bed switch, a lane of its own, a
  bus converted); saved and read back in both states; read as an older fermata would read it; a render copy asked for either mix; the
  swap there and back, exact; undo and redo across a swap never touching the automation of the mix that rests; the mix removed.
- **A bounce** (in part 2): of the encoder bus with the immersive mix loaded - a 12-channel file named "(7.1.4)", the spot on the right
  speaker channel and nowhere else; asked for the stereo mix instead - a 2-channel file with no format in its name.
- **Off-screen** (`tools/fit-check`): four new scenes, last in the run - the mix made from the check project's edit, its mixer with the
  encoder strip, the room view, the 3D panner, the stereo mix loaded again. Each says in the log what the project holds.

### Checked here
- The core tests: **all pass** (the plain build), and under the address and undefined-behaviour checkers: all pass, **0 reports** (the
  stress, time-format, remote-hub and ReHarmoniSer tests too).
- **The check for Windows found one thing, and it is put right**: a variable in the room view was called `near`, a word Windows' own
  headers turn into nothing - the build on GitHub would have stopped there. Renamed; the check passes.
- The compatibility check: passes. The readers' fuzz test (13 targets, 60 s each): nothing found. The key map: passes. The syntax of all
  50 files of the two programs' windows: clean. The whole of fermata compiled for the off-screen check: 0 errors.
- fermata:Live's check: one timing test of the recorder's drives ("a dropped drive is not taken on again ...") **failed on the first run
  and passed on the second**, with nothing changed between; nothing of that code is touched by this build (in `src/live` only the version
  number changed), and it had passed in every run of 4.2.40. Said here because it happened.
- Off-screen, 1920 x 1080: **208 windows, 3 problems - the same three as 4.2.40** (the "Find other versions" status line), and the report
  of the 204 older windows word for word 4.2.40's. The four new scenes: "made: yes", "the mixer holds its immersive mix: yes; encoder bus:
  Main, 7.1.4", "stereo mix loaded again: yes; the immersive one rests: yes"; their pictures looked at (the mixer's Stereo | Immersive |
  Room keys and its 12-meter encoder strip, the room view with the whole room in it, the panner's two views).
- The pictures against 4.2.40's (run again today with the 4.2.40 program, and 4.3.0 run twice): of the 148 that come out the same from
  run to run, the only ones that differ in both 4.3.0 runs are the two of an edit's mixer - they have the new key. (The main window's
  differs by its free-disk-space figure; three take-window pictures differed in one 4.3.0 run and not in the other.)

**Not checked here, and why:**
- Nothing could be run on Windows, so nothing was heard: the numbers the engine puts on each speaker are checked, not the sound.
- A real surround plug-in was not loaded: converting a bus re-prepares its plug-ins through the same code 3.39.0 uses for a bus whose
  format changes, which the tests exercise with test plug-ins only.
- The swap's time with a full mixer of real plug-ins is not known: it starts each of them again.
- The six pre-delivery checks were not run as a set on this build: they will be run in full on the last of the three builds (as agreed
  for this run of builds). Of the six, the compatibility check, fermata:Live's check, the check for Windows and the syntax of the windows
  were run here (above); the long session, the tool checks of fermata:Live and the sandbox script were not.

## 4.2.40
Built 24 December 2026 (the conversation for both programs; built with Claude Fable). The ninth and last part of the check of the whole
program: clean-up.

Asked for on 24 December 2026: "Carry on"

**How it was.** The check of the whole program was asked for on 21 December ("... a really in-depth check of the code to see a few
things: And left over old code that is no longer used that can be gotten rid of. Any potential errors or things that will cause
conflicts, crashes, hangs or similar should be straightened out. Any slimlining of useful code ..."). Parts 1 to 7 (4.2.32 to 4.2.38)
looked for the errors, part 8 (4.2.39) for what is slow. This part is the first of the three things asked for: old code that nothing
uses any more, and the same code standing in two places. The plan's rule for it (`docs/CODE-SWEEP-BRIEF.md`, area I): nothing the
program does may change at all.

**How it was looked for.** Not by reading alone. Both programs were built here with every routine kept apart, and the linker was asked
which of them the finished program does not contain: those nothing reaches. The sources were compiled a second time so that every
routine written in them is kept, used or not, and the two lists compared: what is written and never used. Every name in the sources
was counted (one that appears once is defined and never used); every setting that is written was matched with a place that reads
it; and every block of code was compared with every other, to find the ones that are the same twice. Each thing found was then
looked up by hand in all the code - also in the parts that are only built on Windows, which this machine's build does not see - and
in the tests and the tools, before it was touched.

### What was taken out (nothing used it)
- **Left from things that are gone.** The window that drew coloured borders round the whole screen for talkback (the borders went
  long ago; the window's code and its place in the program were still there). The bar for dragging two areas of the main window
  apart. The remote control's old way of switching the coloured waveforms (its button has gone another way since 4.2.23), and the
  Trim window's old way of asking for a piece to be played by its number (since 4.2.24 it hands over the piece itself). The
  writing of a waveform's outline on the calling thread (since 4.2.8 it is written in the background). A setting written at every
  export - the folder of the last export - that nothing has read for a long time.
- **The Trim window's first way of not filling the undo history** (4.2.19: small changes went into the edit at once, marked "no
  step yet"). Since 4.2.24 the Trim window works on a copy of its own and writes it back in one go, and nothing in the program has
  marked a change that way since - only the test written for it still did. The two routines, the mark and the timer that went
  with them are out, and so is that test (the tests of what the Trim window does now - its copy, its own undo, Write back - stay).
- **Small routines nothing calls**, in fermata: two that put the Ctrl / Alt / Shift box's lines into one text, a width the three
  recording lamps "would like" and one for the take-matching lamp, a look-up of a mixer strip in the edit window, which channels are
  ticked and which hums are listed in two panels of the ReTouch window, the state of the time read-out, the main window as the
  window-placing code knows it, a size of the video lane, and seven more of that kind in the audio code (the largest input a
  rate converter can ask for, the two rates of the rate bridge, the cores set aside as they were asked for, a disc layout's length in
  seconds, the factor of the true-peak meter, a spare limit in the file formats).
- **Small routines only their own tests called**: the point of a volume change nearest a place (the edit window has its own),
  "delete every render", the shuttle's speed as a text, a bar mark as a text. Each went with the one or two lines that tested it.
- **In fermata:Live**: where a session's waveform ends and how coarse its overview is, the playback stream's rate and its count of
  drop-outs (kept up to date and never asked for), the port of the link to the recorder, the last mix command, a field of the
  second seat's key strokes, a name for files that no file was named by, and ten one-line questions nothing asks ("is it
  connected", "is it listening", "is it open", a take's "still recording", and the like - the values behind them are all still
  used where they are needed).
- Two places in the ReHarmoniSer chose between a text and the same text.

### The same code twice, now once
- **Ctrl+Z and Ctrl+Y** were the same thirty lines twice, word for word but for which pile a step is taken from and which it goes
  onto - every change to one had to be made to the other by hand. One body now. That the two were identical, and that the one
  body is that body, was checked by program before it was changed; the undo tests (among them 200 runs of 25 operations on an
  edit, each undone and redone all the way) pass as before.
- **The mixer's two label looks** (the small sunk read-out, the tiny caption) stood in the mixer and again in the low-cut panel.
- **Where a take's bars should be searched** stood in the versions window and again in the search it shares with the take window.
- **fermata:Live's big black time display** was written out in the Primary's take window and again in the Fixer's, and the time
  text under it likewise.
- Each pair was compared by program first (the same but for names), and the windows were photographed before and after
  (below).

### Seen and left - with reasons
- **The Noise-mode window and the ReTouch window share some twenty blocks of code** (the largest is the layout of the tabs' controls),
  each written into its own window. Making them one means giving the two windows a common part: a rebuilding of two of the
  largest files, of the kind the plan says to ask about first - like splitting `FixTools.cpp`, which was not done either. Say
  the word and it is a build of its own.
- The edit window and the take window have a handful of twin routines (scrolling to a time, the lasso's rectangle, the redraw
  after waveforms arrive); fermata's and fermata:Live's main windows draw their strips alike. Two classes each time, not a helper.
- **fermata:Live: a merged take's event is read in two places** (the Primary and the recorder window), by the same dozen lines.
  No test reaches either, and the plan's rule here is "only where tests cover it": left, and noted as worth one shared routine
  with a test of its own.
- Routines only the tests use were kept where the tests need them to do their work (a save under another name, waiting for the
  pre-roll memory, the text form of a window, a few counters).
- The names with `rx` in them that now mean "a linked program" stay, as the plan says.

### The tests
- No new tests: nothing new can happen. Out of the tests went five lines with the four small routines only they called, and the
  one test of the Trim window's old "no step yet" mark.

### Checked here
- **Both programs compiled whole, twice** (once plainly, once with the off-screen check in them): fermata's 58 files and
  fermata:Live's 45, with no error. That is the first test of a clean-up: a routine taken out that something still called stops
  the build. It did, once - one of the two video lane sizes was in use in the edit window, and was put back.
- **The audio core rebuilt whole and its tests:** ALL TESTS PASSED.
- **The same tests under the memory-error checker** (reads and writes outside a block, use after free, leaks, undefined
  behaviour): the core tests, the stress test, the time formats, the remote control's hub and the ReHarmoniSer's two test
  programs - 0 reports in each.
- **The readers of files from outside, fed broken files:** 13 targets, 5,126,032 inputs, nothing found.
- **Every window photographed in 4.2.39 and in this build** (the off-screen program, a 1920 x 1080 screen): fermata's 199 windows
  and dialogs, 207 pictures. 150 of them are the same to the dot whenever the same program is run twice; all 150 are the same to
  the dot in this build - the mixer (the label looks), the versions windows (where bars are searched) and the edit window
  among them. The other 57 differ between two runs of one and the same program (a folder's path in a label, a
  clock, waveforms still arriving); in this build they differ in the same places and nowhere else. The check's own report - which
  window fits, which label is cut - is word for word the same. fermata:Live's 13 windows and dialogs: all 13 pictures the same to
  the dot (the Primary's take window, with the big time displays, among them).
- **The six pre-delivery checks, all run in full now that the check of the whole program is finished** (as asked on 23 December):
  1. the compatibility check - passed; 2. fermata:Live's recorder tests - passed; 3. the Windows-only code compiled against
  stand-ins - OK; 4. fermata:Live's recorder under the memory, the thread and the audio-thread checkers - 0 reports in each;
  5. the whole set of test programs built and run from nothing (12 programs) - all passed; 6. the syntax of all 50 window files - clean.
- The key map tests passed. The long session test (two simulated hours: 41 takes, 106 automatic saves, 13,979 undo ticks)
  passed: no save failed, memory in the steady state grew by 0.19 MB.

**Not checked here, and why:**
- Nothing could be run on Windows. What was taken out was searched for in the Windows-only parts of the code by hand, and the
  check that compiles those parts against stand-ins passed; a routine used only from somewhere this search could not see would stop
  the Windows build with "not declared" at once, rather than change what the program does.
- The Fixer of fermata:Live is not among the windows the off-screen check opens, so its big time display - now the shared
  one - was compiled and compared as code (the two were the same but for the name), not photographed.
- The off-screen check shows two labels cut on its test project, in 4.2.39 and in this build alike: the status line of "Find
  other versions" when its text is at its longest, and an output's name in fermata:Live's mixer. Changing them would be a change
  in what the program shows, which this part may not make; they are noted for a later build.

## 4.2.39
Built 23 December 2026 (the conversation for both programs; built with Claude Fable). The eighth part of the check of the whole program:
snappiness and a long session.

Asked for on 23 December 2026: "Carry on"

**How it was.** Parts 1 to 7 (4.2.32 to 4.2.38) looked for what is wrong. This part, the eighth of the plan's nine areas
(`docs/CODE-SWEEP-BRIEF.md`), looks for what is slow: what the program's one message thread - the thread every click, key and
redraw waits for - pays on a big project, and whether anything grows or drifts as a session goes on. The plan's rule for it: measure
first, change only what measurably helps, and the result must be the same. So a project of the plan's size was built here (14 take
windows of 26 takes on 40 tracks, two edits of 400 pieces of 40 files, 5 mixers, automation, volume changes, real audio under every
waveform), the program was run on it off screen, and a profiler said where the time went: at opening, on a change, on Ctrl+Z, at
every redraw, on an automatic save, and with nothing happening at all.
All times below are from this machine's check build (Linux, a slower build than the one you run, drawing without a graphics card):
the proportions are what matter, not the milliseconds.

### What was found, most serious first
- **Ctrl+Z and Ctrl+Y on a big edit took five times as long as they need.** Before an edit is put back, fermata looks for two rare
  cases - a file that has gone from the disk since, a track that has been deleted since. For that it built two lists of every file
  of every piece (16,000 entries each, on an edit of 400 pieces of 40 files), at every undo and redo, and hardly ever looked
  anything up in them; and it asked the disk about each of the 16,000 files, though they are only a thousand different files. Now the
  lists are made at the first file that needs them, and the disk is asked once for each file. One Ctrl+Z and one Ctrl+Y of a small
  change on that edit: 70 - 114 ms before, 15 - 23 ms now (seven measurements of each). What comes back is the same (the tests
  for both rare cases pass, and a new one has several pieces sharing a lost file).
- **Drawing the playing line in an edit window cost four times what it needs.** While an edit plays, the thin strip the line leaves
  and the one it moves to are drawn again at every refresh of the screen. Two things were worked out for the WHOLE edit at each
  of those drawings, before a look at what was to be drawn. One: a number made from every piece and every file's path, to see
  whether the edit had changed since its volume changes of before 3.50.0 were last read - whether or not it has any. Two: the
  level lines - for every piece of the edit its changes, the areas over it, the row of each of its files and its level at its
  start and end, because a piece's line begins where the piece before left off. Now the first is asked only of an edit that has
  such old changes, and the second passes over the pieces that are not being drawn and fetches the levels they left from the
  piece before the first one that is. Each drawing of the line's strips, on the big edit: 5.7 ms before, 1.3 - 1.6 ms now. What is
  drawn is the same, to the dot: pictures of the window made by the program as it was and as it is - drawn whole, and drawn in
  73 strips - are identical files.
- **An edit with volume changes from before 3.50.0: every redraw after a change copied the whole edit once for each of them.** Each
  old change is read by trying it out on a copy of the edit. The copy - every piece, every file, every frozen version - was made
  afresh for each old change, each time the edit had changed. With a hundred or so such changes on the big edit, the redraw after
  a change took 110 ms, 72 ms of it this; now one copy serves them all, and the redraw takes 52 ms. Only edits whose volume
  changes were made before 10 November are affected; the boxes drawn are the same (compared on 120 random edits).
- **With nothing happening, the edit window counted its takes ten times a second.** The "26 Takes" in the line under the buttons was
  worked out again at every tick of the window's timer, twice - a list of 400 texts made and sorted each time. And twenty times a
  second the automation of every edit was summed up a byte at a time, to see whether it had changed. Together they were over half
  of everything the program's own code did while idle on the big project. The count is now kept until a piece's take changes; the
  sum goes a word at a time. With a take window, an edit window and a mixer open and nothing happening, the message thread
  executed 38 % fewer instructions; by the clock it used between 5.8 and 6.3 % of one processor core before and between 4.6
  and 5.8 % after (five samples and six; what remains is mostly drawing the meters and the once-a-second look at the
  versions strip, and on this machine the clock is a blunt measure of so little).
- **A change on an edit with a great deal of automation.** After every change each automation point finds its piece again, so that
  it stays on its audio. It did so by walking through all the pieces, for every point. The pieces are now sorted once per change.
  With 14,400 points on two edits of 400 pieces (far more than a person places by hand): 8 - 14 ms of every change before, under
  2 ms now. With a few hundred points it was a fraction of a millisecond already. The points end up where they did (5,251 points
  on 60 random edits compared with the old walk).

### Measured and left as it is
- **Opening** the big project: 392 ms (310 ms reading its window files, 19 ms checking the recordings, 62 ms for the audio engine
  and the undo history).
- **A change** (nothing to do with automation): 0.02 ms in the project itself; the windows that are open follow it in 3.5 - 4.2 ms; then
  they are redrawn - a take window with 88 waveforms on screen in 21 - 30 ms, an edit window with some 320 clips on screen in 45 - 65
  ms (waveforms 25 ms, file names 10 ms, edit points, level lines and automation 14 ms). Each of those is what its drawing costs
  per thing on screen; nothing in them grows with the size of the project behind the window.
- **The playing line in a take window**: 0.9 ms a drawing. Left. In an edit that still has old volume changes: 4.1 - 4.8 ms (it
  was 6.3 - 6.5), most of it the summing up of the whole edit, which such an edit still gets at every drawing - telling more cheaply that
  it has not changed is possible, but a box of an old change drawn a moment late is a new way to be wrong; left, and said here.
- **The undo history**: half a second after a change the step is made in 5 - 8 ms. Each step on the big edit holds 1.4 MB; the
  history is full at 30 steps and 41 MB, and stays there.
- **An automatic save**: what the message thread does for it (the copy the saving thread then writes) takes 4 - 7 ms. The whole
  save of the big edit after a change, on the saving thread: 100 - 120 ms. A profiler put a sixth of the saving thread's
  instructions in the search for the tracks a window's file uses (every text of the file looked up among the track ids); a
  version that skipped texts too long or too short to be an id was written, found the same, and made the save no faster by the
  clock - so it was taken out again. Play on the big edit is planned in 2 - 5 ms.
- **The files' names on the pieces**: a version that drew a name only when its own box was in the part being redrawn made the
  playing line no cheaper (a name cut away by the strip's edge costs almost nothing): taken out again.
- **Compressed waveforms** (the plan's lead: a power worked out for every column): 5 billionths of a second a value, 0.2 - 0.3 ms
  of a redraw. Left.
- **A long session with the windows open** (new: the off-screen check's "soak" - three minutes of changes, five a second in
  bursts, with Ctrl+Z and Ctrl+Y between, a take window, an edit window and a mixer open): the memory in use rises while the
  history fills, then stands still (127.4 MB half way, 127.7 MB at the end); the windows follow a change as fast at the
  end as in the middle (4.2 ms and 4.2 ms).
- **A long recording session** (the test of part 2: two simulated hours of takes with the meters, the undo tick, the automatic
  save and the second-drive copy running): 2.03 hours, 45 takes, 116 automatic saves (none failed), no overruns; with the project kept the same size the
  memory in use grew by 0.24 MB from the first quarter to the last, and nothing was left in any list. Passed, as in part 2.
- Seen and left: while two versions of an edit are being compared, the versions strip sums up both edits ten times a second
  (only then); the take window is redrawn after every change of the project, also one that is not its own (23 ms on the big
  project) - telling which changes it can ignore would need a list of everything it shows, and a redraw left out wrongly is
  worse than one too many; the names at the left of an edit window are worked through at every drawing of the line (0.4 ms);
  where a strip's edge cuts a waveform's outline, the one column of dots on the edge is a shade off what a whole redraw gives
  (it always was - found by the new check below, which allows for it).

### The tests
- Core tests, new section: the automation points against the old walk (60 random edits - pieces moved, cut, taken out, put back in
  another order, a point on no piece, two pieces with one id); the number that says "the automation is as it was" (43 single
  changes, each gives another number; what is not heard leaves it); the old volume changes read as areas, against a copy of the
  edit for each (120 random edits, 341 areas, 148 carried into later pieces); Ctrl+Z and Ctrl+Y on pieces that share a lost file
  (each keeps the file it plays now), and with a track deleted since.
- The off-screen check, three new scenes: "soak" (above; it says WRONG when the memory in use grows by more than 4 % in the second
  half, or a change is followed more than half again as slowly at the end), "line-cost" (what drawing the playing line costs in
  each window) and "strips-match" (an edit window's timeline drawn in strips 23 dots wide against one drawing of the whole: not
  a dot may differ inside a strip).
- A slow redraw of an edit window now says in the log which part was slow in six names where it had one ("edit points and the
  rest" is now edit points, volume changes, level lines, marks, automation lanes, names and flags).

### Checked here
- The core tests, plain (ALL TESTS PASSED) and under the memory and undefined-behaviour check: 0 reports, ALL TESTS PASSED; the
  stress test, the time formats, the Stream Deck hub and the ReHarmoniSer's tests under the same check: 0 reports each.
- The fuzz run of every reader (13 targets, a minute each, 5,027,126 damaged inputs): nothing found.
- The off-screen check on the small check project at 1920 x 1040: the edit window (as it opens, with level figures, fix joins, an
  overdub, a long fade, a gap join, the versions strip), a volume change's box, the take window, the Trim window, the versions
  finder, the mixer - 22 windows, 0 problems, every check in the log "as it should be"; and on the two big projects the new
  scenes: line-cost, strips-match (0 dots differ inside the strips), soak (as it should be).
- The pictures of the big edit's window from the program as it was (4.2.38 with only the measuring added) and as it is, whole
  and in strips, on both big projects: four pairs of identical files.
- The long recording session: passed (above).
- The syntax of all 50 window files, the Windows-only code, the key map tests, the compatibility check between the two programs,
  and fermata:Live's recorder tests against the changed core: all passed.

**Not checked here, and why:**
- Nothing could be run on Windows. The times are from a Linux build that draws without a graphics card; on your machine every one
  of them is smaller, and drawing goes through Windows' own renderer. What was changed is work that is not done at all any more,
  so it is saved on any machine - but by how much there was not measured.
- Nothing can play off screen (there is no audio device): the cost of the playing line was measured by asking for its two strips
  to be redrawn as playing does, not by playing.
- fermata:Live's own windows were not measured in this part (it shares the undo that was).
- The Trim window, the Exports window and the mixer were not profiled one by one: the mixer was open through every measurement
  above and did not show.
- The thread check was not run (nothing about threads changed).
- The six pre-delivery checks: once, in full, after the last part.

## 4.2.38
Built 23 December 2026 (the conversation for both programs; built with Claude Fable). The seventh part of the check of the whole program:
files and messages from outside.

Asked for on 23 December 2026: "Carry on. I just want you to do the checks AFTER the whole code sweep/check is done"

**How it was.** Parts 1 to 6 (4.2.32 to 4.2.37) covered the audio thread and playback, recording and saving, files that leave fermata
and come back, edit operations and undo, the mixers and routing, and mastering, bouncing and exports. This part is the seventh of the
plan's nine areas (`docs/CODE-SWEEP-BRIEF.md`): everything fermata reads that it did not write a moment ago - project and window
files, files from recorders and other programs, what the control surface, the Stream Deck, the preamps and (in fermata:Live) the
other stations send. Two rules are checked everywhere: bytes from outside become text only through fermata's own careful reader, and
nothing read from a file is used as a list or an object before it has been seen to be one. And every reader is run against tens of
thousands of damaged inputs (the fuzz test).
The six pre-delivery checks are not asked about any more: they are run once, in full, after the last part.

### What was found, most serious first
- **A file with a list where a mixer or a window should be ended the program when it was brought in.** Three readers asked "is this an
  object?" of what a file gave them, and the library answers yes for a list too - then wrote into it as though it had properties: a
  mixer file (`"mixer": []`), an edit's or take window's file (`"edit": []`, `"window": []`), and a project's backup opened on purpose
  when the backup file itself is a list. Each of those four files, a dozen characters long, took the program down (a null pointer).
  No file fermata writes looks like that; a damaged one, or one made by hand or by another program, can. They are refused with a
  message now, and the writing itself can no longer follow a null pointer anywhere in the project reader. Found by this build's own
  new test, on its first run under the memory check.
- **A mixer file made to do it could do the same another way.** Importing a mixer from another project exchanges that
  project's track and bus ids for this one's - in the file's text. An "id" written to match more than an id (the end of one text and
  the start of the next, with the mixer between them) took the whole mixer out of the file by that exchange; the file had been checked
  before the exchange, not after, and the reader then wrote into a mixer that was no longer there. No file fermata writes can do this,
  and a damaged one would have to be damaged very particularly - but a file from somebody else is exactly where the program must not be
  breakable. The file is looked at again after the exchange (a window file too) and refused; nothing in the project is changed.
- **fermata:Live: a playback station's samples were passed to the audio device as they came.** A sample that is no number at all (the
  result of a fault in a station's own mix) went straight to the outputs; and the samples were read in place out of the network
  packet, where they do not sit on the boundary a number must sit on. Each is now copied out, and one that is no number is silence.
  Nothing of this can reach a recording (the playback path never could).
- **Text from outside through the careful reader in four more places:** a mixer, edit or take-window file brought in from another
  project, a hot keys file somebody sends, and (fermata:Live) a station's name off the network. The first three were read by the
  library's own reader, which takes a file saved in the Windows code page - one byte for an e with an accent - for the wrong
  characters; the name was taken to be valid without a look.
- When a window file is brought in, the tracks it needs and the project has not got are added only once the file has been read and
  has a window in it (they were added first; no file was found that is refused after that point, so this changes nothing seen).

### Read closely and found sound
- **The two rules:** every place that turns a file or a message into text (58 of them were listed and looked at; most are fermata's
  own texts and files it wrote itself), and every place a value read from a file is used as a list - each asks first whether it is
  one, and how long.
- **The Stream Deck's commands** (every number clamped while it is still a number with a fraction, "not a number" moves nothing, an
  unknown command is nothing), **the control surface** (every strip and key number checked against what there is), **the external
  programs list** in the settings (a path that is no whole path is left out), **the Recovery folder's files** (a take's notes, a
  working mixer), **the hot keys file** (a key it does not know is kept for the program that does), and in fermata:Live **the
  playback stream's packets** (a packet that claims more than the largest there is closes the connection; the outputs a station asks
  for are checked on the audio thread itself) and **the control link's lines**.

### The tests
- **A new fuzz target, "files":** the mixer, edit and take-window files of a saved project with everything in it, each damaged in a
  few places and brought into a project that already has those windows (so every id is exchanged) or into an empty one - it must be
  refused with the project untouched, or taken in and the project still save and open - and a tempo map's file. 2,807 such files in
  its minute: nothing found.
- **The whole fuzz run**, all 13 targets (WAV headers, iXML, AAF, comment files, the control surface, the Stream Deck, project files,
  the preamps and ANEMAN, text, import names, timecode, the caches, and the new one), under the memory and undefined-behaviour check, a
  minute each: 3,964,835 damaged inputs, nothing found - no crash, no memory fault, no input that took too long.
- A core test of the mixer file above (first that the exchange really does take the mixer out, then that it is refused and nothing
  changed), of an edit's file in the Windows code page (its name arrives right), and of seven files that are no such thing.
- fermata:Live: a station that sends samples that are no numbers is heard as silence there and as it was sent everywhere else.

### Checked here
- **The core tests** on the finished code under the memory and undefined-behaviour check over the whole file: ALL TESTS PASSED, 0
  reports, 0 leaks; the stress, time-format, remote hub and ReHarmoniSer tests under the same check: nothing reported.
- **fermata:Live's recorder tests**, with the new one: passed.
- The syntax check of all 50 files of window code (clean), the Windows-code check (OK), the key-map tests and the compatibility check
  (passed).
- The changes were searched for names from your recordings, screenshots and logs: none.

**Not checked here, and why:**
- Nothing could be run on Windows.
- No window was opened for this build: the two changes in window code are which reader the hot keys file goes through and the
  question asked of a backup file before it is opened (both compiled; the key-map tests ran; the backup's reader has its core test).
- The thread check was not run for this build (fermata:Live's change is on the one thread that already wrote those samples).
- **Not fuzzed, only read:** the hot keys file, the tuning line and its settings, the Recovery folder's files, the external programs
  list, and fermata:Live's playback stream and control link - each is a few lines that ask before they use what they read. The video
  and PDF readers are Windows' own and cannot be run here.
- The six pre-delivery checks: after the last part, as you asked. (Four of them ran here anyway as this build's own gates.)

## 4.2.37
Built 23 December 2026 (the conversation for both programs; built with Claude Fable). The sixth part of the check of the whole program:
mastering, bouncing and exports.

Asked for on 23 December 2026: "Carry on"

**How it was.** Parts 1 to 5 (4.2.32 to 4.2.36) covered the audio thread and playback, recording and saving, files that leave fermata
and come back, edit operations and undo, and the mixers and routing. This part is the sixth of the plan's nine areas
(`docs/CODE-SWEEP-BRIEF.md`): the renders the Exports window keeps, the export itself (rates, loudness, levels, dither, formats, tags,
stems), the DDP, the listening copies, the bounce, the AAF and video exports - and above all what is left in your folder when an export
is cancelled or stopped by a fault: "always removed, never left half written".

### What was found, most serious first
- **Cancel during the last stage of an export left the file it was writing, half written, in your folder (on Windows).** The export
  keeps each file open until it has checked that every byte reached the disk - and took a cancelled or failed file away while it was
  still open, which Windows refuses. So a Cancel while "Writing 3 of 12" was shown, or a drive filling up at that moment, left that one
  file in the destination, cut short (the files finished before it were taken away properly). It cannot be seen here - Linux lets an
  open file be deleted, so the tests always passed. The file is closed first now.
- **The same with the WAV that goes with a CUE sheet, and worse:** it was written straight over the WAV of that name - emptied at once,
  so a Cancel lost the good one that was there - and then could not be taken away on Windows, leaving a file whose header says it holds
  nothing. It is written beside its place now and moved in only when it is whole: a Cancel or a full drive leaves the WAV that was there.
- **A DDP folder could be left with new descriptors beside the old image.** The new set is built beside the folder and moved in when it
  is whole (since 3.27.1) - but the moving in deleted the old files and moved the new ones one by one. With one file of the old set open
  in another program (a DDP player, a checker), that stopped half way: new DDPID / DDPMS / PQDESCR, the OLD IMAGE.DAT, no checksums. The
  export did report an error; the folder was still a set no one should send. Now the old set is moved aside first, the new one moved
  in, and only then the old one removed - if any file will not move, everything goes back and the message names the file. A file of
  your own in the DDP folder is not touched. The zip is put in place after the set, not before it.
- **An export that was cancelled at one particular moment could wait for an answer nobody would give.** When a piece cannot reach the
  loudness target under the ceiling, the export stops and asks. A Cancel - or the Exports window closing - in the instant before that
  question was put had its signal wiped: after a Cancel the question came up all the same; after the window closed, the program held
  for 15 seconds and then stopped the export's thread by force. The export now looks at Cancel once more before it waits.
- **A format that cannot be written with the chosen settings left an empty file** in the destination (Ogg Vorbis at 384 kHz, say: the
  export says so and stops - and the file it had just opened stayed, 0 bytes).
- **A Stems folder made by an export that was then cancelled stayed, empty.** It goes again (one that was there before, or holds
  anything, is left).
- **A listening copy could have been written with only part of its audio**, without a word, if reading the audio stopped short (a
  failing drive). It is all of the audio now, or no page and a message.
- Smaller: a normalised bounce that could not read back what it had just written left the final file it had begun.
- Found by the memory check while testing the above: when an Ogg or FLAC file is refused, the library fermata is built on (JUCE 8.0.9)
  loses the small object the file was to be written through - 51 bytes, each time. fermata takes it back now.

### Read closely and found sound
- **The Exports window's renders:** two per piece, the newest used and the one before it kept; a new render always replaces the
  OLDER one, which is moved aside first and put back if the new one cannot be moved in; an up-to-date render and its backup are never
  touched by a stems pass; a render that could not be stored is an error, not the old render used in silence; renders of deleted edits
  go; every unfinished file in the renders folder is removed whatever way a render ends.
- **The render itself (Bounce):** a refused write stops it and says so; each file is read back and its length checked; Cancel, a read
  fault and each of the "plug-in was not ready" restarts close their files before taking them away; finished files of earlier pieces
  are kept.
- **The export's stages:** sample-rate conversion with every write checked and the result's length checked; loudness measured per
  piece and per album; the peak levels; dither made by fermata itself (the same words whatever the file format's writer does); FLAC
  tags written beside the file and moved in; MP3 through LAME with Cancel stopping LAME; the work folder removed whatever way the
  export ends.
- **The AAF export** (written beside its place and moved in), the **video export** and the **Atmos export** (each closes its file
  before removing it), the listening copy's page (the same).
- Every other place in the program where a file is written through a stream and may then be removed or moved (16 of them) was looked
  at for the same fault: each closes the file first.

### The tests
- The new set of a DDP goes in whole or not at all: a test with a mover that fails where a file would be "open in another program" -
  once while the old files are moved aside, once while the new ones move in: each time the folder is exactly as it was (and a file of
  the person's own in it untouched), and nothing is left beside it. Without a fault: the new set in, an old file the new set has not
  got gone.
- A DDP written over the one that is there, with its zip: verified, the person's own file kept, nothing left beside the folder.
- The WAV for a CUE sheet: cancelled over an existing one - the existing one whole and readable, nothing else in the folder;
  cancelled where there was none - nothing there.
- An export in a format that cannot be written (Ogg at 384 kHz): the message, and nothing at all left in the destination.

### Checked here
- **The core tests**: ALL TESTS PASSED - plain (on the code before the last two small changes: the listening copy's check and the
  51 bytes) and, on the finished code, under the memory and undefined-behaviour check over the whole file: 0 reports, 0 leaks (the
  first run of it had one - the 51 bytes above - which is how they were found); the stress, time-format, remote hub and ReHarmoniSer
  tests under the same check: nothing reported.
- **The off-screen program at 1920 x 1040:** the Exports window with each of its tabs, the video and AAF export windows, the bounce of an edit, and the
  edit window, Trim window and mixer: 35 windows looked at, none with a problem, none too big for the screen.
- The syntax check of all 50 files of window code (clean), the Windows-code check (OK), the key-map tests, the compatibility check and
  fermata:Live's recorder tests (all passed).
- The changes were searched for names from your recordings, screenshots and logs: none.

**Not checked here, and why:**
- **Nothing could be run on Windows - and the first two findings only happen there.** That Windows refuses to delete an open file is
  how Windows works (other parts of fermata already close first for that reason, and say so); that the files are now closed before
  they are removed is tested here in the only way Linux allows: the same code paths run, and nothing is left.
- The moment between Cancel and the loudness question cannot be hit on purpose; the change is three lines, read.
- A read that stops short in the middle of a listening copy's audio could not be provoked.
- No window code was changed in this part, so nothing new was there to click through.
- The thread check was not run for this build (the one change that touches two threads is the Cancel flag looked at once more).
- **Not read line by line in this part:** the Exports window's own 2,800 lines beyond how it starts, follows and ends its jobs; the
  take sheet and its PDF; the CD-Text and PQ arithmetic of the DDP (their tests and the fileset's own verifier ran again here).
- Of the six pre-delivery checks, four were run as this build's own gates (above); the two others - fermata:Live's recorder under the
  memory, thread and realtime tools, and the whole sandbox build from nothing - were not (last run in full for 4.2.33, four builds ago).

## 4.2.36
Built 23 December 2026 (the conversation for both programs; built with Claude Fable). The fifth part of the check of the whole program:
the mixers and routing - and the fades at the two ends of an edit, decided today.

Asked for on 23 December 2026: "Carry on", and - to the question 4.2.35 ended with, whether a 0 ms fade at the start or end of an edit
should stay - "1. The beginning should be a fade as having no face can introduce a click in the sound"

**How it was.** Parts 1 to 4 (4.2.32 to 4.2.35) covered the audio thread and playback, recording and saving, files that leave fermata
and come back, and edit operations and undo. This part is the fifth of the plan's nine areas (`docs/CODE-SWEEP-BRIEF.md`): the mixers'
own rules and routing - sends, outputs, VCAs, hidden strips, Copy / Paste mix, Match edit, the insert slots and plug-in states, the
strip layout. Part 4 had found that a fade of 0 ms at an end of an edit played as a hard cut until the next piece was put in or the
project opened again, and then went back to 25 ms by itself; it asked which was meant.

### What was changed, most serious first
- **The start and the end of an edit always have a fade - at once.** The old rule (a hard cut at an end of the edit is replaced by the
  usual 25 ms) now holds after every change, in the edit and in the Trim window's copy, not only when a piece is put in or taken out
  and when the project is read. A fade typed as 0 ms or dragged to nothing in the Trim window, or dragged to nothing at the corner in
  the edit window, goes straight back to 25 ms, and a line at the bottom says why. A short fade that IS a fade (1.1 ms or more) stays as you made it; so does
  a long one; and a join in the middle of an edit may still be a straight cut - that is yours to choose. The same rule also catches a
  rarer case the random tests found: a last piece shorter than its own fade-in had its fade-out pushed past its end and squeezed to
  nothing - a hard cut a few milliseconds late.
- **A routing that goes round in a circle is refused - through an output too.** The send dials have always refused a loop, but they
  only looked at other sends. A bus's OUTPUT could be pointed at a bus that feeds it (or two buses at each other), and a send could be
  turned up into a bus whose output comes back: the engine never runs a loop, so it left one of the two paths out of the mix - with OUT
  lit and the box showing it as connected, and no word anywhere. Now the output box and the OUT key refuse such a choice and say which
  bus already feeds the strip; the send dials count outputs as well; strips linked with Shift + Alt are each asked. A project that
  already has such a loop opens and plays exactly as before (the engine still cuts it) - it is only new ones that are refused.
- **A VCA's strip taken out of a mixer lets go of its SOLO there.** "Remove strip" keeps the VCA's settings in that mixer, as it says -
  but with its S lit, the solo went on silencing everything the VCA does not control, with no lit S left in the window to say why.
  Hiding an audio strip has always let go of its solo first; a VCA strip does now too (its level and its MUTE are kept, and the strips
  it controls still show its number). A project saved in that state opens with the solo off.
- **What is done in a plug-in's window counts as a change when the window is closed.** The automatic save (every few seconds, and the
  backup) takes a plug-in's settings from the last time it asked, unless the plug-in reported a change, its window is open or a minute
  has passed - asking a big plug-in for everything takes a noticeable moment. Some plug-ins report nothing for what is done in their
  window (a reverb's impulse loaded from a file): asked while the window was open and the window then closed, the settings from before
  were saved by every automatic save of the next minute. Save itself always asked. Now closing the window marks the plug-in as changed.
- **The control surface panel: one entry did not fit its box.** In THE STRIP KEYS, "Dial home (pan centre / 20 dB gain)" was cut short
  at every window size (the off-screen check found it). It reads "Dial home (centre / 20 dB)" now; what it does is the same.

### Read closely and found sound
- **The strip layout arithmetic** (the 3.26.0 layout): at any window height a strip is never shorter than the METERS strip needs, the
  fader never under its least height, at least 40 pixels of the section above the fader line always in sight; the fader line's drag
  does not rebuild the strips under the mouse (the empty slots a tall window shows are held until the mouse is let go), and the line
  itself is not part of what is rebuilt.
- **The insert slots:** a plug-in moved, swapped or copied between slots is never dropped without a word - one that cannot be put in
  goes back where it came from; a slot whose plug-in is stuck is left as it was and said; the windows of a plug-in close before it
  goes. A plug-in's changed delay is looked for after every change to a slot and on the main timer, and the engine plans again.
- **Copy mix, Paste mix and their undo; Match edit; hiding strips; which send dials a strip shows; VCA numbers, members and removal;
  the engine's own protection** against a loop (it orders the channels and never runs a path backwards), which stays as the last line.
- **The control surface's incoming messages:** queued off the MIDI thread, and the mixer they act on looked up again before each batch
  (it may have been deleted since). The remote desk changes preamps, monitor modes and the stage mix: nothing of the routing.

### The tests
- **The ends of an edit:** the random-operations test of 4.2.35 (200 edits, 25 operations each) now also asks after every operation
  that the edit begins and ends with a fade: 5,000 operations, none without, undo and redo still exact all the way (3,585 steps). A
  direct test: 0 ms typed at the start and dragged at the end go back to 25 ms with the change they are part of - and leave nothing to
  undo; 2 ms and 0.5 s stay; a long fade across pieces stays; the Trim window's copy does the same; a cut at a join in the middle
  stays a cut. A larger throw-away run beside it: 89,680 operations, no end without a fade.
- **Routing:** a new core test - sends alone as before; an output closing a loop refused both ways (the send and the output); through
  a third bus; 'Main' and an output that is off lead nowhere; a track that is sent to; another mixer's routing is its own.
- **VCA:** its solo let go of when its strip leaves a mixer (level and mute kept, the other mixer's solo untouched), not soloed when
  the strip comes back.
- Two older tests built edits by hand with no fades at their ends and then counted what a change touched; they now start from edits
  as the program makes them.

### Checked here
- **The core tests** on the finished code: ALL TESTS PASSED - plain, and under the memory and undefined-behaviour check (0 reports, 0
  leaks) over the whole file; the stress, time-format, remote hub and ReHarmoniSer tests under the same check: nothing reported.
- **The off-screen program:** the mixer scenes (the processing mixer, its METERS strip, pinned strips wide and narrow, the mixer's
  view, Mix changes, the meter bars, a sleeping mixer woken, the plug-in manager, the control surface panel, the edit window's own
  strip and its send lanes) at four screen sizes - 1536 x 816, 1366 x 728, 1280 x 680 and 1920 x 1040; and the edit window, Trim
  window, volume box, versions and tool scenes at 1920 x 1040. The mixers: no problem at any of the four sizes, and their 10 checks "as
  it should be" at each. The edit and Trim scenes: 27 checks "as it should be", none wrong; 32 windows, none too big for the screen
  (the Trim, edit window and volume scenes run once more after the last change to the Trim window: 7 checks, none wrong).
  At the two sizes smaller than a standard 1080p screen the check still names two things outside the mixers, left as they are: one
  status label of the edit window is cut short in a window under about 1,350 pixels wide, and the control surface panel scrolls on a
  1280 x 680 screen (it is made to).
- The syntax check of all 50 files of window code (clean), the Windows-code check (OK), the key-map tests, the compatibility check and
  fermata:Live's recorder tests (all passed).
- The changes were searched for names from your recordings, screenshots and logs: none.

**Not checked here, and why:**
- Nothing could be run on Windows.
- **The new notices and refusals in the windows were not clicked through**: the off-screen program opens windows and looks at them,
  it does not choose from a box or drag a corner. The rules behind them (the fade put back, the loop found, the solo let go of) are
  the core's and are tested there; the window code that asks them is a few lines each, read and compiled.
- **The plug-in window change was not tried with a real plug-in** (none can be started here): one line where the window closes.
- The thread check was not run for this build: nothing that runs on more than one thread was changed.
- **Not read line by line in this part:** the parts of the mixer window that only draw (the meters and their strip, the scope, the
  stage mixer, the low cut's panel, the surface panel, the look), and the wire formats of the control surface and the remote desk
  (`Mcu.h`, `Remote*`) - those belong to part 7, messages from outside, and are under the fuzz test already.
- Of the six pre-delivery checks, four were run as this build's own gates (above); the two others - fermata:Live's recorder under the
  memory, thread and realtime tools, and the whole sandbox build from nothing - were not (last run in full for 4.2.33, three builds
  ago).

## 4.2.35
Built 22 - 23 December 2026 (the conversation for both programs; built with Claude Fable). The fourth part of the check of the whole program:
edit operations and undo.

Asked for on 22 December 2026: "Carry on"

**How it was.** Parts 1 to 3 (4.2.32 to 4.2.34) covered the audio thread and playback, recording and saving, and files that leave
fermata and come back. This part is the fourth of the plan's nine areas (`docs/CODE-SWEEP-BRIEF.md`): everything that changes a take or
an edit, and the undo behind it - for each, one clean undo step, an exact redo, a failure that leaves the edit as it was, and nothing of
the view (playhead, marks, markers, what is shown) inside an undo step.

### What was found, most serious first
- **Ctrl+Z or Ctrl+Y pressed in the middle of a drag could leave an edit in a mixed-up state.** A drag works from how the edit stood
  when it began: sliding a piece keeps the list of pieces as they lay, a point of an automation line is known by its place in the line.
  An undo in the middle of the drag (the mouse still held) put another state of the edit underneath, and the drag went on writing onto
  that - the places of one layout onto the pieces of another, or another point of the line - and letting go made it an undo step. One
  more Ctrl+Z got out of it, but what Ctrl+Y would have brought back was gone. Found by reading, not by doing it. Now Ctrl+Z and Ctrl+Y
  wait while a mouse button is held and say so ("let go of the mouse first") - as the automatic save, the rule that an edit starts at
  0:00 and the link to another program already do. They also refuse while a window is trying something out (its own box has the keys
  then, so this should never be reached: it cannot be now).
- **Two halves of two different snips next to each other were still called a snip.** A snip (F1) is a cut inside one take, marked on
  both of its pieces. Snip take A, snip take B, and take out the pieces between - or put the pieces in another order - and A's half meets
  B's half with a snip mark on each side: the join was shown as "sn", without a number and not counted, though it is an edit between two
  takes. It is the rule you asked for with fix joins in 4.2.32, now for snips: such a join is a numbered edit. A snip whose other half is
  only away (another take put between and taken out again) is still a snip when the two halves meet again.
- **A join could settle one change late.** When a join is settled (its two pieces meeting on the middle of their crossfade), the piece
  before it can become long enough for ITS join to settle too - and that one waited for the next change anywhere in the project, where it
  became part of somebody else's undo step. The sound was the same either way. Now the joins are gone over until nothing moves (in over
  two hundred thousand random operations it never took more than two rounds).
- **The ReHarmoniSer's corrected files could stay in the Fixes folder unused** - when its window was closed, or Cancel pressed, while
  the last piece was being written. This is the clean-up that every other tool got in 4.2.34; the ReHarmoniSer's own job was left for
  this part.

### A question for you (nothing was changed)
- **A fade of 0 ms at the very start or end of an edit does not stay.** It can be typed in the Trim window or dragged in the edit
  window, and plays as a hard cut - until the next piece is put in, taken out or shuffled, or the project is opened again: then it is
  back at 25 ms, by an old rule ("a hard cut at an end of the edit is replaced"). A TAKE's own fade of 0 ms does stay. Should 0 ms stay
  on an edit's ends too, or is the rule right as it is? Tell me which and it goes into the next build.

### Read closely and found sound
- **The undo machinery itself:** one step for everything that changed in the quiet half second; what an undo gives back and what it
  leaves alone; markers, comment flags and the playhead staying on their music when an undo moves the pieces under them; the 30 steps
  (and the 300 for marks 1 / 2 alone); "Undo fix"; a take number never handed out twice.
- **The edit's own operations** (Edit.h): put in, take out, move, shuffle, split, snip and glue, slide and slip, trim to a fade, fade
  lengths, overwrite, replace and ripple, overdubs, closing a gap, copying a fade across, piece levels and gain changes, waiting pieces.
- **The Trim window's copy** (nothing in the edit until Write Back To Clip; one step; its own Ctrl+Z), **the volume box, Find other
  versions, the ReTimEr and the offline tools** (ReTouch, Noise mode, pitch, pitch curve, the ReHarmoniSer): what is tried out is held
  out of the history and out of the saved project, taken out again on Cancel or close, one step when it is kept; a fix that does not fit
  any more leaves the edit exactly as it was and says why.
- Noted and left: an area's stored long-fade span can be a moment behind after a slip at the end of an edit (playback works the span
  out itself, and the next settle or load puts the stored one right); one small routine (`VolumeArea::pointNear`) is used only by its
  tests now - for the clean-up part.

### The tests
- **Every saved value, one at a time.** A new core test changes each saved value of a take window and of an edit in turn - 117 of them
  in the test project - and asks: does it make an undo step, does the undo give back exactly what was there, does the redo give exactly
  the change? 75 make a step: 57 came back exactly both ways, 8 are things a take never gives back by design (its number, its recording
  time and rate, a track's name), 10 are a take's marks and files, which have their own tests. The other 42 are the view's (playhead,
  what is shown, markers ...): changed together with a real change, all 42 were left alone by the undo.
- **Random operations.** A new core test runs 200 edits through 25 random operations each (29 kinds, 5,000 in all, 3,586 undo steps)
  and after every one checks the edit (no piece outside its take, fades in order and inside the audio, no snip between two takes, the
  edit starting at 0:00 ...), that settling it twice changes nothing, then undoes all the way back and redoes all the way forward:
  every state exact. Nothing wrong in any of them.
- The snip rule, both ways round (two takes' halves: a numbered edit; one take's halves apart and together again: a snip).

### Checked here
- **The core tests** on the finished code: ALL TESTS PASSED - plain, and under the memory and undefined-behaviour check (0 reports, 0
  leaks) over the whole file; the stress, time-format, remote hub and ReHarmoniSer tests under the same check: nothing reported.
- **The off-screen program at 1920 x 1040**, 23 scenes of the edit window, the Trim window (its copy, its own Ctrl+Z, Write Back as one
  step, the lock on the edit window), the volume box, Find other versions and the offline tools on pieces and on overdubs: 44 checks "as
  it should be", none wrong; 40 windows looked at, none too big for the screen.
- The syntax check of all 50 files of window code (clean), the Windows-code check (OK), the key-map tests, the compatibility check and
  fermata:Live's recorder tests (all passed).
- The changes were searched for names from your recordings, screenshots and logs: none.

**Not checked here, and why:**
- Nothing could be run on Windows.
- **The new wait of Ctrl+Z during a drag was not tried**: the off-screen program has no real mouse button to hold. It is a few lines,
  read; the mix-up it prevents was found by reading too.
- The thread check was not run for this build: nothing that runs on more than one thread was changed (it ran over the whole test file
  for 4.2.34).
- The ReHarmoniSer's late clean-up was not provoked (it needs a window closed in the last moments of a job): the mechanism has its five
  tests from 4.2.34, and the off-screen check shows a ReHarmoniSer fix that IS used keeps its files.
- **Not read line by line in this part:** the code that makes the sound of the tools (denoise, spectral repair, pitch shift, tuning,
  time alignment, take matching, consonants, the ReHarmoniSer's own engine) - it changes no edit, and its tests ran again here; and the
  smaller panels (marker strip, bars, the take chart and take display, the grid editor, comment flags), where only the places that
  change the project were looked at. What the tools do TO an edit, and every undo step they make, was read.
- Of the six pre-delivery checks, four were run as this build's own gates (above); the two others - fermata:Live's recorder under the
  memory, thread and realtime tools, and the whole sandbox build from nothing - were not (last run in full for 4.2.33, two builds ago).

## 4.2.34
Built 22 December 2026 (the conversation for both programs; built with Claude Fable). The third part of the check of the whole program:
files that leave fermata and come back.

Asked for on 22 December 2026: "Carry on"

**How it was.** Parts 1 and 2 (4.2.32, 4.2.33) covered the audio thread, playback, starting and closing, then recording and saving. This
part is the third of the plan's nine areas (`docs/CODE-SWEEP-BRIEF.md`): everything that sends audio out of fermata and takes audio in -
a part opened in a linked program (RX, Melodyne ...) and the watcher that brings each save back, Export for Processing's "Create files to
edit" and Re-link corrected audio (edit window and take window), "Waiting for corrected audio" blocks, Make a stereo track and moving takes
onto a stereo track, importing takes, importing an AAF, and Import source tracks to project folders.

### What was found, most serious first
- **Re-link corrected audio in the take window could put silence into the take.** The corrected file is read straight from Processing
  Media, where the other program may be saving it at that moment: its header - written first - already says how long the file will be, and
  what is not on the disk yet reads as silence, without a word. So a re-link made while the other program was still writing gave a take
  with silence from wherever the writing had got to, and said it had gone well. (Your original take file was never touched, and Undo fix
  brings it back; a piece of an EDIT never had this - it plays a copy, and the copy is checked.) Now a corrected file that is not whole
  yet, or that changes while it is being read, is refused: "... is not whole yet (is the other program still saving it?). Nothing was
  changed: try again in a moment."
- **Re-linking in the take window turned a 32-bit float take into 24-bit.** The new take file was always written as 24-bit. Your own
  recordings are 24-bit, so for them nothing changes; but an IMPORTED take in 32-bit float lost its format for the whole take - anything
  above full scale cut flat - by the re-link of one corrected stretch. The new file is now in the take's own format.
- **"Create files to edit" wrote 24-bit files of a 32-bit float take**, though its box says "in the format they were recorded" (a part
  opened straight in a linked program always went out as float). It writes float for a float take now. 24-bit takes: as before.
- **Cancel at the last moment left the new files on the disk.** A job that writes files looks whether Cancel was pressed before each
  file (or each block of one). Pressed after its last look - while the last file was being written - the job ended, the window said
  "Cancelled. Nothing was changed", and that was true of the project: but the finished files stayed where they were, in nobody's use.
  The same when the job's window was closed (its X, or Esc) at that moment. What was left behind, depending on the job: a stereo copy
  of EVERY take (Make a stereo track); the copies of an import; a new file as long as the take, per track (Re-link in the take window;
  a ReTouch, pitch or pitch-curve fix of a take); a folder in Processing Media; copies in the Fixes folder; and after Import source
  tracks to project folders, every copy - while the window said "the copies made so far were deleted". Now each of these jobs says what
  it has made, and it is taken away again whenever the job ended well but its result is not used: Cancel came too late, the window had
  gone, or a newer job replaced it. Files that ARE put to use are never touched (checked off-screen: a fix written back with its window
  closing straight afterwards keeps its files).
- **An import "one take window per piece" whose window was closed while the files were copied left its new take windows in the
  project, empty** - one per piece. They are taken away again with the copies.
- Smaller: the search of "Also look in a folder..." (Import AAF) made the whole list of a folder before it looked at Cancel - on a big
  drive Cancel did nothing for a long time; it is heard file by file now. The watcher kept its count of failed reads for a file it no
  longer watched.

### Read closely and found sound
- **A part opened in a linked program:** the files written (2 s of handle each side, cut to what the take has; markers where the part
  starts and ends; float kept), each in a new folder that only this job made, taken away again when the edit changed meanwhile; the
  watcher - it stays out of the way of a recording, a held undo or save, an open box, a mouse drag and an open Trim window; a file still
  being written (it must look the same twice running, and its copy is checked header against bytes); a file that is missing for a moment
  while the program replaces it; a file deleted for good; a save made while fermata was closed; the list of saves already dealt with
  (it does not grow: kept only for files a piece still waits for or follows); bringing a save in (only the marked part, the crossfades
  kept inside what the file has, one undo step, each save a copy of its own in the Fixes folder).
- **Export for Processing and Re-link** in the edit window (copies, checked; the piece must still be as it was sent), Stop waiting.
- **Make a stereo track** and moving takes onto a stereo track: everything is checked before anything is changed, and checked again
  after the files are written (a take recorded meanwhile, a piece placed meanwhile, a version frozen meanwhile: refused, files deleted);
  once it starts changing the project nothing can fail half way; the mixers, the lists of tracks, the automation, the frozen versions.
- **Importing takes** (the copies read back; a linked original is never deleted), **Import AAF** (it makes edits from files that are
  there and changes nothing else), **Import source tracks to project folders** (each copy compared with its original before it gets its
  name).
- No left-over code was found in this area.

### The tests
- New in the core tests: a job's clean-up (`AudioJob::addTidy`) - not run when the result is used, run once after a late Cancel, not
  run after the job's own error, run when the window has gone before the result arrives, run for a job replaced by a newer one; the
  splice of a corrected file that is not whole (refused, no file left - the code before this build said it went well and wrote silence:
  tried here with the old code); a float take spliced stays float, with a sample at 1.5 still 1.5, and a 24-bit take stays 24-bit;
  the export of a float take is float; the watcher forgets the count of a file it no longer watches.
- **A new self-check in the off-screen program, `linked-program`** - the whole way, with real files, for the first time: a part is sent
  out (2 files, with handles; the piece waits), the files are written again where they are as a program does when it saves, the watcher
  brings them in by itself (each track plays a copy in the Fixes folder with the saved sound, follows its file, remembers what it played
  before), Ctrl + Z takes the save out (the piece waits again), a second save comes in as a second copy and the first copy is still
  there.

### Checked here
- **The core tests** on the finished code: ALL TESTS PASSED - plain, under the memory and undefined-behaviour check (0 reports, 0 leaks)
  and under the thread check (0 reports), each over the whole file. The stress test and the remote hub test under both: nothing reported.
- **The readers' fuzz test** (12 readers, 60 s each, under the memory check - the import's name reading and the AAF reader among them):
  nothing found.
- **The off-screen program at 1920 x 1040:** the new `linked-program` self-check - every step "as it should be"; and thirteen scenes of
  the offline tools and the two main windows (ReTouch with a fix, a fix written back on an overdub with its window closing, the pitch and
  pitch-curve windows, Noise mode, the ReHarmoniSer, denoise with a track left out ...): 43 checks "as it should be", none wrong - the
  ones that matter here say the files a fix put to use are still on the disk.
- The syntax check of all 50 files of window code (clean), the Windows-code check (OK), the key-map tests, the compatibility check and
  fermata:Live's recorder tests (all passed).
- The changes were searched for names from your recordings, screenshots and logs: none.

**Not checked here, and why:**
- Nothing could be run on Windows, and no real RX or Melodyne was there: the "program" in the self-check is one that starts and ends at
  once, and its "save" is the file written again by the test. How a real program writes its file (in place, or a new file renamed over
  the old) is covered by the watcher's own tests, not by a real program.
- A corrected file that CHANGES while it is being spliced (the second of the two new refusals) has no test: it needs another program
  writing at the right moment. The first - a file whose header is ahead of its sound - is tested.
- The late Cancel itself was not pressed by hand in the windows: the clean-up is tested in the job class (the five cases above) and each
  job's registering of its files was read, not run under a Cancel.
- Of the six pre-delivery checks, four were run as this build's own gates (above); the two others - fermata:Live's recorder under the
  memory, thread and realtime tools, and the whole sandbox build from nothing - were not (last run for 4.2.33).
- Not read line by line in this part: the import's name-reading rules beyond their first half and the AAF reader (both pure readers with
  their own tests and fuzz runs, run again here), and the offline tools' windows - their jobs and files were read; what they do to an
  edit is the next area's subject.

## 4.2.33
Built 22 December 2026 (the conversation for both programs; built with Claude Fable). The second part of the check of the whole program:
recording and saving read closely, the test file split so that the memory and thread checks run over all of it again, and the six
pre-delivery checks on the finished code.

Asked for on 22 December 2026: "Carry on, include the checks"

**How it was.** Part 1 (4.2.32) ran the automatic checks over everything and read the audio thread, playback, the background threads,
starting and closing. Two things were left over from it: the memory check and the thread check could not get through the core tests,
because the test file had grown into one function of 20,000 lines that those tools could not compile in an hour; and the readers' fuzz
test and the long-session test had not been run. This part is the second of the plan's nine areas (`docs/CODE-SWEEP-BRIEF.md`):
everything between the audio arriving and the files being safe on the disk - the take's writer and its end, the second drive's copy, a
device that stops under a take, the save and its window files, the automatic backup and its question, a project that is opened after
fermata was stopped, the copy of a project, the search for moved files.

### What was found, most serious first
- **A newer automatic backup could be cleared before you had answered the question about it.** When fermata was stopped without a save,
  the next opening asks "A newer automatic backup - open it, or keep your last save?". The automatic save every minute waited for that
  answer, but the automatic saves that are made AT ONCE did not: after a take, after the project's sample rate is chosen (that question
  comes up at the same moment, and is answered first), after a new window, after a save in the background. The first automatic save of a
  session clears what the session before left in the backup folder - so "Open the backup" or "Last save + new recordings", answered a
  moment later, could find nothing there. And one case needed no click at all: a take that was still being recorded when fermata
  stopped gets its markers back as the project is read, which marks the project as changed - exactly when there is a newer backup. Now
  no automatic save of any kind is made from the moment the project has been read until the question is answered (the log says
  "Automatic save held back" once). A save you make yourself is as before.
- **"Open the backup" with a backup file that could not be read.** Each file of the backup was read and written over the project's file
  in one go, with no look at what had been read. A backup file that could not be read just then (held by another program, a drive that
  had gone) or that was cut off by the very stop that made the backup necessary came back as an empty text, and that was written over
  the good file. Nothing was lost - the file it replaced is kept beside it as .bak, and the next opening falls back to it with a note -
  but you had asked for the backup and got a patchwork. Now the whole backup is read first, and nothing is put in place unless all of
  it read properly; the message names the file and says that nothing was changed.
- **And the question is asked again when the backup could not be put in place.** The error used to be shown and the question was over;
  a minute later the automatic save cleared the backup that had just been asked for. Now the same question comes back with the reason
  at its head ("THE BACKUP COULD NOT BE PUT IN PLACE: ..."): try again, or keep your last save.
- **A take's file was never looked at again once it had been finished.** While a take is recorded every write is checked, and a file
  that refuses data is reported at once. But the last step - the last buffered sound, and the header that says how long the file is -
  was taken on trust: a file that fails while it is being closed says nothing. Now each file is looked at once more when its take has
  been finished (it takes milliseconds, on the background thread that finishes takes, never the audio thread). As long as it should be:
  nothing more. Header behind the sound (the sound is all there): the header is put right, and the log says so. Shorter than what was
  written, or not readable: the take is marked cut short and you are told at once, as for any file that stops taking data - while the
  players are still there - with the log saying how many seconds the file holds of how many were written.
- **A project file that another program was holding for a moment was taken as damaged.** A file that is there and not empty but reads
  as nothing is being held - a virus scanner, a cloud folder's own program - not damaged. fermata took it as damaged at once: it loaded
  the save before it and put the good file aside as ".damaged" (nothing lost, and a note said so, but you were working from the older
  save). Now such a file is asked for again, twice, a moment apart, before that is believed. The same for the files of a backup.

### Read closely and found sound
- The take's writer: the buffer between the audio thread and the disk, what happens when the disk falls behind (the gap is counted,
  marked and written as silence of the right length), a write that fails, the header written during the take so that a stopped
  recording keeps its sound; the end of a take; the second drive's copy and how it catches up.
- The audio device stopping, or coming back at another rate, under a take.
- The save: the picture taken on the message thread and written on another; every file written beside the old one and checked before
  it takes its place; the old one kept as .bak; a write that fails half way; which window files a save writes at all.
- **Every value a save writes is read back, and no change to a take window or an edit is missed by a save.** A window's file is only
  written when the window has changed, which is judged from a fingerprint of the window - a value that the fingerprint leaves out would
  be a change that is silently not saved. Every saved value of a take window and of an edit (159 of them) was changed one at a time:
  each one either moves the fingerprint or is a value that loading sets right anyway (13). This is now a permanent test, so a value
  added later cannot be left out without the tests saying so. Saving a project that has just been opened writes the same files again.
- Opening a project after a stop: recordings that were cut off are found and their headers put right; a take's markers and notes come
  back; the automatic backup's takes are found and can be placed.
- Saving a copy of a project (every file is read back and compared before the copy is called good) and the search for audio files
  that have been moved.
- No left-over code was found in this area, and nothing worth making lighter: the recording path already does one pass over the
  sound, off the audio thread.

### The tests
- **The test file is checkable again.** `tests/core_test.cpp` was one function of 20,000 lines; each of its 265 parts is now a function
  of its own. What is tested is the same, in the same order. The memory check now compiles the file in under nine minutes, at the
  tool's normal settings, so the stop-gap in `tools/tool-checks.sh` from 4.2.32 is taken out again (the file is as it was before).
- New tests: the finished take's file (whole; nothing recorded; header behind the sound - put right; 30,000 bytes short - cut short,
  with what it holds; not a sound file; missing); a backup with a window file that is empty, blank, cut off half way or not a project
  file at all, and a backup whose project file is cut off - refused each time, the project's own files exactly as they were, the backup
  still there - and whole again: put in place as before; a file that reads as nothing twice and then reads - read at the third asking;
  one that never reads - given up after three; an empty or missing file - not waited for; every saved value changed one at a time.
- A new self-check in the off-screen program (`backup-held`): a project with a newer backup, one of whose files cannot be read, is
  opened - automatic saves are held from the moment it is read; one asked for (as after a take) leaves the backup as it was; "Open the
  backup" is refused, changes nothing and the question comes back; "Keep my last save" lets the hold go and the next automatic save is
  written. Run once with the hold taken out of the code, it said WRONG, as it should.

### Checked here
- **The six pre-delivery checks, on the finished code:** the compatibility check (passed), fermata:Live's recorder tests (passed), the
  Windows-code check (OK), fermata:Live's recorder under the memory check, the thread check and the realtime guard (0 reports each,
  tests passed), the whole sandbox check - the core tests, the compatibility, stress and other tests, built and run from nothing
  (all passed), and the syntax check of all 50 files of window code (clean).
- **The memory and undefined-behaviour check over ALL the core tests** - the first time since the test file outgrew the tool: ALL TESTS
  PASSED, and one report, in the test file itself (a test that reads a 24-bit sample back shifted a negative number left, which the
  language does not define before C++20; it is now a multiplication). Nothing in the program's own code. The stress, time format,
  remote hub and ReHarmoniSer tests under it: nothing reported.
- **The thread check over ALL the core tests:** ALL TESTS PASSED, 0 reports; the stress test and the remote hub test: 0 reports. For
  this run the test's own reverb generator (a plain loop that runs 150 thousand million times, in one thread) is left unwatched and
  walks its lists by pointer - under the thread check it alone would have taken well over an hour; its sound is the same to the last
  bit, and everything tested with the sound is watched as before.
- **The readers' fuzz test** (random and damaged files into every reader: WAV, iXML, AAF, the project's JSON, the remote protocol,
  LTC, the caches ... - 12 readers, 60 s each, under the memory check): nothing found.
- **The long-session test:** 2 simulated hours - 40 takes, 105 automatic saves (0 failed), 13,880 undo steps: passed; memory in use
  6.8 MB at the start and 7.1 MB at the end, nothing left in any list.
- **The core tests** on the finished code: ALL TESTS PASSED (in the sandbox check, and under the thread check).
- **The off-screen program at 1920 x 1040:** the new self-check `backup-held` - "as it should be", and WRONG with the hold taken out.
- The key-map tests passed. The changes were searched for names from your recordings, screenshots and logs: none.

**Not checked here, and why:**
- Nothing in this build could be run on Windows, and no real drive was made to fail: the finished-take check and the held-file
  re-reading are tested with files made to look that way (a header behind its sound, a file cut short, a reader that returns nothing
  twice).
- The memory check's full run was made before two small changes to the test file (the multiplication above and the unwatched reverb
  generator); the thread check and the plain run of the core tests were made after them.
- The wording and layout of the question when it comes back with "THE BACKUP COULD NOT BE PUT IN PLACE" was not looked at as a
  picture; that it comes back, and what it does, is in the self-check.

## 4.2.32
Built 21 December 2026 (the conversation for both programs; built with Claude Fable). An fx join with a different take on one side is a
numbered edit point. And the first part of a check of the whole program, with Fable in charge: the automatic checks over everything, and
the audio thread, playback, the background threads, starting and closing read closely.

Asked for on 21 December 2026: "Yes, I think if there is an fx join (which doesn't count as a proper 'edit' in the edit numbers, suddenly
has a different take applied to one side of the edit, it SHOULD then become a numbered edit, because we are adding another edit between two
different takes. Please could this be updated. I'd also like for the whole code to be checked and any bugs worked out at this point with
Fable in charge. This should be a really in-depth check of the code to see a few things: And left over old code that is no longer used
that can be gotten rid of. Any potential errors or things that will cause conflicts, crashes, hangs or similar should be straightened out.
Any slimlining of useful code to make the program more efficient, ie use less processing power for the same result."

**How it was (the fx join).** A fix - ReTouch, pitch, de-click, the ReTimEr, Export for Processing - cuts the part it corrects out of a
piece and marks BOTH pieces at each of its joins: "this join was made by a fix, not by an edit". Such a join has no edit number, is hidden
with the fx joins, and is passed over by next / previous edit point. But a join counted as an fx join when EITHER of its two pieces
carried the mark. So when one of the two was later replaced by another take, the mark left on the piece that stayed still made the join
an fx join - between two different takes, with no number (the join in the video of 21 December was one of these).

- **An fx join with a different take on one side is an edit point.** A join is an fx join only while both of its pieces carry the fix's
  mark and both are the same take (the corrected part and the take it was cut from). When another take is put on one side, the marks
  come off: the join gets its number - the edit points after it count one higher - it is shown with the edit points, next / previous
  edit point stops at it, and it sits on the middle of its crossfade like every other (4.2.31). The sound does not change.
- **In the projects you have:** such joins are found when a project is opened (and after any change to an edit) and become edit points
  then. An fx join between a take and its own corrected or retimed part stays an fx join, as before. A piece that is still waiting for
  its corrected audio (Export for Processing) is left alone until the audio is back.

### The check of the whole program, part 1
This build: the automatic checks run over all of both programs, and the first of the plan's nine areas read closely - the audio thread
and playback, every background thread, starting and closing. The other areas follow, one build each. What was found, most serious first:

- **A MIDI timecode port that is not there was looked for sixty times a second.** With MIDI timecode in or out chosen in the project and
  its port missing - rtpMIDI not started yet, or the project opened on another computer - fermata read Windows' whole list of MIDI ports
  sixty times a second, on the main thread, for as long as the project was open. It now looks once in two seconds; a port that comes
  back is opened within that time, as before without being chosen again.
- **Closing could wait for the music finder.** A "give this take up" sent to the Smart Organiser's music finder at the very moment it
  picked up its next take was lost: it read that take to the end regardless. While closing, that meant three seconds of waiting and
  then the thread being ended by force. The flag can no longer be lost.
- **Background work that could be waited for for ever.** If one of these ran out of memory - a very long marked part, above all - it
  ended without saying so, and what waited for it never stopped waiting: Find other versions reading the marked part across edit
  points ("searching" for good), its pitch measuring (no line measured again), the Virtual Master's outline of an edit (never drawn),
  and Import takes' "Reading the audio files" box (never taken off the screen). Each now ends properly and says what it could not do.
- **The meter scale's figures were read from a list that was no longer promised to exist** (the dB marks beside the input meters). It
  happened to work with this compiler; it is now right by the rules. Found by the compiler's own warnings.
- **Two "no id" values that were really random ids** (the ReTimEr's "insert before" piece, a stereo-join plan nobody had filled in).
  Neither could do harm as the code stands; both are now what they say.
- **Less work while nothing happens** - measured, with a take window, an edit window and a mixer open and nothing going on. On the
  test machine the idle program used 7.5 % of one processor core and now uses 3.6 %; the main thread - the one that draws the screen
  and answers the mouse and the keys - 5.3 % and now 2.1 %. What it had been doing:
  - **The edit window's versions strip** (the Edit 1 / + Mixer keys and the lanes under them) was drawn afresh ten times a second for
    as long as an edit window was open - the strip, its keys and boxes, and the window behind them, all sent to the screen again. By
    far the largest part. It is now drawn when what it shows is something else (a comment, a version, the timeline scrolled or
    zoomed, a lane folded), and once a second regardless.
  - **The main window's menu bar** measured the width of the project name, the sample rate, the free disk space and the status line
    thirty times a second - a few hundred text measurements a second - to see whether anything needed moving. The widths are now
    measured when a text changes. The next largest part.
  - **The stage speakers' mix** was worked out afresh sixty times a second, for all 256 inputs there can be, changed or not; now when
    something in it changes.
  - **The thread that watches the Space key** (so that Stop is instant while the screen is busy) woke 250 times a second all day.
    While nothing plays a press can do nothing: it now looks 25 times a second, and 250 again the moment something plays.
- **Left-over code taken out:** what remained of "Save this window" (gone since 3.91.0: the Project menu still worked out which window
  was in front every time it opened, for an item that is not there; and the hot keys list still described it - that line now describes
  Go back to the last save); the waveform outline loader that 4.2.8 replaced; eleven small functions nothing called; two places
  where both branches of an "if" did the same thing, and a switch that could only ever be off.

### What was checked and found sound (nothing changed)
- **The audio thread** (`AudioEngine::process` and what it calls): nothing in it allocates, locks, sleeps or touches a file - the
  realtime check ran the whole of the core tests and the stress test with a guard on the audio thread, and reported nothing. Read
  by eye: the timecode from MIDI, the Pre-Rec memory, the take's writing, the tempo-map click's hand-over (its lists are freed on the
  main thread, never the audio thread), the shuttle, the live gain of the Volume box, Play band.
- **The background threads** (more than fifty kinds in the two programs): listed, and the ones written since the last whole-program
  check read in full for three things - each rests when it has nothing to do, looks at its stop flag inside long work, and is
  stopped before what it reads goes (the music
  finder - see above - the already-used overlay, the key watcher, the shuttle's loader, the pitch measuring).
- **Closing:** the order in which the services are stopped, the last save, the wait for a take that is still being finished on the
  disk, and the safety net that ends a closing which hangs (never before the save is written).
- **Work that comes back later** (72 places where a background job or a timer hands something on to the main thread while pointing at
  its owner): the ones whose owner is a window or a service that can go while the program runs were each read - every one checks
  first that its owner is still there; the rest belong to the application itself, which outlives them.
- **Ids that mean "none"** (the bug of 3.17.2): every id in the program that is made without a value - the two above were the only
  ones ever asked whether they are "none".
- **The compiler's bug-finding warnings** over every source file of both programs: 1,172, read by kind. 583 are a name used twice in
  one function (harmless); 529 "this might be null" - the 94 places in fermata's own code were each looked at: 61 test for it first,
  the other 33 are the compiler not following a loop; and the handful that were real are in the list above.

### Checked here
- The core tests, all of them, on the finished code (ALL TESTS PASSED), built with the realtime guard: no allocation, lock, sleep,
  file or socket call inside the audio thread anywhere in them (the guard's own check - a pretend engine that does all four - reported
  all four). The stress test the same. New parts of the tests:
  - **The fx join:** a fix join as made stays one; the corrected piece replaced by another take - the mark on the piece that stayed
    comes off, and the join is counted (the edit points after it one higher); with its crossfade moved, it is committed like any edit
    point; both marks but two different takes - both come off; a retimed or tuned part against its own take stays; pieces with no
    name and no take known stay (the off-screen check's project has such pieces, and caught a first version of the rule that got
    this wrong); a piece waiting for corrected audio is left.
  - **The MIDI port:** asked for sixty times a second for a minute and never there, the list is read 30 times (it was 3,750); another
    name, or after a port has been opened, at once; across the clock's wrap.
  - **The key watcher:** resting it looks about 10 times in 0.4 s, watching about 100.
  - **The stage mix:** given the same five times, then something else - the change is heard as before.
- The address and undefined-behaviour check (the tool that finds memory errors): the stress test, the time format, remote hub and
  ReHarmoniSer tests - nothing reported. **The core tests under it could not be finished:** this test file has grown into one very
  long function, and compiled the way the check needs it the compile did not end in an hour; compiled the slow-running way, it ran
  clean through about four fifths of its sections and was then stopped (one made-up-reverb loop in a test would have taken hours).
  Nothing was reported as far as it got. Putting this right - the test file in parts - belongs to a later part of the check.
- The thread-clash check, on the finished code: the stress test (takes, plays, plan rebuilds, plug-in slot and send changes, all
  against a running audio thread) and the remote hub test - nothing reported. **The core tests under it were not run,** for the same
  reason as above.
- **Not run in this build:** the readers' fuzz test and the long-session test, which belong to their own areas of the check. With
  the two half-done runs above, they are the first things of the next part.
- The windows, built and opened off screen at 1920 x 1040 on the check project, checking themselves in the log, none wrong: the edit
  window's versions strip (left alone for 3 s: drawn 5 times, it was 30; drawn again within half a second of the timeline being
  scrolled, and of a comment being ticked off behind its back - the picture was looked at); Find other versions across an edit
  point and with Match pitch and Prepare all (10 lines measured, 10 ready, none failed); the Trim window on a fix join (its mark and
  join line on the crossfade's middle); the main window (the picture was looked at: the menu bar's boxes at their right widths, the
  meter scales' figures as before); the mastering window, the mixer, the take and edit windows. (Find other versions' status line
  is still cut short when its text is long - known; its tooltip has all of it.)
- Idle cost: measured thread by thread, old code and new built the same way and run twice each (the figures above; the two runs of
  each agreed to within a tenth of a percent on the main thread).
- The changed windows' source, clean; the Windows-only code; the key map tests; the compatibility check; fermata:Live's recorder
  tests: all passed. Not checked: anything on Windows itself, real MIDI ports, and listening.

## 4.2.31
Built 21 December 2026 (the conversation for both programs; built with Claude Fable). The pitch auditioning tool: Find other versions measures
how sharp or flat every version is against the marked part, can tune a version to it as it goes in, and makes the versions' audio ahead of
listening. And a join whose crossfade was moved away from it - an "fx" join - now sits on the middle of its crossfade, like every other.

Planned on 20 December 2026: "Could we also look at pitch - when doing right click of a 1/2 selection and it brings up a list of other
possibilities from the Take window, we currently have the option to make the speed change so that it fits the speed of the track already in
there. Could you please investigate how fesable it would be to make any pitch discrepencies work too? Like if the other takes are slightly
sharper or flatter, fermata could pitch adjust it to make it fit, the user would get the choice to have it done automatically or manually.
I think also there should be a tick box to have 'audition at changed pitch & tempo' so the user can audition the takes in place as it were.
Though I assume this could take a lot of time to process so perhaps each possible version should have this as a seperate sort of build it so
I can listen at correct pitch and timing?" - and on 21 December: "Can we now build the part of this that needed Fable?" - "Build it".

Asked for on 21 December 2026, with a video: "I am still having trouble with how the edit or 'join' line that fermata shows is displayed.
The fx mark is at the correct point: the middle of where the In and Out streams are. BUT this 'join' line in the trim window, and the place
where the two audio regions seem to change, is wrong. In this case it comes a little before where the actual crossfade is. Why is this, and
can we make it so that it displays in the correct place" - "I want the join mark to also be where the middle of the crossfade is, always
please!" - "build it".

**How it was (the join).** Every join has a mark - where the second piece begins - and a crossfade kept separately, which the Trim window
can move away from the mark. For an ordinary edit point the mark is moved onto the middle of the crossfade after every change (the sound
stays the same sample for sample). A join made by an offline fix ("fx") was left out of that altogether. In the video such a join had its
crossfade 509 to 771 ms after its mark: the edit window changed regions, and the Trim window drew its "join" line, half a second before
the sound changed; only the fx mark was on the crossfade.

- **An fx join whose crossfade has been moved away from its mark is put on the middle of the crossfade**, as edit points are: the
  pieces' edges in the edit window, the fx mark and the Trim window's join line agree. The sound does not change. It happens at once
  for the joins already in a project, when it is opened.
- **The Trim window's "join" line** (and its 0 ms) goes on the middle of the crossfade whenever it is put on the join - on opening,
  on going to another join, and with Centre on join. It used to go on the start of the second piece.
- **Left as it is:** an fx join exactly as the fix made it. There the crossfade lies against the mark on purpose - inside the corrected
  audio, 30 ms long (60 ms where the ReTimEr hands back) - so the mark is at most half of that, 15 ms (30 ms), from its middle. Moving it
  would take that much off the fixed stretch each time the same stretch was fixed again.

**How it was (the pitch).** Find other versions could make a version fit the marked part's tempo (Make it fit, 4.2.16), but a version from a take
where the choir had sunk, or was sharper, went in at its own pitch: the join was heard. Nothing said how far apart the two were. The
fitted audio was made only when Audition or Use was pressed, one version at a time, and nothing else could be listened to meanwhile.

- **Every version's pitch is measured** against the marked part, on a thread of its own, one version after another, and shown on its
  line: "pitch +18 c, drifting to +27" - the version is 18 cents sharp where the marked part starts and 27 where it ends. One figure
  when it does not drift. "(unsure - check by ear)" when there is under a second and a half of music to go by or the measurement
  does not agree with itself; "could not be measured" when there is nothing to go by. The marked part is measured as the edit plays it
  (its fixes and edit points included), on the main microphones, as the search listens to it.
- **How it is measured.** Twenty times a second, every partial that stands out of the sound between 120 Hz and 3.4 kHz is read to a
  fraction of a cent (from how its phase turns, not from which bin of the spectrum it fell in). Over two seconds at a time, all the
  partials of each performance make a picture of which pitches sounded; the version's picture is slid over the marked part's, and the
  slide at which they agree best is the difference there - every voice and every partial at once, with no need to know the notes. A
  line is drawn through those answers, counting the ones nearest the two joins most. It follows a drift only when the music is at
  least 6 seconds and the drift is more than the answers' own scatter.
- **Match pitch** (a tick box under Make it fit): a version goes in tuned to the marked part, by its measured line - or by the cents
  set by hand in the box on its line. A difference under 5 cents is left alone. With Make it fit ticked too, tempo and pitch are done
  in one pass; on its own, the version keeps its own tempo and length (everything after it moves, as a version always did) and only
  its pitch moves. "Extra each side" applies to both. It moves the whole version - the choir's tuning as a whole - not single notes
  or singers: that stays the ReHarmoniSer's work.
- **The cents box on each line** says "auto" (the measured line is used). Click and type a figure - "-20" lowers the version by 20
  cents - or nudge it a cent at a time with - and +; type "auto", or clear it, to follow the measurement again. Up to 200 cents either
  way.
- **How the pitch is moved.** As a tape machine moves it: the take is read a little faster or slower, which moves every partial of
  every voice by exactly the same interval and keeps the microphones' samples side by side; the stretcher (Signalsmith Stretch, as in
  the ReTimEr) then takes up the difference in length. The stretch library can move the pitch itself, and that was built and
  measured first: in a chord's low notes it moved single partials by as little as half of what was asked (10 cents out on a 20 cent
  change), so it is not used.
- **Prepare** (on each line) and **Prepare all** make the versions' audio ahead of listening - fitted, tuned or both, whatever is
  ticked - one after another in the background. A line's button says how far it is ("43 %"), "Queued", "Measuring", then "Ready".
  The ones that are ready are auditioned while the rest are made. Audition or Use of a version that is not made yet makes it first,
  ahead of the queue, and plays it (or puts it in) as soon as it is there.
- **Stop** stops what is playing. With nothing playing it cancels the audio that is being made and what waits to be made.
- **Nothing is measured or made while Rec is on or a track is armed**: the lines say so, and it carries on by itself afterwards.
  Pressing Audition, Use or Prepare for a version that has to be made while Rec is on asks first, as the ReTimEr does. (Make it fit
  used to start regardless.)
- **The list** has two lines of text for each version (the take, the place and the match; its tempo and pitch and what will be done
  about them), and the window is wider and taller for it (920 x 640).
- **The new pieces and files** are named for what was done: "(retimed fit 104.2%, pitch -18c to -27c)", or "(tuned -18c)" when only the
  pitch moved.
- **The help page** of the edit window says so.
- **Shared:** `src/core/Edit.h` - `EditDef::commitJoin` also commits a fix join whose mark no longer lies within its crossfade.
  `src/core/TakeMatch.h`, `.cpp` - `PitchPrint`, `pitchPrintOf`, `PitchOffset`, `pitchOffset` (the measurement) and
  `mixRange` (a take's files mixed to one channel; `analyseRange` now reads through it, unchanged in what it gives);
  `src/core/Retime.h`, `.cpp` - `PitchLine`, `Stream::pitch`, `Request::cents0 / cents1 / word`, the cents and `fitTempo` of
  `makeFitPlan` and `applyFit`, and the `pitch` of `stretch`. A plan with no cents is made and rendered exactly as before.

### Checked here
- The core tests, all of them (ALL TESTS PASSED), with these new parts:
  - **The measurement**, on made-up choirs (four voices of three singers, every singer with their own tuning and vibrato): the same
    music 6 % slower and 10 cents sharp at its start, 30 at its end, measured as +8.7 to +31.7; 40 cents flat over five seconds and
    5 % faster, measured as -40.4; the same pitch sung by other singers, within what is left alone; a performance against itself, 0;
    one second of music, an answer marked unsure; silence, none; 150 cents off (further than is looked for), no confident answer. A
    steady note is read to under a fifth of a cent wherever it falls between the spectrum's bins.
  - **The pitch through the stretcher**: 5 % slower with a line from 10 cents down to 30 down, measured afterwards as -10.1 to -29.3,
    the length exact to the sample; no line, the pitch as it was; the tempo untouched and 50 cents up, measured +50.4; a steady
    three-note chord 20 cents down, every one of its 16 partials within 2.6 cents of that (with the stretch library's own pitch change,
    tried first, the three lowest came out about 10 cents short).
  - **The plans**: made to fit and tuned in one plan (the line from the first join to the version's end, held in the extra audio
    either side; nothing after it moves; the piece named for both); tuned only (its own length, everything after it moved as for a plain
    version, named "tuned"); nothing to change, refused; more than a whole tone, held to it.
  - **The join**: a fix join whose crossfade was moved 0.2 s after its mark, or 0.2 s before it, is committed - the pieces' edges on
    the middle of the crossfade, the fades at the same times, the sound the same sample for sample, and nothing more to do the second
    time; a fix join as the fix made it (centred, or the crossfade beginning or ending at the mark) is left.
- The windows, built and opened off screen at 1920 x 1040 and 1280 x 720 on the check project, checking themselves in the log, none
  wrong: **Find other versions** with both boxes ticked and Prepare all pressed - all 10 lines measured, the 4 that needed audio made,
  every line Ready, nothing failed (the picture was looked at: two lines of text a version, the cents box with - and +, Prepare,
  Audition, Use this one; the window fits both screens); across an edit point, as in 4.2.30; **the Trim window** on a fix join whose
  crossfade had been moved a third of a second: the pieces' edges went onto the crossfade's middle with the fades where they were, and
  the join line is on that middle (the picture was looked at); the Trim window's own undo and Write Back, as before. (The check
  project's takes are copies of one made-up recording: every pitch there is 0, so the tuning was only heard by the tests above.)
- Every window file compiling, the Windows code check, the key map check, compatibility and fermata:Live's recorder tests: all passed.
- A Python prototype of the measurement on harder made-up choirs (reverb, rubato, wide vibrato) before it was written: see the notes.
- **Not checked here:** real takes, and listening. Whether a tuned version sits well at its joins, and how the stretcher sounds on
  twenty real microphones, can only be judged by ear. The measurement has not met a real choir yet.
- **Seen, not changed:** the join in the video is between two different takes, yet fermata calls it a fix join (no edit number, "fx"):
  the second piece still carries the fix mark of a repaired piece that used to stand before it. Asked about separately.

## 4.2.30
Built 20 December 2026 (the conversation for both programs). Find other versions works on a marked part that runs across edit points, or over
a ReTouch, ReHarmoniSer or other fix.

Asked for on 20 December 2026: "I'm wondering, also, if there is a way to make it so that fermata can look for 'alternative' versions of
selections that include an edit point. An edit being present, or a reharmoniser or retouch bit shouldn't mean that an alternative cant be
found as the timing should still basically be the same, as well as the harmonic content. I belive, for some reason fermata just isn't
looking, or isn't building the sensing to match it, but it should be able to" - "build it".

**How it was.**
- Find other versions was greyed out in the right-click menu unless the marked part lay inside the piece clicked, and refused with "The
  marked part must lie within one piece of the main track (it runs across an edit point, or over a gap)" before anything was searched. A
  fix (ReTouch, ReHarmoniSer, Pitch and the rest) makes a piece of its own, with joins either side, so a part marked over a fix was
  refused the same way. The reason: what to look for was cut from the ready-made analysis of the ONE take the piece came from.
- A piece whose take was not in the take window was looked for on its own, with none of the music either side (the weaker search).

- **The marked part may run across edit points**, and over the pieces fixes made. It is then looked for as the edit plays it: its
  pieces are read with their crossfades and the fixed audio, the main microphones mixed as a take's analysis mixes them (the tracks
  given the role Main, else those named as a main pair, else the first four), without the volume changes or the overdubs - the takes
  have none - and with the edit's own music either side, as before. That takes a moment, on a thread of its own: the window says
  "Listening to the marked part as the edit plays it...", then searches every take as before. The title says "across N edit points";
  the line at the bottom shows all of what it says when the mouse rests on it (it is often longer than the window).
- **The menu offers it on any piece the marks cover.** A marked part over a gap in the edit, where there is no music, is still refused,
  with a message that says so.
- **The takes it was cut from:** a take the marked part comes from in part is searched like any other, and its version of the whole part
  is listed with "(partly in the edit now)". A part that comes wholly from one take, straight on (pieces cut where a fix was made), leaves
  that take's own place out of the list, as a single piece always did.
- **The new joins** of a version are placed against the first piece's audio (where the marked part starts) and the last piece's
  (where it ends). Using a version replaces everything between the marks - the fixes in it too: the version's audio is its take's own.
  Volume changes stay on the timeline.
- **Bars:** when the takes have their bars entered, the bars of every take the marked part comes from count.
- **A piece whose take is not in the take window** is looked for the same way - as the edit plays it, now with the music either side.
- **The help page** of the edit window says so.
- **Shared:** `src/core/Playback.h`, `.cpp` - `segmentsForMatching` and `mixForMatching`: an edit's pieces on chosen tracks, mixed to one
  channel the way a take's files are mixed for take matching. Nothing calls them but fermata's Find other versions.

### Checked here
- The core tests, all of them (ALL TESTS PASSED), with one new part - **a marked part across an edit point**: two made-up takes of the
  same 24 chords (one quieter, starting a second later), and an edit of the first 6 seconds from one and the next 6 from the other. A
  stretch of one piece, mixed as the edit plays it, gives exactly the analysis its take's own files give; a part marked across the edit
  point, with the music either side, is found once in each take, at the right place in each (within a tenth of a second).
- The window, built and opened off screen at 1920 x 1040 and 1280 x 720 on the check project, marked 1.5 s either side of its first edit
  point: it opened (it used to refuse), listened to the edit and searched every take, checking itself in the log; the picture was looked
  at. (The check project's takes are short made-up recordings, so what it found says nothing about real music.) The line at the bottom
  was cut short there, as it has been whenever it says a lot: it now shows all of it when the mouse rests on it - changed after the
  pictures were taken, and compiled.
- Every window file compiling (the finder and the edit window), the Windows code check, the key map check, compatibility and
  fermata:Live's recorder tests: all passed.
- **Not checked here:** your real takes. Mark across an edit point, and over a ReTouch fix, in a piece with several takes of the same
  music, and see what it finds.

## 4.2.29
Built 20 December 2026 (the conversation for both programs). The figures along a level line say only levels that hold; every point of a
volume change says its amount; a right-click inside a change opens its box; and a change made in that box while it plays is heard at once.

Asked for on 20 December 2026, with a video: "WHy when I try to add 8dB of gain to these three clips does fermata only at 6.8dB?" - "but,
if I then click on the automation point there (the green one) it DOES say 8dB? Weird" - "Yes, please fix the labelling"; then "also, if I
right click on the area where the volume change is, I'd like for there to be an option 'change clip gain amount'. As well, I'd like all
the automation dots to always display the amount at that point."; and "if I press play on the pop up box where you type in the gain
amount and it is playing back, changing the gain changes the gain in real time as it's playing. I think at the moment it continues
playing at the volume set when it begins playing - I'd like it to track any changes live."

**How it was.**
- The sound was right: +8 dB. The figure was not. A level line writes a figure where each piece starts, and where its level settles. A
  piece that starts partway up the change's fade-in (0.3 s long) got the level at its first sample - +6.8 dB - and the +8.0 dB where
  the fade-in ends, a pixel or two further on, was left out, because two figures are never written over each other. The green point
  says its own amount, +8 dB, so the two disagreed.
- A point of a volume change said its amount only while it was held.
- A change was opened by a double-click on its line or a corner, or one click on its triangle; a right-click in the middle of it offered
  only new changes.
- Play in the Volume adjustment box read the music a few seconds ahead with the change as it was when Play was pressed: what was
  changed in the box after that was heard only after Stop and Play again.

- **A level line's figures are levels that hold.** A piece that starts in the middle of a fade (of a volume change, or anything else
  that glides) gets no figure at its start; the figure comes where the level settles. The same at a piece's end: a level still on its way
  somewhere gets no figure there.
- **Every point of a volume change says its amount** beside it, small, in the points' colour: "+8.0 dB", "0 dB", "-6.0 dB", "off". The
  first point of a track's change has it on its left, the last on its right, a point at the end of a level part on its left (over that
  part) and the others on their right; above the point when the track's row has room, below it when not. Two never lie over each other:
  an amount other than 0 dB is placed first, so a corner's "0 dB" gives way. The point being dragged shows its amount and time, as
  before. Where a point says the same figure the level line would, the level line leaves its own out.
- **Right-click inside a volume change: "Change clip gain amount..."** opens that change's Volume adjustment box - the amounts, From,
  To and the fades - as a double-click on its line does. Inside it on a track it changes, that change; on another track, any change
  over that time. ("Change this volume adjustment..." is still offered on the line of an older kind of change.)
- **While the box's Play plays, every change in the box is heard at once**: a fader moved (followed twenty times a second while it
  plays), an amount typed, From, To or a fade changed, a track added or taken out. The play goes on without a break; the new level
  glides in over 15 ms, so a fader moved while it plays does not click. A track the change had at Off when Play was pressed has
  nothing to bring back: turned up, the play starts again from where it is.
- **The help page** of the edit window says so.
- **Shared:** `src/core/Playback.h`, `.cpp` - `AreaFix`, `areaFixFor` and `PlaybackSession::setAreaFix`: a volume change altered while
  an edit plays, put right in the sound as it is handed over; `src/core/AudioEngine.h` - `AudioEngine::setAreaFix`. Nothing changes
  unless a program calls them (fermata's Volume adjustment box does; fermata:Live does not).

### Checked here
- The core tests, all of them (ALL TESTS PASSED), with one new part - **a volume change altered while it plays**: a made-up edit with a
  +6 dB change, played block by block as the audio device would. Heard at +6 dB; the amount changed to -6 dB while it plays: at -6 dB
  within 15 ms and one block, gliding there with no jump; the change's end then moved a second earlier: the level back to the piece's own
  after the new end and still -6 dB before its fade-out. Also: a change that is unchanged needs nothing; one taken away goes back to the
  plain level; one that had a track at Off and turns it up starts the play again; a track newly added is changed from its plain level.
- The windows, built and opened off screen at 1920 x 1040 and 1280 x 720, checking themselves in the log, none wrong: **the level
  figures** - a piece starting partway up a +8 dB change's fade-in, on both tracks: +8.0 dB is said, no figure part way up; **the points'
  amounts** - each point labelled, none over another (the 0 dB corners give way where the change is only a few pixels wide); **the
  right-click** - inside the change finds it, a sample before it or at its end finds none. The pictures were looked at: the amounts
  small and readable beside the green points, the first on the left, the rest on the right. The volume-points check of 4.2.25 passes as
  before. At 1280 x 720, the 4 problems are the edit window's "... Takes ..." line, cut as before.
- Every window file compiling (the edit window and the box), the Windows code check, the key map check, compatibility and fermata:Live's
  recorder tests: all passed.
- **Not checked here:** the sound itself through an audio device - there is none here. The core test plays the edit the way the device's
  callback does, but listen to a fader moved while the box plays, and to typing an amount, for clicks.

## 4.2.28
Built 20 December 2026 (the conversation for both programs). A bus send at Off can be automated; the box that says what Ctrl / Alt /
Shift do moved to where there is room, opaque, with its words checked; a plug-in installed in another folder on another computer is
found.

Asked for on 20 December 2026: "In the mixer, the bus sends. I think in the automation lanes, even if a bus send is technically 'off' I
still need it to show up in the list. For example, the default position in the mixer migbt be to send nothing to the bus, so it sits at
'Off' in the mixer. BUt then I want to draw in some automation send. Because it's 'off' it's not listed in the avaliable automation
list. Can we make it so that all busses are able to be automated to, even if they are technically 'off'?" - "Yes, go for it!"; with a
video, "can we put that translucent yellow box that appears in the top left corner when ALT, CTRL or SHIFT are pressed, into a place
where there is actually space for it. Perhaps in the top right area somewhere. At the moment it isn't readable. OR it could go there
still but it would need to be a opaque box so it's readable. Can we also check the text written there is accurate." and "Please assume a
standard 1080p screen with standard ratio sizing". And on 19 December, a project opened on a laptop: "why am I getting this warning on
this laptop? ... even though I have the correct plugin installed" - "No compatible plug-in format exists for this plug-in".

**How it was.**
- The automation list of a row offered only the sends the strip already had. A bus never sent to has none, so it was not offered; and a
  send turned down to Off was not saved, so after the project was opened again it was gone from the list - and any automation drawn on
  it with it: a lane only drives a send that exists. So automation drawn on a send whose dial sat at Off played until the project was
  closed, and then did nothing.
- The box that says what Ctrl, Alt and Shift do was drawn see-through into the corner above the first track's name, 240 pixels wide,
  over the LANES key and the "fx joins" box, its words squeezed to fit. Its words in the edit window did not mention the points of a
  volume change (Alt + drag one moves it on every track, Alt + click its line makes a point on every track, Shift makes the steps
  fine), and Ctrl + Shift said only "redo".
- A project keeps each plug-in by the full path of its file on the computer it was saved on, and fermata looked there and nowhere
  else. Installed in another folder - or not installed at all, or a plug-in of another kind than VST3 - the plug-in library said "No
  compatible plug-in format exists for this plug-in" for all of them.

- **Every bus is in a row's automation list**, as the mixer offers it on that strip (the same buses, in the same order), marked
  "(off)" when its send is at Off and "(automated)" when points are drawn on it. Picking one that the strip has no send to yet makes
  the send, at Off - nothing is heard until you draw. A bus the strip could not send to without feeding back into itself is listed as
  "(would loop)" and cannot be picked.
- **A send at Off that has automation drawn on it is kept** when the project is saved, with its own settings (pre or post fader and the
  rest), and the player makes such a send if a project from an older fermata lost it. A send at Off with nothing drawn on it is still
  left out of the file, as before.
- **The box is now at the top right of the tracks** (and of the takes in a take window), just below the strip at the top that stays in
  sight, so it covers no control - only audio, and only while the keys are held. It is opaque, as tall as its words need, in larger
  writing (13 point, the keys in 14 point bold), up to 440 pixels wide. Clicks go through it.
- **Its words were checked against what the mouse does** with each mix of the keys, in both windows. Added in the edit window: Alt -
  "Drag a point of a volume change: move that point on every track of the change", "Click a volume change's line: a new point there on
  every track" (and the lasso's line now says a fade's corner is still dragged as a fade); Alt + Shift - the same point on every
  track, in fine steps; Shift - "Drag a point of a volume change: fine steps"; Ctrl + Shift - dragging a track's clip to another track
  and adding a run of tracks to the selection by their names (both already did that), as well as redo; Ctrl + Alt + Shift - the run of
  tracks too. With automation shown: Alt + Shift fine steps as Alt, Ctrl + Shift deletes a point as Ctrl and Shift do; Alt's line
  reworded ("fine steps, and snap does not catch it"). In the take window: Ctrl + Shift - adding a run of tracks by their names. The
  rest was right as it was.
- **A plug-in that is not where the project says** is looked for on this computer: first in its list of plug-ins (filled by a scan -
  the same plug-in, by its id, wherever it is), then in the VST3 folders (a file of the same name, in any sub-folder). Found, it starts
  with all its settings; the log says where it was found, and the project keeps the new place when it is saved. Not found, the
  message says plainly: "it is not installed on this computer", and where it was on the computer the project was saved on. A plug-in of
  another kind (AU, AAX, VST2) is named as such: "fermata uses VST3 plug-ins only". A plug-in on the ignored list, or one that crashed
  a scan, is never taken.
- **The De-hum tab in ReTouch is as tall as the others** until it has hums to list. It always took two more rows than the other tabs, for
  its list, so before Find hums (or when nothing is found) there were two empty rows between Find hums and the Add / Soft <-> Hard row,
  and under the tab buttons. Now Find hums sits on the first row and Add / Soft <-> Hard on the third, level with Consonants and De-hum,
  as the Gain tab's rows are; the two rows for the list are added once hums are found (and go again if a new search finds none).
- **The help pages** of the take and edit windows say where the box is, and the edit window's that a send at Off can be automated.
- **The six checks for 4.2.27**, run after that zip went out: all passed (compatibility, fermata:Live's recorder tests, the Windows
  code check, the thread and real-time checkers - no reports - the sandbox and its recording stress test - no overruns - and every
  window file compiling).
- **Shared:** `src/ui/SpectralWindow.h` - the De-hum tab's rows (`HumPanel::rowsWanted`); `src/core/Project.cpp` - `Project::mixerToVar` keeps a send at Off that an Edit's automation lane with points drives;
  `src/core/Playback.cpp` - `automationPlanFor` makes, at Off, a send a lane with points drives that is not there (only to a bus or a
  track that exists, never to itself).

### Checked here
- The core tests, all of them (ALL TESTS PASSED), with one new part - **a bus send at Off, automated**: a made-up project with a track,
  two buses and a lane with points on a send to the first, which the track never had. The player makes the send, at Off, and drives
  it (-6 dB where the lane says -6); a lane to something that is not a bus or a track, or to the track itself, makes nothing. Saved:
  the send is in the file, at Off, pre-fader as it was set; a send at Off with nothing drawn on it is not. With the lane's points
  taken off, the automated send is left out again.
- The windows, built and opened off screen at 1920 x 1040 and 1280 x 720, checking themselves in the log, none wrong. **The keys box**,
  in the edit window and in a take window, for each of the seven mixes of Ctrl, Alt and Shift: shown, saying exactly what the window's
  list says for those keys, inside the view, to the right of the names and below the band at the top - 440 pixels wide, 47 to 107
  tall (the pictures were looked at: top right of the tracks, opaque, every line readable). **The send lanes**: a bus the first track
  has never sent to is in the list as "(off)"; picked, the send is made at Off and the row shows it; with points drawn the player
  drives it and the mixer is saved with it, still at Off. **A plug-in elsewhere**: a made-up "Check Reverb.vst3" in a vendor's
  sub-folder is found from a Windows path saved on another computer (the bundle, not the file of the same name inside it); one on the
  ignored list is left alone; a plug-in that is nowhere gets "it is not installed on this computer"; an AU one is named as such.
  **De-hum**: the tab, before Find hums, as tall as the Gain tab at full width, Find hums on the first row and Add / Soft <-> Hard on
  the third (pictures looked at side by side).
- Every changed window file compiles here (the edit and take windows, ReTouch, the plug-in host, the mixer window, fermata:Live's
  Fixer); the Windows-code check, the key map and help pages test, the compatibility check and fermata:Live's recorder tests pass.
- **Not checked here** (no plug-ins, no Windows, no real mouse or keyboard on this machine): a real plug-in found in another folder
  and its settings going in; the keys box with keys really held; the lane menu itself (its list is the same function the check
  used, but the menu was not opened); a send at Off automated and heard. The six checks every delivery can run were not run on this
  build: last run on 4.2.27, one build ago.

## 4.2.27
Built 19 December 2026 (the conversation for both programs). ReTouch's "The audio changed while the repair was being made" warning: it
now says what really stopped the write-back, and a track whose recording is shorter than the piece no longer stops it at all.

Asked about on 19 December 2026, with a picture of the ReTouch window after a Denoise on 20 channels: "What is this warning?" - "The
audio changed while the repair was being made, so nothing was changed. Please try again." - and, once it was explained, "Yes" to both
parts of the fix.

**How it was.** When Write back (or playing the fixed sound) could not put the repaired audio into the edit, the window always gave the
same reason: the audio had changed. That is only one of several reasons the edit can refuse. Another one is quite likely in a session
with many microphones: **one track's recording started a little later, or stopped a little sooner, than the piece says** (a microphone
armed late, a recording that stopped early on one track). Its file then holds less than the piece, so its repaired file could not reach
the whole stretch that was fixed, and the edit refused the fix **on every track**, each time it was tried.

- **A track whose recording is shorter than the piece no longer stops a fix.** Where that track has no recording, it was silent before
  the fix and it stays silent; everywhere else it is fixed as asked, and the other tracks are fixed over the whole stretch. This holds
  for ReTouch, De-click, Denoise, the consonant tools and Gain in the ReTouch window, Noise mode, the Pitch curve and Pitch process, on
  a marked part or an overdub. (The ReHarmoniSer already did this.) The log says when it happens: "... has no audio for 1.250 s of the
  fixed stretch (its recording stops sooner than the piece): it stays silent there, as it was".
- **When the edit does refuse, the window says why**, in words: the piece it was made for is no longer in the edit, or has been changed
  since; the piece is out in another program; not every track's repaired file was made; a repaired file has gone from the disk; a
  repaired file does not reach the whole stretch. The same goes for the Pitch curve and Pitch process windows and the take window's
  ReTouch and Pitch curve. Nothing in the edit is changed in any of these cases, as before.
- **Shared:** `src/core/AudioOps.h`, `.cpp` - `PieceResult::sourceStartsLater` / `sourceEndsSooner`, set by `fixPiece`; `src/core/EditFix.h`
  - `applyRegionJob` takes a repaired file that stops where its source does, and its refusals are worded for people (the sample numbers
  go to the log only); `src/ui/SpectralWindow.h` - `RepairContext::whyNotApplied` (optional: fermata:Live's Fixer sets none and keeps
  the old words).

### Checked here
- The core tests, all of them (ALL TESTS PASSED), with one new part - **a track whose recording is shorter than the piece**: a made-up
  piece of 6 s on three tracks, one whose file stops 2 s early and one whose file starts 2 s late. The fix code says so of each file; a
  fix from 1 s to 5 s is put in, and the edit, played, gives: every track corrected where it has audio, including the first track past
  the second's end; the short tracks silent where they were silent before; outside the fixed stretch everything as it was; the edit's
  length the same. A fix ending a sliver before the piece's end is taken to the end (no sliver of a piece is left). A repaired file
  that is short for any other reason is still refused, and the reason is in words without sample numbers.
- The fix windows built and opened off screen at 1920 x 1040 and 1280 x 720 - ReTouch (with a fix and Write back on a marked part and on
  an overdub, then Undo fix), Noise mode, Pitch process, Pitch curve, the ReHarmoniSer, and an edit's mixer starting its plug-ins: 25
  checks "as it should be" at each size, none wrong.
- **Not checked here**: the warning in the picture itself - no log of it was seen, so it is not known which reason it was; if it comes
  again, the window now says. A real recording with a shorter track. The six checks every delivery can run: they are run after this zip.

## 4.2.26
Built 19 December 2026 (the conversation for both programs), with Claude Fable. A big project opens sooner: an edit's mixer starts its
plug-ins the first time it is used, not when the project opens. And ReTouch, the ReHarmoniSer and the Pitch window open on an overdub
that is clicked with no marks set.

Asked for on 19 December 2026, with the session file of a big project: "now that I have many tracks, each with their own set of plugins
and multiple revisions of mix and edits, I think fermata is loading all the plugins as soon as the project is loaded, making the
loading time be quite long. Would making it so that ONLY plugins that are loaded in an active mixer would be loaded. So each time a
mixer is called on for the first time, is when the mixer is loaded, rather than all of them at the beginning of opening the session?"
And on 18 December: "if the user clicks on an 'overdubbed' bit of audio with no 1/2 selection made, then they should be able to bring
up any of the offline processor tools to manipulate that audio section (e.g. the retouch, reharmoniser etc..." - and the next morning:
"I tried clicking on an overdubbed bit of audio but it didn't allow me to open it in the retouch. Can we make it so it happens please?"

**How it was.** Opening a project started every plug-in of every mixer in it: the processing mixer's, the cue mixers', and those of
every edit's own mixer - and every edit has one, a whole mix with all its plug-ins. With a dozen edits that is a dozen more mixers'
worth of plug-ins started before the project could be used, every one of them for an edit that was not on screen. (The session file
lists the mixers; what is in them is in the files beside it, which were not sent, so how many plug-ins that is and how long they took
could not be counted here.) The offline tools read only the main line of takes: with an overdub clicked and no marks set they asked
for marks.

- **When a project opens, only the processing mixer and the cue mixers start their plug-ins.** An edit's mixer is read with every
  plug-in kept exactly as it was saved - which plug-in, in which slot, with all its settings - and none of them started.
- **An edit's mixer starts its plug-ins the first time it is called on**: when its edit window opens, when its own mixer window opens,
  or when the edit is played from anywhere else. A "Starting the plug-ins of ..." box names each plug-in as it starts (3 of 12). From
  then on that mixer is as it always was, until the project is closed. So the time the plug-ins take is no longer spent at the start
  for everything: it is spent once for each edit, when that edit is first used.
- **Nothing is started while a take is recording**, and nothing starts by itself when it stops - that is the moment the next take
  may have to begin. An edit window or mixer opened during a take shows the plug-ins by name as "not loaded" and a line says why;
  once the take is over they start at the next click anywhere in that window, or when that edit is played. The edit is never played
  without its plug-ins: a play asked for during the take says why instead.
- **A mixer that is never called on is saved back exactly as it was read** - the same plug-ins with the same settings, to the letter -
  and it does not count as changed.
- **Bounce, Listening copies, the exports and mastering are as they were.** A render has always worked on a copy of the mixer with
  plug-ins of its own, started for that render from the saved settings; it still does, whether the mixer itself has been started or
  not, and it leaves that mixer as it found it. If a plug-in of a mixer that has not started cannot be started for the render, the
  render stops and names it, as it does for a mixer that is running.
- **A plug-in that is missing or will not start** is told of when its mixer starts, in a box that lists them, and no longer at the
  opening of the project for the edits' mixers. Its slot keeps it with all its settings ("not loaded"), as before.
- A mix copied onto an edit's mixer that has not started changes what that mixer will be and still starts nothing.
- What this does not shorten: the processing mixer's and the cue mixers' own plug-ins are started at the opening, as before.
- **Click an overdub, with no marks 1 / 2 set, and press ReTouch (or Enter), ReHarmoniSer (or H) or Pitch**: the tool opens on that
  overdub - its own audio, on every track it has, from its first sound to its last. What the tool shows is the overdub alone, without
  what lies under it; Play in the tool plays the edit at that place, so the two are heard together, as they are in the edit.
- **Write back puts the corrected audio into the overdub**: it is still one clip, in the same place, with the same fades and the same
  level, and nothing else in the edit is touched. Undo fix takes it out again (Ctrl + Z too); the original files are never changed.
  The Pitch window has both its tabs, Pitch curve and Pitch process ("Process extra" as for a marked part).
- **An overdub is always worked on whole.** A part of it would have to become a clip of its own, and overdub clips move freely, so
  the parts could be slid apart afterwards. The box drawn in ReTouch, or the note picked in the ReHarmoniSer, still decides what
  changes inside it.
- **With marks 1 and 2 set the marks win**, as before: the tools work on the main line between them, and an overdub lying over that
  stretch is not part of it. A main piece clicked with no marks still opens whole, as before.
- **Not in this build**: Noise mode (it shows the main line of the whole edit; overdubs are not in its picture), the ReTimEr and
  Export for Processing are unchanged and do not open on an overdub.
- **Shared:** `src/core/Mixer.h` - `MixerState::asleep`; `src/core/Project.h`, `.cpp` - `Project::lazyEditMixers` (off unless a
  program switches it on: fermata does, fermata:Live does not), `waitingPlugins`, `wakeMixer`, a mix applied to a sleeping mixer
  starts nothing (`applyMix`), and `pluginsMissingFrom` counts what a sleeping mixer keeps as saved; `src/ui/SpectralWindow.h` - one
  more step for the off-screen check (`"fix-write"`: a fix, then Write back), never used by a program.

### Checked here
- The core tests, all of them (ALL TESTS PASSED), with one new part - **an edit's mixer read asleep**. A made-up project: a processing
  mixer and three edits, with stand-ins for plug-ins - on a strip, bypassed, on a bus and on a send - one of which never starts. Read
  the way fermata now reads a project: only the processing mixer's plug-in is started; the two edits' mixers that have plug-ins are
  asleep, the one with none is not; written out again, the mixers are to the letter what was read; nothing counts as changed. The
  first edit's mixer woken: its four plug-ins started once each, with the settings they were saved with, at the engine's rate (96 kHz
  asked for, 96 kHz given), its bypass as saved, the other edit's mixer still asleep, still nothing changed, still written out as it
  was read; woken a second time, nothing more starts. The second: the one that will not start stays in its slot as saved, the other
  runs. A render through a mixer that is still asleep starts its own four and leaves the mixer asleep; a render through the mixer
  with the plug-in that will not start is told its name and its strip (and is not, if that slot is bypassed). A mix put onto a
  sleeping mixer starts nothing, counts as a change of that mixer, and starts when the mixer is woken; a plug-in put into a sleeping
  mixer by hand makes way for a mix put there afterwards. With the switch off, every plug-in starts as the project is read.
- The windows, built and opened off screen at 1920 x 1040 and 1280 x 720, checking themselves in the log - 33 checks "as it should
  be" at each size, none wrong. **The mixer** (with a stand-in plug-in: that machine has none): the edit's mixer put to sleep, its
  edit window opened - the plug-in started, with its settings, the mixer awake; put to sleep again, and what a click in the edit
  window asks for - the same; again, and its own window opened - the same. **The overdub**: clicked with no marks, the tools are given it; with marks set they are not; a main piece clicked, they are
  not. Then the edit window's own ReTouch button: the window opens on the overdub's three seconds; a fix on a box and Write back;
  afterwards the overdub is one clip still, the same one, its place, length and fades as they were, both its tracks on corrected
  files that are on the disk, the pieces under it untouched; Undo fix - it plays its own files again. The ReHarmoniSer and the Pitch
  window opened on it through their buttons (the pictures were looked at: the overdub's own audio, 0 to 3 s, in each). The pitch job
  the Pitch window makes for an overdub, run by the check itself with a second extra at each end: one clip still, where it was, on
  new files, nothing under it touched; and a job for only the middle of an overdub is refused, the overdub left as it was.
- The same tools on a marked part of the main line opened in the same run, as before (ReTouch, and with a fix made in it; the two
  Pitch windows; the ReHarmoniSer), and an overdub dragged and trimmed in the edit window - its eight checks among the 33.
- Every changed window file compiles here; the Windows-code check, the key map and help pages test, the compatibility check and
  fermata:Live's recorder tests pass.
- **Not checked here** (it cannot be on this machine: no plug-ins, no audio device, no Windows): real plug-ins starting when an edit
  opens, and how much sooner the big project opens - the log's "Opened ... in N ms" line and its "Mixer plug-ins started on first
  use" lines will say; an edit window opened during a take (nothing starts until a click or a play after it); a real mouse click
  reaching the window's listener (what the click asks for was run, not the click); a play of an edit waking its
  mixer (the same call as the edit window's, placed at the start of every play of an edit, but no play was run here); Write back in
  the ReHarmoniSer and Accept in the Pitch window on an overdub (they put the audio back through the same function the ReTouch check
  and the pitch job went through, but were not pressed here); how any of it sounds. The six checks every delivery can run were not
  run: last run for 4.2.22.

## 4.2.25
Built 18 December 2026 (the conversation for both programs), with Claude Fable. A volume change has points on each track's level line -
drag one track's, Alt + drag all of them, click the line for more; the consonant in a box quieter or louder; Play band - only the
pitch range of the box is heard.

Asked for on 18 December 2026, with a picture of an edit with a -12 dB change over two of its tracks: "the ability to draw automation
onto areas where I've changed the volume. For example in this section with a -12 dB volume drop across these two tracks, I want these to
be automation points written in that I can change and add more points to" - and, asked which way round the mouse should work: "Normal
click and drag to move one track's volume around. Alt+drag to move all that are in that batch together and by the same amount". And: "I
also want to use the 'Consonants' engine in the retouch module to be able to manipulate the volume of selected consonants. fermata does
a great job at identifying which bit of the selected area is a consonant and is able to remove it without disrupting the audio around
it. Can we use that selected consonant and add a way to lower/boost the volume of the selected consonant across the multitrack in the
retouch module? For example, one person has fedback that the 's' at the end of the piece is too loud, I want to quieten it without it
doing the whole selected square, just quietening the consonant inside it." - "Put them both in one build together please". And, while
it was being built: "I need to be able to make a selection in the retouch spectrogram and select a button that plays just the audio at
the frequencies selected (so if the selection starts at 500Hz and stops at 1KHz it will only play that 500Hz band. Anything above or
below will not be played."

**How it was.** A volume change was one shape for all its tracks - a level for each, one start, one end, one glide in and one glide
back - and it was changed only in its box, by numbers. The Consonants tab could copy a consonant, take it out and paste it, but not
turn it down where it stood; Gain turned the whole box down, vowel and all. Play always played the whole sound.

- **A volume change shows its points.** On each track it is on there is a small square at every corner of its line: where the change
  begins, where its glide in ends, where its glide back begins, where it ends.
- **Drag a point** and it moves in time and in level on THAT track only; the other tracks of the change stay as they are. **Alt + drag**
  moves the same point on every track of the change, each by the same time and the same dB. A point never passes the points either side
  of it. The first and the last point of a change stay at 0 dB (they are where it begins and ends) and move in time only. Nothing moves
  for the first 3 pixels either way, so a level can be changed without the time and the time without the level; hold **Shift** for a
  fifth of the way, for fine work. While a point is in the hand a label beside it says its level and its time. Dragged down to the edge
  of the row, a point is "off" (silent).
- **Click the line** between two points and there is a new point there, on that track; **Alt + click** puts one on every track of the
  change. A new point sits on the line, so nothing is heard of it until it is moved.
- **Right-click a point**: remove it (on its track, or on every track), type its level, take all the points away again ("Back to the
  plain shape"), or open or remove the whole adjustment. **Double-click a point**: type its level in dB.
- The mouse says what a click will do: a four-way arrow over a point, a cross over the line.
- A change whose points have been moved or added to is **drawn by hand**: each track has its own points from then on. The Volume
  adjustment box says so when it is opened for one: its faders move each track's whole shape up or down (a fader that is not moved
  leaves its track exactly as it is), From, To and the fades are greyed, and **Back to the plain shape** takes the points away - from
  where they began to where they ended, each track at the level its points reached, with the fades the change last had.
- A track whose points are all back at 0 dB is no longer part of the change; a change with no track left is gone. A click on a point
  that moves nothing changes nothing (a plain change stays plain).
- The points stay over their music, each one for itself, when the edit changes (a take put in or taken out before them, a piece slid,
  the ReTimEr). Each drag is one undo step. They are saved with the project.
- Taking hold of a point stops what is playing, as taking hold of a fade's corner does: the change is heard from the next play.
- **The level line's scale.** 0 dB is the middle of the row and 12 dB either way is four fifths of the way to its edge - nearly as
  fine as it was. The last fifth now holds what lies beyond: up to +36 dB, down to -48 dB, with "off" on the edge itself. Until now
  everything past 12 dB lay ON the edge, so a change of -12 dB - the one in the picture - could not have been seen to go any lower.
  Lines and figures already in an edit are drawn a little nearer the middle than before; nothing about how they sound has changed.
- **Consonants tab: "In the box" and Change its level**, in the ReTouch window and in Noise mode. Draw the box round the consonant
  (from about 2 kHz up), set how many dB quieter (-) or louder (+), from -36 to +12, and press Change its level: the consonant in the
  box is that much quieter or louder on EVERY track and channel. It is the consonant the stray-consonant ReTouch finds in the box - what
  Copy consonant would keep - put back at that level: the vowel and the room under it, and everything else in the box, are left as
  they are. A fix like the others: Play to listen, Undo takes it off, write back keeps it. Nothing is kept on the Consonants list.
- **Play band** (a button beside Loop in the ReTouch window and in Noise mode; key **F**). With a box drawn, it plays what Play would,
  but only the pitch range of the box - from its bottom edge to its top edge - is heard: an octave outside the box is 48 dB down. It
  stays on, lit, for every play from that window until it is pressed again; drag the box while it plays and the band follows. With no
  box it does nothing and says why. It changes only what is heard: no audio, no fix, no bounce and nothing recorded goes through it,
  and while a take is being recorded it is not applied at all.
- The ReTouch window's row with Play, Stop and Loop is 98 px longer (Play band), so at a narrow window its Undo / Redo / Write back
  buttons go to a second row a little sooner. The Volume adjustment box for a drawn change is at least 660 px wide (it was 560).
- **Shared:** `src/core/Edit.h` - `VolumeArea::Point`, `shapes` and what works on them (`makeDrawn`, `pointsOf`, `addPoint`,
  `addPointAll`, `movePoint`, `removePoint`, `makePlain`, `mapPoints`, `fit`, `tidy`), `AreaGain::pts` and `shift`; `src/core/Project.cpp`
  - a drawn change's points saved, read and hashed (`"shapes"`, only for one); `src/core/EditVersions.h` and `src/core/Retime.cpp` -
  the points carried with the music; `src/core/SpectralRepair.h` - `RepairParams::consonantKeep`; `src/core/AudioOps.cpp` - the
  consonant put back at a level; `src/core/Consonants.h` - `levelSpec`, `levelGain`, `levelText`; `src/core/PlayBand.h` (new) and
  `src/core/AudioEngine.h`, `.cpp` - `setNextPlayBand`, `changePlayBand`, `playBandOn`; `src/ui/SpectralWindow.h` - `RepairContext::band`,
  the Consonants tab's level controls, the Play band button. fermata:Live's Fixer gets Change its level; it has no Play band (its
  player is its own).
- **Asked for the same evening and NOT in this build** (it comes next, as 4.2.26): opening the offline tools - ReTouch, the
  ReHarmoniSer, the pitch tools - on an overdub that is clicked with no 1 / 2 marks set. Those tools read only the main line of takes
  today.

### Checked here
- The core tests, all of them (ALL TESTS PASSED), with three new parts. **The points**: a plain change shows four corners a track and
  keeps none of them; made drawn, none of a thousand places plays differently, and what is handed to the player and to the offline
  mixes agrees; one track's point moved leaves the other track as it was; a point never passes its neighbours, the ends stay at 0 dB,
  a level is kept between silence and +36 dB; a point added on the line changes no level; the corners numbered alike on every track,
  and a point added on every track at once; played through the pieces and across a join, each track its own shape; saved and read back
  point for point; a different undo state for every move; carried by music put in and taken out before it, and by a piece slid under
  half of it; the box's faders on a drawn change (the whole shape moved, a track added, a track taken off); a track back at 0 dB
  dropped, and with the last one the change is empty; back to the plain shape; music taken out from under every point - the change
  goes with it. **The consonant's level**, on a made-up sung vowel with an 's'-like burst, three channels of two tracks: at -6 dB the
  burst is 0.54 of what it was (all of it would be 0.50) and at +6 dB 1.91 (2.00), in the same proportion on the loud channel, the
  quieter one and the distant microphone; on every sample exactly what the ReTouch takes out, put back so many times; 0 dB changes
  nothing; not a sample moved 0.2 s away from the box; the vowel's own harmonics inside the box's pitch range moved by 1 %, where a
  -6 dB Gain box over the same square took 41 % of them. **Play band**: the filter by itself (through 500 - 1000 Hz a 750 Hz tone
  loses 0.05 dB, 250 Hz is 48.2 dB down and 2 kHz 48.5 dB, each edge 3.0 dB; a band from the bottom has no high-pass and one to the
  top no low-pass; each channel its own memory; silence in it after a stop) and through the engine (a take of 200 - 900 Hz tones
  through 4 - 8 kHz: nothing left to measure; the band changed while it plays to one that holds them: heard again; the play after it
  whole; asked for and taken back; and with a take recording beside it the play is heard whole, and through its band again when the
  recording is over).
- The windows, built and opened off screen at 1920 x 1040 and 1280 x 720, checking themselves in the log - every check "as it should
  be" at both sizes, none wrong. The points, worked on through the edit window's own mouse handlers as a hand would: a click on a
  corner changes nothing; a corner of the first track dragged later and up - that track only, to the level under the mouse; Alt +
  drag on the second track - both tracks, the same time and the same dB; a click on the line - one new point, the level there as it
  was; that point dragged past the edge of the row - off; taken away again; Alt + click - a point on both tracks at one time; the
  pieces and the playhead untouched through all of it; and the scale, there and back. The ReTouch window: Play band with no box (not
  lit, nothing played), with a 500 Hz - 1 kHz box (that band asked for, then the play, then the asking taken back), the box moved
  while it plays (the band follows), Play while it is lit, and switched off (the whole sound); the Consonants tab's new controls
  inside the panel, Change its level at -6 dB making a fix that changes the sound on every track and nowhere away from the box, and
  Undo. The pictures were looked at: the edit window with the points on both tracks' lines, the ReTouch window's Consonants tab, the
  Noise mode window, the Volume adjustment box for a drawn change.
- Found by these checks and put right before this went out: a variable named `far` (a word Windows keeps for itself - the Windows
  build would have failed); B was already the Brush in both windows, so Play band is F; the boxes for From, To and the fades did not
  look greyed for a drawn change, and now do.
- Every scene of the off-screen check was then run in one go at both sizes, as a look for anything else disturbed: 58 checks "as
  it should be" and two wrong at each size - the overdub dragged by its header, and the join drawn as a gap (4.2.19's and 4.2.20's
  checks). The same run of fermata 4.2.24, made for comparison, has the same two wrong and nothing else different but this build's
  17 new lines: in a run of everything the edit window is zoomed far out and a scene before them has left a gap in the check
  project, which neither check was written for. Run in their own group with this build, both are as they should be (all nine
  lines). So they are not this build's; why a full run leaves that gap is still to be looked at.
- What that full run found that does not fit: at 1920 x 1040 the same four lines as 4.2.24's run (a list box in the control-surface
  window and the Find other versions window's summary line, cut). At 1280 x 720 - not compared with 4.2.24 line by line - the edit
  window's "... Takes ..." read-out cut, and the ReHarmoniSer, the control-surface window and the Exports window scrolling. The
  ReTouch window, Noise mode and the Volume adjustment box have no finding at either size; the edit window has only its read-out.
- The Windows-only code compiled against stand-in headers ("Windows code: OK"); the key map and help-page tests, the compatibility
  check and fermata:Live's recorder tests pass; fermata:Live's Fixer window compiles with the shared code.
- **Not checked, because it cannot be here:** anything heard. No real output played a band, and no real 's' was turned down - the
  test's consonant is a burst of noise over a made-up vowel, which says the arithmetic is right, not how it sounds on a choir. No real
  mouse moved a point (the checks send the window the same events). The ReTimEr carrying the points has no test of its own: it makes
  the same call the two tested ways make. The Windows build itself.
- The six pre-delivery checks were not run for this build (last run: 4.2.22, three builds ago, all passed).


## 4.2.24
Built 18 December 2026 (the conversation for both programs), with Claude Fable. The Trim window works on its own copy - Write Back To
Clip; two buttons to hear the edit point; a shuttle dial; the METERS strip stays with the Main strip; a take's name always in view; a
name of your own for the listening copy with all the pieces in it; a denoise no longer refused for one track with nothing under the
room-tone box.

Asked for on 18 December 2026: "I KEEP coming back to this issue that is still not fixed. When I am in the trim window, if I make an
adjustment to the fade in that window, it does NOT write it back to the edit window immediately. Instead it sort of stores what you
want in the trim window. ONLY when the user selects 'Write back to clip' does it actually send that change to the edit window. That has
two good points, it means the user can click out of the box at any time to revert back to the original fade before opening the trim
window AND it fixes the issue of the undos undoing all the little adjustments that can be attempted before the actual fade change is
fixed and written back." Then: "Would BLOCKING the user from doing anything else solve that question?", "Pressing undo while in the trim
window would undo any adjustments made in the trim window ONLY - it's like a safeguarded place where the user only interacts with the
trim window while it is open ... they can do undos IN the trim window, but they can't touch the edit window while the trim window is
open", "Rename to 'Write Back To Clip'", and "blocking level you suggested is perfect". With it: "I also want to have 'play in stream
from edit' and 'play out stream until edit' which allows the user to hear exactly where the crossover point is. Could we also build a
rotary dial that allows the user to fast forward and rewind the audio. The further you pull it clockwise from it's default 12 o clock
position the faster it fastforwards and the further anti-clockwise you turn it the faster rewind it does. The smallest amount moved
makes it go 1/8th speed, 9 o'clock and 3 o'clock are normal speed and twisted round to just before/after 6 o'clock is quadruple speed
and it's all tiny steps inbetween" - "at the moment the only place the speed dial thing is located is in the trim window. But please
incorporate so that I could, at a later time, add it to the take and edit window". And: "in the mixer, I want the meters strip to
actually be kept with the Main strip at all times. So if I put the Main (default Red) strip in the side allocation or simply reorder it
in the centre, the meters strip goes with it." And, with a picture of an edit zoomed in: "when zoomed in and the start of a given take
is to the left of the user's view, the names of the takes in that light blue strip at the top of the multitrack is written with the
beginning of it lined up to the left hand edge, exactly like the name of the exact audio file". And: "I'd like to be able to name the
resulting file when exporting a 'Listening Copy' that contains multiple Edit Windows. At the moment there is no reference to which Edit
revision it is or anything like that, or a date, so if the user can get the chance to add their own name to the main file that would be
great". And, with a picture of the Noise mode window saying "The boxes do not reach any audio of" one of twenty tracks: "I am getting
this error (bottom left) when I try to denoise my audio file. What's going on? I have selected a quiet part where there is only noise
and it won't process it?" - then: "please just leave that track out but give a warning". "Build it without the checks".

**How it was.** Every adjustment in the Trim window went straight into the edit in the project: the edit window showed it, the project
was saved with it, and closing the Trim window without Accept kept it. 4.2.19 had only stopped each one being an undo step of its own.

- **The Trim window works on its own copy of the edit.** It takes the copy when it opens. The drags, the typed lengths, the fade
  shapes, the levels, Close gap - all of it is done to the copy; the waveforms show the copy and Audition plays it. The edit window,
  the saved project and the undo history know nothing of it. "Not in the edit yet" stands beside the buttons while there is something
  to write.
- **Write Back To Clip** (it was Accept; Enter) puts the copy into the edit as ONE undo step and closes the window. **Write Back,
  next fade** and **Write Back, previous fade** (] and [) write this join back and go to the next.
- **Closing the window writes nothing**: the fade is as it was before the Trim window opened. So does going to another fade without
  writing back. **Revert this join** throws the adjustments away and keeps the window open.
- **Ctrl+Z and Ctrl+Y in the Trim window** step back and forward through what was adjusted there - one step for each drag, typed
  length, shape, copy or reset, and one for a fader once it has stood still - and never further than the join as it is in the edit.
- **While a Trim window is open its edit's window is locked.** It can be seen; clicks, drags, the wheel, keys and dropped files do
  nothing there, and a line across its top says why (a click on it brings the Trim window forward). Space there still stops what
  plays. **The project's own Ctrl+Z / Ctrl+Y are held** until the Trim window closes: from any other window a notice says so.
- **The mixer, the take windows and recording are not blocked.** Should the edit be changed all the same while the Trim window is open
  (a take sent to it from a take window, say), the Trim window starts again from the edit as it now is, drops what had not been
  written back, and says so.
- Markers, comment flags, marks 1 / 2 and the playhead - which are no part of an edit's history - are the edit's own at the moment of
  writing back, each moved with its music as the trim slid it.
- **Play out stream until edit** and **Play in stream from edit**: the take going out by itself, with no fade, from the pre-roll up
  to the edit point, where it stops dead; and the take coming in by itself, starting dead on the edit point, for the post-roll. Where
  the sound stops, or starts, is the edit point. (A millisecond at the cut, so it does not click.) Play original A / B are as they were.
- **The Shuttle dial**, at the bottom right of the Trim window. Hold it and turn: clockwise plays forwards, anticlockwise backwards.
  It stands still at 12 o'clock; the first movement is an eighth of normal speed, a quarter turn (3 and 9 o'clock) is normal speed,
  just short of 6 o'clock is four times, and every degree between is a little faster - no steps. The pitch rises and falls with the
  speed, like tape. Let go and it springs back and the sound stops. The pointer starts at 12 o'clock wherever the mouse was pressed
  and follows the hand round; with the mouse further from the middle the same turn is easier to make small.
- **It plays what was played last** - the join as it will sound (Audition), the take going out, or the take coming in - through the
  edit's mixer, ten seconds either side of the edit point, starting where that sound was
  playing, or where the dial was last let go (a broken line in the waveforms), or at the edit point. It does nothing while a take
  records.
- The stretch the dial moves in is read into memory when the dial is first taken hold of (outwards from where it starts, so the first
  sound is there at once) and kept until the join is changed: taking hold of it again reads nothing.
- **The dial is a part of its own** (`ShuttleDial`), and the playing backwards and at any speed is the engine's, not the Trim
  window's: putting a dial into the take and edit windows later needs only the reading from the disk in both directions - a long
  timeline cannot be held in memory as a few seconds about a join can.
- **In the mixer the METERS strip stands right after the Main strip, wherever that is**: in the middle, moved among the strips, or
  pinned at the left or the right - it goes into the pinned area with it. (A mixer with several main outputs: after the first. One
  with none: at the end, as before.) **The Main strip can now be dragged to another place among the strips**, like any other bus.
  Pressing - / + for the strip width keeps the METERS strip where it is on the screen, wherever it stands.
- **In the edit window a take's name stays in view.** The title in the light blue strip above the tracks is written from the left
  edge of the view when its piece begins to the left of what is shown - as the file names in the rows are - so it can be read as long
  as any of the piece is in view.
- **The listening copy with all the pieces in it can be given a name of your own.** Exports > Listening copy: beside "Files", when
  "All the pieces in one file" is chosen, a **File name** box - type the edit's revision, a date, who it is for. Empty, the file is named
  after the album title, or the project, as before (the box shows that name, dimmed). ".html" is added; a name already in the folder
  gets (2). The page the listener sees keeps the album's title. The name is kept with the project. (One file for each piece: each file
  already carries its piece's name and version.)
- **A denoise is no longer refused because one track has no audio under the room-tone box.** The room tone is learned for each track
  from under the box (L). A track that has audio elsewhere in the edit but none there - its takes at that place have no file on it -
  used to stop the whole denoise, with a message that did not say why. Now the other tracks are denoised, that track is left exactly
  as it is, and a warning names it and says what to do to denoise it too (press L on a quiet stretch where it has sound): in the
  Noise mode window's own status line, and in the notice line for the Spectral Repair window. Only when NO track has audio under the
  box is the denoise refused, and the message says so.
- The Trim window is 31 px taller in its controls (one more row); its Slip Left / Slip Right boxes moved to the bottom row.
- **Shared:** `src/core/Playback.h`, `.cpp` - `ShuttleAudio`, `PlaybackSession::setShuttle` / `setShuttleSpeed`;
  `src/core/AudioEngine.h` - `isShuttling`, `setShuttleSpeed`; `src/core/Project.h`, `.cpp` - `writeBackEdit` (and the list of what
  an undo keeps, now a function of its own, `keepOutsideUndo`, unchanged); `src/core/StripOrder.h` - a main Ext Bus is movable;
  `src/core/TrimCopy.h` and `src/core/Shuttle.h` (new); `src/core/MasterDef.h`, `.cpp` - `formName`, saved as `"formName"` only when
  there is one; `src/core/MasterExport.h`, `.cpp` - `listeningCopyFileBase`, `MasterJobSpec::formFileName`. fermata:Live starts no
  shuttle and writes back no copy.

### Checked here
- The core tests, all of them (ALL TESTS PASSED), with two new parts and two changed ones. New: the Trim window's copy - three
  adjustments as steps of its own, the project's edit, history and markers untouched meanwhile, Ctrl+Z / Ctrl+Y through them and never
  past the edit as taken, a write back as one undo step with the markers, the comment flag, marks 1 / 2 and the playhead where the
  trim slid them, a marker added and one moved outside the Trim window kept on their music, the project's own undo and redo of the
  whole trim, 200 steps at most; and the shuttle - the dial's speeds (an eighth, normal, four times, rising all the way, the same
  backwards, never flipping past 6 o'clock), a stretch in memory played at normal, half, an eighth and four times the speed and
  backwards with the place following the sound, silent at a standstill and at both ends, the memory used again without reading, and
  through the engine (silent until given a speed, heard both ways, the place going back, the quick stop, Stop). Changed: a main
  output strip can be moved among the strips and keeps its place; the listening copy named by the user (the name used as typed,
  ".html" not doubled, forbidden characters dropped, a second file of the same name numbered, no name = as before, saved and read back,
  and no key written when there is none).
- The windows, built and opened off screen at 1920 x 1040 and 1280 x 720, checking themselves in the log - every check "as it
  should be" at both sizes, none wrong: the Trim window's copy (the edit in the project, its history and its saved state left alone; Ctrl+Z and
  Ctrl+Y in the window; Write Back To Clip one undo step, undone by the project's Ctrl+Z); the edit window locked while its Trim
  window is open (the veil over all of it takes the mouse, Delete, T, G and 5 are refused and the edit is as it was) and free again
  when the Trim window closes without writing; the dial worked as a hand would (x1.00 at a quarter turn, x-4.00 right round the other
  way, at rest when let go) and the two stream buttons in place; the METERS strip right after the Main strip as the mixer opens, with
  the Main strip dragged to first place, with it pinned at the left, and put back; the strip's title written 6 px into the view with
  its piece beginning 1002 / 1642 px to the left of it (373 pixels of lettering found there in the strip as drawn); the room-tone
  learning itself on the check project's files (every track; one track with nothing under the box - left out and named; no track -
  refused). 4.2.19's to 4.2.23's checks ran again in the same builds. The pictures were looked at: the Trim window, the locked edit
  window, the title, the mixer, the Listening copy page.
- Found by those pictures and put right before this went out: with the METERS strip pinned beside the Main strip and every other
  strip pinned too, the mixer drew no strips at all (its middle was empty, and the strips' height was only given when it was not).
- At 1280 x 720 the two findings are as before: the edit window's "1 Take ..." read-out is cut, and the Exports window's Listening
  copy page scrolls (the new File name box is on the Files line and adds no height).
- The Windows-only code compiled against stand-in headers ("Windows code: OK"); the key map and help-page tests, the compatibility
  check and fermata:Live's recorder tests pass; fermata:Live's Fixer window compiles with the shared code.
- **Not checked, because it cannot be here:** anything heard. The off-screen program has no audio device, so the dial there holds
  nothing, and Audition, the two stream buttons and a denoise's warning were never run through a real play or a real job in a window -
  the playing itself is in the core tests, the windows' part is compiled and laid out. No real hand turned the dial or pressed a key
  in a locked window. How long the dial's memory takes to fill on a 42-track project was not measured. The Windows build itself.
- The six pre-delivery checks were not run for this build, as asked (last run: 4.2.22, two builds ago, all passed).

## 4.2.23
Built 18 December 2026 (the conversation for both programs), with Claude Fable. Space always answers; the redraw storm; WaveColour for
each window; the Trim window's waveforms at a fixed size.

Reported on 18 December 2026, with the log of it: "I just had a hang, again, where I pressed spacebar and the program didn't stop or
pause." Then: "it may have been due to building colour wav profiles ... can't the colour wav profiles be built and then stored so it
doesn't take loads of processing time each time they are turned on and off? And also, can we make it so that the colour WAV profiles are
switched on and off individually per take or edit window, at the moment it seems like it is a global switch? each window should be able
to display it's own preference. Finally, I want to have it so that in the trim window, the size of the waveform is fixed, it doesn't auto
change size to fit the display which seems to happen. There could be some buttons there to change the size of both in and out streams
together (they should always have the same relative size so the user can see any differences immediately)". And: "It's great that the
audio never cracks BUT, how can we make sure that the spacebar stop & start / play and stop button doesn't stop working mid editing?"
Then: "perfect, builld it please".

**What the log showed.** For twelve seconds the main thread drew the edit window and a take window over and over - 25 slow redraws,
each 0.2 to 0.9 s, most of that time spent waiting on the disk - and a press of Space waited its turn behind them. The audio thread was
never late.

- **Space stops what plays at once, however busy the screen is.** The key that plays and stops (Space, unless it was changed) is now
  also watched from a thread of its own. When it goes down while something plays, the sound stops at the audio thread's next block;
  the main thread finishes the stop - the playhead where the sound stopped, the windows told - as soon as it is free.
- **Never a recording.** The watcher does nothing while a take records: Space stops a recording as it always has, through the main
  thread. The engine refuses the quick stop while it records, and the audio thread ignores it then.
- **One press is one action.** A press that could not be answered at once used to be pressed again - and when the screen was free both
  were carried out: stop, and start again. A press made before the press before it had been answered is now dropped.
- **In the Trim window, with Loop lit**, a stop the watcher made is a stop by hand: the audition does not start again. And the
  spectral editor's Space now goes the same way as every other window's (it was the one that did not ask whether the press was a
  recording's, or one already answered).
- **Starting** still needs the main thread (the play is prepared there): in a busy moment it starts when the thread is free. The Play
  and Stop buttons on the screen are mouse clicks and wait for the screen as before - less of a wait now:
- **The redraw storm is gone.** Every file whose colours were ready told every window to draw itself, at once: a take window of an
  orchestral project asks for hundreds. Colours that arrive are now shown at most twice a second (once a second while more are on
  their way).
- **Drawing no longer asks the disk about every file.** With WaveColour on, every waveform of every redraw asked the disk for its
  file's size (it is part of the name the colours are kept under). The size is now asked at most once in ten seconds for a file.
- **The colours were already stored** - each file is coloured once, kept in the project's Waveforms folder and in memory - so switching
  WaveColour off and on did not build them again. That part needed no change.
- **WaveColour is each window's own.** Every take window and every edit window has its own rainbow button, off until it is switched on
  there, kept with the project. The remote control's button switches the take window used last.
- **The Trim window's waveforms have a fixed size.** They used to be made as high as the loudest moment in view allowed, so the same
  music grew and shrank with every move and zoom. Now the size stays as set; **Waves +** and **Waves -** (at the right-hand end of
  the Accept row; also the . and , keys) change it for both streams together, which always have the same size, so a difference
  between them shows. As it opens, a sound at -12 dB just fills its lane.
- The log says when Space had to wait and for how long ("Transport: Space waited 412 ms for the screen"), when the watcher stopped the
  sound first, and when a repeated press was dropped.
- Not built, after a closer look: colouring a fix's new files from the sound in memory. Those files are a few seconds long and take a
  fraction of a second to colour; what hurt was each of the 42 making every window redraw, which the rate limit above ends.
- **Shared:** `src/core/AudioEngine.h`, `.cpp` - `askQuickStop`, `quickStopPending`, `playedForMs`; `src/core/SpacePresses.h` and
  `src/core/KeyWatch.h` (new); `src/core/CoreReservation.cpp` - the watcher's Windows calls; `src/ui/WaveColor.h` -
  `WaveColorCache::sizeOf`. fermata:Live does not start the watcher and never asks for a quick stop.

### Checked here
- The core tests, all of them (ALL TESTS PASSED), with a new part for this: something plays in a loop, the quick stop is asked from
  another thread, the output is silent from the next block and the position stands still; a new play clears it; while a take records
  it is refused and the recording goes on; and the bookkeeping of the presses (a press made before its predecessor was answered is
  dropped, one made after it is carried out, also across the clock's wrap-around).
- The windows, built and opened off screen at 1920 x 1040 and 1280 x 720, checking themselves in the log - all "as it should be" at
  both sizes: WaveColour on in the edit window leaves the take window's off, and the other way round, and is kept with the project
  for that window alone; the Trim window's waveforms are the same size as it opens, zoomed in and zoomed out (4.00, 4.00, 4.00) and
  Waves + makes both streams 1.4 times as high, Waves - puts them back; with Loop lit, a stop made by the watcher does not start the
  audition again; the main thread's half of the quick stop (the engine refuses with nothing playing, a stop the watcher began is
  finished, the press it answered is not carried out again, a press made after it is). 4.2.22's track heads and 4.2.19's Trim undo
  were checked again in the same run. Nothing new is cut off or overlapping at either size (at 1280 x 720 the edit window's
  "1 Take ..." read-out is cut as it was before).
- The Windows-only code compiled against stand-in headers ("Windows code: OK"); the key map, compatibility and fermata:Live tests
  pass.
- **Not checked, because it cannot be here:** the watcher itself. It is Windows' own way of reading a key and the time on a key
  message, compiled against stand-ins and never run - the first real run is on your computer. Nothing was heard, no real hand
  pressed a key or a button, and how much quicker the windows draw on a 42-track project was not measured.
- The six pre-delivery checks were not run for this build (last run: 4.2.22, all passed).

## 4.2.22
Built 18 December 2026 (the conversation for both programs), with Claude Fable. fermata only: which track is which, in the left-hand
column of the take and edit windows.

Asked on 18 December 2026, with a picture of an edit window with tall tracks: "I've realised why I'm finding it tricky to track which
audio region belongs to which track. In the screen shot you can see the name of the audio track with the M and S buttons is at the top of
the track box on the left side and it's meter is at the bottom. Could we make it so that those things appear in the middle. So like there
is an imaginary line in the middle of the box (vertically) and the M and S box and the track title sit just above it and the meter sits
just below it and as the track height scales bigger and smaller, the two lines always sit either side of that central strip (where
possible)." And: "I think I also need more of a defining line between each audio track in the left side bit. Maybe a solid line there to
distinguish between each audio track". Then: "Build it - best do the checks this time too (though send the zip before the checks and then
tell me if they fail and do another zip with the fix)".

- **The name line and the meter stand either side of the middle of a track's box**, two pixels from it each - M, S and the name (and in
  the take window the Rec button) just above the middle, the meter just below. They stay there as the tracks are made taller or shorter,
  for as long as the box has the room.
- **Where it has not**: under about 56 pixels the meter is at the bottom of the box, where it was, with the name line close above it;
  under about 51 the box is as it always was. So at the heights the two windows open with, nothing has moved.
- **The edit window with its lanes shown** has no meter in the box - the lane's label, magnet and padlock are the second line. They
  now stand just under the middle the same way, with the name line (and the + and - boxes) just above it.
- **A solid line between one track and the next**, right across the left-hand column of both windows: one light colour whatever the
  tracks' own, two pixels thick (one when the boxes are very low). In the edit window with lanes shown it is between TRACKS: a track's
  own extra lane rows keep the faint line between them.
- Nothing else moved: the buttons are the size they were, the meter as high (up to 24 pixels) and as wide, and a click goes where the
  button is drawn.

### Checked here
- Off-screen, at 1920x1040 and 1280x720: both windows with tall rows, and the edit window with its lanes shown - each said where its
  first row's lines stand (the name line ending 2 pixels above the middle, the meter or the lane's label beginning 2 below) and that a
  click on the M takes where it is drawn and not where it used to be: all as they should be. The boxes drawn at ten heights from 14 to
  210 pixels, with the meter and with the lane label, and the three windows, looked at.
- Compiled: both windows. Nothing outside them and `TrackHead.h` changed (fermata:Live does not use it: its version stays).
- The six pre-delivery checks were started AFTER this zip was made, as asked ("send the zip before the checks and then tell me if they
  fail"): their result was told in the conversation.
- NOT checked: a real hand on the buttons (the checks send the clicks themselves); the meters moving at their new place with real
  audio. At 1280x720 the edit window's "1 Take, 00:14 [1] ... [2] ..." label is cut short, as it was before this build.

## 4.2.21
Built 16 December 2026 (the conversation for both programs), with Claude Fable. The channels in the picture.

Asked on 15 December 2026, working on a recording of some 48 tracks: "in the harmonizer and retouch window (including the noise mode, or
any spectrogram view) could we have a 'quick render' option that basically lets the user select one track (mono OR stereo) and it
generates the spectrogram from that, rather than all of the audio files. Would that help to speed up the redrawing of the files? Infact,
why not make it more of a feature and allow the user to select whatever channels they like to contribute to the spectrogram, meaning
they can simply turn some off if they want to?" And of what a fix then does, on 16 December: "It should go to every track that was
selected". Then: "Build it!"

- **ReTouch: a Channels button** under the picture, beside the colour roll (when the window has more than one track). It opens a list
  of the window's tracks, each with a tick. Untick a track and it is left out of the picture; **Only** puts one track in alone; **All**
  brings every track back. The last tick cannot be taken off. The picture is made again a moment after the last click. The button
  reads "Channels: 3 of 48" and is lit while tracks are left out.
- **Only the picture changes.** Every track is still heard. **A fix still goes to every track the window was opened on**, and so does
  everything a fix is worked out from - lost samples, hums, the room tone, which side a stray consonant is on.
- **Why it is quicker.** The picture is the loudest of its tracks at every point, worked out track by track: with 3 of 48 in it, the
  first picture, the sharp picture after every zoom and move, and the picture after a fix are each made from 3 tracks' sound, not 48.
  The audio of every track is still read when the window opens - a fix needs it.
- **Noise mode: the same button and list.** There the tracks left out are not read from the disk at all - not for the picture of the
  whole edit (built again when the choice changes), not for a page's sharp picture.
- **The ReHarmoniSer already had this, as its See mixer** (M hides a channel, S shows it alone) - but every channel was analysed first,
  shown or not. Now a channel that is hidden when the window opens is **not analysed** until it is shown (it is then, on the spot), and
  the See mixer has a **Show all channels** button. As before, a hidden channel is also left out of the measuring, and a correction
  goes to every channel.
- **The choice is kept with the project**: ReTouch and Noise mode share one (the tracks left out), the See mixer has its own (M and S).
  A window opened on some of the project's tracks changes only what is kept of those. Like a window's place, it is saved with the
  project's next save and is no undo step. A window that opens with tracks left out says so on its status line.
- In ReTouch, Undo, Redo and Show before show their pictures from the channels ticked NOW (made again first if they were of others).
  The same now holds after Bass detail is changed: those pictures used to be shown with the old detail.
- The log's "Fix timing" lines say how many tracks were in the picture.
- **Shared:** `src/core/PictureChannels.h` (new); `src/core/SpectralRepair.h` - `spectrogram`'s `use`; `src/ui/SpectralWindow.h` -
  `RepairContext::pictureOff` / `keepPictureOff`, `PictureChannelsPanel`, the ReTouch window's Channels button, `JobDialogBase::checkStep`.
  fermata:Live's Fixer has the button in its ReTouch window too; it keeps no choice (every track is in when the window opens).

### Checked here
- The core tests, all of them: passed. New: a picture of some of the tracks is bit for bit the picture of those tracks alone - whole,
  on one thread and several, and made after a fix from the picture before; a change on tracks that are not in the picture leaves it
  as it was; the words for a choice; and how it is remembered (a window changes only what is kept of its own tracks; through the
  project file).
- The ReHarmoniSer's picture (`tests/reharmoniser_picture_test.cpp`, new): a channel is the same whenever it is analysed, the picture
  of some channels is the whole picture with the others turned off, and what cannot be brought in is refused. The rewritten `build`
  was also compared with 4.2.20's own, bit for bit, at three sample rates and all three Detail settings. Its voices test: passed.
- Off-screen, at 1920x1040 and 1280x720, each window checking itself against pictures made afresh (19 lines in the log at each size, all as they
  should be): ReTouch - one channel ticked, a fix (the sound changed on every track), every channel again, Undo, another channel,
  Redo, Show before, and the choice kept with the project; Noise mode - opened with a track left out as if remembered, then built
  from one track, from both, from one again; the ReHarmoniSer - opened with a channel hidden (not analysed), shown (analysed then, the
  picture the same as one made of every channel at once), S, Show all channels. The list drawn with 5 and with 48 made-up tracks, and
  the three windows, looked at.
- Compiled: every changed window, fermata:Live's Fixer window, the Windows-only code. The key map test, the compatibility check and
  fermata:Live's tests: passed.
- NOT checked: how much quicker it is on a real project of 48 tracks - the test project has two (the log's "Fix timing" lines will
  say). A real hand on the list (the checks click its buttons themselves). Anything heard. fermata:Live's Fixer with the button, on a
  real session. At 1280x720 the ReHarmoniSer scrolls as it did before. The six pre-delivery checks were not run (last: 4.2.15).

## 4.2.20
Built 15 December 2026 (the conversation for both programs), with Claude Fable. A join that was drawn as a gap; meters; and three answers
put into the program.

Asked on 15 December 2026, with a video: "you can see in the edit window it shows a big gap at crossfade No.7. However, when I load it in
the trim editor it shows it's covered (AND sounds like it is shown in the trim editor). Why is is displaying wrong in the edit window?"
And, with a picture of a mixing desk's meters: "can the audio track meters in the take and edit windows look a bit more like these ones?
(no numbers needed and these are obviously vertical and we need them to be horizontal in fermata". And the answers to three things asked
before: "Yes, pre should hold the cores. To edit and to head should both default to Equal power curves. Yes, retimer moves the markers
relative to the new size."

- **Why the edit window drew a gap that was not there.** In that join the piece coming in began 92 ms after the piece going out ended -
  but its fade-in had been drawn back in the Trim window to lie on the other's fade-out, so the two crossfaded like any other join and
  the music never stopped. The edit window draws each piece from its own start, and fermata had never moved that start to the crossfade,
  because it took "the next piece begins after this one ends" to mean silence. Now silence is when the SOUND does not meet: a join whose
  fades meet is committed like any other - the piece's edge goes to the middle of the crossfade, every sample plays exactly when it
  did - and the edit window shows it as the join it is. It is put right when the project is opened and at any change.
- **That join was also fragile**: the next piece slid in the edit window would have taken the fade-in off again and left 92 ms of real
  silence. Committed, it cannot.
- The Trim window said "92.2 ms of silence between A and B" of it. For a join like that which cannot be committed (the take has not the
  audio) it now says the fades play across the space.
- **The track meters in the take and edit windows**, in the look of the picture, lying on their side: a near-black well; the bar deep
  green while the level is low, bright green from -30 dB, amber from -9 dB and red from -2 dB (where they were); the hold mark a short
  bright piece of the bar's own colour; and a small clip light of its own at the far end - dark red, amber after a peak in the red
  part, bright red at full scale. Stereo: two bars, one above the other. No numbers.
- **Pre holds the cores too.** With "only while a track is armed" or "only while Rec mode is on", the cores are also kept for the audio
  for as long as Pre is on. Pre is remembered between sessions: a fix tool that has fewer cores for that reason says so ("... kept for
  the audio while Pre is on - switch Pre off and they are this work's").
- **A take sent to the edit - To edit, To head, or inserted at the playhead - is joined with equal power fades on both sides** of both
  its joins. The piece it joins used to keep whatever its fade had been. The other ends of those pieces, and the fades at the start and
  the end of the edit, keep their curves.
- **The ReTimEr carries what lies over the music**: markers, bar marks, comment flags, volume changes and long fades, and a free INSERT
  point. Before the retimed part nothing moves; after it everything is later or earlier by what the part grew or shrank; INSIDE it each
  is as far through the part as it was. Marks 1 and 2 stay where they are, as before (Undo gives back exactly what they marked).
- **Shared:** `src/core/Edit.h` - `EditDef::commitJoin` (a join whose sound meets), `soundMeets`, `equalPowerJoin` in `insertRegion`,
  `insertRegionAt`, `overwriteRegionAt`, `replaceRangeRippled`; `src/core/Retime.cpp` - `applyPlan`; `src/core/CoreReservation.h`,
  `.cpp` - `CoresWhy`, `coresNeededWhy`, Pre; `src/core/Workers.h` - `coresLine`. fermata:Live keeps no cores and has no edits.

### Checked here
- The core tests, all of them: passed. New: a join like the one in the video (a space between the pieces, the fade-in drawn back onto the
  fade-out) is committed with every sample and both fades where they were, is left alone by a later slide, and is put right by opening
  the project; real silence, and a take without the audio for it, are left as they are; a take put in each of the three ways has equal
  power on both sides of both joins and nothing else changed; the ReTimEr's markers, bar marks, comment flags and volume areas before,
  in and after the part; the rule for the cores with Pre.
- One older test said the opposite of the new rule (two pieces 100 samples apart whose fades still cross were "silence, left alone"):
  it now expects the join to be committed, with the same sound, and has a real silence beside it.
- Off-screen, at 1920x1040 and 1280x720: a join like the user's built in the test project - 300 ms between the pieces before, none
  after a change, the audio where it was; the new meters drawn at a row of levels and looked at, and in the take and edit windows
  (empty there: nothing plays off-screen); the CPU cores box with its longer choices; the trim window; and 4.2.19's overdub and trim
  undo checks again.
- Compiled: the changed windows, the Windows-only code. The compatibility check and fermata:Live's tests: passed.
- NOT checked: anything heard. The user's own project - the join was rebuilt from what the video shows, not opened. The meters moving
  with real audio. Keeping and releasing cores on Windows (compiled only). The six pre-delivery checks were not run (last: 4.2.15).

## 4.2.19
Built 15 December 2026 (the conversation for both programs), with Claude Fable. Overdubs float: dragged with a plain click, trimmed by
their ends. The mixer opens where its strips were left. In the Trim window only Accept is an undo step.

Asked for on 15 December 2026: "I think bits of audio that have been overdubbed should float freely. So I should be able to click on it's
audio clip or header area and drag it freely left & right. If the program is in slip L & R it doesn't effect the other tracks. HOWEVER,
if you move the track that the overdub sits on with slip engaged it DOES move with the other tracks normally. The user should also be able
to change the length of the overdub bit by dragging from the right and left sides and dragging inwards to shorten or outwards to length the
selection. Similarly, the fade at the end and beginning works as it does now."

- **An overdub is dragged with a plain click** - on its clip in a track's row or on its header at the top. It used to need Ctrl + click
  first, like a piece of the edit, and a plain drag over it marked a part instead. Nothing else moves with it, whatever Slip L and Slip R
  say (that was already so). A click that does not move 3 pixels only selects it, and playback is stopped only when a drag begins.
- **Slide the piece it lies on and it goes with that piece**, with or without Slip - as it has since 3.47.0; nothing changed there.
- **The start and the end of its clip trim it.** Drag the first or last few pixels of the clip in a track's row: inwards shortens it,
  outwards brings in more of the take. Its audio stays where it is on the timeline. It stops at the start and the end of the take's audio
  (for a repaired or pitch-corrected overdub: of that short file), at 0:00, and at 10 ms long. Its volume changes stay on their audio; its
  fades keep their lengths (no longer than the overdub is now).
- **Its fades are as they were**: the top corners of its header.
- The mouse shows which it will be: a hand over the clip and the header, the left-right arrows at the ends of the clip and at the fade
  corners.
- To mark a part with 1 / 2 across an overdub: drag above or below its clip in the row (the clip is the middle half of the row), or
  Ctrl + Alt + drag on it as before. Ctrl + click on an overdub still selects it with others; Shift + drag still moves its clip to
  another track; Alt + drag is still the lasso.

Also asked for on 15 December 2026, while this was being built: "for the mixer to remember where it was on the vertical scroll bar and load
up each time where the user left the view, at the moment it just goes back to the far left each time". And: "I am also STILL getting it
so that each tiny change I make in the trim window becomes part of the undo history - what I really need is for ONLY the action of Accept
the trim edit is saved (so only the confirmed change) in the undo history (this includes Accept, next or previous fade which would also
save that action as an undo step."

- **The mixer opens where its strips were left.** Where each mixer is scrolled to - the middle, and each pinned area - is remembered with
  the project, the way a window's place is, and put back when that mixer is opened. (It is not a "change": scrolling does not ask for
  the project to be saved, and is written whenever the project next is.)
- **In the Trim window only Accept is an undo step.** A fade dragged, a length typed, a fade shape chosen, a level moved, Reset, the
  copy buttons, Close gap: each used to be an undo step half a second later. Now they are in the edit at once, as before, but none is a
  step. **Accept (Enter)** makes ONE step of everything done on that join, at that moment; **Accept and go to the previous / next fade
  ([ and ])** makes one step for that join before moving on.
- **Ctrl+Z before Accept** takes off everything changed on the join since it was opened or last accepted (Ctrl+Y puts it back).
  Closing the Trim window without Accept keeps the changes, as it always did, as one step. Revert is as it was.
- **Shared:** `src/core/Edit.h` - `EditDef::trimOverdub`, `EditDef::floorOf`; `src/core/Project.h`, `.cpp` - `changedNoStep`,
  `changedLive (false)`, `unsteppedChanges` (undo and redo make a step of them first). fermata:Live has no overdubs and no trim editor:
  nothing changes there.

### Checked here
- The core tests, all of them, after a full rebuild: passed. New in them, 37 checks: an overdub trimmed from each end (its audio where
  it was, nothing else moved, the limits at the take's start and end, a short file, 0:00 and 10 ms, its fades and its volume changes),
  and the undo history with changes that are no step (none made by the ticker, one at Accept, Ctrl+Z before Accept, redo, changes
  folded into another step, a window closed without Accept).
- The key map tests, the shared-code check and fermata:Live's tests: passed. The Windows-only code check: OK. The window code compiles
  cleanly (the edit window, the Trim window, the mixer, the main program).
- Run off-screen in the real windows, at 1920x1040 and 1280x720, with what happened written to the log (three new scenes):
  - `editwindow-overdub` - the mouse worked on an overdub with the events a hand sends, Slip L and Slip R on: a click on its header
    selects it and moves nothing; a 2-pixel drag moves nothing; dragged by its header and by its clip it moves by exactly the drag;
    the end of its clip drawn in, its start drawn in and out again - each by the drag, the other end and the audio where they were;
    the end drawn in past its start stops at 10 ms; no piece of the edit moved in any of it.
  - `trim-undo` - in the Trim window the fade's shape changed and a fade copied, as the buttons do: a second later no undo step had
    been made; Accept made exactly one; Ctrl+Z after it put the fade back.
  - `mixer-view` - a mixer opened with a remembered place (the pinned area 30 pixels along): it opened there and stayed there.
  At 1280x720 the edit window's line "1 Take, ... [1] ... [2] ..." is cut short, as in 4.2.17 - a label these builds did not touch.
- NOT checked here: a real hand on a real mouse (the checks send the events themselves), the cursor shapes, anything heard, the mixer's
  view on a project with enough strips to scroll the middle (the test project's fit; its pinned area was made narrow to have something
  to scroll), and the Trim window's keys [ and ] (the same code as Accept's step, run here only through Accept). The six pre-delivery
  checks were not run as a set (last run: 4.2.15).

## 4.2.18
Built 15 December 2026 (the conversation for both programs), with Claude Fable. The fix tools on many tracks: the wait found and taken out;
the cores kept for the audio only while a track is armed.

Asked for on 15 December 2026: "I'm working on a track now with 48 or so audio tracks. The retouch module (and the reharmonizer) are really
slow. Is there any tweaking/spreading out across RAM or CPU cores we can do to speed up the processing of fixing the audio?" - "The fix
itself is the longest. I'm happy for that to use all the cores. Infact - why dont we ONLY reserve the CPU cores for recording when in Rec
mode?" - "Or, when any track is armed makes more sense".

- **What the wait in ReTouch was.** Not the mend: measured here, a ReTouch box takes about 15 ms a track. It was the overview picture,
  which was made again WHOLE after every fix - every column of every track - on ONE thread: about 0.2 ms a column a track, so with 48
  tracks some fifteen seconds here (less in the real program, but the same proportion) whatever the size of the box.
- **After a fix, only the columns that changed are made again**, and on every core the work may use. Which samples a fix changed is
  looked at, track by track (not worked out from the box), so the picture is the one a whole new picture would be - compared here bit
  for bit with the old code. A box of 0.3 s in 30 s of sound: 1.75 s before, 0.02 s now, on the two cores here.
- **The picture when the window opens, and when the low-end detail is changed, is made on every core too** (it was one thread).
- **The cores kept for the audio are kept only while a track is armed** (or a take records). The rest of the time they "stand by": ReTouch,
  the ReHarmoniSer, bounces and exports have every core of the PC but one. The switch is made as the first track is armed - within a
  tenth of a second, before a take, never during one - and a take that records keeps its cores whatever is disarmed. Audio settings >
  CPU cores has the choice: only while a track is armed (the start from now on), only while Rec mode is on, or all the time (as it was).
- **Tracks stay armed when a project is saved - so Arm None while you edit**, or choose "only while Rec mode is on". ReTouch and the
  ReHarmoniSer now say what they have as they start: "on 23 of this PC's 24 processors", or "on 11 of this PC's 24 processors: 12 are
  kept for the audio while a track is armed - Arm None gives them to this".
- **No more than 32 threads, where it was 16**, so a 24-thread PC gives a fix 23.
- **The helper threads of a fix run a step below the rest of the program**, so with every core busy the windows and the playback still
  get one at once. (The playback's own threads are in Windows' Pro Audio class either way.) While the cores stand by, playback is on the
  cores everything else is on: a heavy fix during playback is less protected than it was - the trade that was asked for.
- **Timings in the log**: "Fix timing: ReTouch (48 tracks x 61.2 s, 1 box) on 23 threads: the tracks copied 0.31 s, the mend 0.12 s, the
  picture 0.02 s ...", the picture window opening (the audio read, the picture), every job of the ReHarmoniSer, and the files written
  back. The next log says what is left to speed up.
- Not changed, and seen while measuring: every fix still copies the sound of every track of the window (and Undo keeps each copy) - on
  48 tracks that is memory and a fraction of a second a fix. The timing line shows it ("the tracks copied").
- fermata:Live does not keep cores for its audio at all (it never did), so nothing changes there.
- **Shared:** `src/core/CoreReservation.h`, `.cpp` - `CoreReservationSettings::when`, `coresNeededNow`, `coresInForce`,
  `CoreReservation::setNeeded` / `standingBy` / `plannedLogicalProcessors` / `when` / `lowerThisThread`; `src/core/Workers.h` -
  `kMostThreads` 32, helper threads lowered, `coresLine`, `logTiming`, `secondsSince`; `src/core/SpectralRepair.h` -
  `SpectralRepair::spectrogram` on several threads and from a picture before a change; `src/core/AudioOps.cpp` - a timing line.

### Checked here
- Measured before anything was changed (made-up tracks at 96 kHz, the two cores here): the overview picture 180 us a column a track on
  one thread; a ReTouch box 15 ms a track; De-click over 2 s 0.2 s a track.
- The core tests, all of them, after a full rebuild: passed. New in them, 97 checks: the picture from the new code against the code as
  it was until 4.2.17 (kept in the test), bit for bit - three low-end details, 1 / 2 / 3 / 7 threads, after a change in the middle, at
  the very start, at the very end, of one sample, of everything, with a range given too wide, with nothing changed, and from a picture
  laid out differently (then the whole is made); when the cores are needed, for each of the three choices, and never given away under a
  take; the thread counts (17 and 23 where 16 was the most, never past 32).
- The shared-code check and fermata:Live's tests: passed. The Windows-only code check: OK. The window code compiles cleanly.
- The ReHarmoniSer's thread helper tried on its own with the new start hook: every job done once, four helpers started for five
  threads, an error comes back as before.
- Run off-screen in the real windows: ReTouch opened on the test project and a ReTouch fix made in it (a new scene, `retouch-fix`) -
  the fix went in, the window says "Fix 1 done", and the log has its lines: "Fix timing: ReTouch (2 tracks x 3.0 s, 1 box) on 1 thread:
  the tracks copied 0.00 s, the mend 0.03 s, the picture 0.04 s (the sound changed from 1.159 to 1.837 s)". The ReHarmoniSer opened
  (its timing line is in the log). The CPU cores box with its new choice fits. At 1280x720 the ReHarmoniSer scrolls (its layout was
  not touched).
- NOT checked here, and it matters: the Windows side of the cores - keeping them and giving them back as a track is armed and
  disarmed, the priority, the other programs let back onto them - can only be compiled here, not run. The rule that decides is tested;
  the switch is the code the CPU cores box has always run. Nor: the speed on a real 48-track project (the log's new lines will say),
  anything heard, playback while a fix runs on every core. The six pre-delivery checks were not run as a set (last run: 4.2.15).

## 4.2.17
Built 14 December 2026 (the conversation for both programs), with Claude Fable. Fades that cross joins; a volume change's fades outside the marks.

Asked for on 14 December 2026, with a video of the final fade-out stopping at an fx join: "Can we please make it so that the fade at the end
there (so the final 'fade out' can exist across the fx fades? But also take fades (or any fades for that matter). So in this example if I
want to make the fade out start at 04:27 I can just drag it to that position?" And, with a picture of a volume change: "it isn't able to
place the fade in until after the selection I chose because there is a fade before it. Can we make it so that those clip fades can go over
a crossfade too? And the time chosen by the user to fade in and out when doing the right click change the volume should be faded fully by
the time it gets to the 1/2 marker. E.g. if the user selects 5 seconds of audio with 1 second fade in and out, the total change results in
7 seconds of changed audio: 5 seconds at the volume specified and 1 second either side getting to the volume amount".

- **The final fade-out can be as long as you drag it.** The corner at the end of the last piece used to stop at the start of that piece
  (the fx join in the video). Now it carries on to the left across any join - fx joins, takes' crossfades - as far as the start of the
  edit. The joins under it stay exactly as they are: the long fade lies on top of them. It is drawn as one white slope across the banners
  and tinted orange down the tracks, like a piece's fade.
- **The opening fade-in the same**, from the corner at the start of the first piece, to the right.
- **Its curve is the curve of that end's fade** (the last piece's fade-out, the first piece's fade-in): choose another in the Trim window
  and the whole long fade has it.
- **It stays with its music.** Music put in or taken out before it or under it moves or stretches it as it does a volume change; trimming
  the end of the last piece moves it along; a take added after it plays at full level - the fade stays over the music it was made on. It
  is part of undo and saved with the edit.
- **To take a long fade off**: drag the corner back inside its piece, or right-click the music under it - Remove the long fade-out (the
  way to it once a take has been added after it).
- **The Trim window's fade-length box** at the start and the end of the edit shows the long fade's length, and a length typed there that
  is longer than the piece makes one. Reset fades takes it off. (The Trim window's picture still shows only the piece's own short fade.)
- **A volume change: what you mark is the part at the full level.** The fade in now comes BEFORE mark 1 and the fade out AFTER mark 2, so
  5 seconds marked with 1 second fades is 7 seconds of changed audio, and the level is fully there from mark to mark. The fades lie over
  whatever is there - a crossfade, the next piece. (They used to lie inside the marks: the level was only reached after mark 1. Nothing
  stopped them at a crossfade - that is where they were put.) In the box, From and To are the full-level part, and the summary says how
  long the whole change is. At the very start or end of the edit a fade is as long as there is room for.
- **Volume changes made before sound exactly as they did**: what is kept has not changed (the ends of the change and the lengths of its
  fades), only how the box describes it.
- Not in this build: long fades in the middle of an edit (either side of a silence) - the edit window has no fade corners there to drag.
  An exported AAF carries neither volume changes nor long fades (it never carried volume changes).
- An older fermata opens a project with a long fade and plays it without one (with the short fade every end has); it drops it if it saves.
- **Shared:** `src/core/Edit.h` - `VolumeArea::fade`, `VolumeArea::setAround` / `flatPart`, `AreaGain::fade` / `curve`,
  `EditDef::longFadeSpan`, `gainsOver`, `edgeLongFade`, `edgeFadeLength`, `setEdgeFadeLength`, `settleLongFades` (in `clampAll`),
  `setFadeLength` at the two ends, `rippleAfter`; `src/core/EditVersions.h` (riders), `src/core/Playback.cpp` (`segmentsForEdit`),
  `src/core/Project.cpp` (saved as `"fade"` in `volumeAreas`). fermata:Live makes neither: it plays as before.

### Checked here
- The core tests, all of them, after a full rebuild: passed on the second run. (On the first, one check failed that has failed here
  before when the machine was busy - a 96 kHz take played on a 48 kHz device, timed in real time; nothing of this build. Run again on
  its own, everything passed.) New in them, 57 checks: a long fade-out and fade-in against the same edit without them at every sample
  asked about and through every join (the pieces and their crossfades times the fade's curve, nothing else); the curve following the
  piece's; the limits; back inside the piece; a take added after it left alone; the end trimmed and lengthened; music put in before
  and under it; the last piece taken away; saved, read back and in the undo hash; the trim editor's box; and a volume change made
  from its marked part, at the ends of the edit, and an old one read back unchanged.
- The shared-code check, fermata:Live's tests and the key map tests: passed. The Windows-only code check: OK. The window code compiles
  cleanly (the edit window, the Trim window, the fix tools, the main program).
- Drawn off-screen at 1920x1040 and 1280x720: the edit window with a long fade-in and a long fade-out over fx joins (the slopes across
  the banners, the tints down the tracks), the Change volume box (its three lines fit), the Trim window. At 1280x720 the edit window's
  line "1 Take, 00:14 [1] ... [2] ..." is cut short - a label this build did not touch.
- NOT checked here: anything heard; the drag itself and the right-click item (no mouse here); the Trim window's length box at the very
  end of an edit with a long fade (the scene opens on a join in the middle). The six pre-delivery checks were not run as a set (last
  run: 4.2.15).

## 4.2.16
Built 14 December 2026 (the conversation for both programs), with Claude Fable. Find other versions: a version can be made to fit.

Asked for on 14 December 2026: "When in the edit window the user right clicks a 1/2 marker selection and hits find replacement audio (from
other takes) the software correctly identifies the other takes and lists their tempo difference to aid the user make a good choice. Could we
have fermata have an option there to 'make the selection fit' tempo wise. So e.g. if the new version is +10% faster then it will use the
ReTimer engine to stretch it a little. I think we need to add time either side so that the user then has enough space to make the edits. The
default will be 2 seconds before and after the selection but the user can make it up to 30 seconds each side if they like". And, while
it was being built: "The crossfades that using this method defaults to should be Equal Power (Sine) fades, at the moment, original fades out
as a liner and the new fades in as a sine. They should both be the latter".
- **"Make it fit"**, a tick box in the Find other versions window (not ticked when the window opens). Ticked, Audition and Use this one
  stretch a version that is faster or slower than the marked part - by the ReTimEr: every track together, the pitch as it was - to last
  exactly as long as the marked part. **Nothing after it in the edit moves**, to the sample: the pieces, the markers, the bar marks, the
  feedback, the automation and the volume areas are where they were.
- **"Extra each side"**: 2 s unless changed, 0 to 30 s (double-click: 2 s). That much of the version's take before and after the marked
  part is stretched with it, as far as the take goes, so both new edit points can still be trimmed or moved over music at the fitted tempo.
- **The first Audition of a version waits** while its fitted audio is made (the status line counts the per cent; Stop cancels). After that
  it plays at once, for as long as the window is open. Changing "Extra each side" makes it again.
- The rows say "(will be made to fit)" beside the tempo; the status line and the notice say by how much it was slowed or made faster.
- The stretch is even over the whole part: it makes the length the same, it does not follow the timing inside the part bar by bar.
- More than double or less than half the length is refused with a reason (the ReTimEr's own limits).
- The fitted audio is new files in the project's Fixes folder; the take is not touched. What was made and not used is deleted when the
  window closes. Ctrl+Z after Use this one puts the edit back.
- Not ticked: as before - the version goes in at its own tempo and everything after it moves to fit.
- **Both new crossfades are equal power (sine) on both sides.** A version put in from Find other versions - fitted or not - is joined to
  the edit by two crossfades; the piece going out used to keep its own curve (linear) while the version came in as a sine. Now the
  fade-out and the fade-in of both joins are equal power. Only those two joins: the other ends of the pieces round them keep their curves.
- **Put right on the way: the volume areas after the marked part.** Auditioning a version longer or shorter than the marked part moved
  them along with the music, and they stayed moved when the version came out again (and after Ctrl+Z of Use this one). They are now put
  back with everything else.
- **Shared:** `src/core/Edit.h` - `EditDef::replaceRangeRippled` gives both new joins equal-power fades; `src/core/Retime.h`,
  `src/core/Retime.cpp` - `retime::makeFitPlan`, `retime::applyFit`, and `Request::handle` (the seconds
  made again beyond a whole piece's edit points: 20, as before, when it is not given). fermata:Live 0.10.46 does not use the ReTimEr.

### Checked here
- The core tests, all of them, after a full rebuild: passed. New in them: a version made to fit (slower and faster, 2 s / 30 s / no extra,
  odd lengths to the sample, the refused cases, and that markers, bar marks, marks, the playhead and the volume areas stay where they
  were) and the four equal-power curves of the two new joins, fitted and not.
- The shared-code check and fermata:Live's tests: passed. The Windows-only code check: OK. The window code compiles cleanly.
- The Find other versions window drawn off-screen at 1920x1040 and 1280x720: the new row fits (the tick box's text was cut short at
  first - widened).
- NOT checked here: anything heard (how a fitted version sounds, the crossfades), the mouse and keys, and a real fit from start to
  finish in the window - the test project's take window has no other versions to offer. The six pre-delivery checks were not run as a
  set (last run: 4.2.15).

## 4.2.15
Built 9 December 2026 (the conversation for both programs), with Claude Fable. Int Buses selected and linked like audio strips; help on F12.

Asked for on 9 December 2026: "I should be able to click and select int busses in the same way I can select audio tracks, and control them by
pressing shift and alt to make changes to multiple selected strips" and "I'd like to add the feature that if the user presses f12 on their
keyboard it will bring up the user manual in the program and have it open at the page of the thing that they are using. I.e they get stuck
or don't know how to do something, the program see what they are using and they press the button and it pops up the relevant page" - and,
the manual itself not being to hand ("Ill send thr pdf later. Please do everything else"), the help built from what the program knows.
- **Mixer: an Int Bus is selected by a click on its name**, as an audio strip is: a click selects it (a click on the only selected strip
  lets it go), Shift + click every strip from the last one clicked to this one, Ctrl + click one more or one less. Selected strips have the
  blue outline. Audio strips and Int Buses can be selected together.
  - **While Shift + Alt are held, a change to one selected strip is made on all of them** (the outline turns orange): the fader (each keeps
    its own level), the pan - a bus's balance moves with the audio strips' pans - M, S, the sends (levels, MUTE, PRE), a plug-in inserted,
    removed or bypassed, LC and polarity, the output. A plug-in goes only onto linked strips of the same kind of sound: not from a stereo
    strip onto a surround bus, nor the other way.
  - The bus's name is still the handle to move it by, and a double-click still renames it: it is selected when the mouse is let go without a
    drag. Its colour is on the coloured bar at the top of the strip (a click on the name used to open the colour picker too).
  - Right-click the bus's name: "Select every Int Bus", "Select none". An audio strip's "Select every audio strip" still means the audio
    strips, and "Hide the selected strips" hides the audio strips among them (a bus cannot be hidden).
  - Ext Buses and VCAs are as they were: not selected.
- **Help on F12.** F12 opens a Help window at the page of the window you are using - a take window, an edit window, the Trim window, a
  mixer, a repair or pitch tool open in the edit, the pitch pipe ... Pressed in the Help window itself (or Esc), it closes.
  - **A page** says what the window is for, then lists every key and every mouse action it has. The lists are the ones the HotKeys window
    shows, so they are never behind the program, and a key you have changed is shown as it is now.
  - **Find** (top left): type a word or two - "fade", "pin", "bar" - and every key and action that has them is listed, page by page.
  - The pages are listed at the left, to go to another one by hand. "Open the manual (PDF)" and "HotKeys..." are at the bottom.
  - Also Help > "Help for the window you are using". F12 is in the HotKeys list (Everywhere), so it can be changed to another key.
  - **Not yet:** the manual's own chapters as the pages' text. The pages' introductions are short ones written for this build; the manual
    (written for 2.87.0) goes in when it has been brought up to date.
- **Shared:** `src/ui/HotKeysLines.h` - F12 and the Int Bus selection, in the list of keys. fermata:Live 0.10.45 shows neither (its HotKeys
  window shows its own sections).

### Checked here
- **The six checks, all passed** (first full run since 4.2.8): the shared-code check, fermata:Live's check, the Windows-code check, the
  tool checks, the sandbox check (every test program, the core tests among them) and the syntax of every window file.
- The key-map test, with new checks for the help pages: every section of fermata's list of keys is on a page, every page's sections exist,
  each window's list of keys and each window's name lead to the right page, a tool inside an edit window gets its own page, F12 is a key
  of every window.
- Drawn off the screen at two sizes (0 problems): the Help window at the main window's page; the mixer, plain and with strips pinned.
- **Not tried here:** anything with the mouse or the keyboard - selecting a bus, the linked changes with Shift + Alt held (the code that
  makes them is the audio strips' own, now shared, but no bus has been seen following one here), F12 from each window, Find in the Help
  window. The test project's mixer has no Int Bus, so no bus strip has been drawn at all in this build's pictures.

## 4.2.14
Built 9 December 2026 (the conversation for both programs), with Claude Fable. Six things asked for together.

Asked for on 9 December 2026: "In the 'Find other versions' window, the top option should be the original (ie the one that's in the edit
window now) so that the user cna quickly compare what they have now against what the other options are"; "in the trim editor, I'd like to
be able to double click in a box to define how many ms I want the fade in or out to be"; "In the mixer, I'd like to add the ability to pin
strips ... I'd like to be able to choose any strip and pin it to the left or right of the mixer. So I can click and drag it into a sort of
seperated area to the left or the right of the mixer. Then what ever is left in the middle ... has it's own scroll bar. If no strips have
been pinned to the left or right area then those areas dissappear but once atleast one strip is pinned in there the user can adjust the
width size of that area and if there are too many strips to fit in the user defined area, they will also get a horizontal scroll bar ...
Then I want a more defined edge between each strip ... Perhaps a dark black line between each strip (not too thick though). The Ext bus
will appear INSIDE the middle are along with the 'meters' strip area but it, too, can be pinned into the left or right area"; and "double
clicking on the pan knob itself should make the level toggle between 0dB and -infdB. At the moment it opens the type in box - that should
only appear if clicking the level send display box (the black area where the number is written" (the knob with a level and a box under it
is the SEND dial: that is what was changed); and "when copying mixers to other mixers, the layout should change with it. It should look
exactly the same at the other mixer (specifically I noticed that the order of the strips wasn't updated...)".
- **Find other versions: "In the edit now" is the top line.** It sits above the list and stays in sight when the list scrolls, with the take
  the marked part comes from, where it is in that take and how long it is.
  - **Audition** plays the edit as it is: the marked part with the same time before and after as the versions, so one can go back and forth.
  - **Keep this** closes the window and leaves the edit as it was (what Close does; the name says it).
- **Trim editor: each fade's length in a box** - "Out-fade length" and "In-fade length", at the right of the line that says where the fades
  are. They follow the fades as they are dragged.
  - **Double-click a box, type the milliseconds, Enter** (Esc leaves it). The fade changes at once; one step for Ctrl+Z.
  - At a join the fade stays centred where it is and grows or shrinks equally both sides; at the start of the edit the fade-in keeps its
    start, at the end the fade-out keeps its end.
  - The two boxes are separate: typing the out-fade leaves the in-fade as it is ("Copy out-fade to in-fade" makes them the same).
  - Where the take has no more audio that side, or the piece's other fade is in the way, the fade is moved along just enough; if there is
    no room for all of it, it is as long as there is room for and a notice says how long that is.
- **Mixer: strips can be pinned at the left or the right.** A pinned strip is in an area of its own at that side of the window, which stays
  in sight while the strips in the middle scroll. Any strip: an audio track, an Int Bus, an Ext Bus (the main output too), a VCA.
  - **To pin: drag the strip by its coloured bar** (a bus or a VCA also by its name) to the left or right edge of the mixer. While a strip
    is dragged the places it can go show in the accent colour: the pinned area at that side, or - when nothing is pinned there yet - a
    narrow band at that edge. **Or right-click the strip's name: Pin at the left / Pin at the right / Unpin.** With several audio strips
    selected, they go together.
  - **To let one go:** drag it back over the middle, or Unpin in the same menu.
  - **Each area scrolls on its own.** An area with no strips is not there. Between a pinned area and the middle is a black bar: **drag it to
    make the area narrower** (it then gets a scroll bar of its own) or wider - never wider than its strips; double-click it: as wide as its
    strips. So there can be three scroll bars: left, middle, right.
  - The Ext Bus and the METERS strip are in the middle as before; the Ext Bus can be pinned like any other strip (the METERS strip stays in
    the middle).
  - Within an area the strips keep the order they have among themselves; a bus or a VCA still changes places by a drag inside its own area.
  - The pins and the areas' widths are kept with the mixer, in the project. The sound does not change.
- **Mixer: a black line between the strips**, one pixel, down the middle of the gap, which is 5 pixels now (it was 3) so the line has the
  desk colour either side of it.
- **Mixer: a double-click on a send dial switches the send off - or, when it is off, on at 0 dB.** It used to open the box to type a
  level; that box now opens from **one click on the number under the dial** (it took a double-click). Ctrl + click is still 0 dB, one click
  on the dial (and a moment) still its panel.
- **Mixer: a copied mixer brings its layout.** Copy to another mixer (or Copy, then Paste there) now also gives the other mixer the order
  of the strips (the buses and VCAs moved among them) and the pinned strips with their areas' widths, so it looks the same. Undo copy puts
  the layout back too. Not copied: which strips are hidden - that changes what a mixer plays, so each mixer keeps its own.
- **Shared:** `src/core/Edit.h` - `EditDef::setFadeLength`; `src/core/Mixer.h`, `src/core/Project.cpp` - a mixer's pinned strips and the
  areas' widths, saved with it (`pinnedLeft`, `pinnedRight`, `pinLeftWidth`, `pinRightWidth`; nothing is written for a mixer with none);
  `src/ui/HotKeysLines.h` - the new mouse actions, in the list of keys. fermata:Live 0.10.44 uses none of it.

### Checked here
- All the core tests, with 43 new checks: a fade given a length (centred at a join, its outer end kept at the edit's ends, moved along or
  cut short where the take's audio or the other fade is in the way); pinned strips set, moved from side to side, let go, saved and read,
  forgotten with their track, nothing written for a mixer with none; a mixer's layout given to another mixer (the same order of strips,
  the pins, the widths; the hidden strips left alone).
- The key-map test, the Windows-code check, the shared-code check, fermata:Live's check.
- Drawn off the screen at two sizes (0 problems): the Find other versions window with its "In the edit now" line; the trim editor with its
  two boxes; the mixer with nothing pinned, with a strip pinned at each side, and with a pinned area narrower than its strips (its own
  scroll bar; the strips of all areas in line); the black lines between strips.
- **Not tried here:** anything with the mouse - dragging a strip to an edge to pin it, dragging the bar between the areas, the menus, a
  double-click on a send dial, typing into a fade's box, Audition on the "In the edit now" line; copying one mixer to another in the
  window (its code is tested, the windows are not seen following); buses in the pinned areas (the test project's mixer has none). The
  full six checks were not run (last run six builds ago, on 4.2.8).

## 4.2.13
Built 8 December 2026 (the conversation for both programs), with Claude Fable. Five small things asked for together.

Asked for on 8 December 2026: "make the octave up and down buttons feel like a pair together, rather than the clear and octave - look like a
pair and the octave+ button be on its own"; "When in the figures tab, if the user clicks on one of the max value figures (e.g. True Peak
Level) it should move the playhead in the spectrogram to that loudest peak. Same with sample peak level, max RMS and Min RMS. Clickin possibly
clipped samples sould highlight all area with possibly clipped samples"; "The horizontal meters in the edit window should be the same as the
ones in the take window which is perfect. Get rid of the text 'ALL OFF' for the M and S buttons at the top of the track list"; "Is is possible
to improve the sound of the piano sound in the pitch pipe module?" - and, offered a piano that dies away: "No, the piano shound I'd like to
keep it so that it sustains as long as I hold it down but to sound a bit more authentic but not to add much data in the exe file"; "In the
click modle I want the 'Click' sound to be the default and the 'Hi-hat' volume option to go from -40db to +20dB".
- **Pitch pipe: the two Octave buttons are a pair** - the same width, joined, at the right; Clear sits with Play, a clear gap from them. (The
  row was a few pixels too narrow for what was in it, which is why "< Octave" was squeezed against Clear.)
- **Pitch pipe: the Keyboard sound is a worked-out piano note** - still no recordings, so the program is no bigger:
  - the strike has a struck string's whole spectrum and mellows as it rings - the top partials gone in a fifth of a second, the middle ones in
    under a second, the fundamental falling quickly and then slowly to the level it is held at;
  - three strings: the two others drift apart from the note's own after the strike (a piano's shimmer) and die away in a few seconds;
  - the top partials are a little sharp, as stiff strings are, while they last; a felt hammer and a low thud instead of a click; high notes
    die away sooner than low ones;
  - **it still sustains for as long as the key is held, and what is held is exact**: after the first seconds only the note's own string is
    left, its partials whole multiples of the pitch. A real piano's lasting shimmer and sharp partials would make a pure fifth beat like a
    tempered one - so they belong to the strike only, and a pure chord stands still.
  - A note held for minutes no longer slows the sound down (numbers that had died away were kept as ever smaller ones).
- **Spectrogram Editing, Figures tab:**
  - **Max. RMS level and Min. RMS level can be clicked**, as True peak and Sample peak could: the playhead goes to the start of that loudest
    (or quietest) window, in the waveform and in the spectrogram.
  - **The names can be clicked too** ("True peak level" ...): the playhead goes to the higher channel's peak (the louder channel's loudest
    window, the quieter channel's quietest). Until now only the figures themselves took a click.
  - **Possibly clipped samples: a click marks every stretch that has any** in red, along the waveform and down the spectrogram (to the
    nearest 10 ms; stretches a hundredth of a second apart are one). The row stays lit while they are shown; a click again takes them away.
- **Edit window: the track meters are the take window's** - a bar for each channel of a stereo track (it was one bar), green / amber / red
  on the same scale, with the white line that holds the highest level for a second and a half. Both windows now draw them with the same code.
- **"ALL OFF" is no longer written** beside the master M and S at the top of the track list - in the edit window and in the take window (the
  tooltip still says what they do).
- **Click: a new project starts with the sound "Click"** (it was "Soft"). A project that already exists keeps the sound saved in it.
- **Click: the hi-hat's level goes from -40 to +20 dB** against the beat (it was -40 to -6), and its box reads "Hi-hat on every quaver" (no
  longer "Quiet ..."). The hi-hat itself is never louder than full level, however high the two levels are together. The tempo map's click
  has the same slider and the same range; its starting sound is unchanged (Soft).
- **Shared:** `src/core/PitchPipe.h` (the piano note; the hi-hat's range), `src/core/Project.h`, `src/core/Project.cpp` (the click's
  starting sound and the range read from a file), `src/core/TempoMap.h` (the range), `src/core/WaveStats.h` (where the loudest and quietest
  windows and the clipped samples are), `src/ui/SpectralWindow.h` (stretches of time marked down the picture). fermata:Live 0.10.43 has
  none of these windows.

### Checked here
- The piano note, measured (27 new core checks with the click's): it starts from nothing; it falls quickly, then slowly, to about a third of
  the strike and is exactly as loud a minute later; the strike has nine times the energy above the 3rd partial that the held note has; what
  is held has nothing between the whole multiples of its pitch and is within 0.005 Hz of 440; a pure fifth held stands still (its level
  moves by less than 0.3 % over seven seconds); a high note settles sooner than a low one; let go and struck again it sounds as the first
  time; the reed is as it was. The hi-hat: 20 dB and 40 dB above its quietest, no louder at +45 than at +20, never over full level; saved
  and read.
- The figures (19 new checks in the statistics test): the loudest and quietest window are found in the right stretch of each channel, also of
  a part; clipped samples give the right stretches, joined across one clean hundredth, cut to a part; none in clean sound.
- All the core tests, the tempo map test, the Windows-code check, the shared-code check, fermata:Live's check. Drawn off the screen at two
  sizes (0 problems): the pitch pipe (the octave pair joined, Clear apart), the click (the new box and slider), the edit and take windows
  (no "ALL OFF"; the same meter boxes), the Spectrogram Editing window.
- **Not tried here:** how the piano SOUNDS - it was worked out and measured, not heard. The clicks on the figures and the red marks - the test
  project has nothing to render, so its Figures tab is empty here; the code under them is tested, the drawing is not seen. The edit
  window's meters moving (no sound here). The full six checks were not run (last run five builds ago, on 4.2.8).

## 4.2.12
Built 8 December 2026 (the conversation for both programs), with Claude Fable. The "already used" overlay misses fewer takes.

Reported on 8 December 2026, with a picture of three takes of the same bars - the green overlay on two of them and nothing on the third:
"Whilst the green overlay feature is generally working really well. Sometimes it seems to make really obvious errors ... The engine should
see that the take numbers are the same (ish) and perhaps have a little more open tolerance to timing etc to match up those bars?"
- **Why a take was left bare.** A stretch of the edit had to sound alike in the other take within one fixed limit, over its whole length and
  at a tempo of 0.8 to 1.25 times its own - the limits made for searching whole takes with nothing else to go on. The takes' bar numbers only
  decided where in a take to look. And a stretch of 8 seconds or more had a single try.
- **A take that has all the stretch's bars now has leeway.** What the usual limits find is green as before. When they find nothing there:
  1. the likeliest place round those bars counts if it is within a wider limit (0.20 instead of 0.15) and a wider tempo (0.7 to 1.45);
  2. else the whole take is searched with the usual limits, as a take with no bars is - for a take whose bars are not where the numbers
     put them (talk as loud as the music before it, a tempo far from even);
  3. else the likeliest place round its bars is shown in the paler green ("possible") if it is at all alike (up to 0.32). It may be a
     second or two out: check by ear. Beyond that nothing is shown - a take that does not have the music its bars say is left bare.
- Takes with no bar numbers, takes that have only some of the stretch's bars, the stretch's own take, and the take window's "other
  versions" are searched exactly as before.
- **A line in the log** ("Used overlay: bars ... of take ... in take ...") for every search round a take's bars that the usual limits did
  not settle: found with the leeway, found elsewhere in the take, shown as possible or not found - each with how unlike the likeliest
  place was (0 = the same), where, and its tempo. At most 400 a run. The limits above are a first setting; these lines say how to move them.
- Still not covered, and not changed here: a take that has only PART of a stretch (it starts later or stops sooner) shows nothing for the
  part it has - a stretch is looked for whole.
- **Shared:** `src/core/TakeMatch.h`, `src/core/TakeMatch.cpp` - `findVersions` takes an optional tempo range (0.8 to 1.25 as before when
  none is given). fermata:Live 0.10.42 does not use it.

### Checked here
- The overlay's test, 19 new checks on made-up music: a take 30 % slower, a take with a note in five different, one with a note in three
  different (possible), every other note different and another tune (nothing), forty seconds of other music before it (found elsewhere), the
  stretch's own take, and a take the usual limits find (the same answer with and without leeway). All the core tests, the Windows-code check,
  the shared-code check, fermata:Live's check. (The first of three runs of the core tests failed one check that has nothing to do with this
  build - the level of a 96 kHz take played on a 48 kHz device, 3.8.0, which depends on timing; the two runs after it passed everything.)
- **Not tried here:** real recordings - the new limits are set from the figures of 3.7.0, not from the takes in the picture, so whether that
  third take is now green is for the next session (and its log) to say. The full six checks were not run (last run four builds ago, on 4.2.8).

## 4.2.11
Built 8 December 2026 (the conversation for both programs), with Claude Fable. The bars lane.

Asked for on 8 December 2026: "ANOTHER lane ... a bars lane. It will simply let the user mark into the horizontal area of the take or edit
window what the bar number is at that point. For very reperative music it's great to have anchor points to show where we are at any point. The
user simply presses, say, 9, and it drops a marker in (like the standard markers but in it's own lane) and the user just writes in what bar it
is ... there should also be an option for repeats so it could be '40 - 2nd time' or '65 - 4th time' (the user will be able to right click an
inserted bar number and click 'Add repeat mark' and then they write which number of repeat it is ...). Some music may repeat things up to 10
times ... I think the bar numbers display would go above the time. It should be in both the edit and take window ... They are not necessary
linked to anything and a user, obviously, will be able to mark (in the take window) the same bar in many different places". And, asked whether
the bar marks inside a part sent to the edit should come along into the edit's bars lane: "Yes".
- **A bars lane in the take window and the edit window**, above the times (under the marker strip; in the edit window under the comments'
  strip): violet flags with the bar number, each with a faint line down the window.
- **How a mark looks** (asked for the same day, before this build went out: "just the numbers ... if there are hundreds of bars ... the
  numbering will automatically make itself write 001 or 052, even if the user just types 1 or 52. Then for the repeated bit ... a sort of
  smaller font 1st, 2nd, 3rd 4th ... above the bar number ... like in Microsoft Word when you write 2nd"; and, shown a first picture: "the 1st,
  2nd, 3rd etc bits could actually go directly above the bar number ... the purple TAB they sit in should be MUCH tighter to the text ... They
  will also need to dissappear and just show a few of them if the user zooms out and they begin crossing over the top of one another"):
  - a small violet tab, two pixels of violet round the text, with the bar number alone - written with as many digits as the highest bar
    number the window knows of (the bars in the piece from the Bars window, the bars the takes are said to cover, the bar marks themselves):
    with hundreds of bars 1 is "001" and 52 is "052";
  - a repeat mark directly above the number, smaller, its "st / nd / rd / th" smaller again and higher, as Word writes "2nd". The lane is
    one line higher while any mark of the window has a repeat mark, and no higher than the numbers need otherwise;
  - zoomed out, a tab that would run into the one before it is not shown (nor its line), so a few stay readable and none lie on top of each
    other; zoom in and they are all there. The mouse finds the ones that are shown.
- **Key 9** puts a bar mark at the playhead: a small box opens there, type the bar number, press Enter. While the music plays or records the
  mark goes where the music was when 9 was pressed. Esc, or a click elsewhere: no mark.
- **Right-click a bar mark**: change its number; **Add repeat mark** (type which time through it is - 2 for "2nd", 4 for "4th", up to 99th); change or take the repeat mark away; delete the bar mark. **Double-click**: its number. **Drag**: move it. **Right-click the bare
  lane**: a bar mark there.
- **In the take window a bar mark belongs to its take**: it goes where the take goes, and can only be put on a take (between takes a line on
  screen says so). The same bar can be marked in as many takes, and as many times, as you like.
- **In the edit window bar marks lie on the timeline and stay over their music** when pieces are put in, taken out or slid, as the markers do.
- **A part of a take sent to the edit brings its bar marks along** (keys 3 and 4, and Shift + 4), each where its music now is. A mark of the
  edit with the same bar and repeat inside that stretch is replaced, so the same mark is never there twice. Not with an overdub.
- **Part of undo and redo** in both windows: a bar mark made, moved, renumbered, given a repeat mark or deleted.
- **They are linked to nothing else**: not to the bars a take is said to cover, the bar finder or take matching.
- **The lane folds away** like the others: its triangle beside "Bars (key 9)" in the names column, or the LANES key's menu. Folded, the marks'
  faint lines stay; pressing 9 opens the lane again.
- Saved with the project (on the take, and on the edit with each of its frozen versions; a frozen version's marks cannot be changed). A take
  being recorded keeps its bar marks in its take-notes file as well, with its markers.
- The hot keys page lists key 9 and the lane's mouse actions.
- **Shared:** `src/core/BarMarks.h` (new), `src/core/Takes.h`, `src/core/Edit.h`, `src/core/EditVersions.h`, `src/core/Project.cpp` (the marks,
  saved and in undo), `src/ui/HotKeysLines.h` (the new lines). fermata:Live 0.10.41 reads and keeps bar marks; it has no bars lane.
  COMPATIBILITY.md has the new keys (still contract 3).

### Checked here
- A new core test (40 checks): what a mark shows (1st, 2nd, 3rd ... 11th ... 21st); written and read; an edit's marks follow a piece put in,
  taken out and slid; marks coming along from a take (also one already there, and marks at the very ends of the part); saved and reopened in a
  project on a take and on an edit; undo and redo of all of it. All the core tests, the key map check, the shared-code check, fermata:Live's
  check, the Windows-code check. Both windows drawn off the screen with bar marks: the lane, the tabs with their numbers (001, 052), the
  repeat marks above them, the lines; a crowded row thinned out.
- **Not tried here:** key 9 and the number box with a real keyboard; the right-click menu, double-click and drag with a mouse; 9 while playing
  or recording. The full six checks were not run (last run three builds ago, on 4.2.8) - only those named above.

## 4.2.10
Built 7 December 2026 (the conversation for both programs), with Claude Fable. The take window's marks 1 and 2 in undo and redo.

Asked for on 7 December 2026: "I need the setting of mark 1 and mark 2 (or moving them, or removing them - any change to them) to be part of
the undo and redo please".
- **Every change to a take window's marks 1 / 2 is an undo step**: set with keys 1 and 2, P (round the whole take), dragged out with the
  mouse, a flag dragged, taken away with 5, moved by "Go to this one" of the other-versions list, and the tracks marked with Alt + drag.
  Ctrl+Z puts the marks back as they were; Ctrl+Y sets them again. The words on screen say "Undone: marks 1 / 2".
- Until now the marks were left out of undo altogether (they were saved with the project, but Ctrl+Z skipped them).
- **They do not use up the history.** fermata keeps 30 steps; a step of marks alone is not counted among them (up to 300 are kept beside the
  30), so setting marks many times does not push your last 30 real changes out of reach. Two changes made within half a second of each other
  are one step, as with everything else.
- A change to the marks made together with something else in the window (one action) is one step, and both come back together.
- Marks whose take has been deleted since come back as no marks; nothing is undone while a take is being recorded, as before.
- **The edit window's marks 1 / 2 are as they were**: not part of undo - they stay on their music through an undo (3.47.0).
- **Shared:** `src/core/Project.h`, `src/core/Project.cpp` (the undo history). fermata:Live 0.10.40 has no marks 1 / 2 of this kind; its undo
  is otherwise unchanged.

### Checked here
- A new core test (46 checks, some run many times over): marks set, moved and removed are undone and redone in order; the tracks marked; marks changed with something
  else are one step; 30 other steps survive 100 mark steps; the bounds; a take gone or shorter since; recording holds the step back. All the
  core tests, the shared-code check and fermata:Live's check; the take window compiled; the Windows-code check.
- **Not tried here:** the keys and the mouse themselves. The full six checks were not run (last run two builds ago, on 4.2.8).

## 4.2.9
Built 7 December 2026 (the conversation for both programs), with Claude Fable. The take window's "already used" overlay.

Asked for on 7 December 2026: "a light green overlay, that automatically covers every take ... that contains audio that I've already put into
the edit window. So let's say take 1, 2, 3, 4, 5 and 6 all contain bars 1 to 50 of a piece of music, and I'm using take 6 for bars 1 to 30 ...
I have sent the audio from take 6, bars 1 to 30, to the edit window ... the other takes that contain bars 1 to 30 ... because Fermata knows
that that is the same musical content that I've already put into the edit window, it is going to cover that portion of their takes with this
green overlay ... So I can just put my playhead down just where the green overlay finishes into the next bit ... It'll save a lot of time going
back and forth finding the right place and working out which bit is the next bit."
- **Light green over what is already in the edit.** In a take window, every part of a take whose music is in the edit that window sends to:
  - the stretch that was taken, on its own take;
  - the same music wherever it is played in the window's other takes - found with the search of "Highlight other takes with this section"
    (4.2.7), by itself, for every piece in the edit.
  A line runs down each end of the green, so where it stops is plain: put the playhead just after it for the next bit.
- **A paler green with dashed ends** is a place found less surely (the stretch on its own matched, without the music either side): check by ear.
- **It keeps up with the edit**: a piece placed, trimmed, moved in its take or deleted changes the green a moment later. Pieces that follow on
  from each other in a take are looked for as one stretch. A stretch under half a second is green on its own take only.
- **Bars narrow the search**, as in 4.2.7: where the takes have bars, only takes that hold the stretch's bars are compared, around those bars.
  Takes with no bars are compared from end to end when "Include takes with no bars set" (the 4.2.7 setting) is ticked.
- **The Used key** in the take window's head (after Markers) shows or hides it - one setting for every take window, on to begin with. Its
  tooltip says how many stretches are in the edit and how many takes are still to compare or to be analysed.
- **It needs take matching**, which makes the takes' fingerprints: the first time a window has something for the overlay to look for, its take
  matching is switched on (a line in the log says so). Switched off again by hand, it stays off, and only the takes' own stretches are green.
- **Nothing of it may disturb recording or playback.** The comparing is done by a thread of its own at low priority, one take at a time, a
  fraction of a second each, reading no files. It does nothing while anything records or plays (it carries on a moment after), and nothing at
  all while Rec is on. (Because it reads no files it does not wait 5 s after playback as the Smart Organiser does.)
- "Highlight other takes" and "List other versions" (4.2.7) use the same search as before; it was moved into a file of its own so that the
  overlay can run it in the background.
- **Shared:** `src/ui/Uikit.h` (the Used key's picture). fermata:Live 0.10.39 is otherwise unchanged.

### Checked here
- New tests (27 checks): pieces joined into stretches, a take's parts made ready to draw, and the search on made-up music - the first 30 s of
  one take found in the same tune played 3 % slower to within 0.05 s at both ends, not found in a take that does not have it, nor in another
  tune; the same with bars. The take window drawn off the screen with pieces in its edit: the green on the takes, the Used key. The whole
  program built for the off-screen check. Because a shared file changed: the shared-code check, fermata:Live's check and the Windows-code check.
- **Not tried here:** real recordings (how close the green's end is to the true place on real music is for your ears: on made-up music it was
  0.05 s); the overlay while playing or recording (nothing can be played here - that it stands aside is from the code); the Used key with a
  mouse. The full six checks were not run (not wanted for this build; last run on 4.2.8) - only the three named above.

## 4.2.8
Built 7 December 2026 (the conversation for both programs), with Claude Fable. The lag on marks, the freezes when waveforms are first shown, and a
faster redraw - all found in the user's logs of 7 December 2026 (fermata 4.2.5, a 42-track 96 kHz project).

Asked for on 7 December 2026: "Check the log before the checks, incase something needs to change", then "do it all including the checks please
(including the redraw)", and with a second log "I had this stall too!" (a freeze of 16 s).
- **The 16-second freeze: waveform outlines were written to the disc by the drawing thread.** Zooming right out put 468 files on the screen for
  the first time; 354 had no saved outline and were read from the audio, and when they were done all 354 outlines were written to the Waveforms
  folder in one go, about 45 ms each, with the window frozen meanwhile (the freeze report of 16:10 shows exactly that). They are written by the
  background readers now.
- **No more freeze when a take's waveform is first shown.** The saved outline (or, with none, the audio's header) was opened in the middle of
  drawing: 6 - 8 ms a file, 0.2 - 0.46 s when 30 - 54 files appeared at once (a take window opened, or scrolled or zoomed to takes not yet
  shown), 2.2 s for the 468. Now the readers fetch them and the window draws them as they arrive, a moment later. A saved outline is never
  kept waiting behind audio files being read.
- **Marks 1 and 2 (and 5) show at once.** A mark was a "project changed": every open window drew itself again in full before the mark showed -
  the take window 100 - 130 ms and the edit window 150 ms on this project. Now only the mark is drawn (its two flags, and the shading where it
  changed). It is saved and is an undo step as before.
- **While a take plays, only what moves is drawn.** The meters at the left and the playhead's strip are redrawn many times a second; the window
  went by one box round both, so every take, waveform and file name between the meters and the playhead was worked out again at every frame -
  the further right the playhead, the more (the main thread was at 30 - 74 % of a core through playback in the logs). Each part is drawn by
  itself now, in the take window and the edit window.
- **A waveform is drawn 4 to 40 times faster.** Its outline was handed over in a way that compared every little rectangle with every other:
  0.6 ms for a waveform 250 pixels wide, 7 ms at 800, 75 ms at 2400 - nearly all of the time a waveform took. Measured here before and after:
  0.72 -> 0.19 ms, 7.8 -> 0.9 ms, 79 -> 2 ms. The picture is the same, pixel for pixel. In the edit window too (its "pieces 132 ms").
- **The files' names are laid out once**, not at every redraw (40 - 70 ms of a redraw with 100 - 200 files on the screen; 4.9 -> 1.1 ms for 108
  names measured here).
- **The log names more of what the main thread does**: the windows' timers, keys and mouse work in the take and edit windows, a window being
  opened, the Smart Organiser's and take matching's timers. (36 stalls in the logs were "nothing labelled".)
- **A mixer's file is no longer written at every opening** ("Mixer files: 1 of the Edits' 5 mixers had no file of their own in step with the
  project", every time in the logs). A plug-in just started was asked for its settings when the files were compared, and one that does not
  hand back the very bytes it was given made its mixer look changed. The settings it was started with are used. This is the likely cause, from
  the code; the next log shows whether the line has gone.
- **Shared:** `src/ui/WaveDraw.h` (the outline's list), `src/ui/WaveThumb.h` and `src/ui/WaveStore.h` (fetching and writing in the background,
  the quick readers). fermata:Live 0.10.38 draws its waveforms faster by the first; it does not use the others yet.

### Checked here
- New tests of the outlines in the background (32 checks: fetched, written, a damaged one, an unreadable file, a thumbnail gone early, not kept
  waiting by audio) - also run with memory checking on. The drawing changes in a check of their own (55 checks: the same waveform and name
  pictures pixel for pixel, the separate parts of a clip found and painted). The six checks, all passed (their first run since 4.2.0). The take, edit and mixer windows drawn
  off the screen.
- **Not tried here:** Windows' own drawing (Direct2D) - the speeds above are measured with the software drawing of this box, and what was removed
  is work done before anything reaches the renderer, so it is saved there too, but how many milliseconds a redraw takes now is for the next log
  to say ("Slow drawing" lines should be rare); playing; the marks with a real keyboard; the plug-in whose settings made the mixer's file look
  changed.

## 4.2.7
Built 7 December 2026 (the conversation for both programs), with Claude Fable. Other versions of a marked part, in the take window.

Asked for on 7 December 2026: "use the engine that already provides a 'find alternative take' in the edit window and use it in the take window
... I might like to make a 1/2 mark selection and right click it and choose either 'highlight other takes with this section OR List other
versions of this extract here. If the user chooses the first one it will use that blue highlighting tool ... but the box is just around the
part of the take where the originally selected audio is also played. And in the second option, a box appears and the user can hear those parts
in sequence or by clicking each one in the dialogue box and auditioning. When the best one is found the user's view is taken to that section".
And: "Shall we include a 'include takes with no bars set' option, incase the user just simply doesn't have the data for all of them?"
- **Mark part of a take with 1 and 2, then right-click the take.** Four new lines in its menu:
  - **Highlight other takes with this section**: a blue-green box round every place in this take window where the same music is played. A
    solid box is a sure match; a dashed box is a possible one, or one in a take with no bars set - check those by ear.
  - **List other versions of this extract...**: the same search, the same boxes, and a window with one line for each version: the take, where
    in it, its bars, how close the match is and the tempo against the marked part.
  - **Include takes with no bars set** (ticked at first; remembered): such takes are searched from end to end and labelled "no bars". Unticked,
    they are left out. The same tick is in the list window.
  - **Clear the highlights** (or Esc). The boxes also go when a new search is made.
- **In the list window:** click a line to hear that version, from half a second before it to half a second after, through the take window's
  mixer. **Play all** plays them one after another. **Go to this one** (or a double-click) scrolls the take window to that version and puts
  marks 1 and 2 round it; the boxes stay. **Stop** stops.
- **Bars narrow the search**, as in the edit window: with bars set on the marked take, only takes whose bars hold those bars are searched,
  and only around them. Takes with other bars are counted in the status line ("35 takes do not have those bars").
- **Take matching is switched on for the window** if it was off. The search begins at once with the takes already analysed; the rest come in
  as they are analysed (their lines say "analysing this take ..." until then). Nothing is analysed while Rec is on, as before.
- The same music elsewhere in the marked take itself (a repeat) is found too; the marked part is not listed against itself.
- Nothing shared has changed: fermata:Live stays at 0.10.37.

### Checked here
- The window files that use it compiled; the Windows-code check. The take window and the list window drawn off the screen with a search of
  made-up takes: the boxes (solid and dashed), the lines, the status line.
- **Not tried here:** real recordings - how good the matches are is the edit window's engine, unchanged, but this is its first use from a
  take's own marks; anything heard (the audition, Play all); the menu, clicks and double-clicks with a mouse; Go to this one.

## 4.2.6
Built 7 December 2026 (the conversation for both programs), with Claude Fable. The Smart Organiser's guards put right, and a window for it.

Asked for on 7 December 2026: "Maybe the guards of stopping to process are too high now. How about it gets to work after 5 seconds of playback or
recording stopping and stops instantly when recording or using the playback? Perhaps also we should block it from working entirely when fermata
is in Record mode. Finally ... right clicking the box brings up a 'Smart Organiser' window that basically lists all the take windows in the
project and shows if they are processed, processing or waiting to process with bars showing the progress of any processing".
- **It stops at once when anything plays or records, and gets back to work 5 s after it stops.** Its thread asks the engine itself before every
  small piece it reads (a few thousandths of a second of work each), so there is no wait for a timer; it keeps its place in the take and carries
  on from there. (4.2.4 waited 3 s, and looked at playback four times a second.)
- **The wait for your clicks is gone** (4.2.4 stood aside for 3 s after any click, drag or wheel).
- **While Rec is on it does nothing at all**, as it has since 4.2.0: the take in hand is dropped, its files closed, nothing begun until Rec is off.
- **Recording without Rec on** now makes it wait as playback does (it dropped the take in hand and began it again afterwards).
- **The Smart Organiser window: right-click the box.** A line for each take window of the project:
  - its tick - click the line to switch its Smart Organiser on or off;
  - a bar of how much of it is done, with "12 / 26" in it - green when all of it is;
  - a word: **Processed**, **Processing** (with how far the take in hand has got), **Waiting**, **Paused** (playing or recording), **Held: Rec
    is on**, **Off**, or **No takes**.
  Above them, what the finder is doing as a whole - at work and how many takes to go, standing aside for playback or recording, held by Rec, or
  finished. It is a window like the Click window: it stays where it is put while you work.
- The Full Session Export page and the box's tooltip say the same things in the same words.
- **Shared:** `src/core/MusicFind.h` (analyseFiles asks a function whether to wait).

### Checked here
- The finder's tests (63 checks: waiting, carrying on, stopping while it waits). The window drawn off the screen. The window files that use it
  compiled.
- **Not tried here:** playing or recording while the finder has work (nothing can be played here) - that it stops at once and starts 5 s after
  is from the code; the window with a mouse.

## 4.2.5
Built 7 December 2026 (the conversation for both programs). The Smart Organiser's words fit inside its bar.

Asked for on 7 December 2026, from a picture of 4.2.4's box: "In an ideal world the text size will be smaller so that it fits inside the green
bar. It looks like it hangs outside of it a little there."
- The words are smaller (8 pixels high in a bar of 10; they were 9.5 in a bar of 9), and the box is a pixel higher (13), so the bar is too.
- fermata:Live is unchanged (0.10.36).
- Checked here: the take window drawn off the screen again, the box looked at enlarged. Not tried with a mouse.

## 4.2.4
Built 7 December 2026 (the conversation for both programs), with Claude Fable. The Smart Organiser box; the music finder stands aside for playback
and for work in the program, and is about twice as fast; a slow redraw says in the log what was slow.

### The Smart Organiser box
Asked for on 7 December 2026: "a little button called 'Smart Organiser' which is like a tick button that left click toggles on/off. It can be an
oblong box that is the same width as the 'Take Length' box and sits just above it in the bit of space there. The left hand side will be the small
tick box, then the rest of it will be a meter showing how far along processed the audio in that take window is".
- **In the take window's head, above TAKE LENGTH and as wide.** Click it: the music finder (4.2.0) is switched on or off for this take window -
  the same switch as right-click a take > Music, the Session button and the Full Session Export page.
- **Its bar** is how much of the window's takes has been looked at, the take in hand counted as far as it has got. It goes back a little when a
  take is recorded and fills again. Full, it is green. While the finder stands aside the bar is dimmer, and the tooltip says what it waits for.
- **Unticked, the finder lets go of that window at once** - its takes waiting, and the one in hand. (What it has already found stays.)

### The music finder keeps out of the way
Asked for on 7 December 2026: "It is really important that this background process ... does NOT interfere with the program playback. It already
had recording safeguards but it NEEDS to not slow down or lag the playback of fermata either. it is making editing almost impossible".
- **It reads nothing and works at nothing while anything plays, and for 3 s after;** and for 3 s after any click, drag or turn of the mouse
  wheel anywhere in fermata. It stops within a fraction of a second, waits where it is in the take, and carries on from there - a long take is
  not begun again each time. (Recording and Rec mode drop the take in hand and close its files, as before.)
- **About twice as fast** for takes at 48, 96 and 192 kHz: more than half its time went on bringing each track down to 16 kHz, and one plain
  filter does that now (measured here: 0.31 s for a minute of one 96 kHz track before, 0.16 s after). What it finds is the same; 44.1 and
  88.2 kHz takes are brought down as before.
- **The Full Session Export page says what the finder is doing** (asked on 7 December 2026: "it just says 'not looked at yet'. Why?" - it was
  busy with another take window's 26 takes, switched on first, and gave no sign): "waiting: fermata is playing", "waiting: you are working
  in fermata", "after 12 takes of other take windows", or how far the take in hand has got. **And the take window chosen on that page is
  looked at first.**
- The log's line for each take says how long the finder stood aside during it.
- **Shared:** `src/core/MusicFind.h` (Decimator; analyseFiles can pause).

### A slow redraw says what was slow
Asked about on 7 December 2026: "recurring freezes where the audio keeps playing but there is a lag between pressing 2 and the 2 marker setting".
The log had 96 redraws of a take window of 150 to 580 ms in one session with a 48-track project at 96 kHz - from before the music finder was
switched on - and none in a smaller project; it did not say which part of the drawing they were.
- **Every redraw of the take window or the edit window (and every update after a change) of 100 ms or more now writes one line to the log** with
  its parts, slowest first - "Slow drawing: take window, 2380 x 940 in 312 ms: takes 300 ms (26), waveforms 251 ms (182), file names 30 ms
  (182) ..." - and, for a take window, what it was showing: waveforms drawn (and how many were fetched from the disc for the first time), tracks
  shown and their height, the zoom, WaveColour / compressed waveforms, playing or not, and what Windows draws it with. At most a line a second
  for each window; the ones left out are counted.
- Nothing is faster for it yet: the next log from that project says what to make faster.

### Checked here
- The finder's tests, 63 checks (25): it waits when told to, carries on to the same answer, and stops when asked while waiting; the new filter (flat to 6 kHz, 55 dB or more down from 10.5 kHz, in time to the sample, the same length
  out as in, at 32 / 48 / 96 / 192 kHz), a 96 kHz file against the same sound at 44.1 kHz, and all the earlier ones through it at 48 kHz.
- Both programs' window files that use any of this compiled; the take window and the export page drawn off the screen (see the notes).
- **Not tried here:** the box with a mouse; whether playback is now untroubled while the finder has work (nothing can be played here); the
  finder on a real recording.

## 4.2.3
Built 7 December 2026 (the conversation for both programs), with Claude Fable. A moved project opens quickly again after its next save; the take
chart's box takes the keyboard only when it is clicked.

- **A project that was moved or copied is slow to open once, not every time.** Found on 7 December 2026 from a freeze report: a project copied
  to another drive took 15.5 s to open (285 takes; the same PC opens another project in 2 s), and the stall watch wrote a report at 15 s.
  Nothing was wrong with the project - fermata found every recording in the project's own folder, as it should - but it asked the disc about
  every file, three times over (reading the project, "recordings checked", "missing audio files looked for"), and it would have at every
  opening: the files' new places were in memory only. The take windows' and edits' files were not written again by a save, because nothing
  else in them had changed.
  - Now a project whose files were found in its own folder but not where they were saved is marked as changed, and **its next save writes
    every window file again with where its files are now**. The opening after that is an ordinary one.
  - So after opening a moved project, fermata asks at closing whether to save it (answer Save, or press Ctrl+S before): "Don't save" leaves
    the old places in the files, and the next opening is slow again.
  - An edit's files count too (a project with edits but no takes was not noticed as moved).
  - **Shared:** `src/core/Project.cpp` (getFilePath, Project::load).
- **The take chart's "Bars in the piece" box takes the keyboard only when it is clicked.** Asked for on 7 December 2026: "only clicking inside
  the 'Bars in the piece' box puts the user into that box and typing. Too many times I am clicking other stuff and I find myself randomly
  focussed in there". It was the one thing in the chart that wanted the keyboard, so a click on anything that does not want it (the chart, its
  buttons, its list: JUCE then gives the keyboard to the nearest thing that does) put the typing in the box - as did Windows giving the program
  its keyboard back. The box now wants the keyboard only from a click inside it until it loses it again (Enter and Esc still hand the keyboard
  back to the take window).

### Checked here
- A new core test: a project with a take and an edit, copied to another folder - opened there it finds its own files and is marked changed; its
  save leaves no mention of the old folder in any of its files; opened again it is not marked moved or changed. And the same for a project
  with an edit alone. All core tests pass.
- The box: JUCE's rule read in its source (Component::grabKeyboardFocusInternal); the take window compiled. Not tried with a mouse.

## 4.2.2
Built 7 December 2026 (the conversation for both programs). An AAF with a take on spare tracks under other takes is drawn where it plays.

Asked about on 7 December 2026, with two videos and the AAF (from Pyramix): "some of the audio clips SEEM to be playing (you can see them playing
through the audio track's meter) but there is no audio clip in the audio track stream ... The sound we get through the mixer now is correct - it just
doesn't look right ... I just want them to be there so I can see them in place and then edit them later if I need to".
- **What it was.** The AAF had a take on six spare tracks (a second set of the main pair's tracks) from the start of the piece to 1:06, and the next
  take on the main fourteen tracks from 0:11.6, over it. An edit has one row of pieces, so the import put both in the row, overlapping by almost a
  minute - and fermata's rule that a join's pieces meet in the middle of its crossfade (3.84.0's commitJoin, run on every change) took the overlap for
  one long crossfade and moved both pieces' edges to its middle, 0:39, keeping the sound. So the take on fourteen tracks was drawn from 0:39 but
  played from 0:11.6 - the spot tracks' meters moved over empty rows - and the take on the spare tracks was drawn ending at 0:39 but played on to
  1:06 under the next two takes, stopping without a fade. A crossfade over 30 s is not drawn as one (XfadeWave.h), so nothing showed there.
- **The import now makes such a take an OVERDUB.** A piece that overlaps another take by more than a second (or lies wholly inside it) is a layer;
  of the two, the one on fewer tracks becomes the overdub (on as many, the later one). It plays together with what is under it, as in Pyramix, and is
  drawn where it plays; the row keeps the other, at its own place. The import's report and notes say how many pieces were made overdubs.
  - One take's pieces on different tracks (split apart when one track has a crossfade of its own) are never a layer.
  - An overdub gets a 5 ms fade at each end unless the AAF gives it a fade there (it has no neighbour to crossfade with). The first piece of the row
    gets the usual 25 ms fade-in at its start (it had none).
- **A join is no longer moved when its two pieces overlap by more than their crossfade** (the fade-in beginning before the piece before it begins,
  or the fade-out running on past the piece after it): moving them drew each piece far from where it plays. A long crossfade that lies within both
  pieces is moved as before.
- An edit already imported keeps its moved edges (the sound was right): import the AAF again.
- **Shared:** `src/core/Aaf.h/.cpp` (AafPiece::overdubs, aafLayers), `src/core/Edit.h` (EditDef::commitJoin).

### Checked here
- The AAF from the conversation read with the new reader (it is not in the repository or the tests): the take on the spare tracks is one overdub,
  0:00 - 1:06.6, the six takes after it in the row at their own places. That edit, rebuilt the way the import builds it, drawn off the screen: the
  take on fourteen tracks from 0:11.6 on every track, the overdub over the main pair to 1:06.6, the joins at the real joins.
- New core tests: a made-up AAF with a take on a spare track under two takes (written with fermata's own AAF writer, read back); the layer rule
  on its own (a short patch inside a take, a piece on more tracks taking the row, one take's pieces on two tracks); a layered overlap's join not
  moved, and the sound the same; a long crossfade within both pieces still moved. All core tests pass.
- Not tried: the import itself in the program (its window and the files it finds), nothing heard.

## 4.2.1
Built 6 December 2026 (the conversation for both programs). The last of the take and edit windows' buttons made like the rest.

Asked for on 6 December 2026, with pictures of the edit window: "These 4 icons were not updated. They need the title, resizing to be the same size
as the other icons and their hover over descriptions shortening, inline with the other icons ... Also, PDF, Video and LTC should also have some
little icons and made into squares, rather than oblong buttons please."
- **The small toggles beside the transport** - Playhead, Colour (WaveColour), Compress (compressed waveforms), Tuning and Loop - are now the
  size of the other picture buttons, with their names in them under their pictures, and one-sentence tooltips. Their pictures are as they
  were (the rainbow's knock dots too). With Project > Names on buttons off they are as small as the others.
- **PDF, Video and LTC are square picture buttons** with names: a page of music with a red PDF band (PDF), a film camera (Video), a small
  clock over a run of timecode pulses (LTC). **The take window's Tempo map key is one too** (a metronome): it was the same kind of oblong
  word button beside them.
- **LTC is lit while its track is shown** (its words had a triangle pointing down then). In the edit window it follows the version shown.
- What the nine tooltips said in full is in `docs/BUTTONS.md`, for the manual.
- **Shared:** `src/ui/Uikit.h` - the switch for names in buttons is `buttonNamesShown()` (IconButton::showNames() is the same switch), and the
  small toggles (PlayheadModeButton, RainbowButton, CompressWaveButton, LoopButton) take a name with `setWords`; one without a name is drawn
  as before. Four new pictures: `Icon::Pdf`, `Camera`, `Ltc`, `TempoMap`.

### Checked here
- Both programs' windows compiled; the take and edit windows drawn off the screen at 1920, 1536, 1440 and 1280 pixels wide (see the notes).
- Not tried with a mouse: each button's click and right-click are as before (only their drawing and size changed), but untried.

## 4.2.0
Built 6 December 2026 (the conversation for both programs), with Claude Fable. The Complete Session Takes export and the music finder behind
it, and the take window's head put back on two lines.

### Complete Session Takes
Asked for on 6 December 2026: "sometimes a person will ask me for a copy of ALL the takes we made from a session so they can audition them
themselves. It would be nice to think that perhaps fermata can do like an analysis of each audio take, find the first musical entrance and
where the last musical sound finishes and create a copy of that take, through the mixer, from those two points."
- **fermata finds where the music is in each take.** Not by loudness ("some classical music can be really quiet ... it needs to look for
  harmonic content or breaths"): it looks for PITCHED sound.
  - A note stands out as a narrow peak 11 dB or more above the noise around it at its own pitch, at that moment - a pianissimo note in a
    quiet room stands out as far as a forte one in a loud room. In the tests a chord is found exactly when each of its notes is 4 dB quieter
    than the room's noise as a whole; 8 dB quieter, part of it; 12 dB quieter, not.
  - A hum, a lamp's whine or a fan's tone that is there all the time is not music. Coughs, creaks, clicks and page turns are not music.
  - **Talking** before the first music and after the last is left out, as well as fermata can tell: talking's pitch slides and its vowels
    are short, music holds its notes. Talking BETWEEN pieces of music in a take is inside the music and stays. It will not always be right.
  - A **breath** - up to a second of airy noise ending within 0.4 s of the first note - is taken in. The end goes on through the reverb.
  - A false start, or several goes in one take: the music runs from the first musical sound to the last.
  - Every track of the take is looked at (not the LTC track): a spot microphone hears a soft entry the main pair may not.
  - Taken as music, so drag past it: a tuning note. Not found: music that is all unpitched percussion (say so from the take's menu).
- **Between takes, never while recording** (nor while Rec is on), in the background, for the take windows it is switched on for. What it
  finds is saved with each take, so nothing is looked at twice.
- **In the take window** the part of each take before its music and after it is **greyed, subtly**. **Drag either edge of the music** (a
  white line with a small corner at its top) to put it right; fermata then leaves that take alone. A take with no music is greyed all over
  and says "no music".
  - Right-click a take > **Music**: "The whole take is music", "No music in this take", "Find it again", and the switch that shows or hides
    the grey for the window.
- **A "Session" button** in the take window opens the Exports window on its new page for that take window (and switches the finder on).
  The finder is also switched on for a take window by choosing it on that page, or by coming to the page; merely opening the Exports window
  starts nothing. The tick box on the page ("Find the music in this take window's takes ...") switches it off again.
- **Exports > Full Session Export.** Choose the take window; the mixer (any mixer: it starts on the mixer of the edit that take window sends
  to) and its output; the **loudest peak** in dBFS (-1.0 to begin with; a plain sample peak); the **extra time before and after** the music
  (5 seconds each to begin with). The page lists every file it will write with its length and where its music is, and says how many takes
  have none. Export waits until every take has been looked at.
  - Every take with music is written - **DUDs too**. Takes with no music are left out.
  - **One gain for all of them**: every take is played through the mixer, the loudest sample of them all is found, and every take is turned
    up or down by the same amount so that sample is at the level asked for. The gain is after the mixer.
  - 24-bit WAV, at the takes' sample rate (takes at another rate than the first are left out, and said).
  - The output is one of the project's Ext buses (the mixer's Main one to begin with). "Give plug-ins time to prepare", beside the tabs,
    counts here as for every render.
  - All or nothing: stopped part-way (Cancel, or the Exports window closed), or a file that could not be written, and no file of the set
    is left.
- **Where they go**: `<project>/Complete Session Takes/<take window's name>/`. If that folder already holds files, the new set goes into
  `<name> - 2`, then `<name> - 3`: nothing is replaced.
- **Their names**: `Take 105 - Bars 15-45 - DUD - Movement 1 - Concert.WAV` - the take's number (three digits; four for every take once
  any take in the project has four), its bars if entered ("Bar 15" for one bar), DUD if it is one, the take window's name, the project's
  name. A part that is missing goes with its hyphen. Characters Windows does not allow in a name become underscores.
- **Shared:** a take gained `music` (where its music is) and a take window `findMusic`, in the take window's file; `src/core/MusicFind.h` and
  `src/core/SessionTakes.h` are new shared-core headers.

### The take window's head
Asked for on 6 December 2026, with a picture of 4.1.0: "The 'Matching - READY' lamp/button should be the same width as the Next Take box. The
double box Main Idle - 2nd Off should (combined) be the same width as the Rec box. The Align, sheet and tempo map buttons have spilled onto a
third line. I REALLY want to avoid that. Can we make space for them so we are just on two lines and can make that section a bit smaller in
the vertical plane".
- **MATCHING is as wide as Next Take, and MAIN | 2ND together as wide as REC**, each under its box; DEVICE follows.
- **Two lines of buttons.** The named buttons are 32 high (38), and two more ways of squeezing were added to the three there were (the
  buttons down to 36 wide, the gaps to 2). The second line is 58 pixels longer than the first: the zoom keys (- and +) that stood at its end
  are now at the right-hand end of the marks' line.
- **The head is a line shorter**: the marks / playhead text is beside the lamps again (4.1.0 had given it a line of its own), just under
  the buttons' second line.
- The edit window's named buttons are 32 high too, with the same extra squeezing.
- **A window too narrow for two lines of named buttons loses the names, not the two lines**: when none of the five ways puts the named
  buttons on two lines, the window tries them without their names (as with Project > Names on buttons off), and uses that if it needs
  fewer lines. Drawn here: the edit window 1264 wide is on two lines that way (three with names). The take window has two lines with names
  from about 1420 wide; at 1264 it needs three lines with or without names (the name box, Next Take, REC and the two readouts leave under
  530 pixels a line), so it keeps the names there.

### Checked here
- A new test of the music finder on made-up sound (25 checks): a chord under the room's noise, the room alone, a hum, coughs and clicks,
  talking before, after and between, talking alone, a breath, a wide vibrato, music from end to end, reverb, digital silence, two tracks, and
  through WAV files. The core tests have new checks for the names, the folders, the plan of what is written, and the saved music.
- The program was built for Linux and its take and edit windows drawn off the screen at 1536, 1440 and 1280 pixels wide: two lines of
  buttons at each, the lamps at their new widths.
- **Not tried here: any real recording.** The finder has only heard made-up sound - where it puts the start and end of real takes, and how
  well it tells talking from music, is to be seen. Nothing was heard, and nothing tried with a mouse (dragging an edge, the export itself
  from the page).

## 4.1.0
Built 6 December 2026 (the conversation for both programs), with Claude Fable (the driver lines' first part with Claude Opus). Ten things asked for
on 6 December 2026, most of them with a picture, in one build.

### Text that fits
- **The driver lines at the top of the main window always fit now.** Asked for on 6 December 2026, with a picture: "the text doesn't populate
  properly - you can see that it doesn't fit properly. I think this text can be really useful to the user ... it should be a sort of info bar
  that you can click on and it pops up temporarily with more info." The two lines (the driver and device; then the buffer, channels,
  converter and load) were one text in a box two lines high: when the first was longer than the room it was wrapped, and four lines were drawn
  in the room of two, cut off at the top and the bottom.
  - It is always two lines now. Each stays on its own line: made a little narrower if it is too long (to 85% at the most), and if it still
    does not fit, cut after the last whole word that fits, with "...". A notice is wrapped onto the two lines the same way.
  - **Click the lines for everything in full**: a panel with the driver and device, the device's and the project's sample rates, what the
    converter is doing (when the two differ), the bit depth, the buffer in samples and in milliseconds, the latency the driver reports, the
    channels in use out of those there are, the second recording drive, the dropouts the driver has counted, the load (average and peak, late
    blocks, and while recording how full the recording buffer got), and any warning or notice word for word. It keeps up to date while it is
    open. **Copy** puts it all on the clipboard, to paste into a message. Escape or a click elsewhere closes it.
  - The pointer turns into a hand over the lines and they light up a little, to show they can be clicked.
  - The converting note on the second line is shorter ("CONVERTING 96 -> 44.1 kHz, no recording"); the whole sentence is in the panel.
  - (4.1.0) Before a line is narrowed it is written a little smaller (to 88%), so the Manuscript UI's wider type has more of its line showing
    ("in the manuscript style a lot of it gets lost so it might just be a text sizing issue"), and the lines may be up to 620 pixels wide (520).

### The take and edit windows
- **Track names on one line** ("we could have the M, S, TRACK TITLE and ARM lamp all in one line ... which would allow the meter to be higher
  too"). Each track's box has M, S, its name and (take window) ARM along the top, and under them **the meter, as wide as the box** - it used to
  stop short of ARM - **and higher**: up to 24 pixels, with a bar for each channel. "mono" / "stereo" is no longer written.
  - **Colours.** M: dark red, bright red when on. S: dark yellow, bright yellow when on. ARM: a black lamp with white writing, red when on. The
    name is white.
  - **Narrow columns.** As the names column is dragged narrower the buttons shrink; below about 145 pixels M, S and ARM lose their letters and
    are narrow lamps in the same colours. The take windows' names column starts at 170 pixels (150), as the name shares its line now.
  - **Master M and S** above the first track: lit when any track in the window is muted (or soloed); a click lets go of every mute (or every
    solo) at once.
  - The edit window's rows are the same (its bus and VCA rows too), with its master M and S. Its magnet and padlock stay beside the automation
    lane's own box on the second line: they belong to the lane and are only there while the automation rows are shown.
- **Names in the buttons** ("experiment with the buttons ... to put their title in the button square"). Each picture button has its name under
  its picture (Snip, Trim, Glue, Bounce ...), and is a little bigger to hold it (46 x 38, was 34 x 26). **Project menu > Names on buttons**
  switches this off and on, to compare; it is remembered.
- **Short tooltips** ("REALLY tighten the text ... so it's one short sentence"). Each of those 59 buttons now says its name, its key and one
  short sentence. Everything the tooltips used to say is kept, word for word, in the new `docs/BUTTONS.md`, for the manual.
- **MATCHING lamp** (take window): a click now opens its panel; a right-click switches matching on or off for the window (they were the other
  way round).
- **MAIN and 2ND are one box** with a line down the middle, each half lit in its own colour as before; DEVICE is its own box beside it. The
  same in the Recording monitor window.

### The INSERT flag (edit window)
"Sometimes, clicking around ... accidentally moves the INSERT flag position, to the point where multiple times I have made errors sending audio
clips from the take window to the edit window."
- **Only the flag moves the flag.** A click in the ruler no longer moves it, nor a click elsewhere in its strip: take hold of the flag itself
  and drag.
- **It can go anywhere**, and **a join catches it** when it comes within 12 pixels - so the further in you are zoomed, the closer in time you
  must be. Let go inside a piece and the next take cuts that piece in two there.
- **Takes sent one after another stack up in order.** After a take is put in, the flag is at that take's END - wherever the first one went -
  so ten in a row follow each other. (It used to jump to the end of the edit after the first.)
- **Right-click the flag**: Move to time... (type a time, in the readout's format), Move to playhead, Move to the end.
- The End button ("To end") still puts it at the end.
- **Shared:** an edit's file gained `insertSample` (a free insert point; written only when there is one), and `EditDef::insertRegion` leaves
  the insert point at the end of the piece put in.

### The Project designer
- **Drag tracks into their order** on the Audio tracks page: take a track by its name and drag; a line shows where it will go. With several
  selected (Shift + click, Ctrl + click) **they move together**, and Move up / Move down move them all a step. Tracks that were apart end up
  together, in the order they had. A click on one of several selected tracks still selects that one alone (when the button comes up).

### The main window
- **"Main Window"** in the menu bar, between Project Designer and Take Window: every other open window goes to the rail along the bottom and
  the main window is shown. Press it again and they come back, the one used last on top. It is lit while they are away.

### The bounce folder
- **"_Bounced Media"** ("so that it sits at the top of the list in file explorer"). New projects have the folder under that name.
- **A project from before**: when it is opened, fermata asks once - Rename it / Keep the old name / Ask me next time. Rename: the folder is
  renamed before the project is read, and everything that pointed into it follows - the takes and pieces whose files are in it, the Exports
  window's folders, the folders the Bounce and video export windows remember - and the project is saved. If Windows will not rename it (a file
  in it open in another program), fermata says so, carries on with the old name and asks again next time. A project not renamed works as before.
- A project copy has the folder under its new name whatever the original has.
- **Shared:** `Project::bouncedFolder()` and the rename are in the shared core, so fermata:Live's bounces go to the same folder as fermata's.

### Also
- The edit window's line of facts (takes, length, marks 1 and 2) no longer ends in a hint that was always cut short ("click a join and press
  T ..."): the hint is the line's tooltip.
- With names in the buttons, the take window's marks / playhead line has a line of its own under the head (beside the lamps it had too little
  room and was cut short).

### Checked here
- The core tests pass, with new ones: the insert point after each piece (several in a row, a free place inside a piece, the place moving with
  the music, saved and read back); tracks moved as a group; the bounce folder before and after the rename (a take's file, the export folders,
  a copy, the window files written anew). The compatibility check passes. The Windows-names scan passes (it caught one name, put right).
- Every window file that changed, and all of fermata:Live's, compiled with warnings on (none).
- The program was built for Linux and its main, take and edit windows drawn off the screen on a made-up project, at 1536 x 816 and 1280 x 680,
  in both UI styles: the track boxes, the master M and S, the buttons with their names, MAIN | 2ND and the INSERT flag are as described, and
  the check's "text that does not fit" list for those windows is empty. The driver lines and the track boxes were also drawn on their own at
  several widths. (The main window's menu bar is not in those pictures, so the Main Window entry was not seen.)
- **Not tried here: anything with a mouse or by ear** - dragging tracks in the designer, dragging the INSERT flag and its menu, the master M
  and S, the Names on buttons switch, the Main Window entry, the rename question on a real older project.
- Not run for this build: the long test run, fermata:Live's recorder tests, and the compile of every window file of both programs.

## 4.0.0
Built 6 December 2026 (the conversation for both programs), with Claude Fable. Two things in one build: the **tempo map click** (asked for on
5 and 6 December 2026: "a way to build a click tempo map ... a button in each specific take window, and actually separate from the 'click'
option in the main window menu"), and the **three choices after a crash** that were built on 5 December and held back for it.

### The tempo map click
- **A "Tempo map" button in every take window** (at the end of its button row; lit while its click plays). It opens that take window's
  Tempo map window. The main menu's Click is as it was.
- **The lines.** One line for each stretch of bars: the number of bars, the time signature and the tempo. Click a box to type in it. Add line
  (it carries on from the line before), Duplicate, Up, Down, Delete. Each line shows the bars it covers and how long it lasts; under the table,
  the whole map's bars and length. Example: 20 bars of 4/4 at 120, then 60 bars of 5/4 at 120.
- **Tempo change.** Type the tempo a line should end up at in its "Tempo change" box: the tempo slides across the line's bars and arrives
  there on the first beat of the next line. The slide is even to the ear - every beat is the same percentage faster (or slower) than the one
  before ("it should feel like it is changing speed at an even rate").
- **Custom speed change.** Select one line that has a tempo change, press "Custom speed change" and draw the tempo on the graph with the
  mouse. "Smooth" takes the wobbles out (press again for more); "Even again" goes back to the even change. Where the drawing ends becomes the
  line's end tempo.
- **The graph** shows the tempo along the whole map, the selected lines tinted, and a line where the click is while it plays.
- **Count-in** (6 December: "We must have a 'Count-In' section ... either a number of beats or (default) bars ... a different tempo, time
  signature and number of bars ... Each map built has its own Count-In"). Every map has its own: so many **bars or beats** heard before the
  start bar. Left alone it is in the tempo and time signature of the bar the click starts at; tick "Its own time signature and tempo" to type
  others. A new map starts with 1 bar; 0 is no count-in. Counted in beats, it ends where a bar would (2 beats of 4/4 are heard as the bar's 3rd
  and 4th). The line beside it says how many beats and how long. It is saved in the map's file.
- **Start bar and End bar** (to begin with: the map's first and last bar). **The 0 key** - top row or number pad - in the take window starts
  the click: the count-in, then from the start bar, at the moment the key is pressed. It stops by itself after the end bar. Pressing 0 again
  stops it. It works **recording or not**; stopping the click never stops the recording, and stopping the recording stops the click. The
  window's green Play button does the same. The key can be changed in the keys window (Take window, "0").
- **Play selected lines**: click a line's number (Ctrl or Shift + click for several) to hear those lines alone, straight in, with no count-in.
- **The same sound choices as the Click**: the five sounds, the accent on the first beat, the quiet hi-hat on every quaver with its level, the
  level, "Plays to" (any outputs, one or several) and "To talkback". They are the take window's own and are saved with it. The click is never
  recorded.
- **Maps are files of their own**, in the project's new **"Tempo maps"** folder (`<name>.fmtempo`), like the mixer, edit and take window
  files. The list at the top of the window shows the project's maps: choose one to use it here (two take windows can use the same map). New,
  Save, Save as, **Import** (a map from anywhere, copied into the project) and **Export** (this map to a file anywhere).
- **Saving.** Saving the project saves the maps that have changes too (a map that never had a name gets its take window's). In between, an
  automatic save keeps a map's changes beside it as "<name> (automatic backup)" - choose that one from the list after a crash - and takes it
  away again once the map is saved. A map changed and not saved when the project closes is kept as "<name> (not saved)".
- One take window's map plays at a time: pressing 0 in another take window stops the first and starts that one's.
- Not in this build: reading a tempo map from a MIDI file or from Sibelius.
- **Shared:** the map and its player are in the shared core (`src/core/TempoMap.h`, `MapClick` in `src/core/PitchPipe.h`), and a take window's
  file gained `tempoClick`. fermata:Live has no window for it and plays none; it keeps the setting when it saves a take window.
- Checked here (tempo map): a new test of 101 checks (`tests/tempo_map_test.cpp`: bars and lengths, the even change and its arrival, a drawn
  change and Smooth, the count-in in bars, in beats and with its own tempo, the file there and back and a damaged file put right, and the click
  itself played into a buffer: every beat at its sample, the accent, the quavers, stopping at the end bar). The window, the take window and
  the saving were compiled here. **Not tried here: anything by ear or with a mouse** - the sound on real outputs, drawing on the graph, typing
  in the boxes, the file chooser, the 0 key during a real recording.
- The six checks were run on this build and pass: the compatibility check, fermata:Live's recorder tests (plain, and under the address,
  thread and real-time checks), the Windows-code check, every window file of both programs compiled with warnings on (50 files, none), and
  the long test run (core, stress, long session and the smaller tests).

### After a crash
Asked for on 5 December 2026: after a crash, when audio was recorded since the last save, "the user should get the option to 'Leave recovered
recordings ONLY on disc' as well as 'Place new audio files since last save into previously used take window'."

- **Shared:** **After a crash, three choices instead of two when takes were recorded after your last save.** The box that offers the newer
  automatic backup now says how many such takes there are, and offers:
  - **Open the backup**: everything as the backup has it, as before.
  - **Last save + new recordings**: your edits and mixers as you last saved them, and each new take placed in the take window it was
    recorded in, with its bars, name, note and the markers made from then on. A take window that was itself made after your last save is
    made again, holding those takes alone. The project is then saved with them, and a box lists what came back.
  - **Last save, recordings on disk only**: the project exactly as you last saved it. The takes' files stay in the audio folder; the log
    names them.
  With no takes recorded since, the box is as it was (Open the backup / Keep my last save).
- **A take that was still recording at the crash is put right in all three.** In 3.91.0, "Keep my last save" left its file with a header
  that says 'empty'. What was written on that take while it recorded (markers, bars, name, note, Dud) comes back with it when it is placed.
- Known limit: a new take recorded on a track that was added after your last save is placed, but that track has no row; the box says so.
- Checked here (crash recovery): a new core test (two takes only in the backup, one of them in a window made since: counted, placed with bars and marker and
  the window made again, or left out with the project untouched). Not tried here: the box with a mouse, and a real crash while recording.

## 3.91.0
Built 4 December 2026 (the conversation for both programs), with Claude Fable. Asked for on 3 December 2026: "Can we make ALL auto saves, be
the backup save, and only the user selected 'save' option (either by doing it manually at any time or after being prompted to when closing
the file) be the only time the main file is overwritten. If I want to cancel everything I've done since the last time I saved the program,
its not doing it at the moment ... I just want to give the user a bit more obvious route to go back to a known stage in the project
process." And on 4 December: "New recordings are always kept, and would appear in the take window even if not saved."

- **Shared:** **Automatic saves go to a backup; the project's own files are written only when you save.** The automatic save (at most
  every 30 seconds when nothing is going on, and at Record and Stop) now writes into a folder "Automatic backup" inside the project folder:
  a second copy of the project file and of each window's file. The project file and its window files are written by Project > Save, Save
  and close, Save and quit, and Save as - and by the few commands that have always had to save at once because they move or delete files
  (deleting a window with its file, relinking, mending recordings, writing a fix into a new project).
- **Close without saving and Quit without saving go back to your last save.** Every take window, edit and mixer that changed is put back
  as it was then. Before, they skipped only the last of the automatic saves, so the project opened as it was when you left it.
- **New: Project > Go back to the last save...** does the same without closing (it asks first; it cannot be undone). It takes the place
  of "Save this window", which is gone: the project's files are written whole or not at all. The list of windows with ticks in the Save
  and quit box stays (an unticked window goes back to your last save before the rest is saved).
- **New recordings are always kept.** A take recorded since your last save stays in its take window when you go back, close or quit
  without saving, and the project is then saved with it (and with nothing else that changed).
- **New project and Open project ask first** (Save / Don't save / Cancel) when the open project has unsaved changes. They used to save it
  without asking.
- **After a crash or a power cut**, the next opening of the project sees that the backup is newer than your last save and asks: Open the
  backup / Keep my last save. Opening it puts the backup in place of your last save (each file it replaces is kept beside it as .bak).
- Not put back by going back: what is not part of a take window, an edit or a mixer (the track list, the I/O design, the preamps).
- Known limit: after a crash, takes recorded since your last save are in the backup only; "Keep my last save" then leaves them out of the
  project (their audio stays on the disk).
- Checked here: a new core test (a backup save leaves the project's own files untouched, lands at the same paths in the backup folder,
  is written again after a failure, clears what an earlier session left there and nobody else's files, and opens as the changed project
  once put in place), the six checks, and the window code compiles. Not tried here: the boxes and the menu with a mouse, a real crash, and
  a project with plug-ins going back (their settings are put back the way the quit box's unticked windows always were).

## 3.90.0
Built 4 December 2026 (the conversation for both programs), with Claude Fable.

- **A moved voice no longer bulges or thins on its own microphones.** Reported on 3 December 2026 after 3.89.0: "there is now a slight
  volume bulge on the flute part ... the flute now bulges out for a short time towards the end of the note." The passage sent could not
  be measured against its recording (only the fixed version came), so the cause was looked for on the earlier extract's A: there the move
  left holes of 6 to 15 dB, a tenth of a second long, in single harmonics on the flute's own track. Cause: on a spot microphone a little of
  the moved voice (about a third of its amplitude at such moments) stayed at the old pitch, and it beat against the moved copy - quieter
  when the two are out of step, louder when they are in step. Now, on every track where a moved voice is 8 dB or more over the other voices
  at a harmonic, the track's own sound round the voice's pitch is taken out and put back shifted, whole, instead of a fitted copy of it.
  Nothing stays behind there, and the moved note is as loud as the played one at every moment. On the earlier extract: the flute's 1st
  and 2nd harmonics on its own track now follow the recording to 0.1 - 0.5 dB at every moment (before: off by up to 8 dB); the smear after
  the note stops went from +3.0 dB to +0.8 dB; none of the voice is left at the old pitch there. This is used on 27 of the 47 tracks of
  that note (every wind spot and the pairs over the winds), not only the flute's own.
- Also in the move: on the other tracks no more of a harmonic is taken out than the voice's wave alone finds there (twice that, in energy).
- The log's line for a voice move now says on how many tracks the voice's own sound was shifted.
- **Compressed waveforms: the take, edit and trim windows each have their own setting** (asked for on 3 December 2026: "I usually WANT
  compressed view in the edit window, but DONT want it in the trim editor"). On / off and the strength are remembered for each. The first
  time this build runs, all three start as the one shared setting was.
- **Shared:** **Display Organiser: a new layout, "Edit above take"** (asked for on 3 December 2026), beside "Take above edit": the edit
  window on top, the take window below. It is in the shared list of the program's own layouts, so fermata:Live is rebuilt too (0.10.28).
- Not in this build: the change to saving (automatic saves to a backup, the main files only on Save). It waits for the answer on new
  recordings, and will be a build of its own.
- Checked here: Re-HarmoniSer's tests (a new one: on its own channel the moved line is as loud as played at every moment), the six
  checks, and the window code compiles. Nothing could be listened to; the user's bulge itself could not be reproduced (no recording of
  that passage before the fix).

## 3.89.0
Built 2 December 2026 (the conversation for both programs), with Claude Fable. Asked for the same day, after 3.88.0: "I still get some odd
artifacts when tuning two instruments to each other. It makes the instruments sound odd somehow. Any way we can lean in more on taking the
sound from the spot mics and using them to really hone in on exactly how we can manipulate the overall sound and tuning to get the most
natural sounding tuned notes?" Measured on the note it was said of (winds 29 cents above the violins, moved down to them), four things were
found and all four are changed. All of it is in Re-HarmoniSer's Section ReFinement (fermata's own code).

- **Each voice has a start, read on its own spot microphones.** 3.88.0 put a ghost of the note in front of it: for a fifth of a second
  before the winds came in, their harmonics rose by up to 25 dB on the wind spots and 15 dB on the main microphones. Now a voice's part
  begins when the voice is heard to begin on the tracks it is clearest on, and there is nothing of it before that (on sixteen tracks
  looked at, the worst rise before the note is now 1.2 dB).
- **A moved voice is brought to the target at every moment, with a new bar, "Drift".** The winds come in close to the violins' pitch and
  climb 29 cents in a quarter of a second. One amount for the whole note threw that entry up to 29 cents flat, and half of the violins'
  entry with it (while two voices are at one pitch they cannot be told apart). Now each ticked voice has a third bar beside "How far" and
  "Wobble": **Drift**, how much of its own slow drift it keeps. At 0 % (where it starts) the voice is moved by however far it is from the
  target at that moment, and hardly at all while it is within a few cents of it; at 100 % the whole note moves by one amount, as before.
  Its vibrato is not drift and is kept (Wobble). On the centre main microphone, the share of the sound thrown flat at the entry went from
  55 % to 6 %, against 4 % that is there in the recording (left 66 % to 7 %, right 47 % to 15 %).
- **On a voice's own tracks, its loudness is read from the track.** There the moved voice now has the entry, the dips and the ending that
  microphone itself heard, wherever the voice is 8 dB or more over the others (the 2nd harmonic of the flute follows its own track's
  loudness to 0.4 dB, from 0.7; the smear after the note stops went from +7.7 dB to +3.0 dB).
- **Every harmonic up to 8 kHz is moved, not the first 12** (20 on a G4, never fewer than 12 nor more than 40). And a voice is only moved
  where it stands clear of the others, so a harmonic it does not have is not "moved" out of its neighbour's sound.
- **Found on the way: the next note was damaged.** The same players' next note, a tone higher, has its 8th harmonic 3 cents from the 9th
  of the note being moved, and 3.88.0 took 82 - 90 % of it along, 29 cents flat, for the whole of that note. After a moved voice has
  stopped, only its ring is moved now (it may only die away): 0 - 5 % of that harmonic is touched.
- **The take chart ("Bars in the piece") zooms and scrolls.** Asked for on 2 December: "the ability to zoom in and out and move around
  the 'bars in piece' window ... with more [takes] it gets too congested and I can't read it properly". A take's line is now never under
  14 pixels high: when the takes do not all fit, they scroll (mouse wheel, the bar at the right, or drag the chart). New buttons beside
  the summary: **Bars - / +** and **Takes - / +** zoom (also Ctrl + wheel and Alt + wheel, about the mouse), and **Fit all** puts the whole
  piece and every take in view at once, however small, as it used to be. Zoomed in, Shift + wheel, the bar underneath or a drag moves
  along the piece. The ALL line, the bar numbers and the takes' names stay in view. A click still goes to that bar.
- A ticked voice that is already on the target is now moved too unless its Drift is 100 % (it is held on the target at every moment).
- The log (`fermata-log.txt`) has a line for each voice move: when each voice was heard to start and stop, how far it drifts, on how many
  of its own tracks its loudness was read, and at how many harmonics it was moved.
- The move takes longer: on this machine 8 seconds for the 47-track note, from 4.5.
- Checked here: Re-HarmoniSer's tests (new ones for a voice that comes in during the note, climbs, stops and plays on), the window's code
  compiles, and the voices panel and the take chart were looked at on the four screen sizes. Nothing could be listened to here, and
  neither the bars nor the chart's wheel and drag were tried with a mouse.
- Not solved: about 2 % of a moved voice stays at the old pitch while it is held and about 3 % of its neighbour goes with it (the limit of
  telling two voices apart by pitch); a moved voice's own ring after it stops is moved as before.

## 3.88.1
Built 2 December 2026 (the conversation for both programs). Asked for the same day, after a piece put into an edit at the wrong place could
not be moved to the end: "The shuffle mode really isn't working as expected. In shuffle mode, the audio region should stay where it is until
it's moved enough over for fermata to read that it needs to be swapped with the audio region next to it. Then the two regions essentially swap."

- **Edit window, Shuffle: a dragged piece stays put and swaps.** With Shuffle lit, dragging a piece by its top banner no longer slides the
  piece. Its outline follows the mouse, and once the outline's front edge is past the middle of the piece next to it, the two trade places:
  the pair keeps the room it had, each piece keeps its own in and out points in its take, the joins round the two get the standard 30 ms
  crossfade, and nothing before or after them moves. Keep dragging and it passes the next piece the same way (so a piece dragged past the
  last one ends up at the end). Before, the piece followed the mouse over its neighbours and stayed wherever it was let go (an overlap on
  one side, silence on the other), and the swap waited until its middle had passed the neighbour's middle.
- **Shuffle does not use the Slip buttons.** With Slip Left or Slip Right lit, the neighbours used to slide along with the dragged piece, so
  nothing could ever swap (the whole edit moved and went back to 0:00). With Shuffle off, a drag works as before, Slips included.
- Not changed: two pieces cut apart by an offline fix still do not swap; overdubs, markers, flags and automation go with their music; Ctrl+Z
  takes the whole drag back in one step.
- Checked here: the window's code compiles. The drag itself could not be tried with a mouse here. The swap it calls is covered by the core tests.

## 3.88.0
Built 1 December 2026 (the conversation for both programs), with Claude Fable. Asked for late on 30 November, after trying 3.87.0 on
the note it was made from: "This is a HUGE improvement. It still sounds a tiny bit robotic though, I think perhaps because it is tuned
so perfectly and straight through the note. Is there a way to have the same controls in the Section refinement bit than there is in
the note reshape. Like if I can choose to retain some of that note wobble, specifically on the flute part?" - and, to the three things
proposed: "Yes please. All 3".

What was wrong with the moved flute (measured on its own track, before and after):
- Its pitch was not being flattened: a voice is moved by one amount, wobble and all. But this flute's vibrato is hardly a wobble in
  pitch at all. Five times a second its loudness dips, and its pitch dips with it - 15 cents down for under a tenth of a second.
- **The move smoothed the loudness.** It read each voice's loudness in steps of 0.2 seconds, one whole vibrato: of a made-up
  5.5 Hz vibrato in the loudness, 52 to 68 % arrived, at every overtone.
- **The move could not see the quick dips in pitch.** Beside another voice it could only follow a voice in narrow bands, and after
  its six rounds it had about two thirds of a vibrato. What the followed line misses, the move cannot carry: the flute's 2nd
  harmonic, its strongest, came out with its dips up to 6 dB too deep - a pulsing that was not in the playing.

**1. A moved voice keeps its own wobble** (the move itself is changed):
- **The loudness is read as finely as keeping the voices apart allows**, overtone by overtone: two waves of the distance between
  the voices there, between 0.05 and 0.2 s. For two voices 29 cents apart on a G4 that is 0.2 s at the 1st harmonic (they are
  only 6.6 Hz apart there), 0.15 s at the 2nd, 0.1 s at the 3rd, 0.06 s at the 5th, 0.05 s from the 6th. Of a made-up loudness vibrato, 91 to 98 %
  now arrives from the 3rd harmonic up, 78 % at the 2nd; the 1st is as it was (half).
- **Every voice is followed more closely, and faster**: sixteen rounds, not six, made on a few hundred samples a second (the
  audio is brought down to that once). A made-up line with a known vibrato beside a section: the line followed was 1.2 cents
  off the true one, now 0.2; and following two voices takes a third of the time.
- **A voice with a track of its own is followed there** when it is moved - on the flute's spot, not on the loudest channels -
  where it is nearly alone and can be followed in bands wide enough to see a quick dip. Find voices tries it both ways and
  keeps this one only when it takes more of the voice: a single line gains, a section does not (hover over a voice's row: it
  says so).
- On the user's note, the flute moved and measured on its own track against the original: its 2nd harmonic's loudness has the
  same shape (0.99 where 3.87.0 had 0.82; 1 is identical) and its dips are right within 0.6 dB (was 6.0); the 4th 1.00 and
  1.8 dB (was 0.95 and 7.2); the 1st 0.73 (was 0.18). 0.8 % of the flute stays behind on its own track (was 3.8 %).
- **A section now moves nearly whole too.** The same windows reach further, in cents, at the higher overtones, where the old
  0.2 s only took the middle of a section. Moving the violins on this note leaves 4 % of them behind over all the tracks
  (3.87.0: 21 %; at the 6th harmonic 3 % where it was 33 %), and they arrive 0.4 dB under their own level. So on this note
  both rows now say "moves whole", and the red warning (reworded: "cannot be moved whole") is for what still cannot be: two
  voices under about 20 cents apart, which leave a fifth of each other behind.

**2. "How far", for each ticked voice** (0 to 100 %; a bar on its row, drag it; double-click for 100 %): how much of the way to
the target that voice goes. At 100 % it is put dead on the target, which no player is; at 85 to 95 % it stops a few cents short.
Hover over the row to see where it ends.

**3. "Wobble", for each ticked voice** (0 to 200 %): how much of its own pitch wobble the moved voice keeps - 100 % as played,
0 % a straight line, 200 % twice as wide. (A made-up vibrato of 4.2 cents: 4.2 at 100 %, 0.2 at 0 %, 8.5 at 200 %.) Its
loudness wobble always stays as played. A ticked voice that is already on the target can have its wobble changed on its own.
On this flute the dips are the wobble: at 0 % they go, at 200 % they are 30 cents deep.

Also:
- Find voices, Apply correction and Deselect share one line (Find voices had one to itself): that is the room the two bars take,
  and the panel still fits a 1536 x 816 screen with the warning showing.
- Both settings are kept with the correction (taken back out of Corrected Notes, the bars are where they were) and written to the
  log with what was moved.
- No slower: on the two-core machine here Find voices on this note takes 3.5 s (3.87.0: 3.9 s) and the move 4.2 s (was 5.4 s).
- Note ReShape is untouched (its results are compared with the reference as before, and are the same).
- **What it costs, and what is still to do.** Following a line closely, it comes nearer the voice beside it at moments, and a
  little more of that voice's edge is carried along with it (on made-up voices 2 to 4 % of a section's sound, where it was 1 to
  2 %); moved on to that voice, as here, it lands inside it. The 1st harmonic's loudness is still read in 0.2 s when the
  voices are under 10 Hz apart there. A voice on its own with a vibrato wider than about 10 cents can still be found as two or
  three voices (as before). And a move still runs to the end of the box when the voice stops sooner.
- Checked here: the ReHarmoniSer's tests, with new ones for each of these (made-up voices only: the windows; a loudness vibrato
  arriving; a flute-like line with quick dips followed on its own track and not; Wobble at 0, 100 and 200 %; How far); the
  reference comparison of Note ReShape and of the old voice path, unchanged; the extract, as above; the panel in the fit check
  at four screen sizes. Not checked: by ear (nothing can be listened to here), and the bars with a mouse (none here). The
  extract's audio was used here only: it is not in the repository or the tests.

## 3.87.0
Built 30 November 2026 (the conversation for both programs), with Claude Fable. Asked for that evening, with the audio of one note
before and after a correction: "In the original the Flute is sharp against the violins. I tried to use Selection Refinement to centre
the selected note which seems to have done the job BUT it has left an odd sound in the instruments. Can we use this extract to improve
and refine the ability of the ReHarmoniSer?" - and, once it was clear what had happened: "I think I just asked them all to be tuned to
concert pitch ... At the moment the windows specifies 'voices' so it's tricky to define it. Maybe when it finds the instruments or
voices that have the spot mics where the tuning is most obvious (e.g. the flute spot for the flute tuning) it can write the name of
the track where it asks you how you want to retune things."

What had happened on that note (measured from the two sets of files):
- The flute, 29 cents above the violins, **had not moved. The violins had been moved up to it**, about 24 cents. "The written note"
  was counted from a reference A4 that the ReHarmoniSer had measured itself, from the five seconds of audio it was given - nearly
  all of them this one chord with the sharp flute in it - and that came out at about 446 Hz. Against that, the flute was "in tune"
  and the violins a quarter of a semitone flat. Nothing on the screen said which A4 was meant, or which voice was which: there
  were two rows, each a number of cents.
- **Only the middle of the violins moved.** A move follows one line per voice. A flute is one line; a violin section is many
  players a few cents apart, and only what lies on the line goes with it. About a fifth of the violins' sound stayed at the old
  pitch, beside the four fifths that moved: the odd, hollow sound.

**Section ReFinement now says what it found and what it will do** (the move itself is unchanged, sample for sample):
- **Voices have names.** Each voice found is named by the track it stands out on - "Flute 2", "Vln1 F" - in its row, at the end of
  its line on the picture and in the status line. Every track that is shown in the See mixer is looked at; the name is the track
  where that voice is most of the sound. When no track is a voice's own (two voices share one, or it is half of what is there) it
  is "Voice 2 (Decca L)".
- **Under each name: what the voice is, and what a move leaves of it** - "a single line: moves whole", or "about 22 c wide: a move
  leaves about a fifth behind". This is measured, not guessed: Find voices makes the move as a trial on each voice's own tracks
  and looks at what is left at the old pitch. Hover over a row for the figures.
- **"Move to" says what the voices are moved to, in full**: "To G4 at A = 440.0 Hz", "To G4 at A = 446.4 Hz, measured" (or
  ", as set" when the A4 was typed in Ensemble ReCentre), and "To where Vln1 F is now" for each voice. (It was "the written
  note" or "the strongest voice".) The cents in the rows are counted from what is picked, and the ticks start again when it
  changes: every voice more than 6 cents from it. A line under the list gives the target in Hz and where its A4 came from.
- **A measured A4 is no longer trusted blindly.** When it was measured from too little music - less music round the note than
  the note itself, or under four seconds of it - the line says so ("measured from only 5.2 s of music, most of it this note"),
  and the list starts on A = 440 instead when a voice is nearer the note there. When a measured A4 leaves no voice on the note, with
  voices either side of it, the line says that it may be a blend of the voices. The same warning is in the Note Selection box
  ("A4 measured from only 5.2 s: check it") and in Ensemble ReCentre, for note corrections too.
- **A warning before a wide voice is moved, with a way out.** If a ticked voice cannot be moved whole, it says so in red - "Vln1 F
  is too wide to move whole: about a fifth of it would stay at the old pitch and sound hollow beside the rest" - and a button
  offers the clean way round: **Move Flute 2 to Vln1 F instead**. The single line moves, whole; the section is left alone.
- **After Audition and after Apply correction, the status line says what the move left**: "Flute 2 moved whole", or "About a
  fifth of Vln1 F is still at its old pitch (too wide to move whole)". The log gets the figures (which track, how wide, what the
  trial left) for every voice found, and what was moved to what.
- Corrected Notes names a single moved voice: "Flute 2 -29 c at 0.15 s".
- On the user's note this now starts on "To G4 at A = 440.0 Hz" with only the flute ticked, 29 cents down, and "moves whole"
  beside it. Tried here on the 42 tracks: the flute's sound arrives at the violins' pitch at the level it had (0.1 dB under on
  its own track), with 4 % of it left behind there.
- Find voices takes a few seconds longer than it did (it follows every voice and tries the move): about 3 seconds more for
  this note on a slow two-core machine, less on a real one. A long note is tried over its middle four seconds only.
- **Not in this build:** moving a whole section cleanly (using the spot tracks to take each instrument apart from the others),
  and keeping a move inside the note - on this note the flute stops well before the box ends. That is the next, larger piece
  of work. Until then a section is best left where it is, with the single lines moved to it.
- Checked here: the ReHarmoniSer's own tests, with new ones for all of this (made-up players: a single line beside a section
  of twelve; the trial's answer is compared with what the real move leaves); the move's output on the extract is the same
  samples as before this build; the panel in the fit check at four screen sizes, with two new pictures. Not checked: by ear
  (nothing can be listened to here), and the clicks (no mouse here). The extract's audio was used here only: it is not in the
  repository or the tests.

## 3.86.0
Built 30 November 2026 (the conversation for both programs), with Claude Opus. Asked for that afternoon: "In the project designer I'd
like to be able to delete multiple audio files at once by shift clicking them or ctrl clicking them in the usual way to select
multiple files and then press the delete button and it confirms to delete however many tracks are selected".
- **Project Designer, Audio tracks: several tracks at once.** Click a row to select it; **Ctrl+click** adds a row or takes it away;
  **Shift+click** selects every row from the last one clicked to this one. **Delete selected** (or the Delete key, or the right-click
  menu's "Delete the N selected tracks") then asks once - "Delete these 5 tracks?" with their names (the first twelve, then how many
  more) - and **Delete 5 tracks** removes them all. As before, files already recorded stay on the disk.
- The Delete button on a row still deletes that row alone, whatever else is selected. A right-click on one of the selected rows keeps
  the selection, so its menu acts on all of them.
- Only the Audio tracks page selects several rows; the other pages of the designer are as they were.
- Checked here: fermata built; the designer in the fit check at two screen sizes, with a new picture of the tracks page with rows
  selected at once; the six pre-delivery checks (they include the take list import of 3.85.0). Not checked: the clicks themselves
  (no mouse here).

## 3.85.0
Built 30 November 2026 (the conversation for both programs), with Claude Fable. Asked for that day, with a two-day session's take list
(a spreadsheet saved as a PDF: eight pages, 284 takes of nine pieces): "It contains all the pieces we recorded ... with the names on,
what range of bars were recorded in each take. I'd like fermata to be able to import this PDF and intelligently understand which takes
contain which bars based on this list and which piece (take window) it all belongs to, so I don't have to go in an manually insert all
the data", and "this is a decisive list and I'd want it to overright what I already have in (or give me the option to overright or not)".
- **Import a take list** - in the Take Windows menu: "Import a take list (PDF): the takes' bars and notes...". Choose the PDF, and a
  window shows what the list would do before anything is done:
  - the list in its **parts** - a part is a run of takes that counts up from a low number, with the name written beside its first
    take - each with a box for **the take window it belongs to**. fermata sets the box where the names are alike ("Night Ferry - 2
    Crossing" is "Night Ferry 2 Crossing"); you set it where it could not (a part with no name in the list, or a piece recorded in two
    sittings: fermata gives a take window to one part only, the one it fits best);
  - under each part a row for every take: what the list says, **the bars the take has now, the bars it would get**, and the list's
    note. A take whose bars the list would replace shows both, in amber; a take of the list that the take window does not have is
    said so;
  - **Replace bars that are already entered** (ticked: the list is the truth; not ticked: only takes with no bars get them) and
    **Add the list's notes to the takes' notes**;
  - **Import** (on the left) does it all as **one step of undo**; **Cancel** does nothing.
- **The rules**, as given: the list's take 7 is that take window's take 7. FROM is a number, or "Top" (bar 1). TO is a number; "End"
  is the piece's last bar - the take window's "bars in the piece" when that is entered, else the highest bar the list names for the
  piece. **An empty TO cell: the bar the take already ends in, when one was entered - else the FROM bar.** A number in the list always
  wins. "fs" (a false start) is a note, never a dud. Notes are added to what a take already has, never instead of it, and never
  twice: importing the same list again changes nothing.
- The pieces of the edits that came from those takes get the bars too (the score's marks and the take chart read them there), as
  when bars are typed in the take window.
- **How it reads the PDF.** fermata now reads a PDF's text together with where each piece of it stands on the page
  (`src/ui/PdfText.h`: the file's objects, fonts and their letter tables, and the pages' drawing commands - nothing but what JUCE
  already has). A table can only be read back that way: a row with an empty cell has nothing where the cell is, and only where the
  rest stands says which cell it was. The row of titles is found by its words ("Take", "From", "To"; whatever is above it - the
  session's details - is left alone), and where one column ends and the next begins is taken from the takes' rows themselves.
- **What it cannot read:** a scan or a photograph of a list (there is no text in those, only a picture) and a PDF locked with a
  password - each is said in words. A list whose table has no "Take" and "From"/"To" titles is said so too.
- **Checked here** with the list this was built for (it stays out of the repository: it is a person's own): all 284 rows, their
  take numbers, FROM and TO cells came out the same as from an independent reader of the same file (pdftotext), including the 19
  rows with an empty TO. Working on the columns' edges also showed 8 notes on the later pages that a first version had filed under
  "Master" - they are written from the left edge of the notes column there, and are now notes.
- Tests (`tests/takelist_test.cpp`, run by the core test script): two made-up lists - one built like a spreadsheet's PDF
  (`tools/take-list/make_sample.py`), one printed from a browser, which draws letter by letter - the rules above one by one, and
  files that are not what they should be: cut short at 65 lengths, 400 with bytes changed at random, a locked one, an empty page,
  objects that point at each other for ever. Run as well under the address and undefined-behaviour checks, and 4,500 damaged
  copies of three PDFs put through the reader there: no fault, nothing that does not come back.
- Also checked: fermata built here; the new window in the fit check at two screen sizes; the check for names that Windows' headers
  break. Not checked: the file chooser and the clicks (no mouse here), and a take list from another program than these two.
- fermata:Live is not changed by this build (nothing shared changed).

## 3.84.0
Built 30 November 2026 (the conversation for both programs), with Claude Fable. Asked for on 29 November: "Maybe we could get a
show/hide fx crossfades. Just because of the sheer amount of little audio edits we make at the final stages of noise reduction etc...
we end up with lots of fx crossfades. That tick box will make the vertical line dissappear and th fx box at the top be hidden from
view so it looks like just one clip of audio. The actual take crossfades etc would always be visible", then: keep the "sn" joins
visible like the take changes; one setting for the whole edit window, not join by join.
- **"fx joins" - a tick box in the edit window, beside the LANES key** (at the left, level with the time ruler). Ticked, as it
  always was: every join shows. Not ticked: the joins that ReTouch, Noise mode, a pitch correction, a gain box of the Mastering
  window or an Export for Processing left in the edit are hidden, and the pieces either side of each look like **one clip**:
  - no vertical line and no grey "fx" tag;
  - one banner over the run of pieces at the top (the name of the take the fixes were made in, and its times when the run begins
    and ends in the same take), one file name on each track;
  - no frame ends or rounded corners where the pieces meet, no fade tints, no hatching - the wave runs straight through, and it is
    still each piece's own sound, so what you see is what plays;
  - no line there in the tuning lane either;
  - a hidden join cannot be clicked.
- **Always shown, whatever the box says:** your edits (the numbered flags), snips ("sn"), and the two ends of the edit.
- **A piece you click still shows as itself**: its own orange frame on every track and its own stretch of the banner in orange. What
  you take hold of is the real piece, so you can see what a move, a trim or Delete will act on.
- The box belongs to the edit: it is saved with it, each edit keeps its own, and it is not an undo step. Nothing of the sound or of
  the edit changes - T on a selected piece still trims its join, the fixes still treat their own joins as they did.
- **Shared:** the setting is in the edit (`EditDef::showFxJoins`, saved as `"showFxJoins": false` only when off) -
  fermata:Live needs a rebuild.
- It was first built as a key ("fx") in the row of keys at the top; the fit check showed that row going onto a third line in a
  1280-wide window, so it became a tick box in the names column, where it takes no room from anything.
- Checked here: the shared core's tests with the new ones; both programs built; the edit window's fit check at four screen sizes,
  with two new pictures (the same edit with its fx joins shown and hidden). Not checked: clicking it - there is no mouse here - and
  an edit with hundreds of fx joins. The other five checks were last run on 3.83.0, one build ago.

## 3.83.0
Built 29 November 2026 (the conversation for both programs), with Claude Fable. The export of 10:35 that morning (3.82.0) had its
reverb again, and its log showed why it had been missing: sound reached the reverb 0.10 s into the piece and nothing came out of
it until 3.75 s; the check found it, and the piece was rendered a second time. Asked for then: "a tickbox option 'Give plugins time
to prepare', default 5 seconds in 5 seconds increments up to 20 seconds".
- **Give plug-ins time to prepare** - a tick box and a time (5, 10, 15 or 20 s; 5 unless changed) at the top of the Exports window,
  beside the tabs. Ticked: no render goes through a mixer's plug-ins until they have been running for that long. While it waits,
  fermata plays them the opening of the piece over and over and throws the result away - so a plug-in that needs time gets time,
  and one that only gets going once it is given sound gets sound - and lets the mixer ring out before the real render starts. The
  time is counted from when the render's plug-ins were started, so when several pieces are rendered only the first one waits.
  It is for every render of the project that goes through plug-ins (the Exports window's, Bounce out), is saved with the project,
  and is off until ticked. A render with no plug-ins never waits. The progress bar stands still while it waits (the DDP page's render line says why).
- **Shared:** the wait itself is in the shared render (`src/core/Bounce.cpp`), the setting in the project's mastering settings
  (`"prepare"` and `"prepareSeconds"`, written only when set).
- **The check of 3.81.1 stays, ticked or not**: after each piece its opening is run again, and if a plug-in did something else the
  piece is rendered again. So a time that is too short costs a second render, not a wrong file. With the box ticked and enough time,
  the first render is right and nothing is rendered twice.
- **Shared: the opening second by second in the log.** Asked that morning, after the fixed export: "Is it possible that I am still
  missing some reverb at the very start? It 'just' sounds a little dry for the first sort of 3 seconds." The log of that export could
  not say: it shows the reverb's first sound at 0.32 s and that two runs of the opening agreed, but both runs start with the reverb
  cold, so a reverb that comes up to strength slowly every time it starts would pass. Each render now writes, for each plug-in, the
  level of what went in and of what came out for each of the first ten seconds - in the render, and when the opening was run again.
- What the box is really for, beyond saving the second render: a plug-in that takes longer to get ready than a whole short piece
  takes to render. Both goes of the opening then agree (wrong both times) and the check has nothing to see. A test now has exactly
  that plug-in: wrong without the box, right with it.
- Checked here: the shared core's tests with the new ones; both programs built; the Exports window's fit check at four screen sizes
  (the box first went in the row below the tabs, where it made the DDP page scroll sideways at 1360 wide - moved beside the tabs).
  Not checked: the box with a real plug-in. The other five checks were not run (last on 3.78.0).

## 3.82.0
Built 29 November 2026 (the conversation for both programs), with Claude Fable. Asked for that morning, after finding one file in a
project's Mixer Windows folder where the project has six mixers: "Could we build in a function to save every mixer as a seperate file
please?", "I want projects to be backwards compatible so an old project would now open as it was before, reading the mixer from the
project file, but it would immediately create and save new mixer files when a project is opened", and "maybe include a log of how it
works for working out what's going in here".
- **Shared: every mixer has a file of its own in the project's Mixer Windows folder - the mixer of each Edit too.** Until now only
  the mixers that are not an Edit's (the processing mixer, the cue mixers) had one; an Edit's mixer was saved inside the Edit's file.
  Now each Edit's mixer is also written as `Mixer Windows/<the Edit's name>.fmmix`, a mixer file like the others: written again
  whenever the mixer changes, renamed with its Edit, gone with its Edit, and read by **Import a mixer file (.fmmix) as a new mixer**
  - so an Edit's mix can now be brought into another project, or into the same one as a mixer to compare with.
- **A project saved before this build opens as it always did, and gets its mixer files at once**: the mixers are read from the Edits'
  files, and the mixer files are written as the project opens (the project file itself is not touched until you save). The log
  names the files it wrote.
- **The Edit's file still holds its mixer as well, and that copy is the one read.** The two are written by the same save. This is
  what keeps three things as they were: an older fermata or fermata:Live opens the project exactly as before (it would have read a
  second list of mixers as more mixers, so these are listed apart, under a new key it does not know); an Edit's file still brings
  its mixer with it into another project; and an Edit and its mixer cannot end up from two different saves. If an older program
  saves the project, it leaves the mixer files where they are, and the next opening in this one puts them right.
- **Shared: a render writes the mixer it goes through into the log, in words** - a line for each track and bus that carries
  anything: gain and fader, MUTE and SOLO, each plug-in and whether it is bypassed, where its output goes, every send with its level
  and whether it is taken before the fader, and a list of what is connected to nothing. It is read from the mixer the render
  actually uses, not from what a window shows. With 3.81.1's lines on what each plug-in did, one export's log now says what the
  mixer was and what came through it.
- What this does not do: change what an export sounds like. A render never reads a mixer file - it copies the mixer that is open.
- Checked here: the shared core's tests, with new ones (the files exist and match the Edit's file; nothing is written when nothing
  changed; a project without them gets them on opening and its project file is left alone; a read-only opening writes nothing; files
  left stale by an older program are put right under their own names; rename, delete, import). Both programs built. The other five
  checks were not run (last on 3.78.0).

## 3.81.1
Built 29 November 2026 (the conversation for both programs), with Claude Fable. Reported that night: "My exports do not sound the same as
my mix!!! The export is much drier than what I hear in my mixer. As though the reverb channel isn't rendering", "It's MOST obvious after
the beginning phrase", and that the reverb's bus is fed by a send from another Int bus. The project: 96 kHz, one plug-in (a reverb on an
Int bus), a 19-second render.
- **Shared: a render now checks itself against plug-ins that are not ready when it begins.** A render goes through a copy of the
  project with plug-ins of its own, started a moment before, and runs many times faster than the music - so a plug-in that goes on
  loading after it has started (a reverb reading its rooms from the disk) is not yet itself while the first phrases go through it. No
  host is told when a plug-in is ready, so the render finds out for itself:
  - a plug-in that is given sound and gives none over the start of a piece is **waited for** (15 s at most), and the piece begun again;
  - when a piece is rendered, the mixer rings out and **the start of the piece is run through it once more**. Every plug-in must do
    what it did the first time (second by second, within 2 dB). If one does not, it was not ready when the render began: the files are thrown away and
    the piece is **rendered again**, and checked again.
  This costs a second or two on a render with plug-ins and nothing on one without. Everything that renders through a mixer goes this way: the
  Exports window, the Mastering window's renders, Bounce out.
- **Shared: the log says what each plug-in did in every render**: when sound first went into it and first came out, how loud each
  was, and how much it changed - with "SOUND WENT IN AND NONE CAME OUT", "it let the sound through unchanged" or "no sound reached it"
  where that is so - whether it had to be waited for or the piece rendered again, and, before the render starts, whether each plug-in
  of the copy is set as the one in the mix (settings that differ are named).
- **A send from one Int bus into another is rendered** - checked first, since that is how this reverb is fed: a test now renders a
  track through an Int bus that also sends to a second Int bus with a plug-in on it, and the file has both. The fault was not there.
- What this build cannot say: **whether this was the cause.** No real plug-in runs on the machine this was written on. The fix is
  for the one cause that fits everything reported (dry most of all at the start; a render copy that starts its reverb half a second
  before it is needed; a 96 kHz project); the tests use stand-in plug-ins that are late in the two ways a real one can be (silent at
  first; passing the sound unchanged at first). If the export is still dry, the log of one export now says where the reverb's sound
  went missing.
- Checked here: the shared core's tests (with the new ones), both programs built. The other five checks were not run (last on 3.78.0).

## 3.81.0
Built 29 November 2026 (the conversation for both programs), with Claude Fable. Asked for that night: "Can I also get a 'ReDo' button in
all the Retouch style windows (so retouch, noise mode and the mastering window) next to the undo button".
- **Shared: Redo in the ReTouch and Noise mode windows**, beside Undo. It puts back the fix that Undo took off last - the same fix, not
  one made again - and can be pressed as many times as Undo was. A new fix empties what can be put back. (The window is fermata:Live's
  Fixer's too: fermata:Live 0.10.23.)
- **Redo in the Mastering window**, beside Undo on the Peaks and gain page. It puts back the gain box that was taken off last - by Undo,
  by Take it off or by Change it... - exactly as it was, brushing and feathering included. A new gain box, or any other change to the
  piece, empties what can be put back (fermata then says so).
- Not run here: the ReTouch window's Redo (it needs a mouse to make a fix). The Mastering window's was run on the Linux rig: a gain box
  made, taken off, put back by Redo and taken off again, the tracks' levels following each step. Both programs were built; the six checks
  were not run (last on 3.78.0).

## 3.80.0
Built 28 November 2026 (the conversation for both programs), with Claude Fable. Asked for that night: "Can we make the note selection any
quicker in the ReHarmoniSer window? At the moment it takes AGES each time I select a note, the measure of the note specifically"; and, of
a note it had split in two ("it sounds like two voices, one tuned and one untuned"), "Can we have the ability to ignore the window trying
to split the voices so it tunes all the sounds there?". fermata only: nothing shared changed.
- **ReHarmoniSer: measuring a boxed note is about twelve times quicker in a 96 kHz project** (six times at 48 kHz), on the machine it was
  timed on: a 3-second note with a voice beside it, 12 tracks at 96 kHz, 39.5 s before and 3.2 s now; with nothing kept apart, 5.0 s and
  0.5 s. On a computer with more cores it gains more. Three things:
  - the note is measured from a copy of the tracks at a lower rate - an eighth, a quarter or a half, the lowest that still holds
    everything the measuring follows (the note, a voice up to a semitone above it, and their overtones up to the eighth). At 96 kHz a
    note up to C5 is measured at 12 kHz, up to about D6 at 24 kHz; a very high note keeps the full rate;
  - of each filtered signal only the values that are read are made (400 a second, not 96,000);
  - all the cores work on it (it was one for each track measured, four at most).
  The line it finds is the same to within 0.05 cent on every note tried, with the same voices found beside it; the ReHarmoniSer's own
  tests - against the original Python and against made-up voices of known pitch - pass as before. The retune itself is untouched: it
  still works on the full range, so every overtone moves with the note.
- **"One voice only" is now "Tune it all together"** (Note ReShape, beside Advanced). It always did this: fermata looks for no separate
  voices on the note and keeps nothing apart, so everything in the box moves as one. The name said "solo"; it is as much for a unison, a
  doubled part, or any note whose correction sounds like one voice tuned and one left behind. The note's read-out says "All tuned
  together" while it is ticked.
- **Tune them together**: a key beside Measure again, there whenever the read-out says voices beside the note were kept apart. One press
  ticks Tune it all together and measures the note again.
- **Fixed: "Wobble +/-51.1485 c"** in the note's read-out is "+/-51 c".
- Not run here: the ReHarmoniSer window itself (it needs audio and a mouse); the engine was timed and compared outside it, and fermata
  was built. The six checks were not run (last on 3.78.0).

## 3.79.0
Built 28 November 2026 (the conversation for both programs), with Claude Fable. Asked for that evening: "On the tuning guide in the edit
and take window. The maximum scale is currently +/- 25c. I think we need to have +/- 100c. Default it to 25 above and below but have a
place where the user can choose to enlarge it with options of +/- 25, 50, 75 and 100c"; and "can we make all the lanes at the top,
including the tuning lane and the video lane etc, height adjustable by grabbing the join under that lane and dragging up and down. The
arrow key commands still only effect the track heights. Lanes are done only with clicking and dragging". fermata only: nothing shared
changed.
- **The tuning line's scale: ±25, ±50, ±75 or ±100 cents.** In the tuning menu (right-click the Tuning key, or the lane's name box):
  **Scale**. ±25 is the default; the choice is kept with the project, as the line's other settings are, and is the same in the take and
  edit windows. The lane's name box says which is in use. The faint lines across the lane are every 10 cents at ±25 and ±50, and every
  25 cents at ±75 and ±100.
- **A lane's height: drag the line under it.** The mouse turns into an up-and-down arrow over the bottom edge of the **tuning lane** (take
  and edit windows), the **video lane** and the **guide** (edit window); drag up or down. The video lane's pictures grow and shrink with
  it. A **double-click** on that line puts the lane back to its usual height, and the LANES key's menu has **Lanes back to their usual
  heights** for all of them. The heights are kept for each window, like the folded lanes. The tracks always keep at least 80 pixels.
  The arrow keys are as they were: the tracks' heights only (and the guide's while it is selected, as since 3.43.0).
- Not made adjustable: the thin strips of flags along the top (markers, the listeners' comments, a version's comments and changes) and the
  takes' and pieces' banners - what is in them is of one size, so a taller strip would only be emptier. Say if you want those too.
- Not run here: the dragging itself (no mouse on the machine this was written on). The lanes were looked at in both windows at heights
  of their own and at ±100 cents. The six checks were not run (last on 3.78.0).

## 3.78.1
Built 28 November 2026 (the conversation for both programs), with Claude Opus. Reported that evening on 3.78.0: "I just opened the new
build and I just have spinning blue circle. It's not responding" - then "The first time I had to get fermata to sample rate change the
audio interface". fermata only: nothing shared changed.
- **Fixed: fermata froze when it changed the audio interface's sample rate to the project's.** The Merging driver offers 288 channels at
  48 kHz and opens only 144 at 96 kHz, but after the change of rate it still listed 288. fermata switches on every channel the driver
  lists, so it asked for 288, the driver opened 144, fermata took that as a change and asked again - 1,300 times in four minutes, with
  the window never free (the log of 28 November). It asks once now; when the driver gives fewer channels at that rate, those are used,
  and the log says so in one line. The fault was there since 3.1.5; it only shows when fermata itself moves the device to a rate with
  fewer channels (opening a 96 kHz project with the Anubis at 48 kHz). Opened with the Anubis already at 96 kHz, nothing went wrong.
- Not run here: no Merging driver on the machine this was written on. fermata was built; the six checks were not run (last on 3.78.0).

## 3.78.0
Built 28 November 2026 (the conversation for both programs), with Claude Fable. Asked for that day, with 3.77.1's plug-in copying
confirmed ("it seems to be working as expected now"): "a set of transport controls in that mastering window"; and "Adding the video now
works. Can you remove the export video error function for sending to you as it seems obsolete now".
- **Mastering window: transport keys**, the edit window's five, in the top row where Play was: to the start, back 5 seconds, Play / Stop,
  forward 5 seconds, to the end. While the piece plays, play carries on from where a key takes it (inside the selected part it still
  stops at the part's end; outside it, it plays on through the piece); at the very end it stops. **Home** and **End** do the first and
  the last from the keyboard (Home did already), Space is Play / Stop as before.
- **Help > Save the video report is gone**, and with it the copy of the report that was built into fermata. Video is read on the user's
  computer since 3.75.1. The build still writes `video-reader.txt` beside Fermata.exe - what the video reader was built from - and the
  message of a build that has no reader now points to that file.
- **Tidying** (asked for: "any other diagnostic bits still in the code that might be hanging around from previous tests"): five
  leftovers of past bug hunts are out. Three hidden switches, set from outside the program and never by a user - one logged why the
  automatic save waited, one logged every press of Play / Stop (the line for a SLOW press stays), one held the edit window's picture
  still for timing. **Shared:** the take matching's hidden switch that printed its figures, and the line the Noise / ReTouch window
  wrote to the log after every play (how many screen refreshes came late), are out too - fermata:Live 0.10.22 is the rebuild.
  Also out, asked for a little later: the line the edit window wrote to the log after every play of two seconds or more ("Edit window
  playhead: ..." - late screen refreshes, slow redraws, where on the timeline).
  Kept on purpose: the crash and freeze reports, the log, the preamps' traffic in the log, the build's video trial, the built-in test
  plug-in, and the switch that times the windows' drawing.
- **The Windows-code check now knows the right name.** Its stand-in for Windows' video headers (`tools/win-stubs/mf/mfapi.h`) had
  `MF_MT_AUDIO_SAMPLES_PER_SEC`, a name Windows does not have - which is how 3.73.0 to 3.75.0 passed the check here and then had no
  video reader in the real build. 3.75.1 put the program right; the stand-in is now right too (the check failed on it, correctly, when
  it was run for this build).
- All six pre-delivery checks were run for this build (the first full run since 3.71.0): see the notes.

## 3.77.1
Built 28 November 2026 (the conversation for both programs), with Claude Fable. Asked for that day, as the sure way beside Link the
settings: "a button at the top of the window that says 'copy to selected audio tracks' and fermata copies that plugin's settings to all
the other tracks ... 'Selected tracks' being the ones selected on the right hand box"; "build it at the top next to the bypass etc. It
uses that instance of the plugin to copy it". fermata only: nothing shared changed.
- **A plug-in's own window: Copy to ticked tracks**, in its top row to the left of Bypass. It copies ALL the settings of THAT plug-in, as
  they are at that moment, to the same plug-in on every other track ticked on the Mastering window's Plug-in page. The window's top row
  then says "Copied to N other tracks" for five seconds, the Mastering window's status line says it too, and the piece is measured
  again. It does not wait for fermata to notice that a control moved, as Link does: it copies when you press it.
- The key is there only while the Mastering window is open and the plug-in is one of its piece's (in a track's post-fader slot); it is
  grey when no other ticked track holds the same plug-in. A plug-in in any other slot has the row it always had.
- Not run here: no plug-in loads on the machine this was written on, so the key and its window have not been seen. fermata was built.
  The six pre-delivery checks were not run (last: 3.71.0).

## 3.77.0
Built 28 November 2026 (the conversation for both programs), with Claude Fable. Reported that day, on 3.76.0: "The link to all tracks
still isn't working ... the EQ change I make is being processed on the track that is showing in the preview, but on ALL the other tracks
it isn't applying the same plugin changes"; asked for: "bring up the specific plugin for each track ... to check and see that it is being
processed", and "We can get rid of the 'Mastering' button in the 'Exports' page too. That window is accessed only through the top menu
button". fermata only: nothing shared changed.
- **Fixed: Link the settings copied the plug-in's OLD settings when the piece was not playing.** A plug-in takes what is set in its window
  with its next block of sound, and a piece's own mixer rests unless that piece plays. Set with the piece stopped, the plug-in's state -
  which is what Link copies - was therefore still the old one: the other tracks were handed that, and when Play started only the track
  whose window was open took what had been set. A plug-in that is not being run is now handed what was set in its window before its
  state is read, and after a copy every setting of every track is read back and compared (one that still differs is set by itself).
- **The same fault, everywhere a plug-in's settings are read:** set in its window while its mixer rested (a piece's own mixer with the
  piece stopped, a mixer with no output, no audio device at all) and not played afterwards, they were missing from the SAVED project,
  from the render the Mastering and Exports windows measure and export, from Copy settings and from a copy of the plug-in put on another
  track. All of these read the plug-in's state, and all now get what the window shows.
- **Fixed: what was set in the 0.8 seconds after a copy was never copied.** Link looked away for that moment after each copy - from the
  plug-in being set as well as from the others. A band made and at once switched to a high-pass left the other tracks with the band
  alone, and the end of a drag longer than two seconds was lost.
- **Mastering > Plug-in: every track's row has a Window key.** It opens THAT track's own plug-in - what it is set to, and that track's
  sound going through it as the piece plays - and is lit while that window is open. (A double-click on the row did this already, unseen.)
  The status line now says when Link has copied, and to how many tracks.
- **Exports: the "Mastering..." key is gone.** The Mastering window is the top row's Mastering; its Piece box chooses the piece.
- Not run here: no plug-in can be loaded on the machine this was written on, so the plug-in fixes are made from the code of the plug-in
  host (JUCE hands a changed value to the sound-making half of a VST3 plug-in only in `processBlock`) and are untested until the Windows
  build. fermata was built and its windows checked; the six pre-delivery checks were not run (last: 3.71.0).

## 3.76.0
Built 28 November 2026 (the conversation for both programs), with Claude Fable. Asked for that day: "a sort of system where the changes
made are overwritten as new files for just that bit of audio ... Then there should be a list of changes made somewhere that the user can
undo or change. They would also be able to do this in the main edit window by right clicking an fx render clip and saying 'revert to
original' (in fact, that should be implemented to ALL of those fx clips made by external software, or by the internal reharmonizer or
retouch)"; and the top row: Mastering is the spectrogram window alone, "Exports" - what was the Mastering window, its pages in the order
Listening copy, Virtual Master, DDP, Atmos - sits between Mastering and Help, and Audio settings goes into the Project menu.
- **Every fx clip remembers what was there before.** A fix has always been a new file put in for just that stretch of the piece - ReTouch,
  Noise mode, a pitch correction (ReHarmoniSer), a gain box, audio back from RX or another linked program, a re-linked Export for
  Processing. From this build each track of such a clip also remembers what it played before, each time, back to the recording itself
  (saved with the project). Nothing is lost by a fix any more.
- **Edit window: right-click a piece > Revert to the original audio.** Every track of that clip plays the original recording again, its
  name loses the fix's word, and the "fx" cuts at its ends go where the audio on both sides is whole again - as though the fix had never
  been made. It works for every kind of fx clip. Ctrl + Z brings the fix back (its files stay on the disk). A clip made BEFORE this build
  has no memory: the take is asked for its file (or a neighbouring piece of the same take); when neither is there the menu says the
  original is not known.
- **The Mastering window has a list of changes** (its new **Changes** page): every gain box that is in the piece - where, how much, which
  pitches, which tracks - saved with the project. Click one to go to it. **Take it off** takes that one box off again, any one, in any
  order, whatever else has been done since: the pieces it changed go back to what they played before it (an earlier RX or ReTouch fix
  under it stays). **Change it...** (or a double-click) takes it off and puts its box back as the selection, with its gain and its tracks
  set as they were: alter the gain, the box, the feathering or the tracks and press Reduce. **Undo** on the Peaks and gain page is now
  simply "take the newest one off", and no longer forgets when the window is closed.
- **Mastering is the spectrogram window.** The top row's **Mastering** opens it (for the edit worked on last; open already, it comes forward
  as it is), and the window is called Mastering. **Exports** (new, between Mastering and Help) is what was the Mastering window - its
  pages now in the order **Listening copy, Virtual Master, DDP, Atmos**; its "Mastering..." key (taken out again in 3.77.0) opens the Mastering window for the
  selected piece. **Audio settings** has left the top row: it is in the **Project** menu. A controller's Mastering key opens the same
  window as the top row's.
- Left as it was, on purpose: the hot keys list still calls the DDP page's keys "Mastering" (renaming the list would lose keys you have
  changed - its first line now says so); the project's "Mastering renders" folder keeps its name; fx clips in a TAKE window are not part
  of this (a take's fixes are kept differently); fermata:Live's own top row.
- **Shared:** `src/core/Edit.h`, `EditFix.h`, `Project.cpp/.h`, `AudioGather.h` - the memory, revert, the healing of fx joins, the list of
  gain boxes and their place in the project file (two new optional keys: see COMPATIBILITY.md); one message in `MasterExport.cpp`;
  `src/ui/SpectralWindow.h` (`selectBoxes`, `selectedBoxes`); one line of `src/ui/HotKeysLines.h`. fermata:Live 0.10.21 is a rebuild.
- Checked here: new tests in the shared core's test (a fix taken off again leaves the edit piece for piece and sample for sample as it
  was, for every way the marks can cross the joins; one fix inside another; revert; a clip with no memory; saved and read back) - the
  whole core test passes, and the compatibility check; both programs build for Linux; on the rig a gain box was made, found in the list,
  changed, made again and taken off, in a trial project. Not checked here: Windows; the edit window's menu item itself (its code calls
  what the tests test); clips from RX or another program (the same memory, not run); the other four of the six checks.

## 3.75.2
Built 28 November 2026 (the conversation for both programs), with Claude Fable. The Spectrogram Editing window's plug-in could not be heard:
reported the same morning with a screen recording - "I put a high pass at around 2 kHz which should be SUPER easy to hear if applied to
all tracks (which I did) and it made no audible difference" and "it looks like the audio never makes it to the plugin".
- **Play plays the piece itself, live through its mixer** - as the edit window plays it. The plug-in is given the sound (its own display
  moves), and a change to it, or a gain box, is heard at once. Until now Play played the piece's *render* straight to the outputs: nothing
  went through the mixer at all, and a change could only be heard after the next render. The picture, the figures and the meters are still
  of the last render, and follow when the piece has been rendered again.
- **Link the settings works.** Setting the plug-in in one track's window now copies ALL its settings to the other tracks' a moment after
  you let go. 3.75.0 passed each moved control on one by one - and a plug-in only takes a control set from outside while its mixer is
  running, which an edit's own mixer is not unless that edit plays. So the other tracks' plug-ins never changed: the high-pass was on the
  first track only, in the render too.
- **The window knows when the piece has changed.** It went on saying "up to date" with the plug-in changed - most likely because the same
  fault made it believe the plug-in's controls were moving for ever, so it kept putting its look off. It now looks six seconds after a change at the latest; and a change
  made while a render is running leads to another render by itself (it used to stop and wait for Measure again).
- **No render while something plays**: a change made while you listen is rendered and measured when playing stops (the status line says
  so), so the listening does not stutter for it.
- Not checked here: all of it. The rig that builds fermata on Linux has no audio device and can load no plug-in, so playing, Link and the
  plug-in page were not run - the cause was read from the recording and from the engine's code (an Edit mixer runs only while its own Edit
  plays), and the window's other scenes were run again to see nothing else moved.

## 3.75.1
Built 28 November 2026 (the conversation for both programs), with Claude Fable. One fix, found with 3.73.0's video report (Help > Save the
video report), which the user sent from a 3.75.0 build: "NOT ADDED - this build of fermata cannot read video on this computer's system".
- **Video can be read.** Every build so far was made WITHOUT its video reader, so no video could be added on any computer: the reader's
  code asked Windows for the sound's sample rate by a name that does not exist (`MF_MT_AUDIO_SAMPLES_PER_SEC`; it is
  `MF_MT_AUDIO_SAMPLES_PER_SECOND`), in two places in `src/ui/VideoReaderWin.cpp`. The GitHub build tries the reader first, and when it
  does not compile it builds fermata without it rather than failing - which is what happened each time, unseen until the report. Those two
  lines were the only errors in the file.
- Not checked here: this file is Windows-only code and cannot be compiled on Linux. The build's own trial compiles AND links it; if
  something else stops it now, fermata still builds, and Help > Save the video report says what.

## 3.75.0
Built 28 November 2026 (the conversation for both programs), with Claude Fable. The second build of the Spectrogram Editing window - the
mending. Asked for on 27 November: "it throws up the same type of spectrogram window ... It then shows where the top X number of true peaks
are (X being a number definable by the user) and marks them with markers. The user can then try to gain reduce them. This will still be done
on the multitracks rather than a stereo file so that the project is completely manageable / editable all the way up to the export" - with "a
time-and-frequency box ... round the loud part" and "the gain module from the retouch part of the program" (feathering on the box) - and "a
plugin option ... one instance of the plugin for every audio file", on the tracks the user selects, applied "just before the mix".
- **The spectrogram** of the piece's render, under its waveform - the picture and the tools of Noise mode: Rectangle, Time and Brush
  (S, T, B), **Feathering**, Shift to add and Alt to take out, the arrows to zoom, the round colour control, **Picture...** for how it is
  drawn. A click puts the playhead there, in both pictures; the waveform shows the part the spectrogram is zoomed to. A box drawn in the
  spectrogram is also the selection the figures are worked out for. **Meters** hides the meters when the picture wants their room.
- **The highest true peaks** ("Peaks and gain", at the right - the right-hand side is now three pages: Figures, Peaks and gain, Plug-in):
  as many as you ask for (**Highest peaks**: 1 to 100), highest first, each with its time, its level in dBTP and its side, **marked with a
  numbered flag** along the spectrogram and the waveform. Peaks less than half a second from a higher one belong to it, so a loud chord is
  one entry and not thirty. A click on one takes the playhead and the picture there. Under the list: what the highest peak would be with
  all of these brought down - how much room they stand for.
- **Which pitches a peak is made of**: beside each peak is the band that carries most of its height, and how much of it (worked out from
  the peak itself: the sample at the peak is the sum of what every third of an octave adds to it there). **Box it** draws a box round that
  band at the picked peak, for you to move, resize or feather.
- **The gain box - Reduce** (key G): ReTouch's Gain, on the multitracks. Draw a box round the loud part, set **Gain** (-3 dB to start with),
  press Reduce: the sound in the box is turned down by that much - fading with the box's feathering - on every **ticked track**, and goes
  into the edit at once as new piece files (the recordings themselves are never touched). It is one Undo step: **Undo** here, or Undo in the
  edit window. The piece is then rendered and measured again, so the picture, the figures and the peak list show the result.
- **A narrow box round a low note gets the gain it asks for.** ReTouch's Gain slopes in over three of its analysis bands at each edge of a
  box; with its usual 1024 bands a box round one bass note (40 Hz tall, say) got about -1.2 dB of a -3 dB asked for, and spilled 70 Hz
  either side. From this window the gain uses finer bands for a low, narrow box (-2.9 dB of the -3 then, measured), **Box it** makes its
  box at least a fifth of a second long and tall enough, and when a box drawn by hand is still too small for its pitch the status line
  says about how much of the gain reaches its middle. (Noise mode's and the ReTouch window's Gain are as they were.)
- **Which tracks are in the box**: the track list shows each track's own level in the box - or at the picked peak - loudest first (its
  fader counted, before its plug-ins and pan), so you can tick only the tracks the sound is in. All / None tick the lot.
- **The plug-in on chosen tracks** ("Plug-in"): tick the tracks, **Choose plug-in...** - each ticked track gets its own instance, **after
  its fader, the last thing before the mix** (the track's post-fader slot in the mixer; the project's post-fader slots are switched on for
  it). Tick or untick a track later to add or take off its instance (a new one starts as a copy of the first). **Link the settings** (on to
  start with): a control moved in one track's plug-in window moves on all the others, so one window sets them all; off, each is set on its
  own (double-click a track for its window). **Bypass** and **Remove** act on all of them. A plug-in that delays the sound is lined up
  again by the mixer's delay compensation, as any insert is; the delay is shown.
- **Kept up to date** now also hears a fader, a pan or a mute moved in the piece's mixer (it looked only when the project said it had
  changed, and a fader says nothing), and a control moved in the plug-in.
- For the record: what **plays** in this window is the render, so a gain box or a plug-in is heard there once the piece has been rendered
  again (the status line says when). The gain box is a ReTouch fix - new piece files in the edit, undone with Undo - not a setting that can
  be turned up and down afterwards: to change one, undo it and make it again.
- **Shared:** `src/ui/SpectralWindow.h` - the spectrogram picture (`SpectrogramView`) can show marked moments (`setTimeMarks`), take a box
  from the program (`selectBox`) and be zoomed to a span (`showSpan`); nothing it did before is changed. fermata:Live 0.10.20 is a rebuild
  with it. `src/core/WaveStats.h` (fermata only): `topPeaks`.
- Checked here: the peak finder's tests (with the figures' tests: 1698 checks); both programs build for Linux, and the window was looked
  at there in both looks on four screen sizes - a peak picked, boxed, the gain put into a trial project's edit (the piece rendered and
  measured itself again) and taken off with Undo. Not checked here: Windows; a plug-in on the tracks (none can be loaded here: the Plug-in
  page was seen with no plug-in, its code was read through, not run); playing; and the result in the render of a real piece (the trial
  project's mixer lets nothing through, so its render is silent - what the gain did was read from the tracks themselves).

## 3.74.0
Built 28 November 2026 (the conversation for both programs), with Claude Fable. Asked for on 27 November: a mastering window that shows "the
same track long loudness figures that iZotope RX gives in its Waveform Statistics window" - for the whole piece and, "if a range selection is
made ... a separate range of values" for the selection - and, "when audio is played ... a live meter similar to the TC Electronic Clarity M
Stereo device and the Dorrough Loudness meter". This is the first of two builds of that window (the measuring); the spectrogram, the markers
on the highest true peaks, the gain boxes and the mastering plug-in are the next build.
- **The Spectrogram Editing window** (Mastering: the new **Spectrogram Editing...** key beside the tabs, for the selected piece). It measures
  the piece's **render** - the piece through its mixer, the stereo file the Mastering window plays and exports (before the export's own level
  and dither) - and shows the piece's waveform with its loudness along it (short-term, momentary, and the integrated loudness as a line).
- **The figures, for the whole piece** (left and right): true peak level (dBTP), sample peak level, max. / min. / total RMS level, possibly
  clipped samples, DC offset (hover: the level in dB); max. momentary loudness, max. short-term loudness, integrated loudness and loudness
  range (LRA). They are worked out as the window opens. A click on a true-peak or sample-peak figure puts the playhead on that peak.
- **The same figures for a selection**, beside the whole piece's: drag along the waveform. They follow the mouse while it drags. The peaks,
  the clipped samples, the DC offset and the total RMS of a selection are exact to the sample; its loudness and its RMS windows start within
  10 ms of its start. (A click puts the playhead there and clears the selection; Shift + click stretches it; Esc clears it; Ctrl + A: all.)
- **Kept up to date**: when the piece changes - an edit, a fader, a plug-in - its render is made again and measured again by itself, a moment
  after the change ("Keep up to date", on unless you untick it); or press **Measure again**. Only one render is made at a time in the whole
  program: this window and the Mastering window wait for each other.
- **Meters that follow the playhead** while the render plays (Play, or Space: from the playhead, or the selection) - and that show what is
  under the playhead when it stands still: **true peak** bars with the sample peak, a peak-hold line and the highest true peak since Play;
  **peak + average** on one scale (the average as the bar, the peak as a block above it: the gap is the crest); **loudness** - momentary and
  short-term bars, with the integrated loudness and the loudness range of what has played; the **stereo** picture (a vectorscope) with the
  correlation of left and right; and a **third-octave spectrum** with peak holds. A click on the meters starts the holds again.
- **Choices** (remembered): the length of the RMS windows (10 ms to 3 s; 50 ms unless changed), and what an RMS level of 0 dB is - a
  full-scale sine (AES17: 3 dB more than the plain RMS) or a full-scale square wave. **Copy the figures** puts them on the clipboard as text.
- How the figures are made (`src/core/WaveStats.h`): true peak by 4 x oversampling at 44.1 / 48 kHz, 2 x at 88.2 / 96 kHz (ITU-R BS.1770
  Annex 2), from the 12 samples either side; loudness by BS.1770 (K-weighting, 400 ms blocks every 100 ms, gates at -70 LUFS and 10 LU
  under); the loudness range by EBU Tech 3342. Like every 4 x true-peak meter it can read a very high tone up to 0.2 dB low (0.4 dB at the
  very top of the spectrum). The Virtual Master's own loudness and ceiling (the export) still use the meter they had: the two can differ by
  a few hundredths of a dB.
- **Shared:** one new file in the shared folder, `src/core/WaveStats.h` (the measuring; plain C++). fermata:Live does not use it: it needs no
  rebuild or test for this.
- Checked here (Linux): fermata builds with no warnings. The measuring has its own tests (`tests/wavestats_test.cpp`, 1065 checks, run by
  `tools/sandbox-check.sh`): EBU Tech 3341's loudness cases and Tech 3342's range cases, true peaks of tones that miss their crests, clipped
  samples, DC, RMS windows, every block size giving the same result, and 70 parts of a random file whose figures match the samples' own to
  the last digit. Ten minutes of stereo are measured in under 2 seconds here. The window was opened in the small-screen check on a render
  filled with a test sound (1536 x 816 and 1280 x 680, both styles), a selection dragged and a peak's figure clicked in the test build. Not
  checked here: playing (there is no audio device here), so the meters were seen standing still only; the Windows build (GitHub); the
  figures side by side with RX on your own files.

## 3.73.0
Built 27 November 2026 (the conversation for both programs), with Claude Opus. Asked for that night: video still could not be added ("NOT ADDED
- this build of fermata cannot read video on this computer's system") and the file that should say why was not in the download; the buttons
at the top of the edit window on three lines on the smaller screen ("I want them to be on two please" - all three ways offered); and "all of
the 90 degree angles in the UI of fermata that are currently sharp right angles, into softer bends (though still fairly tight) - the
H:M:S:MS display has the right balance of bend".
- **The video report.** Video could not be added because this build has no video reader in it: the GitHub build leaves it out when Windows'
  compiler refuses its code, and the file meant to say why did not come with the download. Now the reason can always be seen, two ways:
  - **Help > Save the video report** writes fermata-video-report.txt (in Documents\Fermata) and shows it: what reads video in this copy,
    this Windows, and the report the build made - what was tried, with which compiler and Windows SDK, and every error. The report is built
    into fermata itself, so it is there even when the download has no file. Please send that file.
  - The download now always has **video-reader.txt** beside Fermata.exe (the same report).
  - When a video is NOT ADDED because the reader is missing, the window says to save the report.
- **The buttons on two lines.** In the edit window (and the take windows), when the buttons beside the time readout would need a third line,
  they are squeezed first: the picture buttons 28 pixels wide instead of 34, the gaps between them about half, and the name box narrower (170,
  then 150, instead of 240). As a last step a group of buttons may be split between the two lines. A window wide enough looks exactly as before.
  On a 1280-wide window the edit window's buttons are on two lines in both styles. A take window that narrow still needs three - they stay
  within the height of its name column and boxes, so the timeline does not lose any room (it was four before). "(a new edit is made on first
  use)" in the take window is now "(new edit on first use)", to fit the narrower column.
- **Softer corners.** Boxes have rounded corners - 4 pixels, as the time readout: text boxes and lists, tick boxes, sliders' thumbs and
  slots, scroll bars, tabs, the meters' wells, the main window's input strips and their displays, the take and edit windows' clips, banners,
  overdubs, the guide and video clips, the volume-change boxes, the flags (markers, In / Out, the insert flag, marks 1 and 2), the
  selections, the lasso, the version strip's pieces, the BARS strip and the take chart, Mastering's tracks, the colour picker's swatches, the
  mixer's keys, lists, fader slot, pan and wells, and the graphs' frames. The keys in the Manuscript UI are as round as the others now. Left
  square on purpose: the lanes, rows and name plates that sit edge to edge, grids and lines, and the windows themselves (menus and tooltips
  are drawn by Windows' own windows).
- **Shared:** the look files fermata:Live uses too - `src/ui/Uikit.h` (the corner size and the rounded-box drawing; the meters),
  `src/ui/FermataLookAndFeel.h`, `src/ui/MixerLook.h`, `src/ui/DeskLook.h`, `src/ui/MarkerStrip.h` - so fermata:Live has the softer corners
  as well (fermata:Live 0.10.19).
- Checked here (Linux): both programs build with no warnings; the build file's new video report was tried in a small stand-in project (the
  report written, built in and read back). The small-screen check's take and edit windows at 1280, 1366, 1536 and 1920 wide, in both styles,
  and fermata's and fermata:Live's main windows, mixers and Mastering looked at. Not checked here: the Windows build (GitHub) - and why its
  video reader does not build, which the report will say.

## 3.72.0
Built 27 November 2026 (the conversation for both programs), with Claude Opus. Asked for that evening, with a picture of the edit window's lanes
("Edit 1 comments", "Edit 2 pieces", "Changes since Edit 2", Markers, Feedback): the PDF key in the take window too; the - and + keys on the
second line of buttons, not alone on a third; and "a way of collapsing and opening all of these lanes individually or globally please so that I
can make the view of the tracks below larger if I need to".
- **The lanes above the tracks fold away**, in the edit window and the take windows. Each lane has a small triangle at the top right of its name:
  a click folds it. The guide, the tuning line and the video fold to one thin line with their name on it (a click on the name opens the lane
  again); the thinner strips - the markers, the listeners' comments (Feedback) and the versions' lanes (Edit N comments, Edit N pieces, Changes
  since Edit N) - fold away altogether. With the marker strip folded, the markers' faint lines still run down the tracks.
- **The LANES key**, in the names column beside the ruler: its menu folds all the lanes, opens them all, or folds and opens each one (ticked:
  open). It is lit, with how many, while any lane is folded. A right-click on any lane's triangle opens the same menu.
- Folded lanes are remembered for each window (in fermata's settings, like a view - the project does not change), so a window opens as you
  left it. In a take window, the taller room goes to the tracks straight away (the rows grow to fill it, at the height level chosen).
- **The PDF key in the take window**: the score of the edit the window's takes go into ("To edit goes into") - the same score, window and
  brackets as that edit window's PDF key. If the window has no edit yet, it is made first (as the Edit window key makes it). Right-click:
  another PDF, the PDFs folder, or take the score off the edit.
- **The - and + keys** (zoom) of the take and edit windows are now on the buttons' second line, at the right under the pin and sun / moon
  buttons; on a narrow window, where the buttons go under the head, they stay at the end of the buttons.
- Checked here (Linux): fermata builds with no warnings. The small-screen check's take and edit windows, open and folded (and with a frozen
  version, its three lanes open and folded), on all four screens and in the Manuscript UI: the lanes fold, the tracks get the room, nothing new
  is squashed. Clicks on the triangles, on a folded lane's name and on the LANES key were tried in the test build. Not checked here: the Windows
  build (GitHub); the PDF key's file chooser.

## 3.71.0
Built 26 November 2026 (the conversation for both programs), with Claude Opus. Asked for that evening, with a picture of the Mastering window's
Listening copy page on a smaller screen, its "Your name" box a sliver at the bottom: "fermata should be able to detect the size of the screen,
realize that that box won't be properly visible and either change the relative sizes to make it fit OR make a scroll bar. That should be program
wide". (Why it was a sliver: the page took its rows one by one from the top, and the last one got what was left.)
- **Every window and dialog now fits the screen it is on** (`src/ui/FitLayout.h`). After a window lays itself out, fermata looks for controls
  that came out squashed - shorter or narrower than they need to be to read or use, or cut off by the panel they are in. If there are any, the
  window's contents are laid out as big as they need to be, with a **scroll bar** (down, across, or both - across only when more than a
  couple of dozen pixels are missing). The mouse wheel scrolls it, and Tab brings the box with the keyboard into view. A window that is big
  enough never changes, and the scroll bar goes away as soon as the window is made big enough again. Changing tab (Mastering) or a row that
  appears is noticed too (a check three times a second).
- **The rows close up before anything scrolls**: on the Listening copy and Atmos pages the gaps between the rows shrink first (6 pixels down to
  2), so on a screen a little too small the page still fits; only when that is not enough does it scroll.
- **No window opens bigger than its screen**, a remembered size from a bigger screen included, and a window or dialog that is partly off the
  screen is brought back onto it. Dialogs that were a fixed size (bigger than a small screen) now fit it and scroll.
- Windows that already look after a small size themselves are left as they are: the main window (its strips squeeze), a take or edit window
  (the timeline), a mixer (its strips), the meter bridge, the video picture and the score (they get smaller).
- Text that did not fit its box, found while checking: the Render from box (Mastering), the DDP builder's "Also make a .zip" and "Also make a
  WAV + CUE sheet", the ReTouch window's Bands, Multi-resolution and Bass detail boxes (and the same in Noise mode), the Pitch window's row of
  buttons (the window is now wide enough for it: "Process extra, each end" and its box were squeezed out), and the Audio settings' note (now
  beside the pre-take length, where it has room). The HotKeys window is quicker to resize (its list is not laid out again when only its height
  changes).
- A new check for developers, `tools/fit-check.sh`: it builds fermata for Linux with a test driver in it (never in the program you run), opens
  every window and dialog it can (and every Mastering tab) on screens of 1536 x 816 (1920 x 1080 at 125 %, less the taskbar), 1366 x 728, 1280 x
  680 and 1920 x 1040, and writes what does not fit in each, with a picture of it.
- Checked here (Linux): both programs build with no warnings; the compatibility check and the Windows-code check passed. The small-screen check
  on the trial project, in the Fermata style and the Manuscript UI, on all four screens: 64 windows and tabs each time; nothing squashed is left;
  nothing scrolls on the big screen. At your size (1536 x 816) the Listening copy page fits, "Your name" whole, and only the ReHarmoniSer scrolls
  (its last 45 pixels); at 1366 x 728 the Listening copy page scrolls too, and at 1280 x 680 also the Mixer controller and Bounce Out. The
  slowest fitting: 79 ms on the unoptimised Linux build. Not checked here: the Windows build (GitHub), Windows' own scaling (125 %) - the check
  uses the same sizes in its pixels.

## 3.70.0
Built 26 November 2026 (the conversation for both programs), with Claude Opus. Asked for that evening, with a picture of the MT48's strips:
"you can see the input meters are not full height like channel 5-8 ... Can you please fix this so that any channel there shows a full height
meter. I'm also interested in having a 'headroom' reading in there ... which will hold the value until the user hits a reset button (there
should be one on each channel and a global button for all). So that I can run the preamps in a rehearsal and see how much headroom there is.
Then I can adjust the gains, hit the global reset, and see how the difference is."
- **A full-length meter on every input strip** of the main window - with preamp controls (MT48, Anubis, Hapi) as well as without: from under
  the strip's display down to the TALK key, its scale beside it with the finer marks (0, -3, -6, -9, -12, -20 ...). The strips are wider for
  it (84 -> 112 pixels); the gain knob and the preamp keys keep their size beside the meter, and the monitor keys sit two by two (E S / S-L T).
- **HEADROOM on every input strip**, above the monitor keys: the highest peak of that input since it was last reset, as the headroom left
  below 0 dBFS ("16.9 dB") - blue, orange within 9 dB of full scale, red within 2 dB ("AT 0 dBFS" when a sample reached full scale). It holds
  until it is reset: click it to reset that input; **RESET PEAKS** in the top row (beside the CONTROLLER box) resets every input. Right-click
  it: reset this input or every input, or show the peak itself ("-16.9 dBFS") on every strip instead of the headroom (remembered). The peaks
  are the true sample peaks the meters are made from, whatever window is open, recording or not.
- Checked here (Linux): both programs build with no warnings; the compatibility check passed. On the Linux build's screen, with a trial-only
  copy of the main window that gives inputs 1-4 preamp controls (there is no preamp here): the meters the strips' whole length on all eight,
  the preamp keys and knob beside them, HEADROOM and the monitor keys; the right-click menu (one menu, not the strip's too) switching every
  strip to PEAK dBFS, the choice saved. The readings drawn for a range of peaks (none, -26.8, -16.9, -7.3, -1.2, 0, -100 dBFS) in both forms.
  Not checked here: real audio (no device here) - the reading on a real input, and the reset with signal; the Windows build (GitHub).

## 3.69.0
Built 26 November 2026 (the conversation for both programs), with Claude Opus. Asked for that day: the HotKeys list made editable, with a
save / export, "so multiple users can set and save their preferences"; fermata to use the key file loaded last (a copy kept in the Fermata
documents folder), the standard keys when there is none; fermata:Live to read the same file in the same way; combinations allowed.
- **The keys can be changed.** Help > HotKeys (also Project > HotKeys...): click a key in the list, press the new one (with Ctrl, Alt or Shift
  if you like) and press **Use this key**. **No key** leaves a job without one; **Its standard key** puts one back. A key that is not the
  standard one has an orange edge. Every window's own jobs can be changed - the take, edit, Trim, ReTouch, Noise mode, Pitch, ReHarmoniSer,
  ReTimEr, Mastering, Display Organiser and Take Display windows, and the keys that work from every window (Space, R, M, U, I, Ctrl+B, undo,
  redo). Not changed: Esc and Tab, the keys of a box being typed in, the questions' keys, and the mouse.
  - A key that already does something in that window: it asks whether to swap the two or leave the other with no key.
  - The same key in other windows: it lists them, each with what the key does there, ticked where it is the same job (Loop is L in the
    take, edit and ReHarmoniSer windows, but L in ReTouch is the room tone) - change the ticked ones too, or only this window.
  - A key moved to another does nothing where its job was (L does nothing in the edit window once Loop is F5 there).
- **Save keys as... / Load keys...**: the keys in use as a file of their own ("Dave's keys.fermatakeys", in Documents > Fermata > Hot Keys to
  begin with), to load again later, on another computer, or in fermata:Live. **Back to the standard keys** puts every key back (a saved file
  is left as it is). The keys in use are kept in Documents > Fermata > Hot keys in use.fermatakeys and used from then on; fermata and
  fermata:Live both read it, and a change in one is picked up by the other within a few seconds.
- The take window's REC and STOP keys show the keys in use. Other buttons' tooltips and the manual still name the standard keys.
- Checked here (Linux): the key map has a test of its own (`tools/keymap-check.sh`): every standard key of both lists read back; what a key
  becomes in each window, from a window that hands its keys on (the mixer), and in a box; the file saved, loaded, kept for the other
  program, read again when it changes. On the Linux build's screen: Loop moved from L to F5 (the take, edit and ReHarmoniSer windows ticked,
  ReTouch and Noise mode not) - F5 switched Loop in the edit window, L did nothing, F5 from the edit's mixer did it too; the mixer moved from M
  to Ctrl+M - Ctrl+M opened and closed it, M did nothing; back to the standard keys - L worked again. fermata:Live's HotKeys window opened from
  its Help menu with its own list. Not checked here: Windows (the build on GitHub); R and Space with a recording (no audio device here).

## 3.68.0
Built 25 and 26 November 2026 (the conversation for both programs): the lane, the picture window and lining up with Claude Opus; the decoding,
keeping the picture in step and the camera's sound with Claude Fable. Asked for on 24 and 25 November: a video clip in the edit window, from
the .mp4 H.264 files the videographer sends, "as light weight as possible ... not having to install extra codecs but just rely on what a PC
may already have installed as default", and so that a Mac version can do the same later.
- **Video in the edit window.** A video lane under the tuning line: small pictures of the clip along it, the camera's sound drawn faintly
  under them, the clip's name, and a padlock. The edit window's new **Video** key adds a video the first time; after that it opens and
  closes the picture (right-click: the lane's menu).
  - **No codecs of fermata's own.** The video is decoded by Windows itself (Media Foundation, part of Windows 10 and 11): MP4 and MOV with
    H.264 everywhere; H.265 when Microsoft's "HEVC Video Extensions" are installed; WMV, AVI, MPEG-4, MPEG-2. Nothing is added to fermata
    and nothing needs installing. On the graphics card when the computer has one that can (far lighter on the processor - which is the
    audio's), else by the processor. A Mac version would use the Mac's own in the same way: one small file of fermata changes.
  - **Lining up, by itself, when a clip is added.** First the timecode: the timecode track in the file (most cameras that record timecode
    write one), a Sony camera's XML file beside the clip, or LTC on one of the camera's sound channels - matched against the timecode of the
    takes the edit is cut from (their LTC track). If there is no timecode that matches, by sound: the camera's sound is matched against the
    edit's (the tracks marked Main for Time alignment, else the first six), to the millisecond. If neither can be used (no sound, or no match
    sure enough), it is put at 0:00 - or, when several files are added together, straight after the one before (a camera's split files).
    The box at the end says how each clip was placed. A clip lined up by sound has the hall's delay of where the camera stood (about 3 ms a
    metre further from the stage than the mics): the box says so.
  - **Locked; unlock it to move it.** A clip is locked when it is placed. Click the padlock to unlock it; then drag it along the lane - the
    picture follows as you drag, so it can be set by eye (Ctrl + Z puts it back). Right-click a clip: lock / unlock, line it up again, a
    frame earlier / later, start it at the playhead, type where it starts, show the file, find it again when it has moved, take it out.
  - **The picture.** A window of its own showing the frame at the edit's playhead: while playing, and at once when the playhead is moved or
    stepped. It opens over the edit the first time and then goes back where it was left - on any screen, so it can live on a television or
    projector. Double-click it for full screen on that screen (Esc to leave). "Bring the picture here" in the lane's menu fetches it.
  - **In step with what you hear.** While playing, the picture is drawn for the sound that is reaching the speakers at that moment, not the
    sound fermata is working on: the delay of the edit's mixer (its plug-ins), the driver and the live rate converter are allowed for, and
    so is a computer screen's own delay. A television or projector shows the picture later still: right-click the picture, **Picture
    earlier or later**, and type how many milliseconds earlier it should be drawn (a setting of this computer).
  - **The camera's sound** can be switched on (the lane's Sound key, or its menu) to hear it with the edit - for checking the sync by ear;
    it can be switched on and off while playing. It comes out of the outputs the edit is heard on, beside the mix and as late as the mix
    is; it is in no mixer, so it is never in a bounce, an export or a mix. Any sample rate (it is converted as it plays); a channel that
    carries timecode is left out. It is kept as a WAV in the project's "Video Sound" folder (about 1 GB an hour for stereo).
  - **If the picture looks wrong** (a graphics card's driver can do that): right-click it and untick "Decode on the graphics card". The
    same menu says how the clip is being decoded. If the card's decoder stops in the middle, fermata carries on without it by itself.
  - Saved in the edit; the small pictures are kept in the project's Analysis folder, so a clip is read once. A clip whose file has gone is
    drawn red, with "Find the file..." in its menu. A file Windows cannot decode says why (which decoder is missing) in the box and in
    the picture.
- **Known, and not done.** A phone's upright clip may be shown on its side (the log says when a file is marked as turned). A clip moved
  while the edit is playing: its picture follows at once, its sound from the next Play. On a computer too slow for a file the picture
  falls behind by up to a second and jumps on (it never holds up the sound).
- Checked here (Linux): the part of the video that is fermata's own on every system - the decoder's thread, the frames kept ready, the
  picture never waiting, the small pictures, the sound written out - has a test of its own over a made-up decoder (`tools/video-check.sh`),
  also under the thread and address checkers: no faults. The camera's sound through the audio engine, its rate converter, the timecode
  readers and the matching by sound are in the core's tests. On the Linux build's screen, with a stand-in decoder that exists only in this
  session: a 25-second H.264 MOV added to its edit (lined up by sound at 2.9998 s; it is 3.0), to another edit (no match: put at 0:00, as it
  should be), the picture at the playhead and after a click elsewhere (the frame's own number against the time shown), full screen and back.
- **Not checked here, and it matters:** the file that talks to Windows' decoder (`src/ui/VideoReaderWin.cpp`) could not be compiled where it
  was written - there are no Windows headers there. The build tries it first and leaves it out if it does not compile (fermata is still
  built, and the picture says "this build of fermata cannot read video"): then **video-reader-did-not-build.txt** lies beside Fermata.exe in
  the build - please send it. If it compiles, what is still untried is everything that needs a real file on real Windows: that the picture
  appears, the right way up, in step; the camera's sound read out of the file; full screen on Windows.

## 3.67.0
Built 25 November 2026 (the conversation for both programs), with Claude Fable. Asked for on 25 November: "we have fable usage. Can you please
check and build everything/finish anything off that needed Fable to look at that we have left." This is that pass: the parts built on Opus
since 3.55.0 that were set aside for Fable - the MIDI timecode's timing (3.56.0), the solo of an Int Bus (3.58.0), the recording feed behind
WaveColour while recording (3.59.0), the tuning line's threads (3.63.0), where windows open (3.64.0) - and then the rest of what was built
since 3.55.0. What was found is mended here; what was found right is said too.
- **MIDI timecode coming in (the Hapi's LTC_in through rtpMIDI): the timing.**
  - **A new setting: the MIDI timecode offset.** The LTC track's timecode is made from the MIDI timecode by when each message arrives, and
    the messages arrive a little late (the Hapi's own work, the network, rtpMIDI - a few milliseconds, the same every time). The offset is
    that lateness, added back. In the LTC IN menu: **"MIDI timecode offset: 0.0 ms (type it...)"** and **"Measure the offset against LTC on
    an input"**. To measure: feed the same running timecode to the Hapi's LTC input and, as LTC, to any audio input; choose that input in
    the menu; fermata listens for 8 seconds, says how far apart the two are and offers to set the offset so that they agree. It is a
    setting of this computer (its network), not of a project, so it is measured once.
  - **Placed by the driver's own latency.** The block of audio the timecode is matched to was taken to be one block old; it is as old as
    the driver says its input latency is (which adds the driver's and the network's own buffers). The figure goes into the log when the
    device starts ("the driver gives its latency as ...").
  - **A timecode source that drifts is followed without a break.** The LTC made from MIDI timecode was set once and then left to run on
    the audio's clock until it was a whole frame out, then set again (a break in the code). A camera's or a recorder's own clock drifts
    against the audio for as long as a take lasts, and the first setting itself was one message's arrival, a millisecond or so either way.
    It is now kept on the timecode by a trim of its speed (0.02 % at most - far inside what tells 24 from 23.976), so the code has no break
    in it, as LTC on an audio input has none. It is set again only after a real jump (half a second at once, or 5 ms on the average of the
    last half second).
  - **No more lost blocks.** Seldom - by my reckoning once in some hours of running timecode, not something measured - the audio thread
    could ask for the newest message at the very moment the MIDI thread was writing it, and took that for "no timecode": the LTC stopped
    for that block - a gap on the LTC track, in a take. It now carries on from the message it read before.
  - **24 is not taken for 23.976 (or 30 for 29.97) because one message came late.** That decision is made from how fast the frames really
    come, after six seconds; one message a few milliseconds late just then could flip it for a moment, and each flip set the LTC again.
    It now takes eight messages in a row, each clearly on the other side.
  - **A port that goes away is opened again by itself when it is back** (its rtpMIDI session removed and made again). It used to stay
    "open" and silent, and choosing it again in the menu did nothing. It is never closed while timecode is still arriving on it.
- **MIDI timecode going out (the Hapi's LTC_out):** it now says where the LTC is at the moment it is heard (the driver's output latency
  on), so it agrees with LTC on an output channel when both are on; the time each block is stamped with is steadied by the audio's own
  clock (it wobbled by up to a millisecond or more with the driver's call); and the same clash of two threads that could lose a block
  coming in could make the timecode going out start again with a locate - it now waits the one millisecond for the next look.
- **The tuning line.** Four things, all in the background work:
  - **A take's line could be cut short or empty, and stay so.** When a take stopped, fermata could start measuring its files in the moment
    before they were finished on the disk, and that line could replace the one measured while it recorded - and be the one kept in the
    project's Analysis folder. The files are now left alone until they are finished, and the line measured live always stands. (If a take
    of yours shows a line that stops early: right-click the Tuning button > Measure every take again.)
  - A take whose files could not all be opened (a drive away) was kept as "no steady pitch" for good. It is now shown as far as it goes and
    measured again another day.
  - While a take recorded, lines that were already stored could wait many seconds to appear (each take that could not be measured yet
    held the queue for a second). They now come at once.
  - Switching the line on, or opening the take window, in the middle of a take made fermata work through everything it had missed as
    silence. It now starts from where the sound still is; the whole line is measured from the files when the take is finished.
  - **In an edit window, the tuning lane no longer costs time at every tick of the playhead.** Each redraw of the lane - the playhead's
    narrow one too, many times a second while the edit plays - looked up the take behind every piece of the edit and asked for every
    take's line; for an edit imported from an AAF it first listed every take file in the project. On a long edit that is milliseconds
    of work each time, for a strip a few pixels wide. It now looks up only the pieces being drawn. What is drawn is the same.
- **Windows and boxes (3.64.0).** If you had not clicked in any fermata window yet (working by the keyboard since it started), or the
  window you last clicked in had closed, a new box that opened on the other screen was left there: the safety net took the new box
  itself for the window to open over. It now takes the main window. The "please wait" window sits over the window you clicked in, too.
- **The solo of an Int Bus (3.58.0):** checked case by case - a soloed bus, a chain of two buses, a soloed track and its reverb bus, a
  muted send, a VCA - and found right; nothing changed. Two new tests keep it so (a chain of buses; a soloed track's bus carrying no other
  track).
- **The recording feed behind WaveColour while recording (3.59.0):** read through for anything that could disturb a recording, and found
  right; nothing changed in it. The waveform colours' background reader now also holds off until a stopped take's files are finished (as
  the tuning line's does).
- **Imports laid out like a take window (3.57.0):** a stereo file made from the RIGHT mic's file alone kept that file's name as if it were
  the left side's, so a later import laid out like that window could read the right mic's name as the whole track's. It is kept as the
  right side's now.
- **Shared:** `src/core/Mtc.h`, `Ltc.h` / `Ltc.cpp`, `AudioEngine.h` / `AudioEngine.cpp`, and one line of `Project.cpp` - fermata:Live is
  rebuilt as 0.10.14 and needs a test (it has no MIDI timecode of its own; its recorder is its own code and is not changed).
- Checked here, on the Linux build: new core tests for the timing (a clock 0.01 % fast and a driver's call up to 1.5 ms late steadied to
  under 0.2 ms; a source 0.005 % fast for two minutes followed to within 0.42 ms with no break - it fell 6 ms behind before; a first
  setting 2 ms out gone after 40 s; a ten-frame jump followed within half a second; one message 50 ms late not taken for a jump; 30
  frames a second with a late message every half second never taken for 29.97; the two threads hammered against each other - of 400,000
  reads between 1,500 and 64,000 came at the wrong moment, none of them mixed up and none lost; the offset measured as 3.002 ms for
  timecode that came 3 ms late) and for the solo; the tuning line's trial with new cases (the live line arriving during a measurement
  of the files - the old code lost it there, shown by running the same case against 3.66.0; a file away; six takes waiting; joining a
  take 20 s in); both programs built with no warnings; the six pre-delivery checks; and, because audio-thread code changed, the
  engine's own tool checks - nothing inside the audio callback allocates, locks or waits (realtime check, 0 reports) and the thread
  check (0 reports, the new two-thread test included). The address check passed on the stress test, and on the new timecode tests and
  the tuning trial run on their own (0 reports); the whole file of core tests could NOT be built under it here - the compiler ran out
  of this machine's memory on that one file - so that run was not made. **Not checked: any real MIDI port, rtpMIDI or the
  Hapi** - there is none here, and MIDI timecode has still never run on the real thing. The measuring box was tried with made-up
  timecode in a test, not on the screen with a port. Windows: GitHub builds it.
- What this pass did not do: the window code of the take, edit, mixer, main and score windows built since 3.55.0 was searched for the
  known kinds of mistake (a callback that outlives its window, the line that stopped the Windows build) and built without warnings, but
  it was not read line by line as the core was. An offset for MIDI timecode going OUT was left out on purpose: see DEVELOPMENT-NOTES.

## 3.66.0
Built 24 November 2026 (the conversation for both programs), with Claude Opus. Asked for on 24 November: "in the PDF viewer ... the PDF I have
contains four movements in one single document but the four movements are split over 4 separate take and edit windows. Can we make a function
to tell fermata which pages of the PDF that edit and take window is referring to".
- **Each edit can have its own pages of the score.** The score window has a new **Pages** key (it says "All pages", or e.g. "Pages 5-8"):
  click it to set this edit's first and last page. Or right-click any page: "This edit's pages begin at this page", "... end at this page",
  "Which pages..." and "Show all the PDF's pages again".
  - Only those pages are shown (Page Up / Page Down, Home and End stay within them), and Save the marked score saves only those pages.
  - This edit's bars are counted from the first bar of its first page, so the takes' brackets land in this movement and not in the first
    one, and the "bars in the piece" given to its take window is this movement's (it stops at the edit's last page).
  - **"Bar 1 is the first bar on the first of these pages"** (ticked) gives that bar the number 1, as "This bar's number is..." does, so
    the movement's bars are numbered from 1. Untick it when the movement starts part-way down a page, then right-click its first bar: "This
    edit's music begins at this bar" (as before) - and "This bar's number is..." if it is not counted as 1.
  - **The first time a PDF that another edit already has is opened in an edit's score window, fermata asks for this edit's pages** and
    suggests the pages after the other edit's (pages 4-6 taken: it offers 7 to the end).
  - The bars are still found once for the whole PDF and shared by every edit that has it. Choosing another PDF for an edit, or taking the
    score off, sets its pages back to all of them.
- **Shared:** `EditDef::scoreFirstPage` / `scoreLastPage` (`src/core/Edit.h`), saved in the edit's file only when set, a view like where
  the score window was looking (not undone) - `src/core/Project.cpp`. fermata:Live is rebuilt as 0.10.12 (nothing of its own changed).
- Checked here, on the Linux build (trial only), with a 12-page PDF of four pieces given to two edits: the first edit's score window asking
  for its pages (another edit had the PDF); pages 4-6 - only they shown, Page Down / End stopping at page 6 and Page Up / Home at 4, the first
  bar of page 4 made bar 1 (it was counted 39), the take window given 38 bars instead of 152; the second edit asking with 7-12 suggested;
  the pages kept when the project was saved and opened again; a take with bars 2-5 bracketed on page 4 (not page 1); the marked PDF saved
  with pages 4-6 only (3 pages); the right-click page items. Run again for the shared change: the compatibility check, the core tests (with
  new checks: the pages saved and read back, kept when the same PDF is chosen again, cleared by another), both programs' window code (no
  warnings) and the Windows-only code - all passed. Not checked: Windows (its PDF reader is Windows' own; GitHub builds it).
- A crash found in the trial and mended before delivery: the page line was read before the pages were laid out (the window closed fermata as
  it opened a score). It never reached a build you had.

## 3.65.0
Built 24 November 2026 (the conversation for both programs), with Claude Opus. Asked for on 24 November, with a screenshot of a take window: "I
want to know how long the selected take is, as well as the length of time between the 1 and 2 markers. The text that starts: 'EDIT 002 -
Cathedral 01 - W...' is cut short, but it seems nothing is in the way ... Can we either just use up all the available space there OR make it so
that hovering over that text brings up a secondary box that writes out the full text there and also shows the length of the take selected?"
Both are done.
- **The marks line under the readouts uses all the room there is.** It stopped at the right edge of the time readout whenever the buttons
  beside the readout took two lines, even though the space to the right of it was empty (the buttons' lines were counted 4 pixels deeper
  than the buttons). It now runs to the window's right edge whenever no button is beside it. In a window so narrow that the buttons take three
  lines, it still stops at the readout's edge.
- **It also says how long the take is, and the time from Mark 1 to Mark 2 in minutes and seconds:** "EDIT 002 - Cathedral 01 - West Door
  (03:52.416 long):  Mark 1 03:19.204   Mark 2 03:56.324   (1 to 2: 00:37.120)". Before, the 1-to-2 time was in seconds at the very end
  ("(37.12 s)"), the part that was cut off. With no marks: "Playhead: 003 - ... (02:10.500 long)  01:02.250".
- **Hovering over the line opens a box with it all written out:** the take's full name, its length, Mark 1 and Mark 2, Mark 1 to Mark 2, and
  the length of each other selected take (Ctrl + click adds takes to the selection).
- Checked here, on the Linux build (trial only): a 1900 px wide take window with the buttons on two lines beside the readout - the line written
  out in full past the readout's edge; the 1440 px window with three lines of buttons - stopped at the readout, as before; the hover box with
  the marks' take and a second selected take. Not checked: the Windows build (GitHub builds it).

## 3.64.0
Built 24 November 2026 (the conversation for both programs), with Claude Opus. Asked for on 24 November, after a Make a stereo track box opened
on a second screen that nothing showed (the PC's HDMI output goes to a fibre distribution box, so Windows always thinks there are two screens) and
fermata seemed stuck: "WITH THE EXCEPTION of the 'Take Display' screen, we absolutely should make it so that all the windows open over the window
you clicked in"; and, for moving a track's clips onto another track, "the option to 'remove the current track from take window' and 'Delete track
from the project' ... It should remember the previously used option (there would also be a 'keep audio track' option too)".
- **Every window and box opens over the window you clicked in.** Boxes (questions, messages, settings), dialogs (the fix tools, imports,
  exports), the program's windows (take, edit, mixer, mastering ...), Audio settings and plug-in windows. Why the stereo box went to the other
  screen: a box was centred on the middle of the take window's timeline, which is much wider than the window (it scrolls inside it), so the middle
  could be far to the right - on the other screen. And a window with nothing to go by opened in the middle of Windows' main screen, whichever
  screen fermata was on.
  - A window that remembers where it was (a mixer, a take window ...) goes back there only when that place is on the same screen as the window
    you clicked in; otherwise it opens over that window, at its remembered size. (So a window you keep on the other screen comes back to the
    screen you are working on each time it opens.)
  - Anything else that still opens on another screen is moved over the window you clicked in at once (and fermata-log.txt says so).
  - The Take Display screens are left alone: they belong on the other screens. Windows' own Open / Save boxes are placed by Windows.
- **Moving a track's clips asks what then happens to that track.** Right-click a track name > "Move its clips onto ..." (or "onto another
  track", or "Move the clips of all ... tracks named like this"): the box that asks also has **Keep the track**, **Remove it from this take
  window** and **Delete it from the project** - the one you chose last time already chosen, so Enter does the same again.
  - Delete only deletes a track with no audio left anywhere in the project. If it still has some (in another take window, or an edit not made
    from these takes), it is removed from this take window instead, and the status line says so.
  - Ctrl + Z puts the clips back (with Remove, the track's row comes back too) - but not after Delete: deleting a track cannot be undone, so
    its clips stay where they went. The box and the status line say so.
  - Dragging clips onto another track does not ask (it moves only the clips you drag).
- Checked here, on the Linux build (trial only), with two screens side by side made for the test: the stereo box from a long take window opens
  over the take window (with JUCE as fermata used it, the same box lands on the right-hand screen - shown by a small test program); a take window
  remembered on the right-hand screen opens over the main window at its remembered size; a box made to open on the other screen is moved over
  its window at once, and one on the right screen is left alone; the move box with its three choices, the last answer already chosen the next
  time; Move + Delete (the track gone, the status line saying Ctrl + Z cannot bring it back); Move + Remove, then Ctrl + Z (the clip and the row
  back). Not checked: a real second screen or the fibre box on Windows, and the Windows build (GitHub builds it).

## 3.63.0
Built 23 November 2026 (the conversation for both programs), with Claude Opus - to be gone over with Claude Fable later ("Build it all now with
Opus, and then we will do a pass with Fable later to stabilise it all"). Asked for on 23 November: a tuning line ("a tool that is used both
during the take window use (to show quickly after a take how the pitch of the take is and where it goes up or down) ... process while the take
is being recorded so the user can see it live and then it gets stored for viewing after and during editing"; "the option to show/hide the
tuning line ... a fixed pitch called 'Absolute' (i.e. A=440 or any other Hz for A) or ... 'Relative' mode, where the tuning is relative to the
starting pitch"); and two Import AAF fixes after an imported edit showed one nearly empty row instead of its twenty tracks.
- **The tuning line.** A new **Tuning** button in the take and edit windows (beside WaveColour: a little line rising and falling). Lit, a lane
  under the take banners shows the ensemble's tuning across each take: a reading every 2 seconds (each from 4 seconds of music), green on pitch,
  red going sharp, blue going flat, +-25 cents across the lane. It is measured the way the ReHarmoniser's Ensemble ReCentre measures the choir's
  own A: the steady, held pitches of the four loudest channels. Each take shows where it ends (Relative) or where it starts and ends (Absolute)
  at its left; hover over the line for the value at that moment, both ways. The lane's name box (or a right-click on the button) has the
  settings:
  - **Relative** (the default): cents from where each take starts - in an edit window, from where the edit starts, so joining a take that has
    gone flat to one that has not shows as a step. (An edit imported from an AAF finds each piece's take by the file it plays.)
  - **Absolute**: cents from A = 440 Hz, or the A you set ("Set A for Absolute...": 442, 415, ...).
  - **Measure from**: the loudest channels at each moment (the default), or the tracks you tick (the main pair, say: a spot mic would show
    that one player's tuning).
  - Show / hide; **Measure every take again**.
  The mode, A and tracks are kept with the project; shown / hidden is remembered on this computer.
- **Live while recording.** With the tuning line shown when Record is pressed, the take is measured as it comes in and the line grows along it
  (a running "now -6 c" at its left); when the take is finished its line is kept, without reading the files again. Takes recorded without it,
  imported takes, and takes measured from other tracks are measured from their files in the background (never while a take records: the
  lane says "measuring..." until then). Each take's line is kept in the project's Analysis folder, so it is measured once.
- It needs held, pitched notes - choir, strings, wind, organ. Fast passages, percussion, piano and silence leave gaps. A reading is good to about
  2 to 3 cents; a drift of more than a quarter-tone still reads as one line.
- **Import AAF: one Pyramix track, one row.** Each Pyramix track's clips go onto the fermata track that most of its clips' files are on. A clip
  whose file is a Pyramix render with a name of its own (a pitch correction or a CEDAR ReTouch pass) goes onto that row too, as long as it has
  the same number of channels - before, it went onto a track of its own (the odd "Ice Shining 018 20 {...}" row). The summary says how many.
- **Every track an edit plays has a row.** Import AAF gives every track the edit's pieces play a row; and when a project opens, an edit whose list
  of rows leaves out a track it plays (an AAF imported before this build could) gets that track back as a row, at the bottom. Its audio played
  all along; now it shows.
- Checked here: a test program for the measuring (a slow drift read to within 1.6 cents; the live path and the file path giving the same
  line; A = 442; an 80-cent drift staying one line; silence, white noise and a rumbling room giving no readings; a live reader that falls
  behind marking its line for measuring again; the store writing each take's line once and then nothing more). On the Linux build (trial
  only), a made-up project with a drifting take, a sharp one and a Pyramix-style render, and an AAF of an edit of them: the lane in the take
  window (Relative and Absolute at A = 442 - the sharp take read -9 to -22 c, as it was made), the hover value, the settings menu and the
  Set A box; the lane in the edit window both ways, on the pieces imported from the AAF too; the AAF import putting the render's piece on its
  track's row (the summary said so); and an edit saved with a row missing getting it back when the project opened. Not checked: a real
  recording (there is no audio device here - the live path ran only in the test program, on made-up feeds), and the Windows build (GitHub
  builds it).

## 3.62.0
Built 23 November 2026 (the conversation for both programs), with Claude Opus. Asked for on 23 November: the name of each clip's file on the
clip, "in very small writing ... starting from the top left corner. Just so I can identify which physical file each audio clip refers to";
and an "import source tracks to project folders" button for audio a project uses from outside its own folder.
- **Each clip shows its file's name.** In the edit window (every piece and overdub, on every track) and the take window (every take, on every
  track), the name of the audio file that clip plays is written small on a dark strip at its top-left corner. When a clip starts left of
  the window the name stays at the window's left edge, so it can still be read; on a narrow clip it is cut short ("..."), and it is left out
  where the row is too low to hold it. In the take window it keeps clear of the DUD / Bar words along the bottom.
- **Project > Import source tracks to project folders...** Copies every audio file the project plays from OUTSIDE its own folder into it,
  and then plays the copies: files imported with "Use the audio files where they are", an AAF import's audio found in another folder, files
  found again on another drive. First a box lists them (how many, how big, the first ten and where each is used) and asks "Copy them in" /
  Cancel. Each file is copied, read back and checked against the original before the project uses it: a take's files go into its take
  window's folder in Recorded Media, files only an edit plays into Recorded Media/From elsewhere; a name already there gets " (2)". The
  project is saved before and after. **Your original files are not changed or deleted** - delete them yourself once you are happy. Cancel
  (or closing the window) while it copies deletes the copies made so far and changes nothing. Files that cannot be found are listed and
  left as they are; parts waiting for corrected audio (Export for Processing) are left alone. Like Find missing audio files, Ctrl+Z does
  not undo it (the save before is the project's .bak). The import and Import AAF boxes now mention it where they say files are not copied.
- **Shared:** `src/core/AudioGather.h` is new (fermata only: fermata:Live does not include it and is unchanged at 0.10.11).
- Checked here: the core tests (all pass; new: what is planned - two files of one name, a file only an edit plays, a file recorded here
  left alone, a missing one listed -, a cancel part way leaving nothing behind, the copies byte for byte with the originals' dates, the
  project pointed at them - the takes and the edit's pieces -, saved and read back, a second look finding nothing, a plan not used on
  another project). On the Linux build (trial only), a project with one take imported "where it is" and one recorded into it, and an edit
  of both: the file names on every clip in the edit and take windows (a piece starting off screen keeps its name at the left edge); then
  Import source tracks to project folders: the box listed the two outside files, Copy them in copied them into Recorded Media/Sonata, the
  saved take and edit files then named the copies, the originals were untouched, and a second try said nothing needs copying.

## 3.61.0
Built 23 November 2026 (the conversation for both programs), with Claude Opus. Asked for on 23 November: a way to weight WaveColour so that a
quieter knock on a stand is drawn black too, "in the same way that the waveform button can have a menu about how heavy the waveform display
compression is"; the same box at the end of every export; and three changes to the listening copies.
- **How readily a knock is drawn black.** Right-click the rainbow WaveColour button (take window, edit window): Normal (as before), Light,
  Medium or Strong. Black has always meant a block (about a tenth of a second) whose sound is more than half below 100 Hz. A knock under the
  music is less than half, so it kept the music's colour. With a weighting, a block is also black when its sound below 100 Hz is a smaller
  share (Light 30 %, Medium 18 %, Strong 8 %) AND it came suddenly (at least 2.5 times the block before). A sustained deep bass note (organ
  pedals, double basses) does not come suddenly, so it keeps its colour, though at Strong one that starts suddenly can turn its first moment
  black. A knock is now measured the same wherever it falls in its tenth of a second: before, one landing near the edge between two blocks
  was measured at a tenth of its size or less, so the same knock was caught or missed by chance. Near-silence is left alone. Choose the
  lightest weighting that catches your knocks. The change is drawn at once (nothing is worked out
  again), in every window, while recording too. Choosing a weighting switches WaveColour on, and black dots on the button show a weighting
  above Normal (one, two or three). Remembered on this computer.
- To make that possible each block's colour now keeps how much of it is below 100 Hz (one byte, added to the end of the saved colour files in
  the Waveforms folder). **A take's colours saved by an earlier version are worked out once more** the first time it is shown: on an existing
  project the colours come back over a few moments, as when it was first opened.
- **The same box at the end of every export.** Bounce Out, the Virtual Master (with its stems), the DDP, the listening copies, the Atmos
  files, Export AAF and Export for video edit: once the bar reaches 100 %, a box says what was exported, what each file is called (the
  first 15, then how many more) and where it is, with Show the files and OK. Before, some said so in a box and some only on their status
  line. When the box is closed, the bar empties and reads **Export complete** until the next export starts. (The renders the Mastering
  window makes by itself for its player are not exports and say nothing.)
- **Listening copies (the feedback page).**
  - **Instructions:** the long explanations ("What was said about each version...", how comments are saved and sent back) have gone from
    the page into an **Instructions** box. It opens by itself the first time the page is opened (in that browser), and the Instructions
    button at the top brings it back.
  - **A name before commenting:** a listener has to type their name (top right) before they can add a comment or a reply. Without it,
    the name box is marked red and the page says why. The Add button is dimmed, with "Type your name at the top right to add comments"
    beside it.
  - **The editor's name:** the Listening copy tab has a **Your name** box (the same name your notes in the edit window are written with,
    kept on this computer). Your replies are then shown as "David Jones (Piece Editor)" instead of "Editor": in the conversation, and on
    the line above the picture ("Edit 1: David Jones (Piece Editor)", the column of line names widening to fit). Replies written with no
    name take it too.
- **Shared:** `knockweight` and each block's share below 100 Hz (`WaveColorData::low`, `BlockAnalyser::colour`'s `lowShare`, the end of a
  `.fwcol` file) in `src/ui/WaveColor.h`; `AudioEngine::LiveFeed::low` (`src/core/AudioEngine.h`); `RainbowButton::onMenu` and its dots
  (`src/ui/Uikit.h`); the listening copy page (`src/core/ReviewPageTemplate.inc`, `ReviewPage.h` / `.cpp`: `Spec::editor`) and
  `MasterJobSpec::editorName` (`src/core/MasterExport.h` / `.cpp`). fermata:Live 0.10.11 uses the colours too. See `COMPATIBILITY.md`.
- Checked here: the core tests (all pass). The knock weighting's own test: a knock under a chord at 16 places across a block - at 0.10 caught
  by Strong only, at 0.18 by Medium and Strong, at 0.28 by Light too, never by Normal, never more than two blocks; an organ pedal fading in
  never black at Normal, Light or Medium (one block at most at Strong); the colour file saved with the shares, read back, an old one worked
  out again. The 3.59.0 test of the colours while recording: still exactly the file's own, shares too. On the Linux build (trial only), a
  take with knocks of 0.10 / 0.18 / 0.28 / 0.45 under a chord at 4 / 8 / 12 / 16 s and an organ pedal on another track: Normal blackened
  the 16 s knock only, Light 12 and 16 s, Medium 8, 12 and 16 s, Strong all four; the organ pedal kept its colour at every weighting; the
  menu ticked the one in use and the button showed its dots. Bounce Out: the box (Bounce complete, the file's name, the folder, the
  loudest peak), then OK left the bar empty reading Export complete. The listening copy in a browser: the Instructions box opened the
  first time and not on a reload, the button brought it back; Add refused without a name (the name box marked red, the reason given) and
  opened once one was typed; the editor's replies and the line above the picture read "David Jones (Piece Editor)". Not tried on screen:
  the other exports' boxes (the same code as Bounce Out's) and the Listening copy tab's Your name box.

## 3.60.1
Built 23 November 2026 (the conversation for both programs), with Claude Opus. Asked for on 23 November, after seeing 3.60.0's stereo link.
- **ST L / ST R in the middle of the display.** On a stereo-linked input strip the tag now sits centred in the black display, between your
  name for the input and the driver's name, and your name has the display's whole width again (in 3.60.0 the tag was at the right-hand end
  of the name line).
- Checked here: on the Linux build (pretend preamps, trial only), inputs 1 and 3 linked: ST L and ST R centred between "name" and
  "01-110 Hz" / "03-330 Hz". No change to the shared code; fermata:Live is unchanged (0.10.10).

## 3.60.0
Built 23 November 2026 (the conversation for both programs), with Claude Opus. Asked for on 23 November: three things for the edit window's
automation, and three for the meter bridge and the main window's input strips.
- **Each lane's value at the playhead.** The label at the bottom of each automation lane's name ("Fader v", "Pan v" ...) also shows the lane's
  value where the playhead is, in gold at its right-hand end ("-3.0 dB", "L30", a plug-in's own words). It follows the playhead while the edit
  plays and stays at the cursor when it is stopped. A lane with no points shows where its control stands in the mixer, which is what it plays.
- **Snap for automation.** Each lane has a magnet button beside its padlock. It is on unless you switch it off. With snap on, a click anywhere
  in the lane puts the new point on the line, at the level already there at that moment, however high or low the click was. Between two
  points it goes on the slope between them, so nothing changes until you move it. Keep the mouse button held and drag (or click the point
  again and drag) to move it up or down. It moves by as much as the mouse does, from where it is, and catches the levels of the lane's other
  points on the way (and its own starting level), shown by a dashed line across the lane. Alt + drag: ten times finer, nothing caught. Click
  the magnet to switch snap off for that lane: a point then goes where you click, as before. The setting is saved with the project, and
  Ctrl + Z undoes it.
- **Every point's value beside it.** Each automation point shows its value in a small box beside it (above and to its right; under the line
  near the top of the lane; on its left at the right-hand edge). Where two boxes would overlap, or a box would cover another point, those
  boxes are left out, and only those. Zoom in and they come back. Rows too short to hold them show none.
- **Meter bridge: "Used I/O only".** A tick box beside Reset peaks. Ticked, the bridge shows only the inputs a track records from (a strip
  in the mixer) and the outputs something is routed to: an Ext Bus of any mixer, a talkback pair, the click, the pitch pipe and LTC out. It
  follows the routing by itself as it changes. Each meter keeps its real number, and the captions say how many of how many are shown.
  Unticked: every input and output of the driver. Remembered.
- **Input strips with no preamp controls.** The meter runs the length of the strip, from under the name display down to the TALK key, with
  more marks on its scale (0, -3, -6, -9, -12, -20, -30, -40, -50). Before, it was a short meter under an empty space. The GAIN caption
  over nothing is gone. Strips with preamp controls are as they were (the knob and keys fill them).
- **Stereo-linked preamps.** Right-click an input strip in the main window and choose "Make left channel of stereo input", then click the
  input that becomes the right channel. The right one takes the left one's preamp settings at once, and from then on a preamp control
  changed on either (gain, 48V, pad, low cut, Mic / Line, phase ...) is changed on both. That includes changes from the Stream Deck and the
  control surface. Only the preamp controls are linked: tracks, monitoring and everything else treat the two inputs as before. The strips
  show ST L / ST R, and right-click either to unlink them. Esc, a right-click or a click on the left strip again cancels the pick. Saved with
  the project.
- **GitHub:** each build's downloads are now kept for 3 days (GitHub's default is 90), so they no longer fill a free account's 500 MB of
  artifact storage. When that storage was full, the build still ran but its downloads could not be stored ("Artifact storage quota has
  been hit").
- **Shared:** `AutoLane::snap` (`src/core/Automation.h`); stereo-linked preamps (`Project::preampLinks`, `preampPartner`, `isPreampLeft`,
  `linkPreamps`, `unlinkPreamps`; `setPreamp` sets both inputs of a pair) and the project file's `"snap"` / `"preampLinks"` keys
  (`src/core/Project.h`, `.cpp`); `desk::DeskScale::fine` (`src/ui/DeskLook.h`). See `COMPATIBILITY.md`.
- Checked here: the core tests (all pass; new: snap on by default, saved only when off, kept by a reload, its own undo step, and points put
  on the line - before the first point, on a slope, after the last - changing nothing the lane plays; stereo-linked preamps - the right
  takes the left's settings and the hardware is told, either one sets both, a pair saved and read back, a new pair replacing the old,
  unlinking). On the Linux build, with a pretend audio device and pretend preamps on inputs 1 - 8 (trial only): the lane values at the
  cursor (at 10 s: -5.6 dB on a slope, L43, -6.0, -10.0 dB); a click high above a lane put the point at -3.0, on the line; a new pan point
  dragged down was caught on another point's centre value, with the dashed line; the boxes beside the points, those too close together
  left out and shown again after zooming in; the magnet lit on every lane but the one saved with snap off; inputs 9 - 16 (no preamps)
  with meters the length of the strip; inputs 1 and 3 linked through the right-click and the pick (3 took 11.0 dB, 48V and PAD; gain and
  low cut changed on 3 were sent to both), ST L / ST R, unlinked again; the meter bridge with Used I/O only ticked showing inputs 1 - 4 of
  16 and outputs 1 - 2. Not tried: Windows, the real preamps and the routing changing while the bridge is open.

## 3.59.0
Built 23 November 2026 (the conversation for both programs), with Claude Opus. Asked for on 23 November: the coloured waveforms (WaveColour)
while a take is being recorded - they only came once the take was finished.
- **WaveColour while recording.** With WaveColour on, the waveforms in the take window are coloured as they record, a moment behind the
  sound (the colours are worked out a block of 4096 samples at a time - under a tenth of a second at 48 kHz); the newest sliver stays in
  the plain recording colour until it is done. They are worked out from what is being recorded, in the background at a low priority, the
  same way the finished files are coloured, so a take looks the same while it records and afterwards. When the take's files are finished
  it keeps those colours at once (before, a finished take was worked out again from its files, which took a while).
- Switch WaveColour on before you press Record: a take started with it off is coloured once it is finished, as before. A take whose files
  lost sound to an overrun, or one the colouring fell more than about 1.5 s behind on (a computer far too busy), is shown as far as it
  could be coloured, and coloured from its files once the recording has stopped.
- The live waveform keeps in time with the file after a block far bigger than the audio device said it would send (it used to lose that
  time, so the rest of the take was drawn a little early until Stop).
- **Shared:** the engine hands each recorded track's sound to the colouring (`AudioEngine::LiveFeed`, `setLiveFeeds`, `getLiveFeed`,
  `liveFeeds`) - only when asked, so fermata:Live's recordings are untouched; `WaveColorCache::put` takes colours worked out elsewhere for a
  file (`src/ui/WaveColor.h`). See `COMPATIBILITY.md`.
- Checked here: the core tests (all pass; new: the feed's ring - stereo and mono, silence, a reader that fell behind - and a take recorded in
  session mode whose feed holds exactly its file's samples, the pre-roll included). A test program records two takes without a device:
  while recording, 82 of 82 blocks were coloured as they came in; the colours handed to the finished files were the very colours worked out
  from the files themselves; a take watched only 4 s in was not handed over; with WaveColour off nothing is fed. On the Linux build, with a
  pretend audio device built in for the trial only: 7 tracks recorded with WaveColour on were coloured while recording (110 Hz red to
  770 Hz green, the clicks of input 1 marked), and a second after Stop the finished take had the same colours, saved in the Waveforms folder.
  Not tried: Windows itself and a real interface.

## 3.58.0
Built 23 November 2026 (the conversation for both programs), with Claude Opus. Eight things asked for on 22 November: soloing an Int Bus
properly, Enter in the take window, a moving progress bar while denoising, coloured waveforms in the take window, the mixer's Shift + Alt
link for outputs, moving buses and VCAs among the strips, and the strips' layout.
- **Solo an Int Bus: you hear only what goes into it.** Soloing a bus used to leave every track that feeds it fully open, so their own
  outputs (to Main, say) went on playing beside the bus. Now a track that feeds a soloed bus plays only along the paths that lead into it:
  its fader output and its other sends are silent, and its send (or output) to the soloed bus stays live. What the soloed bus goes on to
  (its own output, its sends) is heard as before. A track soloed itself still plays through everything it goes to, as before. The same
  when the bus is soloed by a VCA that controls it.
- **Take window: Enter opens ReTouch, DeClick & Denoise** for the part between marks 1 and 2 (or the take selected whole), as in the edit
  window. It did nothing in the take window. (Added to the hot keys list.)
- **Denoise (and every other job in ReTouch / Noise mode) no longer looks hung.** The progress bar shows real progress as it comes; when a
  long step gives none for a second (a long box being denoised, the picture being made again), the bar runs its moving stripes and counts
  the seconds ("Working... 12 s") until real progress comes again.
- **Coloured waveforms (WaveColour) in the take window.** I could not make them fail to show here: on the Linux build the take window
  colours its takes. What I did find is that the colours came one file at a time, oldest first - a take window of an orchestral session
  asks for hundreds of files, so the takes on the screen could wait many minutes. Now several files are coloured at once (up to four,
  leaving two cores free), the ones drawn last (on the screen) first, at a low priority, and none while recording. If they still do not show
  for you, tell me what you see (the button lit but plain waveforms? colours in the edit window?).
- **Mixer: Shift + Alt now links the output too.** With strips selected (click the name plates, Shift + click for a run) and Shift + Alt
  held, changing one strip's output - the OUT button, or the place it goes to (hold the keys as you open the list; you may let go before
  choosing) - changes every selected strip. Also linked now: LC on / off, polarity, the low cut's panel (opened with the keys held: its title
  says "+ 5 linked"), a send to another track (+), and the colour (the coloured bar clicked with the keys held, or "Colour of the 6 selected
  strips..." in a selected strip's name-plate menu). Faders, sends, pans, M / S and plug-ins were linked already.
- **Move Int Buses, VCAs and Ext Buses sideways among the strips.** Drag a bus or VCA strip by its coloured bar (or its name plate) left or
  right: a bright line shows where it will go, the view scrolls at its edges, and it stays there - next to the 8 strings that feed it, say.
  A click without moving still picks the colour. Right-click its name plate for **Move next to the strips that feed it** (a VCA: the
  strips it controls) and **Move back to its usual place**. The main output's Ext Bus stays where it is. Each mixer keeps its own order,
  saved with the project; a moved strip follows the track it sits after when tracks are reordered, and keeps its spot when that track is
  deleted or joined into a stereo track.
- **The mixer strips' layout:**
  - **M and S are under the fader** (they were above it), then the post-fader slot (when it is on), then OUT.
  - **A stereo track's two pans are side by side on one line**, like a mono track's one pan (each half as wide; their read-outs above them,
    click one to type a position). The pan section is one row on every strip now.
  - **The fader and its meters run nearly the whole height of their well**: the travel goes from just under the peak read-out to just over
    the fader's reading (the cap tucks under them at the very ends), so the empty bands above +12 and below -inf are gone.
  - **Reset peaks** is lower down in the METERS strip, just above Phase scope (it was at the top).
- **Shared:** the engine's solo (`AudioEngine`); `MixerState::stripPlaces` and the new `src/core/StripOrder.h` (the strips' order; the
  project file gained `"stripPlaces"` on a mixer); `Project::forgetStrips`; `StereoJoin` keeps a moved strip next to the stereo track; the
  progress bar of the ReTouch jobs (`src/ui/SpectralWindow.h`); the waveform colouring's workers (`src/ui/WaveColor.h`). See
  `COMPATIBILITY.md`.
- Checked here: the core tests (all pass; new: the bus solo - heard only through the bus, its other ways out silent, a soloed track as
  before - and the strips' order: a drag, back again, a track moved, hidden or deleted, a bus removed, saved and read back). On the Linux
  build with a made-up 11-track session: the new strip layout; the Strings bus dragged between Cb and Fl, the VCA moved next to its strips
  from the plate menu, both still there after closing and opening again; six strips selected, Shift + Alt held as strip 2's output list
  opened, the keys let go, Reverb chosen: all six went to Reverb; Shift + Alt + double-click on a selected strip kept the selection; Enter
  in the take window opened ReTouch, whose bar ran its stripes ("Working... 9 s") while it scanned; WaveColour coloured the take window.
  Not tried: Windows itself, a real orchestral session's colouring time, and the Alt key's behaviour on Windows.

## 3.57.0
Built 22 November 2026 (the conversation for both programs), with Claude Opus. Importing a piece onto the tracks of a piece already set up:
the same tracks, your names and your stereo tracks, with no new tracks - and the same for a piece that is already imported on tracks of its
own.
- **Import: one "Tracks:" choice instead of two tick boxes.** *By name* (as before without a tick), *One set of tracks* (the old tick box),
  *The project's tracks in order* (the old "Use the existing audio tracks") and, new, **Lay it out like a take window**. Fermata remembers
  the choice (the old tick boxes' settings are carried over).
- **Lay it out like a take window.** Choose the window whose layout to copy (Fermata offers the take window you last imported into). Each
  mic's file goes on the track the same mic went on in that window, whatever you have renamed the track to, and a left and a right file go
  into the stereo track you made from that pair (one stereo file is written per take). No new tracks are made, and the mixer keeps one set
  of strips.
  - **How Fermata knows which mic is which:** every imported take remembers the name its file had when it came in, including the two files
    behind a stereo track made with *Make a stereo track*. Those names are read again exactly as an import reads names, and matched to the
    new files' names - the same mic name; a stereo track's name with L / R after it; the same name without the take numbers at its end; or
    the end of the name ("Gloria SPOT4" and "SPOT4").
  - **The list** shows every mic of the import and where it goes, with a few words on how that was found. Anything Fermata could not match
    for sure is in orange and goes on a track of its own - pick its track in the list. A pick is remembered on that track, so the next piece
    finds it without asking. A mic can also be left out.
  - **Red rows**: two files of one take would go on the same track (or on a stereo track and one of its sides). The import waits until one
    of them is changed.
  - **A take with only one side of a stereo pair** (one mic's file missing): the stereo file is written with that side silent, and the
    window says so.
  - A mic that window never had goes on a track of its own; a mic missing from this piece just leaves its track empty in this window.
- **Move this window's takes onto the tracks of another take window** (the take window's Import button, and the right-click menu of a
  track's name). For a piece already imported onto tracks of its own: the same matching and the same list, then every track's clips go onto
  the matching track of the other window, and a left and a right mono track are joined into that window's stereo track (a new stereo file
  per take; the mono files stay on the disk). The takes stay where they are in time, and the pieces of edits made from them go along (the
  frozen versions of edits stay as they are, as with moving clips). Ctrl + Z puts the takes back. Afterwards Fermata offers to delete the
  tracks that are left empty.
  - Not done (and said why): a take that already has audio on the track it would go on; a pair whose takes are out being processed; a pair
    in an edit that has automation on one of the two mono tracks (move the takes before automating, or delete that automation first).
- **Fixed: the import window's list of left / right pairs, the "Mic 1 + Mic 2" box and the "one take window per piece" box were never
  shown.** They were never added to the window, so they worked unseen with their defaults (every L / R pair joined into a stereo track,
  each piece in its own take window) and could not be changed. They are there now, above "Recorded with" (not with "Lay it out like a take
  window", where that window's stereo tracks decide the pairs).
- **Fixed: a Decca tree's L and R files no longer land on the same track as its centre file.** With "Tree-L", "Tree-C" and "Tree-R" (the
  -C file is the track "Tree"), the joined left / right pair was named "Tree" as well, so a take had two files on one track. A pair whose
  name a file of its own already has is now called "Tree L-R" (the tick list shows that name).
- **Shared:** the project file keeps, on a track, the mics remembered for it (`mics`, `micsL`, `micsR`, written only when there are some)
  and the take window last imported into (`lastImportWindow`); the import can write a stereo file from one side, and names a joined pair
  "... L-R" when a file of its own has its name (both in `ImportPlan`); new
  `src/core/TrackLayout.h`; `src/core/StereoJoin.h` can join two mono tracks of one take window into a stereo track that is there already
  (see `COMPATIBILITY.md`).
- Checked here in the core tests (the matching, the plan, the one-sided stereo file, the Decca tree's names, the join into an existing
  stereo track with an edit made from the takes, Ctrl + Z, saving), and both windows tried on the Linux build with a made-up orchestral
  session (piece 1 renamed and an Omni pair made stereo; piece 2 imported laid out like it; piece 3, imported the old way, moved onto the
  same tracks and its 9 empty tracks deleted). Not tried: Windows itself, and your real file names - if a mic is matched wrongly, the list
  lets you put it right; send me a few of the file names and the matching can learn them.

## 3.56.0
Built 20 November 2026 (the conversation for both programs), with Claude Opus. Timecode as MIDI: the Hapi's LTC_in and LTC_out, reached
through rtpMIDI, as well as LTC on an audio channel.
- **LTC IN can now come from a MIDI port.** Click the LTC IN lamp: under "Or as MIDI timecode (MTC), on a MIDI port" are the MIDI ports
  on this PC - choose the rtpMIDI session that is connected to the Hapi's `LTC_in` (for example "Hapi LTC I/O"). fermata makes LTC from
  the MIDI timecode and records it on the LTC track with every take, exactly as LTC from an audio input is recorded, so the takes'
  timecode, the AAF and the video export work as before. The lamp goes green when timecode is arriving; its tooltip names the port and
  the frame rate.
- **LTC OUT can also be sent as MIDI timecode.** Click the LTC OUT lamp: "MIDI timecode (MTC) port" chooses the port (the session
  connected to the Hapi's `LTC_out`, which plays it out of the Hapi as LTC). It can go to a port and an audio output at once, or to the
  port alone. Frame rate, start time and Restart now work as before.
- **How exact it is.** MIDI timecode arrives in small messages a quarter of a frame apart, with the network's wobble on them. fermata
  averages that out and only moves the LTC it makes when it is more than a frame out, so it can sit a millisecond or so away from where
  LTC on an audio input would have been. For sample-exact timecode, an audio input is still the better route.
- **Frame rates.** MIDI timecode has codes for 24, 25, 29.97 drop-frame and 30 only. 23.976 and 29.97 non-drop are sent with the codes of
  24 and 30; coming in, fermata tells them apart by how fast the frames arrive (after about 6 seconds of running timecode).
- **A port that is not there** (rtpMIDI started after fermata, the Hapi switched off) is tried again every few seconds; the lamp's
  tooltip says so meanwhile. After changing the rtpMIDI setup, restart fermata so it sees the ports (Merging's own advice).
- **Shared:** new `src/core/Mtc.h`; the shared engine has an input of its own for the LTC made from MIDI timecode (input 256, so a
  driver with all 256 inputs would lose its last one to it) and sends MIDI timecode; `src/core/Ltc.h/.cpp` gained small helpers; the
  project file gained `ltcInPort` and `ltcOutPort` (see `COMPATIBILITY.md`).
- Not tried here: there is no MIDI or Hapi in the test computer. The reading, the 29.97 / 30 telling apart, a locate and the LTC made from
  MIDI timecode were checked in the core tests with timecode fed in by hand, including network wobble.

## 3.55.0
Built 12 November 2026 (the conversation for both programs), with Claude Fable. The score: scans, the printed bar numbers read, the
brackets on clear paper and moved by hand, the marked score saved as a PDF. Tried on three real scores the user sent for the purpose
(kept out of the repository): a choir score from a notation program, a 52-page orchestral score from another, and a scanned score.
- **Scanned scores work.** A scanned page is first turned upright (by its barlines and stems) and each of its staves is laid level
  (a book's page bends on the glass), the paper's own grey is allowed for (a shadow no longer counts as ink), and then the bars are
  found as on any page. fermata's log says which pages it took for scans. On the scanned score sent, every bar of every line was
  found. A photograph taken square-on of a flat page should do as well; a close-up at an angle, or a curling page, will still miss
  things - the Bars view and the right-click corrections are there for those.
- **The bar numbers printed in the score are read.** fermata looks above the start of each bar for a small number standing alone,
  reads its digits, and believes it only when it makes sense with another number near it (two numbers eight bars apart that differ
  by eight are bar numbers; a tempo's 88, a tuplet's 3 and a page number never are). The count then follows the print:
  - a **new movement** that starts again at 1 is found by itself (its first line prints no number: fermata counts back from the next
    line's number), and so is a **pick-up bar** (it becomes bar 0);
  - in the **Bars** view a **green** number was read from the print, a **blue** one is counted on from there, and an **orange one
    with a !** is where the print and the count disagreed - look just before it for a barline too many or too few;
  - your own "This bar's number is..." always wins, and "Use the bar numbers printed in the score" on a bar's right-click switches
    the reading off for a score where it does harm.
  On the orchestral score sent, 54 of its 55 printed numbers were read and all four movements numbered themselves; on the scan, 10
  of 11. The take window is told the piece's length from these numbers (the first movement's, unless "this edit's music begins at
  this bar" says another).
- **A "4 over 4" is no longer taken for a barline** (the two 4s' uprights, one above the other, are a stroke the whole height of
  the staff - found on the first real score tried; it made every number after bar 1 one too high).
- **The brackets keep off the music.** fermata now knows what is on the paper above each system, and puts a bracket where it covers
  no staff, note, stem, beam or slur - and off the words where it can, climbing a little to find clear paper. Where the page is
  crowded it covers words rather than music, and then you can move it:
- **Drag a bracket to move it** (anywhere; a click on a number still plays the take). **Right-click a bracket** for "This bracket
  bigger / smaller" and "Put this bracket back where fermata had it". The **a** and **A** keys at the top make all the brackets
  smaller or bigger. All of it is kept with the score's bars.
- **Save the marked score as a new PDF** (the PDF key's menu). Each page is a picture of the score at 300 dots to the inch with the
  brackets and numbers drawn sharp on top, exactly where the window shows them. The score's own PDF is not touched. (The music in
  the new PDF is a picture: it prints the same, but its text cannot be searched. About a quarter of a megabyte a page.)
- The bars of a score opened in 3.54.0 are found again the first time it is opened in this build (the finder changed): a barline
  taken off or a number given by hand in 3.54.0 has to be given again - though the reading of the printed numbers should now do
  most of that.
- Not in this build: photographs as files (a scan or photograph has to be inside a PDF, as agreed); keeping the original PDF's own
  sharp music under the marks; reading anything but the bar numbers.

## 3.54.0
Built 11 November 2026 (the conversation for both programs), with Claude Fable. The takes marked on the score; the Edit window's
version keys: look and listen.
- **The score shows where every take started and stopped** (asked for on 11 November 2026, with a photograph of the user's own pen
  marks: "annotate the score ... the score will have markings on that show the bar range that each take covered").
  - **fermata finds the bars.** The first time a PDF is opened in the score window, fermata looks at every page (in the background, the
    pages you are looking at first), finds the staves, which staves belong together as a system, and the barlines, and counts the bars
    through the whole score. That is kept in a small file beside the PDF, so the next time the bars are there at once. It is made for a
    score exported from a notation program; a scanned or photographed score is not level enough for it.
  - **The brackets.** Above the music, at the barline: a bracket with its bar going off to the **right** where takes **started**, one
    with its bar going off to the **left** where takes **stopped**, each with the takes' numbers - in a red pen colour, the numbers in
    order (lowest first) on both. There is **one** start bracket and **one** end bracket at a barline, however many takes began or
    stopped there. They come from the bars typed for each take: "Bar 12 - 29" starts at the barline before bar 12 and stops at the
    barline after bar 29 (the beginning of bar 30). A new take's numbers appear as soon as it has stopped and has its bars.
    A **Dud** take's number is grey. Many takes at one barline wrap onto more rows; brackets that would write over each other step up.
  - **A bar that was not typed comes from the sound**, when take matching is on for the take window: the take is laid over a take whose
    bars were typed and its first and last bar read off. Those numbers carry a **?**, and they join a bracket that is within a bar of
    them instead of making one of their own. Right-click such a number, "Keep these bars for the take", to make them the take's own.
  - **Click a take's number** to hear that take: from its start at a start bracket, its last seconds at an end bracket.
    **Right-click** it to set the take's bars (the take window and the edit's pieces follow).
  - **The Takes key** (top of the score window) shows and hides the brackets. **The Bars key** shows the bars fermata found, each in
    a box with its number - to check them. The printed bar numbers are **not read**: the bars are counted from 1, so where the score's
    own numbering differs, **right-click a bar** and give it its number ("This bar's number is...": the bars after it count on from
    it - a pick-up bar, a second movement that starts again at 1, a bar carried over a line end, which is given the same number
    twice). The same menu takes off a barline that is not one, adds one that was missed, says "this edit's music begins at this bar"
    (when one PDF holds several movements with the same bar numbers), and finds the bars of the whole score again.
  - **Takes brought in from another program are placed the same way** (asked for on 11 November 2026: "50 takes of a piece ... this
    system could then analyse the audio files and then cross reference with the users bar numbering and dud markings once they have
    added them"). Switch take matching on for their take window (or right-click the **Takes** key, "Listen to the takes of ..."),
    type the bars of one take that has the whole piece - or of a few that cover it between them - and every other take is laid over
    those and put on the score from its sound, with a ?. Each take whose bars you type afterwards is used as well. The Takes key's
    right-click says how many takes are placed, and "Write the bars found from the sound onto their takes" makes them the takes' own
    bars in one go (only bars that are empty are filled), so the take window, the bar strip and the take chart have them too.
  - **The take window is told how many bars the piece has.** When the score's bars have been found, their count goes to the take
    window as its "bars in the piece" (the bar strip and the take chart run to there) - if the window had no number. A number you type
    in the take window is yours and is never replaced; if you leave fermata's number alone and later put the score's count right, the
    take window follows.
  - Not in this build: printing or saving the marked score as a PDF; dragging a bracket; reading the printed numbers.
- **The Edit 1 / Edit 2 / Edit 3 keys have two halves** (asked for on 11 November 2026: "can we make it a bit simpler").
  - **Edit N** shows and plays that version in the window, through the mixer as it is now.
  - **+ Mixer** shows it and gives the mixer that version's settings too - the mixer as it was when the version was frozen.
  - Each half is lit for what is in use: the pieces on show, and whose mixer. The newest key is the edit you are working on: its
    **Edit N** brings you back to it, its **+ Mixer** brings your own mixer back as well.
  - A frozen version is **look and listen only**. While one is on show the window says so, the keys that change an edit are dim, a
    click along the timeline moves the playhead and nothing else, and **Esc** takes you back. **Your working edit is never touched** -
    nothing is replaced, so there is nothing to undo.
  - If the edit is playing when you click a key, it carries on from the same music in the other version: a straight comparison.
  - Your own mixer is kept safe while an older one is in use, in the program and in a file: if fermata stops meanwhile, it is put back
    when the project opens. Changes made in the mixer while an older version's settings are in it are not kept.
  - The other things a key's menu had are on a **right-click**: the changes lane, "Make the working edit as Edit N was..." (the old
    "Put back everything", which does replace your work, with Ctrl+Z), "Make the working mixer as Edit N's was...", Remove, Freeze.
- **Every version's comments lane is always there**, whichever version is on show, and the **Feedback key** at the top of the window
  shows or hides them all together with this edit's own flags. (Each version's lane used to be switched on its own, from its key's
  menu.) While a frozen version is on show the working edit's own comments have a lane too. Every flag stands where its music is in
  what the window is showing.

## 3.53.0
Built 11 November 2026 (the conversation for both programs), with Claude Fable. Recording reliability - Windows kept awake, dropouts and
device stops marked on the take, a take's markers kept safe while it records; the plug-in window's Bypass, Copy and Paste keys;
plug-ins told the name of their channel; the false crash report when closing after a score was open.
- **Shared: Windows stays awake while a take records.** An ASIO driver does not keep Windows awake by itself, so with a power plan that
  allows sleep a long take that nobody touched the mouse during could end with the computer asleep. From Record to Stop fermata now asks
  Windows not to sleep and not to switch the screen off (the log says when it asks and when it lets go).
- **Shared: a dropout is marked where it happened.** fermata counted late blocks and the driver's own dropout reports, but nothing said
  WHERE in the take. Now each one puts a marker on the take at that moment - **Dropout? (late block)** when fermata's audio thread took
  longer over a block than the block lasts, **Dropout? (driver)** when the driver itself reported one - and a line in the Recording
  monitor with the time. The device lamp turns amber ("2 DROPOUTS?") and "Recording stopped" says how many. The question mark is
  honest: these are the moments a dropout is likely, to go and listen to. At most 40 marks a take.
- **Shared: a device that stops and starts again in a take no longer leaves a hidden join.** The time it was away is now written into
  every track as **silence**, so the take is as long as the time that really passed and what follows is still where it belongs against
  a clock, timecode or a second recorder; a marker - **Device stopped: 2.3 s of silence** - shows the place. It is measured with the
  computer's clock (right to a few milliseconds). Only up to a length that can be written at once without holding up the sound that
  follows (about 6 minutes for 8 tracks at 48 kHz, 35 seconds for 40 tracks at 96 kHz): a longer stop is left out as before and the
  marker says **... missing here**. A stopped device is not counted as a disk overrun.
- **Shared: what you write on a take while it records is kept safe.** The project is not saved during a take (the disk is the
  recording's), so if the program stopped before Stop the sound was kept but the markers made during the take, its bars, its name, its
  note and Dud were lost. They are now written to a small file every three seconds (only when something changed), and given back when
  the project is opened and the take is found cut off. The dropout and device marks above are markers, so they are kept this way too.
- **The plug-in window has Bypass, Copy and Paste keys** (asked for on 11 November 2026), on the top row beside the pin.
  - **Bypass** is the slot's own bypass, the same switch as in the mixer's slot menu: amber while the plug-in is bypassed, and it
    follows when you switch it in the mixer.
  - **Copy** keeps the plug-in's settings; **Paste** gives them to the same plug-in on any other channel, in any mixer. Paste is only
    live in a window of the same plug-in (an EQ's settings mean nothing to a reverb), and its tip says what is copied.
  - The slot's menu in the mixer has **Copy settings** and **Paste settings** too, and on an **empty** slot **Paste (plug-in) with the
    copied settings**, which inserts the plug-in already set.
  - The top row now also says where the plug-in sits: "Pro-Q 4   |   Piano - The Egg Man EDIT".
- **Plug-ins are told the name of their channel** (asked for on 11 November 2026): "channel - mixer", as in "Piano - The Egg Man EDIT",
  and the channel's colour. A plug-in that lists its instances across the project (FabFilter Pro-Q's instance list) shows them by that
  name instead of 1, 2, 3. It follows when a channel or a mixer is renamed (within a second).
- **Shared: fixed - your replies were left out of a listening copy after an extra freeze had been taken away** (found on 11 November
  2026 from four of the user's edits). A reply remembers which version was being made when it was written, and a copy leaves out what
  was written for a LATER version than the copy is of. Replies written in Edit 3 kept that "3" when the extra freeze was removed and the
  edit was in Edit 2 again - so every copy of Edit 2 left them out. The number now follows when a freeze is undone, a project that has
  the wrong numbers is put right when it opens (the log says so), and the copy no longer trusts a number the edit does not have.
- **Shared: in the listening copy a comment ticked done is as clear as any other.** Its flag above the picture was drawn faint; with a
  listener who gave no name it was a faint "?" that was easy to miss. A done comment now has a tick on a full-strength flag, and a
  comment with no name says "Note".
- **Fixed: a crash report was written when fermata closed after a score had been open** (found from the report of 10 November 2026).
  Nothing had crashed: fermata had finished closing, and Windows' own PDF reader failed in its tidying-up as Windows unloaded it. Now,
  when a score was shown in that run, fermata ends itself the moment its own closing is complete; and anything Windows reports after
  that point is written as one line in the log, not as a crash.
- For developers: `FERMATA_TEST_PLUGIN=1` offers two plug-ins built into fermata ("fermata (test)" in the slots' menus; `TestPlugin.h`),
  so the slot, the plug-in window's keys, copy and paste and the channel name can be tried on a machine with no plug-ins.

## 3.52.0
Built 10 November 2026 (the conversation for both programs), with Claude Fable. The comments workflow as the user set it out: the next
edit starts when the comments on this one come in; the listening copy shows each round's comments with the editor's replies under them.
A listening copy of any version; a frozen version can be removed; the noise picture's stutter.
- **Importing comments starts the next edit** (the workflow asked for on 10 November 2026: "it's on the import that it creates the new
  edit"). The comments file says which version it is about, and fermata does what follows from that:
  - comments on **the version you are working on** (say Edit 1): fermata asks **"Start Edit 2 and show them above it?"**. *Start Edit 2*
    keeps Edit 1 exactly as it is (frozen, with its mixer), starts Edit 2 the same, and puts the comments in the Edit 1 lane above the
    timeline, where you click each one to read it and to write your reply while you make the changes. *Keep on Edit 1* puts them on the
    version you are in, as before. Cancel imports nothing;
  - comments on **a version that is already frozen** - a second listener's file about Edit 1, when Edit 2 has been started - go straight
    to that version's lane, with the others. No question.
  A file that does not say which version (a review website's list, an old copy) is taken as about the version you are working on.
- **Comments are only ever added.** The first file of an import used to REPLACE the listeners' comments the version already had, so a
  second listener's file threw the first listener's away. Now every file adds to what is there; a comment that is already there (the
  same file imported twice, or sent again with a change) is updated, not doubled.
- **An export freezes nothing.** The "Freeze this version now?" offer in the Export complete box is gone ("let's just make it so that
  you don't even get the option to freeze an edit when you export it"). The Freeze key in the Edit window is still there for a version
  you want to keep without waiting for comments.
- **Shared: the listening copy shows each round on two lines** (the same request). Above the picture of the sound, for each version:
  **Edit 1 comments** - what the listeners said, each where that music is in THIS recording, not at its old time - and under it
  **Edit 1 editor** - your replies, in gold, each at the comment it answers. The last line, **Edit 2: yours**, is where the listener's
  new comments go. At the side, "The conversation so far" has a **tab for each version**: click its name to open or close it (the tick
  boxes above the picture do the same, and the browser remembers). The round this version answers and this version's own notes start
  **open; older rounds start closed**. So a copy of Edit 3 opens with Edit 2's comments and your replies to them, and Edit 1's a click
  away. (3.51.0 showed your replies in a lane of their own called "Replies on this version", away from the comments they answer.)
- **Shared: a listening copy of any version** (asked for on 10 November 2026: "how do I make sure that the edit version I am exporting
  is Edit 3?"). On the Listening copy tab every piece has a key - **Edit 3** - that says which version its copy is made of. It shows the
  newest unless you choose an older, frozen one from its menu. An older version is rendered as it was frozen: its own pieces, fades,
  levels and automation, through its mixer as it was then (settings and plug-ins), with the conversation as it stood for that version.
  Nothing in the project is changed by it. The file's name and the page say which Edit it is. With "all pieces through one mixer"
  chosen an older version goes through that mixer as it is now, and the Export complete box says so.
- **Remove any frozen version** (asked for on 10 November 2026: "How can I delete an edit?"). Right-click a frozen version's key -
  **Remove this frozen version...** used to be offered only for the newest. Now any one can go: the later versions are renumbered, its
  comments (and your replies) move to the version before it, placed by their music, and the listening-copy choices are reset. The
  version's pieces are not put back anywhere: the edit you are working in is untouched.
- **Fixed: comments doubled after a freeze.** fermata keeps a safety copy of imported comments in the project's folder, and on opening
  the project it gave that copy back to an edit whose comments had moved to a frozen version - so Edit 1's comments were on Edit 1 and
  again on Edit 3, and in the listening copy twice. The copy now follows a freeze, and a project that already has the doubles is put
  right when it is opened (the log says how many were taken off; your replies stay).
- **Write Reply: Enter adds it.** In the reply box (and the box for a note of your own) **Enter** is Add and **Shift + Enter** starts a
  new line.
- **Shared: the noise picture no longer stutters behind the other windows' drawing** (reported on 10 November 2026 with a log: the
  picture's playhead jerked while the sound was fine; the computer was at 5 to 15%). All of fermata's windows are drawn by one thread,
  and during play the Edit window and the take windows behind were redrawing themselves ten or more times a second, 150 to 470 ms at a
  time on that project. Four changes:
  - while Noise mode, ReTouch or another process window is in use and the music plays, **the Edit window and the take windows hold
    their picture** (a kept image, shown in a fraction of a millisecond) and draw themselves again when the play stops or you go back
    to them;
  - the noise picture **redraws only the strip the playhead is in**, at the screen's own rate, instead of the whole picture 30 times a
    second;
  - after a fix the Edit window draws once, and the waveform pictures refresh once a second, while a process window is in use;
  - the log names the noise picture when it is the one that takes long, and after each play writes how many screen refreshes came late.
- For developers: `FERMATA_TEST_HOLD=1` holds the pictures whenever a process window is in use (no sound card needed to try it).

## 3.51.0
Built 10 November 2026 (the conversation for both programs), with Claude Fable. Replies to the listeners' comments, which go out in the
next listening copy with the whole conversation; an edit's score (a PDF) in a window of its own; any number of pinned windows, plug-ins'
included; an old volume change drawn as the whole section it covers.
- **Shared: Write Reply** (asked for on 10 November 2026: "it sort of allows a conversation across versions"). Click a comment's flag -
  on the timeline, or in an earlier version's lane above it - and the box that opens has **Write Reply...**. What you write is kept
  under that comment, signed with your name (asked for the first time, then remembered for every project), with a **gold ring** round
  it. **Change...** on a reply of yours alters it; Delete takes it away. The Feedback key's menu has **Write a note of your own at the
  playhead...** for something nobody asked about. Importing a newer comments file for the same version no longer touches what you wrote.
- **Shared: every listening copy carries the conversation.** Above the picture of the sound the page has a lane for each version, and
  tick boxes to show or hide each one (the browser remembers them):
  - **Edit 1, Edit 2 ...**: what the listeners said about that version, each comment placed where that music is in THIS recording (a
    comment whose music is no longer in the edit is marked "not in this version"), and what you wrote while that version was being made;
  - **Replies on this version (Edit N)**: what you wrote while making the version they are listening to - each reply says whom it
    answers, on which version, and quotes the comment, so it reads on its own with the older lanes hidden. A reply is therefore kept
    under its comment in fermata, and shown to the listener in the lane of the version it is about.
  The side of the page lists the same as "The conversation so far". **Everyone has a colour of their own** (by their name, the same in
  fermata and on the page - the flags on the Edit window's timeline are in those colours too; they were all teal), and the editor's
  replies have the gold ring. A comment ticked "done" in fermata says "done". The listener's own new comments are in a strip called
  Yours, in their colour; **Reply** on anything in the conversation writes an answer at that moment, which comes back in the notes file
  saying what it answers. A first listening copy, with no comments yet, looks exactly as it did.
- **The score: a PDF for each edit** (asked for on 10 November 2026). The Edit window has a **PDF** key. The first click asks for the
  file and **copies it into a new "PDFs" folder in the project's folder**, so it is moved, copied and archived with the project. After
  that the key opens and closes the score, in a window of its own that can be pinned, that remembers its place, its page and its size
  of page, and in which Space still plays and stops the edit. Page Up / Page Down, Home / End, + and - (or Ctrl and the wheel), 0 or
  "Fit width"; the page can be dragged about with the mouse. Right-click the key (or "PDF..." in the window) for another PDF, the
  folder, the computer's own PDF program, or to take the score off the edit. Choosing or changing a score is not an undo step.
  **The pages are drawn by Windows' own PDF reader** (part of Windows 10 and 11; nothing is installed). That part **could not be compiled
  or run where this was made**: the first build on GitHub is its first compile. It is built on its own and only if it builds - if it
  does not, fermata is still built, the score window says that this copy has no PDF reader and offers the computer's own PDF program,
  and the build's log says why under "PDF pages" (please send me that if it happens).
- **Shared: any number of windows can be pinned** (asked for on 10 November 2026: "so I can see two, three or more at once"). Pinning
  one window no longer unpins another. **A plug-in's window has a pin too**: a thin bar of fermata's own above the plug-in, with the
  plug-in's name and the pin at its right end. Pinned windows stay in front of fermata's other windows (press Play in the Edit window
  and they stay where they are); another program still covers them, as before.
- **An old volume change is drawn as the whole section it covers** (asked for on 10 November 2026, from a picture: "that whole section
  on the orange track should be encircled"). A change made before 3.50.0 was drawn piece by piece: a box to the end of the piece it
  began in, nothing round the pieces that carried it on, and a separate mark where a later change brought the level back. It is now one
  box, round the tracks it raises, from where the raise begins to the end of the glide that takes it back - the same reading the box
  makes when you click its triangle. Nothing in the edit is changed by this: it plays exactly as before, and the level lines still show
  what plays. (Open it and press Done to make it a volume area for good, as in 3.50.0.)
- A click on the empty part of the line with the "subheading (optional)" box no longer puts the keyboard into that box - only a click
  in the box does. A click on the empty part now takes the keyboard out of it.
- "Change the volume change" is **"Change the volume adjustment"**, and one that is there already is called an adjustment in its box
  and in the piece's menu ("Change this volume adjustment...", "Remove this adjustment").
- The Listening copy tab says which version each copy will be of. It is always the piece as its Edit window has it now - its newest
  version - and the name ("The Lion - Edit 3") is in the file's name, at the top of the page and in the notes that come back.
- **Not in this build**: choosing an older, frozen version for a listening copy (asked for on 10 November 2026). A frozen version has
  to be made through the mixer settings and automation it was frozen with, which the export does not do yet; it is the first thing for
  the next build. There is no switch yet to leave the conversation out of a listening copy.

Checked here: the shared core's tests (all pass, with new ones for the replies, which lane of the listening copy each note goes to, the
colours, the score's folder, and the saving and undo of all of it); the compatibility check, the Windows-code check and fermata:Live's
recorder tests (all pass); the changed windows' code compiled with every warning on (none). Both programs were built for Linux and
fermata was run on a virtual screen: a reply written from a comment's flag, saved, and found in a listening copy that fermata then
made, opened in a browser (the lanes, the tick boxes and that they are remembered, Reply, a new comment, the notes file that comes
back, a phone's width, light and dark); the score window with a stand-in for Windows' PDF reader (choosing the file, the copy in the
PDFs folder, the pages, bigger and smaller, the place remembered when the project is opened again); the score and a mixer both pinned
and both staying in front of the Edit window; an old volume change drawn across its join; the subheading box. **Not checked**:
anything on Windows; the PDF reader itself (see above); a plug-in's window with its new bar and pin (there are no plug-ins on this
machine); anything by ear. The address, thread and realtime checks and the long sandbox run were not run for this build.

## 3.50.0
Built 10 November 2026 (the conversation for both programs), with Claude Fable. A volume change is now an area of the edit, with one box
that says what it does and changes all of it; the Fermata style UI is in Inter throughout; the mixer's send dials fill with green.
- **Shared: a volume change is an area of the edit** (decided on 10 November 2026, after looking at the file of the edit that was asked
  about). An area is so many dB for each track it is on, from a start to an end, with a fade in and a fade out. It belongs to the edit,
  not to a piece:
  - **it crosses joins by itself** - no copy of it has to be carried into the next piece;
  - **it is added on top of each piece's own level** (the Trim window's level, with its "normalise" glide): neither overwrites the other.
    Until now every level was written into a piece as an absolute figure for every track, so a raise, the Trim window's level and the
    normalise glide overwrote one another - in the edit that was asked about, a +4 dB raise on one track was being melted away by the
    next piece's normalise glide, and the "fade back" had been stored as a level for all eleven tracks;
  - **it stays with the music**: put a piece in, take one out, slide, shuffle or re-order pieces, and each end of the area stays over
    the music it was over (as the markers do). An area whose music is deleted goes with it. Undo and redo bring it back as it was.
  What plays is the piece's level times the areas over it - when playing, bouncing, mastering, exporting for video, and in the pictures
  of the noise window. The LTC track is never touched.
- **One box for it** (it replaces the little mixer of "from here to next edit" and the box of "between the 1/2 marks"). It says in words
  what the change does - which tracks, how many dB, from when to when, over how many pieces, with what fades - and everything can be
  changed there: a fader for each track (0 = that track is left alone), **From**, **To**, **Fade in** and **Fade out** (type a time such
  as 1:33.27; the fades in seconds, any length - they were limited to 1 second). Play plays it from 2 seconds before to 2 seconds after.
  **Done** (on the left) keeps it as one undo step, **Cancel** leaves no trace, **Remove this change** takes it away.
- **One click on a teal triangle opens that box.** A triangle stands where an area starts and where its fade out begins; the box is
  drawn round the tracks it is on, its fades shaded, and each track's level line (3.49.0) shows the area and the piece's own level
  together, with the figures.
- **"Change volume from here to next edit..."** makes an area from where you clicked to the end of that piece - and its end can now be
  changed in the box, so it can run on over as many joins as wanted, with a fade out. **"Change volume between the 1/2 marks..."** makes
  one between the marks, on the marked tracks. A piece of the overdub layer keeps its own little mixer (an area is of the timeline: it
  would change what lies under the overdub too), and "between fades (this take only)" is still the piece's own level.
- **The volume changes made before this build stay as they are and sound as they did.** When one is opened (click its triangle) it is
  shown as the area it amounts to, and Done keeps it as an area. A change on its own is read with what was meant: where the next pieces
  start at the same raise (a loose copy the program made when a piece was cut or replaced) the area runs on through them, and where a
  later change brought the level back, that change's glide is the area's fade out. For the edit that was asked about that gives: Spot2
  +4.0 dB, from 1:33.27 to 2:10.63, fade in 1 s, fade out 1 s, over three pieces. **Keeping it changes what plays in two places, both on
  purpose**: the raise now holds until its fade out (it had been sinking since 2:07.5 under the normalise glide), and the third piece's
  tracks now reach 0 dB at its end (they had been left at +0.6 dB).
- **Not in this build**: the versions' changes lane does not yet list a volume area that was added or changed since a frozen version;
  an area's ends are changed in the box, not by dragging them; an older fermata opening a project from this one plays it without the
  areas and drops them when it saves (the project file gained a key, "volumeAreas", written only when there is an area).
- **Shared: the Fermata style UI is in Inter throughout** (decided on 10 November 2026, from the typeface boards). Its ordinary weight
  is Inter Medium, a step heavier than the Regular it was (bundled: `assets/Inter-Medium.otf`); bold text is Semibold, as before. The
  displays - the project's name, the rate, the disk, the drivers' names, the dB read-outs on the desk - are in Inter too, with figures
  that are all one width so a running number does not shiver; they were in the system's console typeface. The Manuscript UI is as it
  was (its serif, and the console typeface in its displays). Lists that line up in columns (the recording monitor, the logs) keep the
  console typeface in both.
- **Shared: the mixer's send dials** (`src/ui/MixerLook.h`). The band round a send dial fills with **green** as the send is turned up.
  It was drawn in the colour of the channel the send goes to: a send to a dark bus drew a dark band on the dial's dark ring, which could
  not be seen - the band seemed never to fill. A send that is **muted** (its own MUTE) has its whole ring **pulsing red**; it went grey.
  (A send silenced by its channel's MUTE keeps the red outline round its read-out.)
- The Click window's Tap key says what it does: from the third tap the tempo follows the taps - the average of the last eight, to the
  nearest half a beat a minute; a pause of more than 2.5 seconds starts a new count. (It said "four taps or more".)

Checked here: the shared core's tests (all pass, with new ones for the areas - playing, saving, undo, staying with the music - and for
turning old changes into areas, on a copy of the edit that was asked about); the compatibility check, the Windows-code check, both
programs' window code and fermata:Live's recorder tests. Seen running (both programs built for Linux, a four-track test edit with that
edit's pattern of old changes): an old change opened as an area and kept; its end and fade out typed; a new area from the right-click
menu, lengthened over a join; a piece deleted under two areas and the undo; the type in the Fermata style UI in fermata and
fermata:Live; a send dial's green band and a muted send's red pulse. Not seen: the areas being heard (no audio device here - the
tests check the gain the player works out, sample by sample); anything on Windows.

## 3.49.0
Built 10 November 2026 (the conversation for both programs), with Claude Fable. What an edit's volume changes do is drawn; the tab keys of
the noise and ReTouch windows open their tab first. Nothing changes how an edit sounds.
- **Edit window: the level every track plays at is drawn** (asked for: "it is unclear what I have done"). In every piece that has a level
  of its own - from a volume change, from the level the Trim window gave the piece, from "normalise volume over next take", or carried
  into a piece when it was split or replaced - a thin teal line runs through each track's row: the middle of the row is 0 dB, higher is
  louder (12 dB reaches the row's edge). Where the level settles on a new value the figure is written beside the line: "+4.0 dB", "0 dB".
  A level that is **carried over a join** is one unbroken line with no new figure; one that is not carried gets its new figure at the
  join. A level that every track of the piece has alike (the Trim window's) is written once, on the top row, as "+2.0 dB, all tracks".
  Until now a piece that started at a level showed only a small dash under its banner - not which tracks, not how much - so a level
  carried over an edit could not be seen, and a box round every track did not say what each track did there.
- **One click on a volume change's teal triangle opens it** (it took a double-click). The box's edges still open it with a double-click.
- **Shared: the ReTouch window's tab keys** (`src/ui/SpectralWindow.h` - fermata:Live's Fixer opens the same window, so it needs a rebuild
  and a test). R, G, D, N and H did their work the moment they were pressed, whichever tab was open: a key pressed to look at the Gain
  tab changed the gain. Now a key pressed from another tab only opens its tab; pressed with its tab already open it does the tab's work
  (R ReTouch, G Gain, D De-click, N Denoise, H looks for the hums). C opens Consonants, as before. L (room tone) and P (paste a
  consonant) are as they were.
- **The noise window's tab keys**: the same (it is fermata's own window).

Seen running here (the Linux build, the Manuscript UI): a four-track test edit given the same pattern of levels as the edit that was
asked about - the lines, the figures at and after the join, "all tracks" - and one click on a triangle opening its change. Not seen here:
the two windows' keys (they are compiled, for both programs, but were not opened), and anything on Windows.

## 3.48.0
Built 10 November 2026 (the conversation for both programs), with Claude Fable. Six things asked for that day, all in the Edit window (two
of them in the take window as well). fermata's own code only: nothing shared changed, fermata:Live is as it was.
- **Edit window: one line where there were two.** The Edit tabs, the subheading box, Freeze and Changes had a line of their own under the
  line of text ("9 Takes, 04:53 - click a join ..."). They are now on that line: the keys first (they stay where they are whatever the
  text says), then the text, then "Leave space before the first edit" at the right. The timeline gets the freed line. When the window is
  too narrow for all of it the text is cut short with dots (the hint goes first, the takes and the length stay); only when not even that
  fits - a very narrow window, or many frozen versions - does the text go back to a line of its own.
- **Fixed: the first track's name flickered between bold and ordinary while the edit played** (Edit window; the same fault was there for
  the take window's first track). The name's size was set but not its weight, so it took the weight of whatever had been drawn just before
  it - and that differs from one redraw to the next while the playhead moves. Every other row always followed the bold M / S keys of the
  row above. All the names are now bold by name, as all but the first always were.
- **A lane's first automation point goes where the control stands.** Click anywhere in a lane that has no points - high or low - and the
  point is put at the level the mixer has: a bus at -6 dB gets its first point at -6 dB, a pan at L100 at L100, a bypass that is on at On.
  (It went under the mouse, so the control jumped to wherever the click happened to be, and its real level had to be looked up in the
  mixer and typed in.) Its height stays put for as long as that click is held - a hand that moves a little cannot nudge it - and dragged
  sideways it still moves in time. After that it is a point like any other. Every later point goes under the mouse, as before.
- **The dashed line of a lane with no points lies where the control stands** (it lay at 0 dB, or the centre, whatever the mixer said), and
  follows the mixer: move the fader and the line moves. It is where the first point will land.
- **Double-click an automation point to type its value.** A fader, gain or send: the level in dB ("-4.5", "3", or "off" for silence). A
  pan: "L30", "C", "R100". A plug-in's control: as the plug-in shows it ("-3.0 dB", "350 Hz" - the plug-in reads the text; one that reads
  no text takes a number from 0 to 1). A switch or a selector - a bypass - takes no number: its positions are offered in a menu, by the
  plug-in's own names for them (On / Off), the present one ticked. Set is on the left, Cancel on the right; Enter sets, Esc cancels. A
  double-click on an empty part of a lane adds a point and opens the box for it.
- **The up / down arrows size the rows round the track you clicked** (Edit window and take window). Click a track - its name, or anywhere
  along it - and Down makes the rows taller with that track kept in the middle of the window; Up the same, smaller. (The window kept its
  place in pixels, so taller rows showed the tracks nearer the top and the one being looked at was gone.) With no track clicked, or after
  scrolling away from the clicked one, the track in the middle of the window stays in the middle.

Seen running here (the Linux build, on a test project, in the Manuscript UI): the one line at several window widths, the first point in a
lane after its fader was pulled to -11.3 dB and to -17.9 dB, the dashed line following the fader, the typed value, and the rows sizing
round a clicked track in the Edit window. Not seen here: the flicker itself (it needs an edit playing through an audio device; the cause
is read from the code and the video), the take window's rows, a real plug-in reading typed text, and anything on Windows.

## 3.47.0
Built 10 November 2026 (the conversation for both programs), with Claude Fable. The rest of the fourth code sweep: edit operations and undo
(area D), and - read the shorter way, by what has changed since the last sweeps, as agreed on 9 November - the mixers, mastering, the readers
and the drawing (E to H), then the clean-up (I). fermata:Live's windows were read too (`LIVE-CHANGELOG.md`, 0.8.0). Everything found, with
what was left alone, is in `docs/SWEEP-4-FINDINGS.md`. Two changes are to how the program behaves, decided on 9 and 10 November 2026: the
first two below.
- **Deleting a piece takes what lies over the music with it** (decided: "it all needs to stay with the content, rather than the timeline").
  Edit window: Delete (with the gap closing), R (remove and close the gap) and glue used to move only the pieces that follow; the overdubs,
  markers, comment flags, the fix marks and the playhead stayed where they were on the timeline - over other music from then on. They now
  move up with the music they belong to (a marker that lay over the deleted piece itself stays where it is). Undo, and redo, keep each one
  on its music: markers and comment flags are not part of an undo step themselves - one added or renamed since is never taken away or
  changed by Ctrl+Z - so until now an undo left them where the change had put them; that was already so for a piece put in, since 3.5.0.
- **Sliding pieces takes what lies over them along too** (decided: "sliding pieces should also move markers and overdubs"). Edit window:
  dragging a piece along (with Slip Left / Slip Right, the pieces on that side too), shuffling it past its neighbours by its banner, and
  Move earlier / Move later. Trim window: sliding A or B under the join (with its Slip switches), and trimming the edit's first fade with
  Slip right on. The overdubs, markers, comment flags, marks 1 and 2, the playhead and automation points fixed in time each stay over the
  same place in the same piece. One that lies in a silence, or after the last piece, stays with the piece before it. Marks 1 and 2 that end
  up the wrong way round (a shuffle took the piece under one past the other) are cleared. Ctrl+Z brings everything back with the music.
  An overdub dragged by itself still moves alone.
- **Move clips leaves the frozen versions where they are** (decided: "frozen clips should stay in place"): nothing changed there.
- **An opening fade dragged earlier keeps the first piece's volume changes on their music.** Dragging the first piece's fade-in to the left
  (the piece reaches back for it) moved every volume change of that piece later by the same amount, so a ride came in late. The same in the
  piece's own start being moved (`anchorStart`).
- **A track that only a frozen version still plays is not thrown away as empty.** After moving clips to another track, or deleting takes, a
  track with nothing left on it is offered for removal; the frozen versions of an edit (Edit 1, Edit 2 ...) were not looked at, so a track
  one of them still played could go - and that version was then silent there.
- **The changes lane no longer slows the edit window.** While the lane showed, every frozen version's mixer - with all its plug-ins' settings -
  was written out as text ten times a second, only to see whether the comparison had to be made again.
- A damaged project file's bar numbers are believed up to 99999 (a bar number of two thousand million made the take chart count that many bars).
- **Clean-up** (decided: "remove them"): the functions nothing called any more are out - the old way of playing a disc through the mixers
  (`AppContext::playDisc` and what it left in the playback watcher; the Mastering window has played its finished renders since), and small
  leftovers in the take window, the ReHarmoniSer, the device guard and the spectrogram. Nothing the program does changes.
- **Shared:** `src/core/Edit.h` (the moves above), `src/core/EditVersions.h` (the rule that keeps things on their music, now also used when
  pieces slide), `src/core/Project.h` and `Project.cpp` (undo's memory of where markers were; the frozen versions counted in "has this track
  audio"; the bar limit; an unused function out), and unused functions out of `src/core/Ravenna.h/.cpp`, `AdmWriter.h` and `Surround.h`.
  fermata:Live needs a rebuild and a test (it is built with them, though its own windows use none of the changed edit operations). No
  file format changes.

## 3.46.1
Built 9 November 2026 (the conversation for both programs), with Claude Fable. The first part of the fourth code sweep - the audio engine, starting
and closing; recording and saving; files that leave fermata and come back - read line by line, and one thing asked for. Everything found, with what
was left alone, is in `docs/SWEEP-4-FINDINGS.md`. Four things the sweep found were put to the person and decided on 9 November 2026: they are
marked "decided" below. Nothing else here changes how a feature is used.
- **"Number the files" gives each file the number its piece has in the list** (asked for on 9 November 2026). Mastering window, Virtual Master:
  exporting only pieces 11 and 12 of twelve made "01 - ..." and "02 - ..."; they are now "11 - ..." and "12 - ...", the numbers shown beside them
  in the list. The track-number tag written into the file follows the same number.
- **New project could replace an existing project's file.** A new project given the name of one that is already there (the suggested name is
  always "New project") wrote an empty project over the first one's project file without asking: the audio and the take, edit and mixer windows
  were untouched, but the design, the input names and the mastering list were gone. It is now refused, with the reason, before anything is written.
- **The second drive no longer deletes a file that is already there.** A take's copy on the second drive replaced any file of the same name - and
  a project started again under the same name (after the main drive failed, say) names its takes the same, so the new take 1 deleted the second
  drive's copy of the first take 1. A file that is already there is now kept as "<name> (earlier copy).wav". And when the second drive's folder
  is the project's own, the 2ND lamp says there is no second copy (the "copy" would have been the recording itself).
- **Closing straight after Stop can no longer cut off the end of a take.** On a drive that was behind, the last moments of a take were still
  being written when the closing safety net (which ends the program 15 s after closing starts) could step in. Closing now waits for the takes'
  files, and the second drive's copies, before the last save and before the safety net starts.
- **Session mode (Pre): a longer block of audio from the device no longer puts old sound into the take.** A block bigger than the engine had been
  told to expect was left out of the pre-roll memory, and the take got the sound of some seconds earlier in its place. It is recorded as it came.
- **Noise mode: Undo, or "Throw them away", can no longer leave the saved project pointing at deleted audio.** Its fixes are in the edit at once,
  so the automatic save writes them; Undo then deleted the fix's files there and then. A crash - or "Quit without saving" - before the next save
  left the edit with holes where those fixes had been. The files are now deleted only once the project has been saved without them.
- **An edit whose file could not be read keeps its mastering entry.** A missing or unreadable edit file is reported when the project opens, to be
  put back - but the next save dropped that edit's Virtual Master entry (file name, tags), its CD clip (ISRC, pause) and its alignment, and
  could give its file's name to a new window. They now wait for the file to come back.
- **"Make a stereo track" takes the frozen versions of an edit with it** (decided). The frozen versions (Edit 1, Edit 2 ...) were left on the
  two mono tracks, which no longer exist: silent when compared, listened to or put back - and the change cannot be undone. Each frozen version
  is now changed exactly as the edit itself is: its pieces play the new stereo files (the same file as the edit's own piece wherever the two
  are the same audio, so the changes lane shows no difference that is not one), its automation follows, and the mixer settings kept with it
  get the stereo strip with the left track's fader, output and sends. The question box says so when a frozen version is involved.
- **Re-linked audio is copied into the project** (decided). "Re-link corrected audio" in an edit made the piece play the very file in
  Processing Media: saving that file again from the other program changed the edit without an undo step, and the job's folder could never be
  cleared. The corrected files are now copied into the project's Fixes folder ("... (re-linked).wav") and the piece plays the copies. Saves
  brought in from a linked program (RX, Melodyne ...) were copied beside the original in Processing Media; those copies ("... (saved 1).wav")
  now go to Fixes too. Processing Media is a hand-over place and nothing more; copies already made stay where they are and go on playing.
- **Record is refused while a ReTouch or Pitch window is trying something out** (decided), as New, Open, Close and Quit already were: the
  project cannot be saved in that state, so the new take would have been in no project file until the window closed. (fermata:Live is not
  changed: there the Fixer fixes while the Primary records.)
- **The sample-rate box has its action on the left and Cancel on the right** (decided), as every other box.
- **A fix that could not read its audio says so.** Putting corrected audio into a take (re-linking, a save from a linked program) and a fix
  written as a whole new file carried on when a read failed part way - a drive dropping out - and wrote silence there, reporting the fix as
  made. Both now stop with an error and leave no half-made file.
- **An AAF with the audio inside it no longer freezes the program.** The import read the whole file into memory: for an AAF with embedded audio
  that is the whole session's audio (the window froze; with too little memory the program ended). Such a file is now refused at once, with what
  to do: export the AAF again with the audio linked.
- **A preamp change is never sent late.** A gain or 48 V change made in the moment a RAVENNA device's connection dropped was sent when the
  connection came back - seconds or hours later, perhaps during a take. What was waiting is dropped with the connection.
- **Importing a mixer or window file with a track that has no id no longer hangs the program.**
- **A new project that cannot be written goes back to the start panel** and says why, instead of staying open as a project whose every save fails.
- **The Media window no longer lists whole drives every 3 seconds.** A file brought in from the top of a drive, or from a music library, made
  the window read all of that drive or library again and again while it was open. Only the project's own folder is read to the bottom now. A
  file that lives in a new place is also highlighted at the first click.
- **Linked programs: a file deleted by hand no longer makes later saves arrive half a minute late.**
- Small things: the multitrack import says which file it left out when a take already has a file for that track; a value typed into a row of
  the Design window's tables that has just gone (the audio device changed) is no longer written; Up on the first bus and Down on the last keep
  the selection; the Display Organiser's list checks its rows.
- **Shared:** `src/core/AudioEngine.cpp`, `BackupCopier.h`, `Project.h/.cpp`, `Ravenna.cpp`, `MasterExport.cpp`, `RxWatch.h`, `StereoJoin.h`,
  `AudioOps.cpp`, `ImportPlan.cpp`, `Aaf.cpp` changed. fermata:Live needs a rebuild and test (its own code calls none of the changed parts); it is
  0.7.1 in this build for its own fixes (`LIVE-CHANGELOG.md`).

## 3.46.0
Built 9 November 2026 (the conversation for both programs), with Claude Fable. After a look through the whole code for bugs (the mastering section read
closely; every source file of both programs through a static analyser): five things put right, and Find other versions for edits that came from an AAF.
- **Find other versions works for an edit imported from an AAF** (an edit made in Pyramix, say). Its pieces do not say which take window they came
  from, and the search stopped there. Now the take window is found for them: by the piece's audio file being one of a take's files (first in the
  take window whose "To edit" is this edit, then in any other) - the search then has the music either side of the marked part, as for a piece cut in
  fermata; else the take window whose "To edit" is this edit; else the only take window there is. With several take windows and nothing to say
  which, a menu asks. Take matching still has to be switched on for that take window.
- **A crossfade with a missing audio file no longer makes the edit window redraw without end** (3.45.0's crossfade pictures: a file that could not
  be read was asked for again at every redraw, which caused the next redraw). Such a crossfade is drawn as before 3.45.0 and tried again when the
  file is back.
- **Several pieces through one mixer: the first piece's reverb is no longer under the start of the next.** Rendered one after another through the
  same mixer (the Mastering window's "All pieces through ...", a bounce of several ranges), the pieces shared its reverbs and delays, still ringing.
  The mixer is now left to ring out, unheard, before the next piece. With each piece through its own mixer (the usual setting) it never happened.
- **The Atmos tab no longer needs a stereo output.** It asked for one - "There is nothing to render yet: add a stereo Ext bus" - to render a stereo
  master the Atmos file never used. A surround-only project now exports, and an Atmos export no longer renders the stereo masters on the side.
- **An Atmos file is checked on the disk when it is finished**, as every other export is: a drive that filled in the last moment could leave the
  file without its description and still be reported as written.
- **The export box says when a piece came from its previous render.** "Use previous render" (DDP builder tab) stays on for a piece until it is
  switched off or the piece is rendered again, and every export then uses that older render without a word. The box at the end of an export now
  names those pieces.
- Shared: `src/core/Bounce.cpp`, `src/core/MasterRender.h/.cpp`, `src/core/MasterExport.h/.cpp`, `src/core/AdmWriter.cpp`. fermata:Live needs a
  rebuild (its own behaviour is unchanged).

## 3.45.1
Built 9 November 2026 (the conversation for both programs), with Claude Opus. From the freeze reports of 9 November 2026: none of them was a crash, and
none happened while Fermata was closing (each closing that day finished cleanly). Three were the reverb Seventh Heaven Professional starting up, and
one was Fermata's own.
- **Closing the ReHarmoniSer while it is busy no longer freezes Fermata.** The window waited for its job (an analysis, a measurement) to notice that
  it should stop - up to a minute, on the main thread. Now the job is asked to stop and left to finish on its own; the window closes at once. Starting
  a job while one runs no longer waits either (the new one starts by itself once the old one has stopped).
- **Rendering the Mastering previews starts only the plug-ins it needs.** The render made its own copy of every plug-in in the project - every
  Edit's mixer, the processing mixer, all of them - on the main thread, so one out-of-date piece waited for every reverb in the project to start
  (25 s on 9 November). Now only the plug-ins of the mixers the pieces are rendered through are started. The same in the Bounce window.
- **The Mastering window no longer stops Fermata for seconds while it checks the renders.** Working out whether a preview is up to date took
  seconds for a mixer with a big plug-in's settings in it (the work grew with the square of the size), every time the project changed while the DDP
  tab was open; it is now a fraction of a second. The renders made by earlier versions stay up to date (the result is exactly as before). Looking at
  pieces that have never been rendered no longer rewrites the list of renders on the disk (that took 5 s on a busy drive).
- **A plug-in that is slow to start is named, and not called a freeze.** Fermata has to wait for a plug-in while it starts (a VST3 plug-in is made on
  the main thread) and cannot make it faster. The log now says which plug-in took how long ("Plug-in slow to start: Seventh Heaven Professional took
  18.9 s to load"), the stall watch says how much of a stall was spent waiting for plug-ins, and no freeze report (and no "Fermata got stuck" message
  at the next start) is written for that time - only for time Fermata itself was stuck, or a stall over 2 minutes in all (a plug-in that never
  finishes starting).
- Shared: `src/core/MasterRender.cpp` (the fingerprint, the render list), `src/core/Project.h/.cpp` (`cloneForRender` with a list of mixers),
  `src/core/Bounce.cpp`. fermata:Live needs a rebuild (its own behaviour is unchanged).

## 3.45.0
Built 9 November 2026 (the conversation for both programs), with Claude Opus.
- **A volume change shows which tracks it changes.** Instead of a teal line from the top of the edit to the bottom at each end, a change is now a teal
  box round only the tracks it moves - from where it starts to where its glide back ends (a change from here to the next edit: to the next change of
  the same tracks, or the end of the piece) - with its glides shaded inside the box. Tracks that are not next to each other get a box each (tracks 2,
  3 and 7: two boxes). The triangles at the top of the tracks, where it starts and where it glides back, are bigger. Double-click a triangle (or the
  edge of the box) to change it again or press Remove this change, as before. The box that opens now says where the change really ends (it said the
  end of the piece).
- **Crossfades are drawn as they sound.** Through every crossfade, each track shows the sound it makes - the first piece fading out and the next
  fading in, added together with the fades' own curves - instead of one take's waveform up to the join and then a hard switch to the other. The
  crossfade is hatched, with its yellow / orange tint, so it is clear where it is. It is worked out on its own thread the first time a crossfade
  comes into view (zoomed in far enough for it to be 4 pixels wide or more); until then, for a moment, the old picture shows. The fades are drawn,
  not the pieces' volume changes (as the rest of the waveform shows the files as they are).

## 3.44.0
Built 9 November 2026 (the conversation for both programs), with Claude Fable.
- **The De-Hummer: a De-hum tab in Spectral Repair and in Noise mode (key H).** Draw a box round the hum - a stretch of room only is best, two seconds
  or more - and press H (or Find hums): every tone that never changes in the box is listed, loudest first - the mains (100 Hz), a buzz with its
  harmonics as ONE line ("Buzz at 30.18 Hz: 16 harmonics, 211 - 1751 Hz"), a row of evenly spaced tones high up (a power supply's whine), a whistle -
  each with how far it stands above the room, how far it wanders, a tick, and its pitch in a box to retype if it looks wrong (a buzz: its fundamental,
  and the harmonics follow; the exact pitch is measured near what you type). The faint ones (under 15 dB) start unticked. Add types a hum the finder
  missed. Soft <-> Hard: how much comes off (6 to 40 dB, shown) through a notch 1.5 to 4 Hz wide plus each tone's own wander. De-hum then takes the
  ticked hums out of the box's stretch of time on every track - each tone through its own narrow notch that follows the hum's level from moment to
  moment, so the room noise and the music beside it are untouched - fading in and out at the box's edges. Nothing changes outside the box. Spectral
  Repair: a fix like the others (Play, Undo, Write back); Noise mode: straight into the edit, and with no box the whole edit, after asking. Press H
  again afterwards to see what is left (the list shows the twelve loudest). A note held right through the box cannot be told from a hum: untick it.
  Checked on the user's 17 room and spot recordings (the 1440 Hz whistle, the 30.18 Hz buzz with harmonics 7 to 49, the mains at 100 Hz, and a
  decaying chord left alone), and in tests/core_test.cpp.
- Harmonics in Spectral Repair and Noise mode moved from H to **Shift+H**.
- Shared: `src/core/DeHum.h` (new: the finder and the remover), `src/core/AudioOps.h/.cpp` (`FixSpec::Kind::Dehum`, `FixSpec::hum`), and the ReTouch
  window itself (`src/ui/SpectralWindow.h`: the De-hum tab) - fermata:Live's Fixer gets the tab in its ReTouch window, and (0.7.0, its own change) a
  one-step "De-hum" in its fix list that finds and takes out the hums of the chosen part. fermata:Live needs its rebuild and a try of both. No file
  format changes.

## 3.43.0
Built 9 November 2026 (the conversation for both programs), with Claude Opus.
- **Transport keys in every mixer.** Right of the "Mixer name" box: |< (back to the start), << (back 5 s), Play / Stop, >> (forward 5 s) and >| (to
  the end), for the window the mixer plays: an edit's own mixer works its edit window (with loop, the guide's solo and the window's playhead exactly
  as that window's own keys); the processing mixer and the cue mixers work the take window that is playing, or the take window used last. They work
  with that window closed too (on its playhead in the project). The tooltips say which window; not while recording.
- **Send dials: double-click to type the level.** Double-click a send dial, or the number under it, and only the little box opens - type the level
  ("-6", "+2.5", "off") and press Enter. Ctrl + click is 0 dB now (as on the faders and pans; a double-click used to be 0 dB). A single click still
  opens the send's panel after a moment.
- **Change volume goes to +36 dB.** The right-click "Change volume..." boxes (from here to the next edit, between fades, between the 1/2 marks, and
  "Change this volume change") go up to +36 dB of extra gain (was +12 dB, and +30 between the marks). In the per-piece box the lower four-fifths of
  each fader work as before (-inf to +12 dB) and the top fifth goes on to +36; its All fader moves +/-36 dB. The trim window's Level faders still
  work in +/-12 dB, but widen to show a take that has been raised further, instead of stopping at +12.
- **The visual guide sizes on its own.** Click the guide's name box in the edit window (GUIDE, its S or the take's name): it lights up, and while it
  is selected Up / Down make the guide alone shorter / taller and , / . make its waveform smaller / bigger - the tracks are left as they are. From then
  on the guide keeps its own height and waveform size (while the window is open, as the tracks' heights). A click anywhere else ends the selection.
- **ReHarmoniSer: drag the time ruler to move along.** Zoomed in, drag the time ruler above the picture left or right to move through the audio
  (the picture follows the mouse, as the piano keys move the pitch). A click on the ruler still puts the playhead there; the playhead's white
  triangle still drags the playhead; with everything in view the whole ruler drags the playhead as before; double-click still shows it all.
- Shared: `src/core/Edit.h` - the most a piece's level (the trim window's Level) can be is +36 dB (was +24), the same number the volume boxes use
  (`kVolumeChangeMaxDb`). Nothing in the project file changes (it always kept up to +60 dB). fermata:Live only needs its normal rebuild.

## 3.42.0
Built 7-8 November 2026 (the conversation for both programs), with Claude Fable.
- **Edit versions: Edit 1, Edit 2, Edit 3 ...** Every edit is a version of itself, numbered from 1. When a version goes out to be listened to you
  **freeze** it - Mastering asks after it has made the listening copies ("Freeze" / "Not now"), or the **Freeze as Edit N** key above the edit's
  timeline does it any time; never by itself - and you carry on in the next number, starting from exactly what the frozen one holds. A frozen
  version keeps its pieces, fades, levels, overdubs, automation, markers, its listeners' comments and its mixer's settings; nothing you do after
  touches it. Each version can have a **subheading**: "The Lion - Edit 1", "The Lion - Edit 2 - More reverb", "The Lion - Edit 3 - composer's
  notes" (the box beside the version tabs; the edit window's title shows the full name). The listening copy carries the name too, and says which
  version it is, so the comments that come back from it go to that version.
- **One comments lane for each earlier version.** Above the timeline: "Edit 1 comments", "Edit 2 comments" ... each with the comments made on that
  version, shown where their music is now (a comment on a bar is still on that bar after the edit before it got shorter; one on music that is
  gone is drawn hollow, at its old time). Each lane is shown or hidden from its version's tab; a flag's colour is its writer's (one colour a
  person when the file gave none); click a flag to read the thread, tick it done, delete it or go there. Edit 1 has no lane (nothing has been
  listened to yet); Edit 3 has lanes for Edit 1 and Edit 2. Feedback > Import comments puts a file's comments on the version its listening copy
  was of; a file from before 3.42.0 (which does not say) goes to the version you are in.
- **The changes lane.** The **Changes...** key (or a version's tab) compares this version with a frozen one: that version's pieces are drawn on a
  line of their own, and under them a flag for every change made since - a piece trimmed ("starts 0.42 s later in the take"), a fade changed, a
  level changed, a piece replaced by a fix, a piece taken out or put in or moved, a gap opened or closed, an overdub moved or added or taken out,
  an automation lane changed - with a bar along the stretch it covers. Changes to pieces that touch are one flag. Click a flag: **Put back from
  Edit k** makes just that stretch as it was (the pieces, where they lie, the join fades; what comes after moves by the difference in length, as
  when a passage is replaced - Ctrl+Z undoes it), **Hear Edit k here** plays the frozen version from just before that spot (on its own timeline,
  through the edit's mixer as it is now), **Hear this version here**, **Go here**. A version's tab also offers: hear it from the same music as at
  the playhead; put back everything from it; put back its mixer settings; remove the last frozen version (its comments come back onto this one).
- **The mixer's Changes list.** In an edit's own mixer, the **Changes...** key beside the phase scope lists every setting that differs from the
  mixer as it was when a version was frozen - faders to 0.1 dB, input gain, pans, mutes, solos, outputs, VCA assignment, each send's level and
  switches, the low cut, polarity, each plug-in (added, taken out, changed, bypassed, or its settings changed), VCAs - each with its own **Put
  back** key, and one key for the whole mix. The version compared with is chosen at the top (the same choice as the changes lane).
- Shared: `src/core/Edit.h` (the versions in an edit), `src/core/Project.cpp` (saved in the edit's file, kept across undo, their files relinked
  and renamed with the rest), new `src/core/EditVersions.h` (freezing, comparing, putting back), `src/core/Feedback.h`, `src/core/ReviewPage.*`,
  `src/core/MasterExport.*` (the listening copy's name and version). Keys only added, contract still 3 (COMPATIBILITY.md). fermata:Live needs a
  rebuild and test: it carries the versions through when it saves a project and shows nothing of them.

## 3.41.0
Built 6 November 2026 (the conversation for both programs).
- **The ReHarmoniSer shows which take you hear at an edit point.** When the marked part crosses an edit point and the OUT STREAM and IN STREAM
  windows open, each one now has a translucent green layer over its picture, as strong as its own take is heard at every moment: full where that
  take plays alone, fading with its crossfade and gone where it has faded out - the incoming take's layer grows with its fade-in the same way. So
  across the crossfade you can see both, each as strong as it sounds, and the part of the outgoing take carried on past the edit point (which you
  do not hear) has no green. It shows the whole time, not only while playing. The picture itself is unchanged under it.
- **The edit window's visual guide stays where it is put.** Adding pieces to the edit moved it: put in at the start of an edit, every piece added
  after that pushed it along by that piece's length. Now nothing moves it but you (dragging it, or its menu's "to the start" / "to the
  playhead") - not adding pieces at the end, in the middle or at a place, and not the edit moving to begin at 0:00 or at "Leave space before
  the first edit".
- Shared: `src/core/Edit.h` (the guide is no longer moved with the timeline). fermata:Live needs a rebuild (it has no visual guide: its own
  behaviour is unchanged).

## 3.40.1
Built in the fermata:Live conversation, 6 November, with Claude Fable: a sweep of everything written since the 3.39.0 Part 2 sweep (the post-fader
slot, the Atmos export) and of what it touches. Three fixes, none of which a project without those features would meet:
- The Atmos export no longer refuses because of the Virtual Master's own file format (with the Virtual Master set to MP3 and no LAME installed it
  said "MP3 files need the free LAME encoder"; the Atmos files are WAV whatever the Virtual Master makes).
- A file that passes 4 GB is decided from the whole file's size - the ADM description is bigger than the margin allowed for with many buses - so
  such a file is RF64 as the profile requires rather than a RIFF file with an overflowing size field.
- A pasted mix (or an older snapshot) without a post-fader slot leaves the slot as it is, bypass included, as the other slots are left when a
  snapshot has fewer entries; only a revert or undo empties it.
- Shared: `src/core/MasterExport.cpp`, `src/core/AdmWriter.cpp`, `src/core/Project.cpp`. fermata:Live needs a rebuild (its own behaviour is unchanged).

## 3.40.0
Built in the fermata:Live conversation, 6 November (the post-fader slot with Claude Opus; fermata's own Dolby Atmos export with Claude Fable, which also
looked the post-fader slot over: see `docs/ATMOS-EXPORT.md`).
- **Dolby Atmos master files written by fermata itself: the Mastering window's new Atmos tab.** The same pieces as the Virtual Master (ticked, in its
  order, its names + " (Atmos)"), each written as one **ADM BWF** file - 24-bit, at the project's 48 (or 96) kHz, covering exactly the stretch the
  Virtual Master's stereo file covers, so the two line up to the sample as the delivery spec asks. **Tick the surround buses to write** (a reverb
  bus, a bed ...): every ticked bus goes into the file as its own **bed plus objects**, named after the bus, as the Dolby Atmos Composer builds a
  Composite - a 9.1.6 bus is a 7.1.2 bed plus the wides and the front and rear tops as fixed objects, a 7.1.4 bus a 7.1 bed plus four, a 5.1.4 bus
  a 5.1 bed plus four - so the Mastering Console can give a reverb bus and the dry sound different binaural settings. Each bus is taken as it leaves
  its own fader (what it is sent on to - the bus your speakers hear - is not in the file: the tab says so when that bus's fader is not at 0 dB or has
  plug-ins, and when a ticked bus feeds another ticked bus, which would put its sound in the file twice). The **LFE is low-passed** on export, at a
  frequency you set anywhere between 100 and 150 Hz (the delivery spec's range; 120 Hz to start with), with TPDF dither as the render is cut to 24
  bits. Files over 4 GB are written as RF64, as the profile requires. The files hold the audio and the ADM description (checked against a master that
  Dolby's tools wrote and Apple Music released); Dolby's own metadata block - the binaural render modes, the downmix and trims - and the loudness
  are the Fiedler Mastering Console's job: open the files there and let it write the delivery files. No Composer, Beam or real-time pass is needed;
  bounces leave the Atmos plug-ins out as before.
- **Post-fader slots** (**Project menu > Post-fader slots**): every audio track and bus gets one more insert slot, **under its fader** (just above
  its OUT / Main out row). It sits after the fader and the mute and before the output: the meters, the output, the post-fader sends and a bounce of
  the channel all take what comes out of it; pre-fader sends do not. **This is the place for a Dolby Atmos Beam** on a bus: the Composer then
  follows the bus's fader and its automation (a Beam in the inserts above the fader does not). The plug-in's delay is compensated like any other,
  its parameters can be automated ("Post-fader: ..." in a lane's menu), and linked strips (Shift + Alt) get it too. Switched off, the slots are
  hidden and anything in them is left out of the sound - it stays in its slot with all its settings, and fermata names it and asks first.
  - A track's post-fader slot works on its stereo signal (after its pan). A track's send or output into a surround bus is placed by the surround
    panner and leaves before it; so does a send that carries on when the channel is muted.
- Shared (the Atmos export): `src/core/AdmWriter.h / .cpp` (new: the bed / object layouts, the ADM description - axml and chna - and the ADM BWF file
  writer with its RF64 path; the LFE low-pass), `src/core/MasterExport.h / .cpp` (`makeAtmosSpec`, `atmosExportNotes`, `AtmosExportJob`),
  `src/core/MasterRender.h / .cpp` (the render batch can keep surround buses among its stems, at their full width), `src/core/MasterDef.h / .cpp`
  (the Atmos tab's settings, saved under "atmos" in the mastering settings - only once they differ from the defaults; the view can be 3),
  `cmake/SharedCore.cmake` (the new file). fermata:Live does not use the Mastering window; it needs a rebuild and a test.
- Shared (the post-fader slot): `src/core/Common.h` (`kPostSlot`, `kChanSlots`), `src/core/Mixer.h` (a strip's and a bus's slots, one more),
  `src/core/Project.h / .cpp` ("postFaderSlots" - only when on - and "postSlot" - only when it holds something - so older projects and an older
  fermata read and write as before), `src/core/AudioEngine.h / .cpp` (the slot after the fader; delay compensation for what is taken after it; a
  project without the switch is processed exactly as before), `src/core/Bounce.cpp`, `src/core/Playback.cpp` (its automation),
  `src/core/MasterRender.cpp` (a render made with the switch on is told apart). fermata:Live never switches it on; it needs a rebuild and a test.

## 3.39.0
Built in the fermata:Live conversation, 5-6 November (in two parts: see `docs/SURROUND.md`). fermata only: fermata:Live gets no surround.
- **Surround Int Buses and Ext Buses.** A bus can now be stereo (as every bus was) or **5.1, 7.1, 7.1.2, 5.1.4, 7.1.4, 9.1.4 or 9.1.6** - the
  surround and Dolby Atmos formats in use. Choose it when you add one (**+ Strip > Int Bus / Ext Bus**), in the Project Designer's new **Format**
  column, or later by right-clicking the bus's name plate (**Format**). The bus's coloured bar says so ("INT 9.1.6").
- **For the Dolby Atmos Composer's bus,** an Ext Bus can also be **7.1.4 + headphones** or **9.1.6 + headphones**: the Composer plays its speaker
  channels and then, with headphone monitoring on as well, a binaural pair - so its bus goes to one driver output per speaker ("Out 1-16") and to a
  headphone pair ("Phones").
- **The channels are in the Dolby order** - L R C LFE, the surrounds, the wides, then the tops front to back - on the bus, its meters, its driver
  outputs and its files. A plug-in on a surround bus is told the bus's speaker layout (as a VST3 speaker arrangement), so a 9.1.6 reverb (Seventh
  Heaven Professional, Spacelab) or a Dolby Atmos Beam recognises the bus as 9.1.6.
- **A surround bus has a meter for each channel** (its strip is wider for them), grouped front / surrounds / wides / tops.
- **Sending a mono or stereo track into a surround bus: a surround panner** on the send (click the send dial) - a top view of the room with the bus's
  speakers lit by how much they get; drag the sound front to back (and left to right), set its height, spread and centre. By default it follows the
  track's own pan from left to right, at the front, at ear level, so a stereo track lands on L and R and a spot mic where its pan puts it. The same
  panner for a strip whose output goes into a surround bus (the round button beside its output). A surround bus sent into a stereo one is folded down
  as Dolby's Lo/Ro does; into another surround format, channel for channel.
- **A surround Ext Bus is never a main output** ('Main', the talkback and the cue mixers that follow stay stereo).
- **A bounce of a surround bus is one multichannel file** (24-bit, or 32-bit float as before) with its channels in the Dolby order and its format in
  the name ("Piece - Verb (9.1.6).wav"). The Mastering window keeps to stereo buses (a Dolby Atmos master is the Composer's file).
- **Bounces leave out the Dolby Atmos Composer and its Beams** (and Spacelab, when a Composer is in the project): a bounce works on a copy of the
  project with plug-ins of its own, only one Composer can run on a computer, and a copy of a Beam would join your live Atmos mix while the bounce ran.
  The bounce window names what it left out. The Atmos file itself is written by the Composer while the piece plays through it: the mixer's new
  **Atmos pass** button (shown while a Composer is loaded) plays the edit you were last in from 3 s before its first sound to 10 s after its last, so
  the Composer sees the play position start before its in-point and pass its out-point, with the reverbs' tails. Space stops it.
- **Every plug-in is now told the position of the sound it is actually processing**: the transport's, less how late that sound is because of plug-ins
  before it (delay compensation). A Dolby Atmos Beam behind a reverb with latency stays in time with one that is not; the Composer, and Spacelab, rely on
  this ("latency compensated song position"). Plug-ins in a bounce are told it is an offline render (most do more when they may take their time).
- **A plug-in that will not take the bus's layout** runs in the nearest it will (its output in the bus's layout with stereo in, or on L and R only, the
  other channels passing it by): the slot's tooltip says so, and the log says what each plug-in on a surround bus runs in. For the Composer's bus
  ("9.1.6 + headphones") the plug-in is given an 18-channel layout and its channels by position - the manual says an unknown layout plays in the
  Composer's own channel order, which is fermata's. If the Composer will not take 18 channels it gets the speakers alone (no headphone pair).
- **The mixer warns** when two Composers are loaded, when the project is not at 48 or 96 kHz (all the Composer accepts), or when the Composer's mixer
  goes to no driver outputs (the engine runs that mixer whatever its outputs, so the Composer can monitor on its own).
- Shared: `src/core/Surround.h` (new: the formats, the panner, the fold-downs, the plug-in channel sets), `src/core/Mixer.h` (the insert slots' layout
  and play-position lateness, the send's panner, a surround bus's headphone pair and channel meters), `src/core/Project.h / .cpp` (the bus format saved
  as "format" - only when not stereo, so older projects and an older fermata read stereo; the panner as "surroundPan" / "outSurroundPan"; "hpFirst";
  render copies leave out the Atmos plug-ins), `src/core/AudioEngine.h / .cpp` (buses run at their width: sends through the panner or the fold-downs,
  delay compensation, outputs per speaker and the headphone pair, meters per channel; a stereo project is processed exactly as before),
  `src/core/Bounce.cpp` (multichannel files; offline mode told to the plug-ins), `src/core/HostTransport.h`, `src/core/Common.h`, `src/core/LowCut.h`,
  `src/core/MasterRender.cpp / MasterExport.cpp` (stereo buses only). fermata:Live keeps a project's bus formats when it saves and its own mixer is
  untouched (its main output is always stereo); it needs a rebuild and a test.

## 3.38.1
Built in the fermata:Live conversation, 5 November.
- **Noise mode asks before a De-click of the whole piece.** With nothing selected, D (or the De-click button) used to go straight through the whole piece on
  every track - a long job that cannot be stopped once it has started, so a D pressed by accident locked the window up for a long time. It now asks first:
  "De-click the whole piece?", with the piece's length and how many audio tracks it would go through. **De-click the whole piece** (on the left) starts
  it; **Cancel** (on the right), Enter or Esc does nothing, and no key starts it by habit - Space does nothing either. With a box or a Time selection drawn,
  De-click goes ahead as before.

## 3.38.0
Built in the fermata:Live conversation, 5 November.
- **After a fix, only the part of the sharp picture it changed is made again.** ReTouch, Gain, Denoise, De-click and Consonants, in Noise mode and in the
  ReTouch window (and its Undo, and Show before / Show fixed): the rest of the picture stays sharp, and only round the fix - the change itself and about a
  third of a second either side, the reach of the picture's analysis - shows the quick picture until it is made again. A 0.25 s fix on a 10 s page makes
  about a tenth of the picture again; on the test machine a ReTouch box in Noise mode re-made 17% of a 19 s page, in 1.4 s instead of 7.7 s.
- **Dragging the view along keeps the sharp picture of what stays in view.** Drag the time ruler (Noise mode, the ReTouch windows) or scroll the
  ReHarmoniSer sideways (Shift and the wheel): what was already in view moves with it, still sharp, and only the strip it uncovers is made. Moving 10 s of a
  20 s view makes half of it; a nudge, a few percent. Zooming still makes it all again.
- **Noise mode, while playing: a fix no longer throws away the next page's picture made ahead** when it does not reach that page (a fix on the page you
  are on, away from its very end), so the page still turns straight to the sharp picture.
- The parts are made from exactly the analysis points the whole picture has there (on one grid from the start of the audio, in whole pixels), so they
  join it without a seam - checked pixel for pixel against the whole picture. (The sharp picture now sits on whole pixels of the timeline: up to half a
  pixel from where it was, which nothing can see.)
- Fixed too: a sharp picture that was being made while a fix went in could be shown after it - the sound before the fix - until the view moved.
- Shared: `src/core/SpectralPicture.h` (the picture made in parts) and `src/ui/SpectralWindow.h` (the picture view keeps its sharp picture through
  fixes and drags; the ReTouch window redraws only round its fixes). fermata:Live's Fixer uses both: it needs a rebuild and test.

## 3.37.0
Built in the fermata:Live conversation, 5 November.
- **The spectral pictures and the ReTouch fixes are several times quicker, with the same results.** The sharp picture (Noise mode and the ReTouch windows), the
  quick picture under it, and ReTouch, Gain and Consonants now use a much faster FFT (the maths at the heart of each: pocketfft, already in fermata for the
  ReHarmoniSer and the denoiser). Timed on the test machine (one core): the sharp picture of a 19-second page 4.1 s -> 0.9 s, of a 2-second page 0.9 s -> 0.2 s;
  the quick picture of 22 s 0.32 s -> 0.18 s; ReTouch on a 1-second box 0.17 s -> 0.05 s; Gain 0.05 s -> 0.01 s. The fixed audio is bit for bit what it was;
  the pictures differ by less than 0.00002 dB (far too little to change a colour).
- **Every core it may use**: the sharp picture and the ReHarmoniSer stopped at 8 cores. They now use as many as ReTouch does - the cores not kept for the
  audio, less one for the windows, up to 16.
- **The ReHarmoniSer window has ReTouch's sharp picture.** It is made for exactly what is in view, at the size it is shown, every time you zoom or scroll:
  every bit of the sound is moved to the moment and the pitch it really belongs to, so notes are crisp lines and attacks sharp, where the old picture (made
  once for the whole audio, on a grid of at least 10 ms) was soft and went blocky when zoomed. The lines are softened by a pixel or two so they read at a
  glance, a little more low down where an attack would otherwise break into dots. The old picture shows for the moment it takes to make. The See mixer,
  Colour gain, Colour contrast, the colour wheel and Spectrogram (opacity) work on it as before; Detail chooses its window (Pitch longer, Time shorter).
  What you hear and every correction are unchanged. (The analysis also reduces the channels side by side now, not one after another.)
- The Linux check of the window code (`tools/syntax-check-ui.sh`) no longer reports the 16 "missing initializer" warnings - a list that leaves its last
  settings to start empty, as C++ means it to. Microsoft's compiler, which makes fermata, never reported them. No program code changed for this.
- Shared: `src/core/Dsp.h` and `src/core/DenoiseFft.cpp` (the fast FFT, `dsp::FastFFT`), `src/core/SpectralPicture.h` (its FFT, every core, and adding
  tracks up with their own levels for the ReHarmoniSer), `src/core/SpectralPyramid.h` and `src/core/SpectralRepair.h` (their FFT). fermata:Live's Fixer
  uses these - its ReTouch picture and fixes get quicker in the same way, with the same results: it needs a rebuild and test. `tools/syntax-check-ui.sh`
  (the warning above) checks both programs.

## 3.36.0
Built in the fermata:Live conversation, 5 November.
- **Consonants in Noise mode**, as in the ReTouch window - a fifth tab, **Consonants [C]**, so the consonant tidying can be done on the final pass without leaving Noise mode:
  - **Copy consonant**: draw the box round the consonant (from about 2 kHz up) and copy it - every track and every channel, as each microphone heard it, read as the edit plays (with the fixes already made here). Name it; it is kept with the project.
  - **Copy and remove**, for an early or late consonant: it is kept (as "moved") and taken out where it is.
  - **Paste here [P]**: click the time ruler where it should start (a click on the picture takes the box away), choose it in the list and press P. Each track gets its own part of it, across an edit point too.
  - **Level**, and **Nudge** with comma and full stop (1 ms; with Shift 5 ms): they change the consonant just pasted, which stays one fix (one Undo takes it off).
  - **Rename** and **Delete**. It is the same list as the ReTouch windows': a consonant copied in one can be pasted in the other.
  - Like Noise mode's other fixes, each goes into the edit at once, Undo takes it off and Write back to clip keeps it.
- **Noise mode turns the page straight to the sharp picture while it plays.** As soon as the page you are looking at has its sharp picture, the next page's is made
  in the background, so when the playhead turns the page the sharp picture is already there (it used to show the quick, blurry one for a second or so while it
  was made). A fix you make while it plays changes the audio, so the next page is made again once the page in view has its own new picture; if the page turns
  before it is ready, it carries on and appears as soon as it is done. Not with Loop (the page does not turn), and not when zoomed so far out that there is no
  sharp picture.
- Shared: `src/ui/SpectralWindow.h` - the picture can now be asked what the next page's sharp picture would need, take one made ahead, and say whether its own
  is showing (only Noise mode uses them). fermata:Live's Fixer uses this file: it needs a rebuild only.

## 3.35.1
Built in the fermata:Live conversation, 5 November.
- **iZotope RX: Overwrite Original File is what sends the audio back.** fermata has always watched the WAV files it sends to RX, and brings each one back when it is written. RX's Save (Ctrl+S) only keeps an RX document and never writes those files, so it never brought anything back; **File > Overwrite Original File** (Ctrl+Alt+S) writes them. fermata's instructions now say so (they told you to press Save), and the explanation shows once more the next time you open something in RX.
- **Files written one after another come back together**: Overwrite Original File in RX's Composite View writes every file of the view in a row, and fermata now waits until none is still being written, so they come into the edit as one step - one Ctrl+Z takes the whole pass out (until now each could come in on its own).
- **More times on the ruler** (edit and take windows): the labels are now every 2, 5, 10, 15 or 30 seconds, 1, 2, 5 minutes and so on - the shortest that keeps them apart - where they used to jump from every 10 seconds straight to every minute (and from every 5 minutes to every 10). A 6-minute edit across a wide screen now shows a time every 15 seconds instead of every minute. It is worked out in the window's own units, which Windows' display scaling scales together with the text, so it is the same on any screen.
- **The edit window's times have a line of their own**, above the edit points' numbers, which used to cover them wherever the edits were close together.
- Shared: `src/core/RxWatch.h` (files written one after another come back together) and `src/core/TimeFormat.h` (the ruler's steps); core_test checks both. fermata:Live uses neither: it needs a rebuild only.

## 3.35.0
Built in the fermata:Live conversation, 5 November. Snip and Glue in the edit window; a click in the ReTouch picture also clears the selection; the ReTouch window shared with fermata:Live's Fixer.
- **Glue: a snip taken away as though it had never been made.** Beside the Trim window button (now a T with a needle and thread) are two new buttons: **Snip** (scissors - the same as F1) and **Glue** (a glue pot). Press Glue, or **F3**, for glue mode: every snip lights up in yellow and the pointer is the glue pot; click a snip - its "sn" flag or its crossfade - and its two sides become one piece again, the take playing straight on. A moment you rolled out of it in the Trim window comes back (and one played twice goes), and everything after it moves with it, so the next edit point stays exactly as it is. The volume changes and the fades either side are kept. Press Glue, F3 or Esc to leave glue mode. Or right-click a snip (its flag or its crossfade): **Remove snip**. Undo brings the snip back. A snip whose two sides no longer play the same audio (an offline fix was made on one of them) is not glued, and it says why.
- **A click in the ReTouch picture takes the selection away** as well as putting the playhead there (Noise mode, the ReTouch window, and fermata:Live's Fixer). A Shift or Alt click keeps it (they build a selection), and so does a click on the time ruler.
- **The ReTouch window is shared with fermata:Live.** The window (the picture, Rectangle / Time / Brush, feathering, harmonics, ReTouch, Gain, De-click, Denoise, Consonants) moved into a file of its own that fermata:Live's Fixer opens too (`src/ui/SpectralWindow.h`, now listed as shared in `COMPATIBILITY.md`). In fermata it opens, works and writes back as in 3.34.0 (with the click above).
- Shared: `src/core/Takes.h` - a fix version made by fermata:Live's Fixer that answers no flag (or is a first attempt) was put into the project pointing at a flag, and an earlier attempt, that never existed: a new id with no value is a random one in JUCE, not "none". They now start as none. (fermata's review of the versions is still to be built, so nothing in fermata used them yet.) `tests/compat_test.cpp` checks it.
- Shared: `src/ui/SpectralWindow.h` - fermata's ReTouch window, shared with fermata:Live 0.4.0 (above).
- Shared: `src/core/Edit.h` - `EditDef::glueSnip` (the glue, above); core_test checks it. `src/ui/Uikit.h` - the Snip and Glue pictures, and the Trim picture without its scissors (fermata:Live draws none of these).

## 3.34.0
Built in the fermata:Live conversation, 5 November. Noise mode and the ReTouch window:
- **Feathering, for every tool** (the Feather button under Spectrogram settings, beside the selection tools): how far beyond your selection the fix fades in and out, **in time** (up to 1 second) and **in pitch** (up to two octaves), instead of stopping at its edge. It works with the Rectangle, Time and Brush selections and with harmonics, for ReTouch (all three methods), Gain and Denoise. The picture shows it: your selection's edge solid, the feathering shaded less and less, and a dotted line where it ends. The button says what is set ("Feather: 200 ms, 2 st"); Off in its panel (or double-click a slider) takes it away. It is remembered.
- A box round a click is still mended exactly as before (feathering does not touch it), and De-click works on the time as always.

## 3.33.0
Built in the fermata:Live conversation, 5 November. Noise mode and the ReTouch window:
- **The picture is the edit as you hear it.** It was made from the pieces butted straight together, so every edit point showed a full-height line: a "click" that was never heard. Now the picture is made with the edit's own cross-fades and piece volumes, exactly as it plays, and so are the room tone learned from marks 1 - 2 and a consonant copied in the ReTouch window. (The fixes always worked on the pieces' own files: they were never fooled.)
- **Harmonics** (key H, on the ReTouch tab): draw a box round a note's lowest line and press Harmonics - a box goes on each of its harmonics (the fundamental is the 1st): 1 to 10 to start with; - and + for fewer or more, or press Harmonics and drag up to add them as you go (down: fewer). There is no limit but the top of the picture.
  - fermata measures the note's exact pitch inside your box (the fundamental and its note name are shown), so the boxes sit on the lines even when your box is not quite centred.
  - **My box is the 1st (fundamental) / 2nd / 3rd / 4th harmonic**: if the noise can still be heard, try the next one - the fundamental and the harmonics below your box are then taken too.
  - **Spread**: 0 = the harmonics exactly 2, 3, 4 ... times the fundamental. Up: each one a little sharper the higher it is, as a piano's are; down: flatter. (The number is how many cents the 10th harmonic moves.)
  - **Thinning**: 100 % (the standard) = every box as wide in Hz as yours, so the high harmonics get the same few Hz either side as the one you drew and keep clear of their neighbours; lower = wider as they go up. Whatever the setting, no box reaches more than 45 % of the way to the next harmonic.
  - The boxes are numbered and are ordinary parts of the selection: Alt + drag takes any of them out (every other one, only the odd ones ...). Your own box is outlined dashed: move or resize it and the harmonics follow.
- **Selection tools**, under Spectrogram settings: **Rectangle** (key S) - a box of any shape, as always; **Time** (key T) - a stretch of time with every pitch in it, from the bottom to the top (half the sample rate); **Brush** (key B) - paint the selection (Size beside it; [ and ] make it smaller and larger). Shift adds and Alt takes out with all three.
- **A click without a drag moves the playhead** to where you click (and keeps the selection). A drag draws or paints, and the playhead stays where it is.
- **L, C and R** beside Before <-> After (Side, for a stray consonant), in all three ReTouch methods: only the sound before the box (0 %), both (50 %), only after it (100 %). Keys: Z, \ and X.
- **Minutes and seconds from 60 s** on the time ruler and in the read-outs (3:47.0 instead of 227.0 s).
- **Fixed: a part taken out with Alt + drag closed up again** as soon as the mouse was let go (since 3.30.1).
- Shared: a fix can now be given a painted shape instead of a box (`src/core/AudioOps.h / .cpp`: the fix is made on the shape's box, then only the part under the shape is kept; a fix with a box works exactly as before). fermata:Live does not use it, but is built from the same core: it needs a rebuild and test.
- Not yet: feathering (next).

## 3.32.0
Built in the fermata:Live conversation, 5 November.
- **The automation lanes are easy to tell apart, also on a wide screen.** With Automation showing in the edit window:
  - **Each lane is washed in its track's colour** right across the timeline, so the colour of the track's name carries on to the far end (the audio tracks blue, the buses violet, or whatever colour you gave them).
  - **A line under every lane**, the whole width of the timeline. Where one track ends and the next begins the line is stronger; between a track's own lanes (Fader and Pan, say) it is lighter.
  - **The lane under the mouse is lit**, and so is its name on the left (a yellow frame), so before you click you can see which lane you are about to draw in.
  - **The lane's name is written again at the right-hand edge** of the screen (for example "Spots · Fader"), so you need not look back to the left. It moves with the window and the scrolling, and steps out of the way when the rows are made very short.
  - **The dashed line in a lane with nothing written yet is brighter.**
- Only how the edit window is drawn changes: nothing in the sound, the mixer or the project file.

## 3.31.0
Built in the fermata:Live conversation, from your notes of 4 and 5 November.
- **fermata never changes the audio device by itself.** Until now the audio library did: when the device in use dropped out of its driver's list (an interface pulled out, Windows rearranging its sound devices as something is plugged in), it closed it and opened another one - the saved one or Windows' default - with nobody asked. Now:
  - **A new interface or driver** found while fermata is open asks: **Keep using** the one in use, **Change to** the new one (playback stops first), or **Choose in Audio settings**. During a recording nothing is asked: the question comes as soon as the take has stopped. (An interface brings several devices at once; they are asked about together, a second and a half after the first.)
  - **The device in use gone**: fermata says so and opens no other device. When it comes back, fermata opens the same device again by itself (after the take, if one was recording).
  - **At start-up**, if the device you used last is not there, fermata no longer opens Windows' default in its place: it says so, and opens yours as soon as it is plugged in or switched on.
- **A polarity key (Ø) on the mixer strips**, beside LC, on every audio track and Int Bus: click it to invert every channel of the strip (after the low cut, before the inserts; the change is ramped over a few milliseconds, so it does not click). Lit orange while on; saved with the mixer; copied, pasted and undone like the rest of a strip. The LC read-out beside the key has made room for it: the low cut's setting is now in the LC key's tooltip (and in its panel, as before: hold the key, or right-click it). It is the mixer's own polarity; the preamp's (Preamps window) is the hardware's.
- **The Avid S1:**
  - **User 3 (the "meter" key along the bottom) puts the preamp gains on the faders** - the motor faders then set each track's preamp gain and the dials the levels - and pressed again gives the faders back their levels. The S1's display says which for a moment. The S1's top-row keys (Inserts, Flip and the rest, apart from Bank and Nudge) never reach fermata - EuControl keeps them - so this is on User 3; the meter bridge is still Ctrl+B. Learn can move it to any other key.
  - **The setup in the Mixer controller window** now has the step that was missing: adding fermata to EuControl's **Applications** list (without it the S1 lamp is green but the S1 does nothing), and to choose "Euphonix EuMidi1".
  - **With no port chosen, fermata takes "Euphonix EuMidi1"** - the lowest-numbered EuControl port - not the first Windows lists (it took "Euphonix EuMidi11", which EuControl does not use for the S1).
  - **The MIDI monitor can be seen again** on a 1080-line screen: the setup text takes only the room it needs, and the other keys sit in two columns when the window is wide enough.
- Shared: the strips' polarity (`src/core/Mixer.h`, `src/core/AudioEngine.cpp`, saved as "polarity" by `src/core/Project.cpp` only when on - older projects read as off). fermata:Live 0.3.2 has the same key in its mixer. Also shared now, unchanged: `src/ui/ClosingLog.h` (fermata's closing log and closing safety net, used by fermata:Live 0.3.1).

## 3.30.2
fermata now lives in a new repository together with its new companion, fermata:Live (the live-concert recorder). Both programs are built from one shared core, so they always open each other's projects. **Nothing changes in how fermata works**: its code is the same as 3.30.1, built with the same settings.
- **One build, two programs.** Every GitHub build now makes `Fermata.exe` (the download "Fermata-windows", as before) and `fermata-Live.exe` (a second download, "fermata-Live-windows").
- **A compatibility check** runs with every GitHub build. It confirms that the two programs still agree on the project file, the sample rates and the code they share. If it fails, the build shows a red cross.
- The old repository is left exactly as it was. The new one leaves out the stray copies of old files that had collected at its top (a `Fermata-3.5.0-...` folder, loose copies of five source files, an old core test and an old copy of the development notes). None of them was used by the build.

## 3.30.1
The fourth code sweep: the code written since 3.27.1 (versions 3.28.0 to 3.30.0) read again by three reviewers, every finding verified and fixed. What it found:
- **De-click over a selection with parts stacked in pitch** (a hole cut out of a box, a band taken out, two Shift boxes over one stretch) de-clicked the same stretch once per part, on the already mended sound, and in Noise mode a digital dropout found there was put back twice. De-click now works once per stretch of time the selection covers.
- **A sliver left by a cut-out** was treated as "a box round a click" (it looked for lost samples instead of repairing). Whether the shape is a click box is now decided from the whole shape drawn.
- **A shape with a corner cut out had a seam in time** where the two parts met: each part fades in and out at its ends, so the fix dipped for a moment inside one shape. The parts are now as long in time as they can be, so the seam lies in pitch, where the tools are feathered anyway.
- **Invisible boxes.** A box dragged wholly under a take-out, or a take-out that took nothing, stayed in the selection as a ghost that could still be grabbed and moved; and dragging a box until the selection emptied left the window believing a box was selected (R then ran a ReTouch over the whole area). Both put right; a plain drag clears the old shape at once again, "Selected: N boxes" counts the boxes drawn, and the fix counts ("3 fixes made", "Fix 3 done") count fixes, not the parts of one.
- **Running out of memory while a fix runs on several cores ended the program** (it used to be a message). It is a message again ("Not enough memory for this fix..."), and the number of cores used is also kept within half the machine's memory for a long area.
- **Display Organiser:** "Save as..." after moving the windows by hand offered "My layout" as the name instead of the layout loaded; a layout composed for windows that are closed was thrown away by "Save as..." when two other windows were open; a take or edit window beside a mixer that needs more room than its part could be squeezed to a pixel wide (now at least 160 x 100).
- **Import:** the import window opened with "Use the existing audio tracks" (or "One set of tracks") ticked but the summary described the plain plan until a box was clicked.

## 3.30.0
- **ReTouch, Gain, De-click and Denoise on every core.** The tracks of a fix used to be processed one after another on a single core. They now run side by side: as many at once as the machine has processors to spare, after the cores kept for the audio engine and one for the windows (a 12-core PC with 6 cores reserved does 11 tracks of a box at once; a 4-core laptop does 3). It scales itself to whatever PC Fermata is on, nothing to set. The same for the files when a fix is written back, in Spectral Repair and in Noise mode. The sound is exactly as before, only sooner.

## 3.29.0
- **Spectral Repair and Noise mode: a selection of several boxes.** Hold **Shift** and draw: each box is added to the selection. Hold **Alt** and draw: the part you draw over is taken out of it (a corner cut out of a box, a hole in the middle; where nothing is selected nothing happens). The selection is drawn as one shape. ReTouch, Gain, De-click and Denoise work on the whole selection at once, each rectangle of it on its own with the same settings, as one fix (one Undo). Room tone [L] learns from every stretch of time the selection covers. A box is still moved by dragging inside it and resized by its sides; a plain drag outside starts afresh, a double-click clears everything. The status line says "Selected: 3 boxes, ...".
- **Denoise: a noise that is only there under the music.** A car outside during the quiet passages, say: no clean stretch of it to learn from, and Room tone would have learned the notes too, so Denoise ate the music. New on the Denoise tab: **"The box has music in it: learn the room tone from its quietest moments"**. At every pitch the box's quietest moments (between and under the notes) are taken as the noise, so the notes drop out of the room tone. Draw a box over a few seconds of the noisy passage (longer is better; Shift adds more), tick it, press L, then draw the box to denoise and press N, with a modest Amount. (A note that never stops during the box stays in the room tone: there are no quiet moments at its pitch.)
- **Gain without the pop-up.** The Gain tab now has its slider in the panel. Set it once (it is remembered), draw a box and press G (or the Gain button): the gain is applied at once, and G again for the next box. The pop-up with its Apply button is gone. In Spectral Repair and in Noise mode.

## 3.28.1
- **Display Organiser: windows that cannot be as small as their part.** An edit's mixer cannot be narrower than its top bar (about 1100 pixels), so "Edit beside mixer" on a 2560-wide screen gave it a part too narrow for it; Windows then widened it from its left edge and the extra went off the right of the screen with its close box. Arrange now allows for each window's smallest size: such a window keeps its right (or bottom) edge where its part ends and the neighbour is made narrower (or shorter) to leave it room; everything stays on the screen. The status line says which windows needed more than their part.
- **Display Organiser: "Save as..." saves what is on the screen.** "Save as..." saved the picture, not the windows as you had moved them by hand (so the saved layout came back as the built-in one). When the windows on the screen are not where the picture has them, "Save as..." now reads the screen into the picture first and says so. "Read from screen" leaves out a window hidden under the others (the main window behind an edit window and a mixer that fill the screen used to be read as a third window and spoil the shape), and measures the windows against the same area below the menu bar that Arrange uses, so a layout read from the screen comes back exactly as it was.
- **Import: "Use the existing audio tracks".** A new tick box in the import window (shown when the project has audio tracks): the files go on the project's tracks in order - the first file of each take on the first track, the second on the second, a stereo file on the next stereo track - whatever the files are called, and the tracks keep their names. Only when there are more files than tracks are new tracks added for the rest. For mixing one piece after another, each a multitrack recorded with the same microphones: import each piece into its own edit window and they all share the one set of tracks (each piece used to make its own set). Remembered for the next import; it and "One set of tracks" cannot both be ticked.

## 3.28.0
- **Rename a bus from the mixer.** Double-click the name at the bottom of an Int Bus or Ext Bus strip: a box opens with the name selected. Type the new one and press Enter (or click elsewhere) to keep it, Esc to go back. It is the same name as in the Project Designer, so every window shows the new one, and Ctrl+Z puts the old one back. Not while recording (the Project Designer is locked then too). A single click on the name still picks the strip's colour, a moment later (so a double-click does not open the colour picker first); the coloured bar at the top still opens it at once.
- **Spectral Repair and Noise mode: the box.** Grabbing a side of a box drawn from the top down flattened it to a line (its pitch range became one frequency, "72 - 72 Hz") before the side had even moved: a side now changes only that side, a corner only its two sides, whichever way the box was drawn. **Drag inside the box to move it** (the pointer is a four-way arrow there): it keeps its size and stops at the start and end of the sound and at the top and bottom of the pitch range. A click inside the box no longer throws it away (double-click still clears it; drag outside it for a new one).
- **The frequency under the mouse.** Over the spectrogram, a yellow tag on the pitch scale shows the frequency at the mouse's height, and the line under the picture the exact frequency, the nearest note at the pitch pipe's A (A4, "C6 +2 cents") and the time. It follows while a box is drawn or moved.

## 3.27.1
The third code sweep: every file of the program read again, old and new, looking for the things no feature test sees. Nothing you can see has changed on purpose, except where something was wrong. What it found and fixed:
- **Recording.** A disk overrun could, with unlucky timing, leave one track's disk writer standing still for the rest of the take: every later block was counted lost, and the audio still in its buffer was thrown away at Stop. The writer now always carries on after an overrun. A file that refuses the last of a take while it is being finished (the drive full, or gone) is now said and marked the way it is during the take. The second drive's copies of the last take are finished before Fermata closes (quitting straight after Stop used to cut them off). The take being recorded can no longer be renamed or removed from its window until Stop (removing it left the recording belonging to no take).
- **Renaming a take.** Every edit piece and guide made from that take now follows its renamed files (they used to point at the old names, and the edit refused to play or played silence). Two tracks with the same name get " (2)" as the recorder names them. An undo never points a piece at a file that is gone any more.
- **Pieces out in RX / Melodyne / Export for Processing.** Placing a take with 4 (or Shift+4, or Find other versions' "Use this one") inside such a piece used to end its wait without a word, so the save never came back: both halves now keep waiting. A Fermata fix on such a piece is refused until it is back (a save would have landed on the fixed file). A fixed part of a piece that came back no longer follows later saves of that file (they replaced the fix and shifted the audio). A save that cannot go in (a track was removed from the edit meanwhile) is now said. Removing a track from an edit keeps a piece waiting for the other tracks' files. The copy of a save is checked body against header. Files that came back are followed every five seconds instead of every second once nothing is out.
- **ReTouch / Pitch previews.** A preview being tried out in a two-stream ReTouch window could be written into the project by an automatic save, and by Save, Save and quit, Close project or Open project with the window open (then it was permanent). The automatic save now waits for it, and Save / Quit / Close / Open say "write it back or close it first". Undo fix after a two-stream fix now checks the right edit (it either refused or put the whole edit back).
- **Mixers.** Paste mix, Undo last copy and the quit box's revert of a mixer replaced plug-ins while their windows were still open (a crash). A plug-in added into an empty slot since the mixer was kept now goes when the mixer is reverted (it used to stay). The "+" send menu, the + Strip menu, a bus's balance box, the stage mixer's boxes, the Delete mixer box and a plug-in drag across windows no longer hold a strip that a rebuild may have deleted. A mixer idle no longer redraws every strip three times a second.
- **Mastering.** A render whose finished file could not be moved into its slot (a file there open in another program) used to pass the OLD render off as the new one and say nothing: it is an error now. A plug-in on a piece's own mixer that failed to start in the render copy was left out of the master without a word (only the processing mixer was checked): every mixer the render goes through is checked. An edit changed while its preview rendered was stamped "up to date" afterwards: the render now stays "out of date" unless only a plug-in's self-changing data differed. A cancelled or failed DDP left a half DDP folder after deleting the previous good one: the set is built beside the folder and moved in only when whole (the zip too). Renders of edits deleted since are removed from the Mastering renders folder (it only grew). The renders list is no longer rewritten (with a flush to disk) on every look. A listening-copy page that fails while written is deleted rather than left half written. Cancel during a bounce's normalise pass no longer waits for the whole pass.
- **Files from outside.** A damaged WAV header saying thousands of channels made the reader loop for ever (the import, the waveforms or playback hung), one saying 65535 channels ended the program; a damaged AIFF saying 0 bits divided by zero: all are refused. Numbers in a damaged project or mixer file (1e400, "nan") are kept finite before they reach a fader, a pan, a send or an automation point. The fingerprint cache refuses a file with a nonsense frame rate. Positions in an AAF are clamped. A cancelled import closes its files before deleting them (Windows refused the delete, so half-written take files were left behind).
- **Quitting.** The Audio settings window, if open, was destroyed after the audio device manager it watches (a crash or a hang at quit). A command line sent to a linked program lost its end when a path held an emoji or a rare character.
- **Playback.** Play waited (up to 15 s on a struggling drive) for the last take's files to be closed even when it did not use them: only a play that uses them waits. A control whose lane lost its points was put back even while ANOTHER edit's automation (or a disc preview) drove the same control, for a one-block blip: it now waits until that play stops. A stereo join and a relink no longer list every window (and every mixer) as "changed" at quit, and unticking one there can no longer undo the join's strip settings or put missing paths back. Ctrl+Z now puts a take window's bars-in-the-piece number back.
- **Snappiness.** While a take records, the whole growing take was drawn 30 times a second (14,400 columns for a 20-minute take, per track): only what is on the screen is, and only the growing end is repainted. The edit window drew every edit-point flag on every playhead frame. The take and edit windows' name columns repainted 30 / 10 times a second with nothing happening. With more than 80 files in view at the closest zoom, every repaint re-read every file. The 20 Hz look at automated controls built a text key for every lane of every edit every tick. Every take window asked the drive for its free space five times a second.

## 3.27.0
- **Undo puts an automated control back.** When a lane gets its first point, Fermata now remembers where its control was - a fader, gain, pan, send, plug-in setting or VCA. When the lane has no points any more - deleted, or taken away by Ctrl+Z - the control goes straight back there (while the edit plays too, the moment the automation lets go of it). Before, it stayed at the last level the automation gave it. Ctrl+Y brings the points back, and the automation takes over again. Remembered with the project. (For automation made before this version, the level remembered is where the control was when 3.27.0 first opened the project.)
- **Compressed waveforms (the picture only).** A new button beside the rainbow WaveColour button in the take and edit windows, and right of Reset crossfade in the Trim window. Lit: quiet passages are drawn much bigger and loud ones a little smaller, like a compressor on the picture - never on the sound - so music that swings from fff to ppp shows both. Click: on / off. Right-click: **Light**, **Medium** (the first time) or **Strong**: something 40 dB down is drawn at about 1/16, 1/6 or 1/3 of the height instead of 1/100; full level stays full height. Works with WaveColour and with the . / , waveform size keys, also on a take while it records. One setting for the three windows, remembered on this computer.

## 3.26.0
- **Automation you can hear while it plays.** While an edit plays, a point you draw, drag or delete in its automation (or that Ctrl+Z brings back) is heard straight away, and the mixer's fader moves with it. Before, the lanes were read once, when the play started, so a change was heard only after stopping and starting again. It works for every lane - fader, gain, pan, sends, plug-in settings, VCAs - with no gap or click. (Grabbing the mixer fader itself on an automated track still does nothing while it plays: the automation wins.)
- **Stems from the Virtual Master.** A new **Stems** row on the Virtual Master tab: tick any Int or Ext buses (all but the one the master is rendered from) and each one is exported too, as its own stereo file for every piece, in a **Stems** folder inside the export folder ("01 - Kyrie - Strings.wav"). They are rendered in the same pass as the master and get the master's gain - the peak setting or the loudness target, per album or per track - so they keep its balance (they add up to the master as long as the master bus has no plug-ins or fader move of its own), in the master's format, sample rate, bit depth and dither. A bus that goes to no outputs works too. A stem that would go over 0 dB is named at the end. The stems' working copies are not kept (the masters' still are), so an export with stems always renders the pieces again. The DDP and Listening copy tabs have no stems.
- **Export complete.** When an export from the Mastering window finishes, a box says so: how many files (and stems), the folder, the loudest peak and any clipped stems, with **Show the files** and **OK**. If it stops with a problem, the box says why.
- **Mixer: taller faders, by dragging.** A line runs across the mixer above the pans (a grip in the middle of every strip). Drag it up and every fader grows: the inputs, LC, inserts and sends above the line keep their size but are covered, and a scroll bar appears at the right of the window to scroll them - all the strips together, so the rows stay lined up. The mouse wheel over them scrolls them too (Shift + wheel, or the wheel anywhere else, still moves the strips left and right). Drag it down for shorter faders, or double-click it for the normal size. Remembered on this computer, for every mixer. A window with room to spare still gives it to the faders (everything above the line in sight). In a short window the section above the line now scrolls and the faders keep their size (before, the faders shrank to their smallest and then the whole mixer scrolled).
- **Mixer: less empty space.** With no send dial on any strip, the empty sends box is gone. "+ send to track" is a small **+** at the right of the SENDS title instead of a row of its own on every strip. With no stereo track in the mixer, the inputs and the pans take one row each instead of two (with a stereo track they stay at two, so that everything lines up). An Ext Bus's output box reads "Out 1-2" (its title is left out when there is only one input row).

## 3.25.0
- **Drag marks 1 and 2 to change the marked part.** In the edit window, put the mouse on the line of mark 1 or mark 2 - on a piece or on its banner, not on the ruler - and a left-right arrow shows: drag it and only that mark moves (it snaps to the start or end of a piece and never goes past the other mark). In a take window the same works on the line over the take's tracks, as well as on the Mark 1 / Mark 2 flag at the top, as before. The playhead stays where it is.
- **The tracks you marked stay marked.** If marks 1 - 2 are on only some tracks (made with Ctrl + Alt + drag), dragging a mark changes only the time: the same tracks stay marked.
- **Ctrl + Alt + click picks the tracks.** With marks 1 - 2 set, hold Ctrl + Alt and click a track inside them (a click, not a drag): only that track is marked. Ctrl + Alt + click more tracks to add them; Ctrl + Alt + click a marked track to take it out again (when the last one goes, every track is marked again). So for a whole piece on some tracks: click the piece, press P, then Ctrl + Alt + click the tracks you want. In a take window: click the take, P, then the same.
- **P now marks every track.** P puts marks 1 and 2 round the selected piece on every track (in the edit window it used to keep the tracks of an earlier Ctrl + Alt selection; the take window's P already did this).

## 3.24.0
- **Export for Processing is now a menu, with your editing programs in it.** In the edit window the Export for Processing button opens a menu: **Create files to edit** (exactly as before: the files go to Processing Media and you re-link them with a right-click when they are done), then **Open in ...** for each program you have linked (iZotope RX, Melodyne or any other), then **Add a program...** and **Remove a program**. The list is kept on this computer, for every project.
- **Open in a program** works as Edit in RX did in 3.22.0, for any program: the marked part opens there with 2 seconds extra each side and markers where it starts and ends, the part shows as a hatched "In RX 1" / "In Melodyne 1" block and plays as it was, and each file saved there comes back into the edit by itself (only the marked part is replaced; Ctrl+Z takes it out). From RX: Save (Ctrl+S). From Melodyne: File > Replace Audio (Melodyne's own Save only keeps a Melodyne document). Files made with Create files to edit are never brought back by themselves: they wait for you to re-link them.
- **The Edit in RX button is gone** - it is "Open in iZotope RX" in the menu now.
- **The first time this version starts** it offers to link the editing programs it finds (RX in Program Files > iZotope, Melodyne in Program Files > Celemony), or to choose one, or Skip. Project > Programs for Export for Processing lists them and adds or removes one.
- **Right-click an "In ..." block:** bring in what the program has saved now, open it there again, **Show the files** (if a program opens without them, drag them in from there), or Cancel and keep the original audio.
- (The take window's Export for Processing button still only creates files, as before.)

## 3.23.0
- **Make a stereo track from two mono tracks.** In a take window, select the two track names (click one, Ctrl + click the other), right-click one of them and choose "Make a stereo track from these two tracks...". Choose which is the left channel and give the stereo track a name (a pair named "... L" / "... R" is named for you). Fermata writes one new stereo file per take that uses the two tracks, in every take window - an exact copy of the samples (24-bit stays 24-bit, float stays float); a take with audio on only one of the two gets silence on the other side. The pieces of edits made from those takes play the stereo track from the same place, with their fades and volume changes (a volume change that differed between the two becomes their average); a repaired or corrected piece gets a stereo file of its own. The stereo track takes the left track's place, colour and spot-mic role and both tracks' inputs, and its mixer strips start with the left track's fader, output and sends (plug-ins are not carried over). The two mono tracks are then removed from the project; their files stay on the disk, untouched. It asks first, because it cannot be undone with Ctrl + Z. If part of either track is waiting for corrected audio or is out in RX, bring it back or cancel it first.
- **The time ruler, zoomed far out.** In the take and edit windows the times along the top no longer run into each other when you zoom right out: past 5 minutes the labelled lines step on to 10, 15 and 30 minutes, then 1, 2, 3, 6 and 12 hours, always at least a label's width apart, and the faint lines between them thin out too (they had become a grey wash). Closer in nothing has changed.
- **The mixer's SENDS no longer double the fader.** A strip no longer shows a send dial for the place its fader already sends to: with the output set to Main (the default), there is no dial for the main Ext Bus. Set the output to an Int Bus or another Ext Bus and the main Ext Bus dial comes back, at the top of the sends, and the bus the fader now feeds loses its dial. The same on Int Bus strips. With the output switched off, every dial is there. A send to the fader's own place that is already turned up (in an older project) stays in sight, with a note in its tooltip, so it can be turned off.

## 3.22.0
- **Edit in RX.** A new button in the edit window, next to Export for Processing (a spectrogram with a gold wand). Mark the part with 1 and 2 (Ctrl + Alt + drag for only some tracks), press the button, and iZotope RX opens with one tab per track: the marked part with 2 seconds extra each side, and markers where the part starts and ends. RX runs as its own program in its own window; if it is already open, the tabs go into it. In the edit the part becomes a hatched "In RX" block and plays as it was.
- **Saving in RX brings it back by itself.** Press Save (Ctrl+S) on a tab in RX and, a second or two later, that track's part comes back into the edit: only the marked part is replaced (the extra either side is only used under the short crossfades), and Ctrl+Z takes it out again. Each track comes back as it is saved; the others stay hatched until theirs are. Saving again later brings the new version in (another Ctrl+Z step). A file whose length, channels or sample rate was changed in RX is turned down with a message, and the edit keeps what it had. A save made while Fermata was closed is noticed when the project is opened.
- **With an edit point between the marks** you are asked, as with Export for Processing, whether to send the OUT stream, the IN stream or both (each its own set of tabs).
- **Right-click an "In RX" block:** bring in what RX has saved now, open it in RX again (if you closed the tabs), or Cancel to keep the original audio.
- **Where RX is.** The first time this version starts it asks where iZotope RX is installed, offering the one it finds in Program Files > iZotope (Skip is fine). Project > iZotope RX location changes it, and the button asks if it does not know yet. The files go to Processing Media, in a folder "RX 1", "RX 2" ...; each save Fermata brings in is kept as its own copy next to it ("... (saved 1).wav"), so RX can go on saving over its file.
- The button's picture is Fermata's own drawing, not iZotope's logo.

## 3.21.1
- **Quitting no longer lists mixers you have not touched.** The quit box (3.19.0) listed every edit's mixer as changed. It compared each plug-in's saved data, which many plug-ins rewrite on their own (meters, analysis, a time stamp), and the faders and plug-in settings that an edit's automation moves when it plays. A mixer now counts as changed only when something a person sets is different: a fader, gain, pan, mute, solo, routing, send, low cut or VCA, or a plug-in added, removed, bypassed or with a setting changed. What automation drives is left out, and so is a strip a new track brings to every mixer. (A plug-in setting kept only in its own data and not offered as a parameter - a reverb's impulse file, say - is not seen.)

## 3.21.0
- **N: the end bar, quickly.** In a take window, N opens a small box with just the **OUT Bar** of the take being recorded - or, when nothing is recording, of the take recorded last - already filled in and selected. Type the bar the take really ended in and press Enter (Esc cancels). For a take abandoned early: the bars set at its start stay, only the end changes. Like the B box it stops nothing. A take with no bars yet gets the full IN / OUT box instead.
- **V: the same bars as the take before.** While recording, V gives the take being recorded the IN and OUT Bar of the take before it in that window, at once - no box, no message; the take's waveform box shows the bars. (Only when there is nothing to copy - not recording, no earlier take, or it has no bars - does a short line in the status bar say so.)

## 3.20.0
- **Trim window: a scroll bar under the waveforms.** At any zoom you can move left and right to audio far from the join - as far as either take goes (the view used to stop at the edit's own start and end, and moving it at all meant dragging the dark band between the waveforms, which few found). **Shift + mouse wheel** (or a sideways swipe or tilt of the wheel) does the same; the wheel alone still zooms. A sideways-only wheel movement no longer zooms out.
- **Trim window: dragging to an edge moves the view along.** Drag a fade, the crossfade or a take to the left or right edge of the waveforms and the view follows (faster the further out you go), so a join can be taken far from where it was without zooming out.
- **Mixer: Match edit and Show all strips** (an edit's own mixer only, in the METERS strip under + Strip). **Match edit** hides the strips of tracks that are not in the edit and brings back those of its tracks that were hidden - once, now (press it again after changing the edit's tracks). **Show all strips** brings every hidden strip back. The processing mixer and the cue mixers do not have them.

## 3.19.0
- **Save this window** (Project menu). Fermata still saves everything automatically as you work, so nothing is lost in a crash. Over that, each take window, edit window and mixer now remembers what you last asked to keep: Project > Save (or Save and close) keeps every window as it is; **Project > Save this window** keeps just the window you used last (the item names it). When you quit, the windows that changed since you last saved them are listed in the quit box with a tick each. A ticked window is saved as it is; **untick a window to let its changes go**: it goes back to your last save of it before the final save. So you can save the work in one window, quit, and have the work in another window go back. New recordings are always kept, whatever you untick, and a window made since your last save is kept too. Only "Save and quit" asks; "Quit without saving" is as before (the automatic saves stay, nothing is put back).
- After a crash or a power cut, what the automatic saves wrote is what comes back - including changes you had not yet decided about; the choice is made only when you quit.

## 3.18.6
Tidying with nothing to see or hear: every tool works exactly as before.
- **The fix tools' source is split** (it was one file of 6,600 lines): `FixTools.cpp` (imports, ReHarmoniSer, copying the project, Export for Processing, the room tone, AAF import), `FixToolsEdits.cpp` (pitch, repair, Noise mode and the pitch curve from the take and edit windows), `FixToolsDialogs.h` (their windows) and `FixToolsCommon.h` (what they share). A new file in the build: `src/ui/FixToolsEdits.cpp`.
- **Minutes and seconds are written by one helper** (`timefmt::minSecText`) instead of five slightly different copies (the consonants, Find other versions, the comment flags, the Align window, the recording monitor). A test checks it writes exactly what each of them wrote.

## 3.18.5
- **A volume change can be changed again afterwards.** Double-click its teal line in the edit window (or right-click it: "Change this volume change..."). For a change made with "Change volume between the 1/2 marks" the box opens with the amount for each track and the fade-in and fade-out times as they are now, and you hear each change at once: **Play** in the box plays from 2 seconds before the change to 2 seconds after it. **Done** keeps it (one undo step), **Cancel** puts it back as it was, **Remove this change** takes it out. A change made with "Change volume from here to next edit" opens its own box with its values, as before.
- **Change volume between the 1/2 marks** now has a separate **Fade in** and **Fade out**, and is heard as you move the faders (it used to be applied only when the box closed).
- Changes made before 3.18.5 between the 1/2 marks cannot be opened again as one (Fermata did not know which points belonged together); remove them and make them again if needed.

The second code sweep, area F (clean-up). Nothing else you can see or hear changes: code that nothing used any more was taken out.
- The last piece of the Trim window's old "Move the join" buttons (removed in 3.16.0), six small functions and a setting that nothing used, and values that were worked out and then thrown away in the main window, the Trim window, the edit window, the fix tools and ReHarmoniSer.
- `tests/ravenna_mock_test.cpp` is gone (an old stand-alone test that no longer compiled; its checks are in the main tests). Delete it from the repository by hand: a zip cannot remove a file.

## 3.18.4
- **The bars written along the bottom of a take no longer vanish when you zoom out.** On a take 50 pixels wide or less, the whole line ("DUD   LOST 0.3 s   Bar 17 - 39") used to disappear, and a take a little wider showed "Bar 1 ...". Now every take shows as much as fits, with the letters left off the end instead of "...": the bars first lose the word "Bar" ("17 - 39", then "17-39"), then the last bar ("17-", then just "17"). A bar number is never cut in half, so a narrow take never shows a wrong bar; DUD, LOST and ROOM TONE keep their place in front and are cut down the same way.

## 3.18.3
The second code sweep, areas C (edit operations and undo), D (files and messages from outside) and E (snappiness). What was looked at and found sound is in the development notes.
- **Find other versions no longer leaves its auditions in the undo history.** Each Audition put a version into the edit and took it out again, and both were recorded as undo steps: after Close, Ctrl+Z put the last auditioned version back in, and after Use this one a second Ctrl+Z could re-insert an earlier audition. The history is now held while the window is open, as the process windows do: Use this one is exactly one step (Ctrl+Z takes it out), Close leaves nothing.
- **Find other versions no longer holds the program up while takes are still being analysed.** Every two seconds it searched every finished take again from scratch; now a take is searched once, and only the newly finished ones are added.
- **Take matching uses far less memory.** Every analysed take's fingerprint stayed in memory - about 3 MB per ten minutes of take, half a gigabyte for a project of 367 takes with take matching on everywhere. At most 48 stay in memory now; the rest are read back from the project's Analysis folder in a few milliseconds when J or Find other versions asks for them.
- **A damaged project file can no longer upset the arithmetic.** The readers' fuzz test (now with a project that has every field added since 3.1.1, a fingerprint and waveform-cache target, and an AAF Fermata exported itself as the starting point) found a sample position near the limits of a 64-bit number that made the maths on it overflow, and a waveform-outline cache whose stated length did not match its points. Positions and lengths read from a file are now kept within a sane range, and a cache file that does not add up is made again. Four 60-to-120-second runs over all twelve targets then found nothing.
- A consonant whose audio file has somehow become a whole take (over a minute) is refused with a message instead of being read whole into memory.

## 3.18.2
The second code sweep, areas A (starting, closing and threads) and B (recording and saving). What was looked at and found sound is in the development notes.
- **The first two drags in a newly opened edit window now work.** Two "is a drag going on?" markers started as random ids instead of empty (the same mistake as the take-matching loop in 3.17.2), so a fresh edit window believed a shuffle and then a clip move were already under way: its first drag of a piece, a mark, a fade or a track name did nothing (the cursor became a hand, playback stopped), the second only drew a yellow box, and only the third worked.
- **Dragging along the take window's ruler moves the playhead again** (scrubbing), and while playing, play carries on from where you let go. The same mistake had made the ruler-drag code unreachable, so only the click itself moved the playhead. (HotKeys has a line for it.)
- **Closing can no longer trip over the waveform colouring.** The rainbow colouring thread asked the project for its Waveforms folder from its own thread; a job still queued when Fermata closed could ask a project that had already gone. The folder is now looked up before the job starts, the colouring is stopped first thing on closing, and a project's colours are let go when another project is opened (they were kept for the whole run).
- Several ids that mean "none" now start empty (the cue-mixer audition, the recording monitor's take, a bounce's automation edit, the automation plan's default mixer, the engine's render mixer, pieces and edits made by an AAF import). All harmless today, each one step from a repeat of 3.17.2.
- The MATCHING box in the main window counts its takes twice a second, not thirty times.
- **A new project no longer inherits the previous one's leftovers.** "Ignore missing files permanently" from the project open before, its window places and its "the project has moved" flag stayed behind when you chose New project or Close project, and were saved into the new project's file.
- **Three cache files are read more carefully.** A take-matching fingerprint (Analysis folder), a waveform outline or a waveform colour file (Waveforms folder) with a garbled header could make Fermata ask for gigabytes of memory and end. They are now checked against the file's real size and simply made again if they do not add up. (The folders can always be deleted: they are rebuilt.)
- Two helper threads rest when they have nothing to do (the second-drive copier looked 25 times a second even with no second drive set up; the take finisher five times a second).

## 3.18.1
- **The take window's marks line has room.** "EDIT 050 - My Holy Place: Mark 1 ..." now sits to the right of the MATCHING / MAIN / 2ND / DEVICE lamps (which start under Next Take) and runs on towards the window's edge, so it is written out at its normal width instead of squeezed.
- **The lamps' writing is a touch smaller, with room above and below,** so MATCHING / READY, MAIN / IDLE ... no longer look crammed. The boxes are the same size.

## 3.18.0
- **Rec | Pre - one button, two halves** (where the Pre-Rec square was, at the right of the menu bar).
  - **Rec** (left half, red when on) puts Fermata into **Rec mode**, for recording and tracking: the computer is kept for the recording. The take matching stops (it carries on by itself when Rec is switched off), and heavy work asks first - a bounce, an export (mastering, DDP, AAF, video, Export for Processing), the ReTimEr, the process windows (pitch, ReTouch / DeClick / Denoise, Noise mode, ReHarmoniSer), a plug-in scan, an import, Save as - offering "Switch Rec off and start". With Rec on, the right half's outline goes red too.
  - **Record needs Rec mode.** Pressing Record (R, the button or the Stream Deck) without it shows a warning that offers "Switch Rec on and record". Rec is always off when Fermata starts, and cannot be switched off while a take is recording.
  - **Pre** (right half, green when on) is what Pre-Rec was: the take starts a few seconds before you press Record. It works with or without Rec.
- **Pre's length: 1 to 10 seconds, 5 unless you change it** (it was always 6). Right-click the Pre half for a slider (also in Audio settings). Remembered on this PC. Changed during a take, it applies from the next one.
- **Take matching is now under your control - nothing heavy runs in secret.**
  - It is **switched on per take window** and **off until you switch it on** (saved with the project). Switch it on for the pieces you are editing: click the new **MATCHING** lamp at the right of a take window's marks row, or use the panel below. Work already done for a window is used at once when it is switched on again.
  - The **MATCHING box** in the main window's top row says what it is doing: OFF, 12 / 26, PAUSED, HELD - REC, READY. Click it for the panel: how many takes are done, the take being analysed, roughly how long is left, **Pause / Resume**, and a switch for every take window.
  - **It never runs while Rec is on.**
  - J and Find other versions in a take window that has it switched off say so and offer to switch it on.
- The meter bridge button's tip now says Ctrl+B (it still said B).

## 3.17.2
- **The real cause of the slow closing, the slow opening and the busy core is fixed.** The background take matching (which fingerprints each take for Find other versions) had a fault: when it had nothing to do, it did not rest - it made up a take that does not exist, "analysed" it, filed it away, and went round again at once, thousands of times a second, for as long as Fermata was open. That is the processor core your log showed busy at 94-100 % with nothing happening, the memory growing to tens of gigabytes (22 GB in one case, 49 % of memory in another), the disk busy, and the long wait on closing while all of it was given back. Now it rests until a take really needs analysing. The closing safety net from 3.17.0 stays, but should no longer be needed.

## 3.17.1
- **B and Ctrl+B swapped.** **B** now opens the bars and notes box of the take clicked last in the take window (also the take being recorded) - the key used most in a session. **Ctrl+B** opens and closes the meter bridge, from any window. (HotKeys updated.)
- **The opening fade takes the first piece with it.** Dragging the opening fade before the first piece now makes the piece itself begin there: it takes in the audio before it from its take - the talking, a conductor's word before the first note - so its box starts at 0:00 together with its fade and shows everything that plays (before, the sound was there but the box still began later). It reaches back as far as the take has audio; an edit saved the old way is put right when the project opens.

## 3.17.0
- **A closed Fermata no longer stays behind.** Your log showed closing stopping at the background take matching: the window had gone, but Fermata.exe went on running - reading audio files and holding memory (22 GB in one case), so the next start crawled ("stuck at 353 of 367") and the old program file could not be deleted. Now the take matching is stopped first, early in closing (up to 3 s, timed in the log), and a **closing safety net** watches the rest: once the project is saved and the audio device closed, if closing has not finished 15 s later - or Fermata is still running 20 s after it finished - where every part of Fermata is goes into the log and the program ends itself. Nothing unsaved can be lost: it only starts after the save.
- **The opening log.** Opening a project now logs every step with its time ("Opening: the audio engine's plan rebuilt (12 ms)" ...), and any take that takes over half a second to check is named, so a stuck opening shows where it stopped.
- **Where every part of Fermata is, in the log.** When the main window has been stuck for 5 seconds, the log gets a list of every thread of Fermata with the functions it is in - with source files and lines, read on your PC from the Fermata.pdb next to Fermata.exe (keep it there). And a thread that keeps a whole processor core busy for three minutes running is shown the same way (the "unnamed thread at 100 %" in your log).
- **Freeze reports from a helper.** The report at 15 seconds stuck is now written by a separate small process (Fermata.exe started again just for that, with no window), not from inside the stuck program - the one written from inside was left empty.
- **Fermata's threads have names** in the log ("Take matching", "Mixer helper 2", "Audio callback (the driver's thread)", "Waveform reader" ...): the audio library names them only in debug builds, so they all showed as "unnamed thread".

## 3.16.0
- **The edit always begins at 0:00.** Drag the opening fade earlier (or later), slide the first piece, delete or replace it - and once you let go, the whole edit moves so the opening fade's first sample is at exactly 00:00:00: every piece, the overdubs, markers, listeners' flags, automation, the guide, marks 1 / 2 and the playhead together. (Before, a fade dragged earlier went before 0:00, where it could not be heard or seen.) It waits while a mouse button is down, while anything plays, while a dialog is open and while that edit's Trim window is open, and happens just after. An edit saved with its fade before 0:00 is put right when the project opens. Ctrl+Z undoes the change together with the move.
- **Leave space before the first edit**: a tick box and a seconds box (to a hundredth of a second) at the right of the edit window's information line. Ticked, the edit begins that many seconds after 0:00 instead. Saved with each edit.
- **Find other versions keeps to the bars.** When the marked piece's take has its bars entered, only the takes that have at least one of the marked bars are searched - takes with no bars entered are left out - and each one only around where those bars are in it (the take's bars spread over its music, from where it begins to where it ends, with room either side), no longer from end to end. The status line says which bars were searched and how many takes were left out and why. The matching itself (timing, consonants, dynamics) comes when the examples arrive.
- **Window names on the taskbar**: an edit window is called "Edit - <its name>" (and its Trim window "Trim - <edit name>"), also when minimised, and follows a rename. (Take windows and mixers already had their names.)
- **The Trim window has no nudge buttons any more** (Slide A, Slide B and Move the join by -100 to +100 ms): joins are set by eye and ear, and the waveforms get the room (93 pixels taller).

## 3.15.0
- **Ignore missing files permanently.** The "Audio files missing" message when a project opens has a new button. It lists the missing files and asks you to **Confirm**; Fermata then never asks about them again for this project (it remembers them in the project file). The places that use them stay as they are and play silence there. A file that turns up again is simply used. **Project menu > Look for the ignored missing files again** undoes it. Meant for files deleted on purpose - not for recordings on a drive that is not plugged in.
- **The closing log.** When Fermata closes, every step goes into fermata-log.txt with the time it took - saving, closing the audio device, handing the CPU cores back, the windows, and then (after the window has gone) the take matching, the plug-ins, the audio engine and the preamp connections - and the last line says "Closing: finished cleanly in 2.3 s". If Fermata.exe is ever still running after its window has gone (so it cannot be deleted for the next build), the log shows which step it was still in.
- **The minute timing lines name Fermata's busiest threads** ("busiest: Mixer helper 2 98%, main thread 12%") and say how hard the main thread worked, so a part of the program keeping a processor core busy while nothing is happening can be found from the log.

## 3.14.0
- **A Help menu** at the right end of the main window's menu bar: **Fermata manual (PDF)** (it looks next to Fermata.exe and in Documents\Fermata for a PDF with "manual" in its name; if there is none, you show it where the manual is, once), **HotKeys**, **Show the log file**, **Show the crash reports** and **About Fermata** (the version, Windows, the CPU and its cores, the memory, the audio device and the project - **Copy** puts it all on the clipboard for a message).
- **Crash reports.** When Fermata crashes it now writes a crash report (a Windows "minidump", a few megabytes) into Documents\Fermata\Crash reports: where every part of the program was at that moment. With the build's Fermata.pdb it shows the exact line - much more than the log's stack trace. The log's crash line now also says what kind of crash it was and where ("access violation reading 0x0 at Fermata.exe+0x1a2b3c"). A program abort (an error it cannot recover from) leaves a report too.
- **Freeze reports.** When the main window has been stuck for 15 seconds, Fermata writes a freeze report of the same kind (at most two a session), so a freeze that has to be ended from the Task Manager can be traced. Not when the PC was asleep.
- The next start says once that a report was written and offers to show it. Only the newest five reports are kept; nothing is ever sent anywhere by Fermata.

## 3.13.1
- **The CPU cores window says it in three lines**: what it does, to press "Find the quietest cores" with the audio interface connected, and that on laptops and newer Intel CPUs at most half the fast cores are kept. The full explanation is in the manual (README, "Keeping CPU cores for the audio").

## 3.13.0
**A laptop is no longer slowed to a crawl by the CPU core reservation.** On a CPU with big (fast) and small (slow) cores - Intel Core Ultra, 12th generation and later - the reservation could take every big core for the audio (a laptop Core Ultra 5 has only two) and, with "ask other programs to stay off", leave Windows, the other programs and Fermata's own windows on the slow cores only.
- **At most half of the big cores are kept for the audio** (two big cores: one; eight: four), whatever is ticked; the CPU cores window says which core was left to the PC. "Find the quietest cores" picks big cores only, within the same limit. A CPU with only one big core keeps none.
- **On a laptop, "Also ask other programs to stay off these cores" is switched off once**, the first time 3.13.0 starts (it can be ticked again), and Fermata runs at "above normal" priority instead of "high" while cores are reserved. The audio threads keep Windows' "Pro Audio" class either way.
- **Programs left off the cores by a crash are set free.** If Fermata crashed, or was ended from the Task Manager, while it kept the other programs off its cores, they stayed squeezed until they were restarted. Now Fermata notes the cores it gave them, and the next start sets them free (also those left by an older version) and says so in the log.
- **The log says more about freezes.** Each "Stall watch" line now adds how hard Fermata's main thread was working through the freeze, how much of the processor Fermata and the whole PC were using, and whether a laptop was on battery or battery saver - with a few words on what that means (Fermata's own drawing, the PC flat out, or the main thread waiting on Windows or a driver). The minute "Timing" lines add the PC's load too, and the log's start names the CPU (big and small cores) and whether it is a laptop.

## 3.12.1
- **The ALL line is at the top of the take chart**, above the bar numbers, in Fermata and in the printed take sheet: top to bottom it is now ALL, the bar numbers, then the takes. Clicking it still goes to that bar.

## 3.12.0
**No take now has a pinstripe.** Every bar that no take covers is still crimson, but now with thin diagonal lines through it, like the pinstripe of a suit, so it can never be mistaken for the bright red of a bar with one take - on the bar strip under the take window's head, in the take chart (the ALL line, the bars lit up by No take, the No take button and the list's swatch) and in the printed take sheet (the shading behind the takes, the ALL line and the key's "none"). The lines run on unbroken across neighbouring bars.

## 3.11.0
**The take chart's colours: how many takes cover each bar, at a glance.** The same colours on the bar strip under the take window's head, in the take chart that drops down from BARS, and in the printed take sheet:
- **No take: crimson. One take: bright red. Two takes: red-orange. Three takes: a darkish yellow. Four takes or more: green** - very light at four, darker with every take, dark green from ten takes on.
- The take chart's buttons are now **No take / Only 1 / 2 takes / 3 takes / 4+** (each in its colour); its ALL line, its list and the summary ("... 10 with three, 28 with four or more") follow. The takes' own lines are blue now, so they never look like the coverage greens.
- The printed chart shades every bar lightly in its colour behind the takes, draws the ALL line in the full colours, and its key shows the scale (none, 1, 2, 3, 4, 7, 10 or more). In the list, the bars with no take are in crimson and those with only one in bright red.
- The bar numbers on the strip are dark on the light greens, so they can still be read.

## 3.10.0
**The take chart goes into the take sheet, and the Guide button gets its picture.**
- **Take sheet (take window button, or Project > Take sheet of every take window):** after each piece's list of takes, its **take chart** is printed: the piece's bars across the page, every take a line from its IN Bar to its OUT Bar (duds grey, not counted), the bars that **no take** has shaded red and those **only one take** has shaded amber, the ALL line, a key, and the list **"Bars with no take or only one"** (e.g. "Bars 61 - 72: only take 6", "Bars 91 - 100: no take" in red) - the list of what still needs recording. A chart too tall for what is left of the page starts a new page; with many takes its lines get thinner so it stays on one page. A piece with no bars entered gets one line saying so.
- **The take chart as a spreadsheet too:** next to the take sheet's CSV, "<piece> - take chart <date>.csv" with every run of bars the same takes cover: Piece, From bar, To bar, Takes (how many), Which takes. Written whenever any bars are entered.
- **The Guide button** in the edit window (shows / hides the visual guide) is a picture now - a tour guide holding up a red flag - instead of the word, the same size as the buttons around it. It works as before: lit while the guide shows, greyed when no guide is set.

## 3.9.0
**Every project has its own sample rate, chosen on purpose.**
- **New project asks for the rate.** After you choose the project's folder and name, a box asks for its sample rate: **44.1, 48, 96 or 192 kHz**. Nothing is picked to begin with and the Create button stays greyed until you click one, so a project is never made at 48 kHz by accident when it was meant to be 96 kHz. Cancel makes no project.
- **The project keeps it.** The rate is saved with the project. The engine runs at it from the first second (behind the 3.8.0 rate converter when the audio device runs at another rate), and **every take is recorded at it**: Record is refused while the device runs at another rate, with a message saying which.
- **The device is offered the project's rate.** When a project is made or opened and the audio device runs at another rate, Fermata asks: "Switch the device to 96 kHz?" - Switch, or leave it (the project then plays through the converter and cannot record until the device runs at the project's rate). A device that cannot run at that rate at all (a laptop's own sound at 48 kHz only) is said so, once per session, and the project plays through the converter.
- **Project > Project sample rate** shows the rate and changes it while the project has no takes (once it has takes, the rate is fixed).
- **Projects from before 3.9.0** take their rate from their takes and keep it from the next save; one with no takes asks for its rate when it opens (Later is allowed) and again before its first take.

## 3.8.0
**A 96 kHz project plays on a 48 kHz device (a laptop's own sound), and the take chart.**
- **Live sample-rate conversion.** When the audio device runs at another rate than the project's takes (a laptop's Realtek sound at 48 kHz, a 96 kHz project), Fermata no longer refuses to play. Everything runs at the project's rate - playback, the mixers, the plug-ins, automation, LTC, the click and the pitch pipe - and what goes to the device is converted to its rate on the way out (and the device's inputs to the project's rate on the way in, so meters, monitoring and the talkback mic still work). It is switched on by itself whenever the two rates differ, and off again when they match. The conversion is clean (everything 120 dB down, flat to 20.6 kHz on a 48 kHz device) and adds about 1.2 ms. It is a whole-device converter: one device has one clock, so every output is converted, never only some.
  - You can see it: the RATE box in the main window says **96 -> 48 KHZ** in amber, the driver line underneath says "CONVERTING 96 kHz project -> 48 kHz device", the DEVICE lamp says CONVERTING, the Audio settings window has a line about it, and a notice comes up when it starts.
  - **Recording is not possible while converting** (a take is always recorded at the device's own rate): Record says so and how to fix it (set the device to the project's rate in Audio settings).
  - The project's rate is the rate most of its takes are at; a new project with no takes runs at the device's rate, as before. One rate at a time: a take at yet another rate is still refused (convert such files offline).
- **The bar strip is always there**, under the take window's head. It is red until you **right-click it and type how many bars the piece has**; then it runs from bar 1 to the piece's last bar, so the bars nobody has recorded show as gaps too.
- **The take chart:** click **BARS** at the left of the strip (or Shift+B) and a chart drops down from that corner: every take as a line along the piece's bars, from its IN Bar to its OUT Bar (100 bars, take 1 bars 1 - 50: half the width), in recording order, duds dimmed, the ALL line brighter the more takes have a bar. **No take / Only 1 / 2 takes / 3+** light those bars up across the chart, and the list underneath says where they are ("Bars 51 - 58: only take 3", "Bars 91 - 100: no take"). Click a take's line, the ALL line or a line of the list to go there. Drag its corner to resize it; BARS, Esc or Close puts it away.
- **Ctrl+B: a take's bars, from the keyboard.** Click a take (also the one still recording), press Ctrl+B, type the IN Bar, Tab, the OUT Bar, Enter.

## 3.7.0
**Find other versions and J tuned on real takes** (a choir, 20 tracks, two pieces: the MHP takes with bars 1-5, 6-10 and 101-104, false starts, and two takes of the Salve). Before this, a 2 - 3 s marked part was matched rightly only about half the time, and bars 1-2 scored as near-identical to the start of bars 6 and 11, whose inner voices differ. Now, on those takes, 93 - 96 % of the right versions are found and no wrong ones, the other piece never comes near, and verses that differ only in the inner parts are told apart.
- **The fingerprint hears the inner voices.** Every note keeps its octave (five octaves, 60 notes) instead of being folded into 12 note names, so an alto line that moves under the same melody and bass counts.
- **It follows the choir's tuning.** An unaccompanied choir sinks: take 1 went from 26 to 55 cents flat, the Salve takes sat a quarter-tone flat all the way. The notes are now read against the choir's own tuning, measured as it goes, and read leaning flat - a choir 50 cents flat is never taken for one 50 cents sharp (which had put two takes of the same music a semitone apart).
- **The marked part is searched for with the music either side** (8 s in all, from its own take): a few seconds can sound alike in two places, eight rarely do. The marked part on its own then says exactly where it starts and ends in each version found.
- **False starts are listed as "possible"**: a false start is shorter than 8 s, so the marked part on its own is also looked for in the rest of each take. Those places are shown dimmed as "possible (a false start, or the same notes elsewhere: check by ear)".
- **Silence says nothing**: a marked part that is mostly silence is not searched, and silence is never "found" in silence (the quiet before one take matched the end of another).
- **Fingerprints come from the main microphones**: the tracks given the role Main in the Align window, or else the tracks named MAIN, AB, ORTF, Decca tree and the like - before, the first four tracks of a take, often spots, which hear only part of the choir.
- **Bars help**: where the takes' bars are entered (the bars and notes box), takes whose bars lie away from the marked part's are left out of the search.
- Tempo limits for a version tightened to 0.8 - 1.25 times, and two versions in one take can no longer overlap. J (the same place in another take) uses the same fingerprint and benefits from all of it.
- The fingerprints a project already has in its Analysis folder are made again once, by themselves, in the background (a minute of music takes about a second).

## 3.6.0
**Consonants: move an early or late one instead of removing it, and keep good ones to put in where one is missing.** A new **Consonants [C]** tab in the ReTouch window (Spectral Repair, from a take window or an edit window).
- **Copy and remove.** Draw the box round an early or late consonant (as for the stray-consonant ReTouch) and press *Copy and remove*: it is taken out where it is, exactly as the stray-consonant ReTouch does (at full strength), and kept. Click the time ruler where it should sound and press **Paste here [P]**: it goes back in there, so every singer's consonant sounds together instead of one singer seeming to leave it out. The start of the box you drew lands exactly on the playhead.
- **Copy consonant.** The same, but nothing is taken out: the consonant is kept under a name you give it (t, s, sh ...) **with the project**, for use anywhere in it, at any time - close the window, edit for hours, close Fermata, open the project next week, open a ReTouch window anywhere and paste it. The list of kept consonants is in the tab (*Kept:*), with *Rename* and *Delete*.
- **Every track and every channel, as recorded.** What is kept is what the stray-consonant ReTouch takes out of the box - the consonant itself, above the vowel and the room - on each track separately, each channel of a stereo track separately, exactly as each microphone heard it. Nothing is mixed down. Pasting puts each track's own part back on that track, so the spots, the main pair and the room keep their timing and balance. A track of the window that the consonant was not copied from gets nothing (the status line says so).
- **Nudge and level.** The consonant just pasted can be moved 1 ms (*<* *>*, or comma / full stop) or 5 ms (*<<* *>>*, or Shift with them) at a time, and its *Level* changed (-24 to +12 dB), until it sounds right (presses made while the last one is still being worked out add up and follow at once); the readout shows how far it has moved. Undo takes it off; Write back to file keeps it, like every other fix, and Undo fix takes it out again afterwards.
- The kept consonants are in the project folder's new **Consonants** folder (small 32-bit float WAVs); a project copy takes them along. Not in Noise mode yet.

## 3.5.0
**Find other versions: every place in the takes where the marked music was played, auditioned in place.** Built on the 3.4.0 fingerprints; tuned on made-up music so far, real takes next.
- **Right-click a piece of the edit with marks 1 and 2 inside it: "Find other versions of the part between the 1/2 marks..."** The window lists every place in every take of the piece's take window where that music was played, in recording order - a take that has it twice (a false start and the real thing, a repeat, several passes) is listed twice, "1st of 2", "2nd of 2" - with how well it matches and how its tempo differs. **Audition** puts the version into the edit in place of the marked part and plays from half a second before to half a second after (adjustable), so the two new joins are heard where they will be; when playback stops the edit is as it was. **Use this one** leaves it in: the edit's rest moves to fit the version's length, and Ctrl+Z (or Undo fix) takes it out again. The joins are found from the music itself: the fingerprint says where to a frame, then the shape of the sound at each join (its onsets) narrows it to the millisecond, and the waveforms' cycles are lined up within that, so the new piece starts and ends on the beats the marked part did. Takes still being analysed are shown as such and appear as they finish; duds are listed but marked.
- **Fixed (3.4.0): a take with more than four tracks was analysed again and again, for ever.** The fingerprint is made from up to four of a take's files, and it remembered only those four, so it never agreed with the take's whole list of files and was always thought stale: the background analysis ran in a loop, and J never had a fingerprint to use. Found in the test build for this version; the fingerprint now remembers all the take's files.
- **The ripple now moves everything.** When a piece is put into the edit and the rest moves to make room (Shift+4, and Use this one above), the markers, listeners' flags, overdubs, the visual guide, marks 1 and 2, the playhead and automation points fixed in time after that place move with the music - before only the pieces moved, so a marker drifted off its beat. (Automation points pinned to a piece's audio followed it already.) The ReTimEr is not changed.

## 3.4.0
**The same place in another take, and a bar-coverage map.** The groundwork for comparing takes quickly; the matching is tuned on made-up music so far and will be tuned on real takes next.
- **J / Shift+J in the take window: the same place in the music in the next / the previous take.** Fermata analyses every take in the background (a "fingerprint" of which notes are sounding, twenty times a second) and lines the takes up against each other, letting one stretch against the other, so it finds the place even when the tempo differs, when a take starts or stops somewhere else, or when it only covers part of the piece. While playing, play goes on from the same place in the other take, so takes can be compared almost instantly. Duds are passed over. When the music does not match well enough (a different piece, or a take that does not reach that far) it says so rather than landing in the wrong place. The analysis runs on a thread of its own, never while a take is being recorded, and its results are kept in the project's new **Analysis** folder, so a project opened again does not analyse its takes afresh. A take just recorded is analysed as soon as recording stops (a minute of music takes about a second).
- **The bar-coverage map:** a strip under the take window's head, there once any take has bars entered (the bars and notes box), showing every bar of the piece and how many takes cover it - dark where none does, brighter the more takes have it (duds not counted) - with the playhead's take outlined and the searched bar marked. Click a bar: the takes that have it are framed (as the magnifying-glass search does) and the playhead goes to it in the playhead's take (or the first take that has it), spread evenly over the take's bar range for now. The next step is to have the matching place the bars exactly, from the one take where they were marked.

## 3.3.0
**Export AAF.** A new button in the edit window (next to Export for video edit) writes the edit as an AAF for Pro Tools, DaVinci Resolve, Pyramix or any other program that reads one: every track's pieces with their crossfades, and the takes' audio files linked by their paths - nothing is copied or embedded, so the other program must see the same drive, or relink by file name (they all can). Each file carries its **source timecode**: the time of day its first sample was recorded, read from the take's LTC track, so a camera synced to the same box lines up with every clip - in Pro Tools that is the clip's original time stamp, in Resolve its start timecode. Stereo files become one clip with two channels; the overdub layer's pieces go on tracks of their own ("<track> OD"); the LTC track's own audio is left out (its code goes in as timecode). The window asks where the file goes (remembered per project) and what timecode the timeline starts at (01:00:00:00 unless you change it). The file is laid out the way Pyramix lays out its AAFs, because those are known to open in Pro Tools and Resolve; Fermata's own Import AAF reads the result back to the same pieces, which is how it was tested here. Opening it in Pro Tools or Resolve is for you to try.
- Also: the three recording lamps in the take window's marks row (3.2.0) show their word on a second line under the name, so the longer words (NOT DELIVERING, COPY LOST) fit instead of being cut short; the lamps are a little wider.

## 3.2.0
**Two new things: a recording monitor, and Export for video edit.**
- **Recording monitor.** Three small lamps - MAIN, 2ND, DEVICE - sit permanently at the right end of every take window's marks row, and the Project menu's "Recording monitor (drives, device, dropouts)..." opens a window that floats above the others (like the meter bridge) with the same lamps large, a line for each saying what is behind the colour, the take being recorded with its running time, and a list of the take's events with the clock time of each: an overrun (sound lost: how many and how much), a file that stopped taking data, the audio device stopping or coming back, a copy to the second drive thrown away or kept. Green: all well. Amber: a warning (the second drive is still catching up, one restart, the disk will be full soon). Red: a problem (sound lost, a copy lost, the device down). Grey: idle, or no second drive. The list stays after Stop until the next take starts, and "Copy events" puts it on the clipboard for the session log. The messages about the second drive's copies and the device, which used to appear only as a notice at the bottom of the main window, are now also in this list.
- **Export for video edit** (a button in the edit window, next to Bounce). Three stereo files of exactly the same length, from the first audible sample of the edit to the last: the edit's mix (its own mixer's main output, as Bounce Out makes it); the takes' timecode as audio, with no fades at all; and a check file with the mix summed to one channel on the left and the timecode on the right. The timecode file's rule: each piece's code starts the moment its fade-in begins and stops a quarter of a second (you can change the gap) before the next piece's fade-in begins, so no code runs through a crossfade; a piece shorter than the gap is left out so the longer runs around it survive. The code is read from the LTC track of the take each piece came from, at the piece's own position, and made again as clean code at the same frame rate, so cameras (Tentacle boxes, say) that carry the same time of day line up with the exact takes used in DaVinci Resolve or any other video editor. The window remembers the folder; the result says how many pieces and runs there were and names any piece whose take had no readable code (silence there).

## 3.1.7
**Code sweep, part F: clean-up.** No change in how anything works: code that nothing used any more is gone (21 small functions, and two branches of the process windows that could never run), and the ReTimEr uses the same message box, window launcher and automatic-save hold as the other process windows instead of copies of its own. The split of the big process-windows source file into one file per tool was left for a session where the result can be built and tried the same day (see the notes).

## 3.1.6
**Code sweep, part E: snappiness on a big project.** Measured first (a project of 14 take windows of 26 takes x 40 tracks and two edits of 400 pieces, and one of 3000 takes), then changed only what the measurements showed.
- **Undo and the automatic save do half the work on a big project.** Every change that settles into an undo step, and every automatic save, compared each window with its last snapshot by hashing it - and most of that time went on the file names, read character by character twice over. The hash now reads them as they are stored: a change settles into an undo step in about half the time (33 to 9 ms on the big project, 29 to 16 ms on the 3000-take one), the save snapshot the same part quicker. Nothing visible changes; it is simply a little less likely that a change made while the program is busy shows as a hitch.
- **Measured and left alone:** the windows' redraws, the change handlers when the project changes (under a millisecond), opening the 3000-take project (about a second), playback start. The one slow redraw here - a take window zoomed right in - is the Linux test renderer filling the waveform shapes, which Windows draws with the graphics card.

## 3.1.5
**Code sweep, part D: the hardware-facing code.** Fixes only, from reading what happens when the audio device, the control surface, the Stream Deck or a Merging device does something unexpected (none of it can be run here, so this is reasoning about the code, with tests where the core can be tested).
- **The audio device stops or restarts during a take.** Before, a take simply went on as if nothing had happened: at the same rate the sound while the device was down was missing (and nothing said so - the clock just stood still); if the device came back at another sample rate (the driver's control panel, a clock change), the rest of the take went into files whose headers said the old rate - unplayable at the right speed from there on. Now: while the device is stopped, or "running" but delivering nothing, the status line flashes AUDIO DEVICE STOPPED / NOT DELIVERING (main window and take window); when it starts again at the same rate the take goes on and you are told the sound meanwhile is missing; when it comes back at another rate the take is ended with what it has (good files at the old rate) and you are told to press Record to go on. The Audio settings window's device chooser is switched off while a take records (it applies a change at once, which restarts the device). A take stopped while the audio thread had stalled now says so, in a message and in the log.
- **The control surface (Avid S1 / Mackie) cannot freeze Fermata any more.** MIDI to the surface was written on the message thread, and Windows waits for the driver with no time limit: a virtual MIDI port whose program had hung (EuControl closing, say) would have held the whole program. It is now written from its own thread.
- **The Stream Deck's control port:** a number that is not a number ("nan") in a command used to pass every limit and could put a not-a-number into a fader or a preamp gain; now it moves nothing. A huge number is clamped before use. A "monitor" command with no input no longer cycles the monitor mode of every track that has no input. A program flooding the port can no longer swamp the program's own message queue: commands are queued with a cap, and the log says when some were dropped.
- **Merging (Ravenna) devices:** a message that changes how many channels a module has now rebuilds the channel list at once (it used to stay stale until the next full settings message, with channels missing or reading as nothing); a message sent in many pieces can no longer grow the memory without bound; a ping in the middle of such a message no longer makes the rest of it be read as a new one; ANEMAN's reply is read like every other outside text. The preamp memory file's numbers are kept finite and within the preamps' range.
- **Smaller:** when not all of a driver's channels can be switched on, the project's channel lists are still brought up to date with that device (they used to keep the previous device's); playback stopped by a device restart is tidied up like a Stop.

## 3.1.4
**Code sweep, part C: error paths and undo.** Fixes only, from reading every place where something can go wrong and asking whether you are told, and the whole of undo.
- **A recording is no longer an undo step.** Ctrl+Z after a take used to take the take out of its window (the files stayed on the disk, in no take) and set the take counter back, so the next take got the same number. Now Ctrl+Z after a recording undoes the change before it and leaves the take and its number alone.
- **Undo puts a take's files back** when a track's clips were taken out of a take window or a fix pointed the take at a new file (the original files are still there), along with the take's Export for Processing marks and the window's LTC row. **A change in the mastering list** is an undo step of its own (it used to undo whatever came before it). Renaming a take renames it in the overdub pieces too.
- **"Undo fix"** (pitch correction, repair, denoise, ReTimEr, Export for Processing) no longer takes later work with it: when the edit has changed since the fix, it says so and points to Ctrl+Z, which steps back through the changes in order.
- **A save that fails is never passed over.** "Save and quit" used to quit anyway, with no message (it was queued after the program had gone); New project, Open project and "Save and close" went ahead and dropped the unsaved changes with the project. Now Save and quit keeps Fermata open and asks (Stay / Quit without saving), and New, Open and Save and close leave the project open and tell you why. Every failed save is in `fermata-log.txt`.
- **Opening a file that is not a Fermata project** no longer disturbs the open project (its window files could be written again under "(2)" names at the next save).
- **Plug-ins that could not be started** are now listed once the project is open (the mix plays without them for now); the slot shows the name with "(not loaded)", keeps the plug-in and its settings for the next save as before, and its menu offers to remove or replace it. **A bounce** whose render could not start one of the mix's plug-ins is refused with the plug-in's name, instead of coming out without it. A plug-in moved or copied between slots is never dropped without a word.
- **An import into one window per piece** that fails part-way no longer leaves copied files in no take and empty windows behind; and an import whose window was deleted meanwhile says so instead of ending silently.
- **Smaller:** a driver whose channels cannot all be switched on is said once (it was only logged); the plug-in list files say in the log when they cannot be written.

## 3.1.3
**Code sweep, part B: data safety.** Fixes only, from reading every place the program writes a file and asking what happens on a full drive, a drive that fails, a crash half way.
- **A full drive can no longer ruin the project file.** The saved project and window files were written without checking that the drive took them; on a full drive a save could replace a good file with a short one and say it had gone well, and the next save would overwrite the backup too. Every file Fermata writes whole is now checked (each write, and the size on the disk); a save that fails keeps the old file and its `.bak` and tells you. The same check covers Save as / Create copy, the preamp memory, the take sheet's PDF and CSV, and the DDP's files.
- **Exports are read back.** Bounce, the mastering exports (WAV, AIFF, FLAC, Ogg), the import copies, Export for Processing and the repair tools' files are checked after they are closed: each must hold exactly the samples that were written. A write the drive refuses stops the export with an error instead of leaving a shorter file. A DDP that fails its own consistency check is reported as an error ("do not send it").
- **The second drive keeps its copy when the main recording drive fails.** Before, the copy was thrown away 20 seconds after the main file stopped growing ("could not keep up"), and at Stop if the main file could not be read back - exactly when it was needed. Now the copy is kept, closed with a header of its own if the main file has gone, with a notice saying so. A second drive that really cannot keep up is still treated as before.
- **A take that cannot start** (a track's file could not be made) no longer leaves empty files behind in Recorded Media, nor second-drive copies and a wrong "could not keep up" notice 20 seconds later.
- **Checked, not changed:** what happens when the recording drive fills up or stops answering mid-take - the status line flashes, the take is marked CUT SHORT, everything that reached the disk is kept with a good header; and a new test runs a simulated two-hour session (40 takes, 105 automatic saves, meters, playbacks) faster than real time: memory flat, nothing drifts.

## 3.1.2
**Code sweep, part A: threads and lifetimes.** Fixes only, from reading the whole program for things that could crash or hang it.
- **A job can no longer be cut off by force.** When a process window started a new job while its last one was still working (in the ReHarmoniSer, Isolate or Original pressed twice quickly), the program waited 5 seconds and then killed the old job's thread, which can leave the program hung for good. Now the old job is asked to stop and waited for, and only the new job's result is shown.
- **Drives that are slow to answer.** The threads that read or write files (playback, the waveform read-ahead, the second-drive copy, Align spot mics) were given 3 - 5 seconds to finish before being killed; a drive that has gone to sleep can take longer. They now get 20 - 30 seconds, and if one ever does have to be killed, `fermata-log.txt` says which.
- **ReHarmoniSer:** the Space that stops a recording no longer also starts playback in the ReHarmoniSer, as in every other window.
- **Mastering and ReHarmoniSer:** after a click on a drop-down, the arrow keys zoom again instead of changing the drop-down, and in the ReHarmoniSer Enter applies the correction instead of opening it.
- **Checked, not changed:** everything else the audio thread does was proved never to wait (no memory asked for, no locks, no disk) by a new automatic check; the windows' callbacks cannot arrive after their window has gone.

## 3.1.1
**The click and the pitch pipe have a talkback dial each.** The Click/Pipe box at the top right of the main window is now two boxes, **Click** and **Pitch pipe**, between Playback and Output. Each sets that sound's level in the talkback speakers, independently. A project saved with 3.1.0's single box gives its level to both.

## 3.1.0
**The click and the pitch pipe can go to the talkback speakers.**
- **To talkback**, a new button beside Plays to in the Click and Pitch pipe windows. Lit (orange, like the TB keys), the sound also goes to the talkback output: the same TB output the talkback mic and Playback go to. Click it again and it stops. It has nothing to do with Plays to, which carries on as before.
- **Click/Pipe**, a new box among the talkback boxes at the top right of the main window, between Playback and Output. Its knob sets how loud the click and the pitch pipe are in the talkback speakers, so the talk mic, Playback and the click or pipe can all be balanced there. The Output knob then sets the whole lot, as before. Double-click the knob to type a level, or Ctrl + click for 0 dB.
- The buttons and the knob are kept with the project. Switching a button on or off fades over a few milliseconds, so it never clicks.
- If no talkback output is chosen, switching the button on says so in the status line.

## 3.0.2
**R does nothing when no take window is open.** Before, it recorded into the take window you used last even after you had closed it, out of sight. Now it only records into a take window that is open: the one the take counter shows, which is the one you used last. With none open, the status line says to open one. The Stream Deck's Record key and the controller's Record button follow the same rule. R in ReTouch and Noise mode still does the ReTouch, and R in the edit window still butts the pieces together.

**The ReHarmoniSer asks before throwing away corrected notes.** Esc, the X or Cancel with corrected notes that have not been written back now asks "Close the window and throw them away?" (**Throw them away** or **Cancel**), as Spectral Repair and Noise mode do. Before, Esc closed the window at once and the corrections were gone. Write back to clip keeps them, as before.

## 3.0.1
**Project > HotKeys: every key in Fermata, and what it does.**
- A new window lists every key and key combination, window by window, in about 200 lines. It covers everywhere, the main window, take window, edit window, Trim window, mixer, the repair and pitch tools, ReHarmoniSer, ReTimEr, Mastering, the Display Organiser, the Take Display, plug-in windows and the Project Designer. It includes Enter, the Shift / Ctrl / Alt combinations, and what the mouse does with those keys held (and the double-clicks and right-clicks). The keys are drawn as keys.
- Type in the Find box to narrow it down ("zoom", "mark", "F2" ...). **Copy the list** puts it all on the clipboard as text, to paste into a document or print.
- The keys keep working while the list is open: they go on to the take or edit window you used last, as from the mixer.
- **Display Organiser: Enter arranges the windows** now also after you click a layout in the list or one of its buttons. Before, the list swallowed Enter, and a clicked button kept the keyboard and pressed itself again.
- **Hints that described the wrong gesture are put right.** Found while making the list:
  - The messages that said "the tracks you marked with Alt + drag" now say Ctrl + Alt + drag (Alt + drag is the lasso).
  - The low-cut slider's tip says a double-click types the value.
  - The automation tip adds Ctrl + click (delete a point) and Alt (finer moves).
  - The insert slot's tip says Shift copies too.
  - The pitch curve's texts call the R button Preview, as it reads.

**Two new keys: U opens and closes the Pitch pipe, I the Click.** Like M and B, they work from the main window and every window on the desk (a minimised one comes back). The menu bar buttons' tooltips say so.

**The take counter goes blank when no take window is open.**
- The "Next Take" number in the main window's menu bar, on the Take Display and on the Stream Deck now belongs to a take window that is open. Close the last take window and the counter turns grey and shows a dash (the Take Display drops the piece's name too); open one and its next take number comes back. Before, the number of a window you had closed stayed up, as if it were still open.
- With several take windows open, the counter shows the one R records into: the take window you used last.
- The take window's own Next Take box is unchanged. So is the R key: with no take window open it still records into the take window used last.
- **Stream Deck plug-in 1.8.1** draws the dash on grey for the Take label and Take number keys and the Take dial. The 1.8.0 plug-in keeps working, and shows a 0 there instead.

## 3.0.0
**The testing tools' sweep: every part of Fermata that reads something from outside was given damaged and random input, tens of thousands of times over, and checked with the memory, thread and undefined-behaviour checkers.** Nothing works differently; these are the problems they found, fixed.
- **A damaged WAV file never crashes Fermata.** A file whose header claims a length the file cannot hold (an RF64 file whose 64-bit size is nonsense - a damaged card or drive) is now read as the length the file really holds. Before, playing, drawing or importing it could crash the program.
- **Recordings mended on opening: RF64 files under 4 GB are mended too.** Some recorders write RF64 whatever the length; such a file left unfinished was given sizes that players ignore, so it still showed as empty. Its own 64-bit sizes are now put right (the audio is never touched, as before).
- **Listeners' comment files** saved by a spreadsheet in the Windows character set (é, ½, curly quotes ...) are read correctly. Before, such a character could make the import read past the end of the text and crash. **A long list now reads at once**: 40,000 comments took hours, now a tenth of a second; a stray quote mark no longer stalls a big file.
- **Track names from field recorders' files** (iXML), **messages from a Merging device** and **lines from the Stream Deck's control port** that are not in UTF-8 are read in the Windows character set instead of crashing; an iXML name with an é in it is no longer lost.
- **A Merging device message about a channel Fermata does not have** (a changed device, a message that went astray) is ignored instead of crashing the program; so is a damaged Mastering renders list.
- **A damaged AAF file** whose index loops back on itself is refused at once ("The AAF file is damaged"). Before, it could fill the memory until the program died.
- A few more impossible numbers are refused cleanly instead of being calculated with: a channel number no device has in ANEMAN's answer, a track number in a field recorder's file, a typed timecode with hours in the hundreds of thousands.

**The mixer's fader caps sit on their marks**
- A fader at 0.0 dB showed its cap at about -4 on the scale, and one at +4.9 dB looked nearer 0: the cap travelled a little less than the scale beside it, so it was drawn up to 12 pixels low near the top and up to 12 pixels high near the bottom (at -inf it sat above the inf mark). The line across the cap is now exactly at the level the reading below shows, all the way from +12 to -inf. The levels themselves were always right - only the cap was drawn in the wrong place - and the cap still moves exactly as far as the mouse.

**For whoever works on the code next:** `tools/tool-checks.sh` runs all the tool checks again, `tests/fuzz_readers.cpp` is the damaged-input test, the 3.0.0 section of `docs/DEVELOPMENT-NOTES.md` has every result, and `docs/CODE-SWEEP-BRIEF.md` is the brief for the deep sweep (Fable 5.1).

## 2.103.0
**ReTimEr: slow the music down or speed it up, without changing its pitch** (edit window: the button with the red spring, after ReHarmoniSer)
- **A whole piece:** click a piece and press ReTimEr. The piece - from the edit point before it to the edit point after it (any fix joins and snips inside it go along) - is retimed evenly, together with **20 s of its take on either side**, so its edit points can still be trimmed afterwards. The pieces after it move along.
- **Marks 1 - 2:** only the music between the marks, with a **ramp in** (the speed glides from normal to the new speed after mark 1) and a **ramp out** (back to normal before mark 2), each in seconds, 0 = at once - for example at once at a bar line or the start of a phrase, then easing back before it hands over to another take. Everything after mark 2 moves along. A mark on (or within 60 ms of) an edit point's crossfade is taken as being on the edit point: the take before it stays exactly as it is, the one after it is retimed from its start (the window says so).
- The window shows the **selected length**; set the **new length** as a time or as a **percentage** (105 = 5 % longer, slower) - typing in either box makes it the one that counts - with the speed that gives, and a picture of the speed along the part.
- **Make retimed audio**, then **Play original** / **Play retimed** (from 1 - 10 s before the part; in the window Space plays the retimed version, O the original), then **Write back to clip**. Nothing in the edit changes before that; **Undo fix** or **Ctrl + Z** takes it off again. The new files go into Recorded Media/Fixes; the originals are never touched.
- **Every track together, through one stretcher** (Signalsmith Stretch): the time differences between the microphones stay exactly as they were, so the image does not smear. Edit points inside the part keep working: each take is stretched on its own, with 5 s of handle at its edit points, and the crossfades stay with the music.
- Inside a take, the retimed audio takes over just before mark 1, through a 30 ms crossfade where the two are still exactly the same sound. Once audio has been stretched it is no longer in step, sample for sample, with the original, so after mark 2 the retimed take **runs on** at the normal speed to the end of its piece when that is within 30 s (it is then never crossfaded with an untouched copy of itself); further than that, it **hands back at the quietest moment** of the next 3 seconds, through a short equal-power crossfade. The window says which it did.
- The automation, the pieces' volume changes and any overdub over the part go with their music. Your markers, the listeners' comment flags and the visual guide stay where they are (the guide is what you are matching). The LTC track is not stretched: a retimed part has no timecode.
- From half to twice the length; within about 10 % either way it is at its cleanest.
- Marks 1 and 2 stay where you put them, so after Undo fix (or Ctrl + Z) the same part can be tried again at another percentage straight away. A piece that is waiting for corrected audio (Export for Processing) is never cut or retimed - also just outside the marks, where the retiming runs on or takes over - the window asks you to re-link it first.

**Also**
- **Undo keeps the INSERT flag in front of the same piece** when the change it undoes had altered how many pieces come before it (a retime, a snip). Before, it could end up one or two pieces further on, and the next take would have gone in the wrong place.

## 2.102.0
**Space and Stop answer at once** (the stalls in the last log)
- **Play no longer holds the program up while it reads ahead.** The window carries on at once; the sound starts as soon as the first third of a second has been read (the playhead waits for it), and the rest is read while it plays. Before, Play waited for over a second of audio to be read first, and asked the disk about every file of the edit - thousands of them in a well-corrected edit, a quarter of a second at every press. Now only the files of the first few seconds are checked; a file that has gone further on plays silent and the log names it.
- **Space and the Stop button no longer wait for the reader to stop and its memory to be freed**: that is done by a thread of its own, after the audio has left it. (Every other stop - a process window's Stop or Revert, closing - still closes the files at once, so preview files can be deleted straight away.)
- **Undo is quick in a big edit.** Half a second after every change Fermata keeps the previous state for Undo; for a big edit that took up to a second, and if you pressed Space in that moment, nothing happened until it was done. It now keeps a plain copy (under a millisecond for the same edit).
- **Saving happens out of the way.** The automatic save takes a quick snapshot (a few tens of milliseconds) and writes the files on a thread of its own - turning a big project into text and making sure the drive has it took a few hundred milliseconds, all of it in the way of the screen and the keys. It also waits for a quiet moment now: not just after Play or Stop or a change, never with a mouse button held, never while recording, and at most every 30 seconds; while the music plays it saves only once 5 minutes have gone by (so a long mixing session is never left unsaved), and after 5 minutes of changes it saves at the next quiet moment. There is no longer a save the moment you press Stop. Starting and stopping a recording still saves at once (in the background), and Save, opening another project and closing still write everything there and then.
- If an automatic save cannot be written (a drive that went away), it says so as before, and the next save writes everything again. **Close or Quit without saving** now writes that failed automatic save again first, so what was saved automatically really is on the disk.
- **The log says when the program was held up, and by what**: "Stall watch: main thread busy for 270 ms at 21:05:31 (starting playback)". A press of Play or Stop that was slow is logged with its timings too. If anything still stalls, the log shows what it was.

**Visual guide track in the edit window**
- Right-click a track's clip in a take window and choose **Use as edit window visual guide track**: that track's audio of the take - the part between 1 and 2 if they are set in that take, otherwise all of it - appears in a grey **GUIDE** lane above the edit's tracks. Typically the run-through recorded at the start of the session, on the ORTF or omni pair, to see how long the gaps between the phrases were.
- **Drag it sideways** anywhere along its lane to line it up; it can start before 0:00 (that part just drops off), and it never makes the edit longer. Right-click it to put its start at 0:00 or at the playhead, hide it, or remove it.
- Its **S** button (where the tracks have theirs) makes Space play **only the guide**, through the edit's mixer on its track, so it is never mixed up with the edit itself; S off, the guide is silent. S is off whenever the window opens.
- The **Guide** button at the top of the edit window shows or hides it. The guide never plays with the edit and is never bounced or mastered; it is saved with the edit, and moving or replacing it can be undone.

## 2.101.0
**Snip (F1 in the edit window)**
- **F1 puts a snip at the playhead:** the piece there is cut with a short normal crossfade (30 ms, equal power, centred on the playhead). It is not an edit point - it gets no number (the edit points keep theirs) and its flag says **sn**, like an offline fix's **fx**. It works while the edit plays, at the moving playhead, and playback carries on.
- The new snip is selected: press **T** (or double-click its **sn** flag) and the Trim window opens on it. Roll the two sides into each other to take a moment out - keeping the breath, losing the one singer who came in a fraction early. The Trim window says "Snip"; next / previous fade skip snips, as they skip the fx joins.
- Not too close to a crossfade or the end of a piece (its own 30 ms crossfade must fit), and not in a piece waiting for corrected audio: the notice says why.
- Snips are kept by Save, Undo and Redo; a take window shows "I sn" / "O sn" where a piece of the take meets one. A Repair, ReTouch or ReHarmoniSer pass over a snip treats it as a real join (two streams), so the roll is never lost.

**Pitch pipe: keyboard sound**
- New tick box **Keyboard sound** (beside Tone): a simple keyboard note instead of the reed. It strikes, settles to a steady level while you hold the key (so it never fades away as a reference), and stops quickly when you let go. Same notes, tunings and chords; made inside Fermata (no samples, nothing to install). Remembered with the project.

## 2.100.0
**Imports that put every take on tracks of its own** ("Rorate Caeli SPOT4 19 18", "Rorate CaeliAB 01" ...)
- **Moving the clips by name now sees through the numbers at the end of a name.** Right-click one of the imported track names and choose *Move the clips of all ... tracks named like this onto the tracks named in their names...*: "Rorate Caeli SPOT4 19 18" goes onto SPOT4, "Rorate CaeliROOM 414 01" onto ROOM 414 (SPOT1 and SPOT11 are told apart). Hundreds of tracks go in one go; the question lists one line per track they go onto ("SPOT4  <  Rorate Caeli SPOT4 01 and 20 more"), and Fermata then offers to delete all the emptied tracks. One Ctrl + Z puts the clips back.
- **Import window: new tick box "One set of tracks"** - each file goes on the project's track named in its file name, whatever numbers or piece name are round it, so the takes line up on the tracks you already have instead of making new ones. A file with no such track gets a new track named without the numbers, which the other takes then share. The list in the import window shows where each lot of files will go. Fermata remembers the tick.

**Closing a window that is playing or recording**
- Closing a take or edit window (its X, or a Stream Deck key) **stops what it is playing**. Before, the sound went on with no window left to stop it from.
- The take window being **recorded into cannot be closed**; a message says to stop the recording first.

## 2.99.0
**Moving clips onto another track** (for an import that put the audio on new tracks of its own - "VivienneSPOT1" beside the empty "SPOT1")
- **Ctrl + Shift + drag** a clip up or down in a take window: the clips the selected takes have on that track go onto the track you let go on, and stay exactly where they are in time. Select the takes first - **Ctrl + A** (new) selects every take, Alt + drag or Ctrl + click choose some; a clip of a take that is not selected moves on its own. While you drag, the clips show on the track they will go to, with "Move 4 clips: VivienneSPOT1 > SPOT1"; held at the top or bottom of the window, it scrolls. It turns red and says why when they cannot go there - a take that already has audio on that track, mono clips onto a stereo track (or the other way round), the LTC track - and then nothing is moved. Ctrl + Shift + click without dragging still adds a take to the selection or takes it out. Hold Ctrl + Shift over the window and the hint box says all this.
- **Right-click a track's name:** *Move its 4 clips onto SPOT1* (the track its name ends with - the longest such name, so "VivienneM50 ROOMS" goes onto "M50 ROOMS", not "ROOMS"), *Move its 4 clips onto another track* (any track), and *Move the clips of all 22 tracks named like this onto the tracks their names end with...*, which lists every pair and asks before it moves them all.
- After that one, the tracks the clips came from are empty, and Fermata offers to **delete them from the project** in one go. A track with no audio on it anywhere also has *Delete track ... from the project...* on its right-click menu (and *Delete the 3 selected tracks from the project...* when several are selected), so they need not be deleted one at a time in the Project Designer. Only tracks with nothing on them in any take window or edit can be deleted from here.
- The pieces of edits made from those takes move with them (the same audio, so the same track); an edit with its own list of tracks gets the new track beside the old one. A track removed from the take window comes back when clips are moved onto it. The audio files are not touched (they keep their names on the disk).
- **Ctrl + Z** puts the clips back (all of them in one step, also after *Move the clips of all...*). Deleting a track cannot be undone; Ctrl + Z after deleting the old tracks leaves the clips where they are, rather than putting them back onto a track that is gone (where they would vanish).

## 2.98.0
A sweep through everything added since 2.71, the Stream Deck code first (that is where the crash was).

**The crash**
- **Fermata no longer crashes with the Stream Deck connected.** The log you sent ends in `RemoteControlServer::broadcast`. Twenty times a second Fermata sends the Stream Deck what to show; the text was handed to the network as a pointer into a piece of text that had already been thrown away. Most of the time the memory still held it, now and then it did not, and Fermata stopped. The control port is rewritten: each Stream Deck (or Neo) connection has a thread of its own that does all its sending and reading, and Fermata only puts a copy of each message in that connection's queue. So nothing points at text that has gone; Fermata never waits for the Stream Deck (before, a Stream Deck that stopped reading could hold up the whole program); a long message the network takes in several goes is finished properly (it could come out garbled); and a Stream Deck that stops reading altogether is let go once 4 MB is waiting for it - it connects again by itself, straight away. `fermata-log.txt` notes when a Stream Deck connects and disconnects, and why. Tested with a test program of its own (messages in and out, a controller that stops reading, eight controllers at once, many threads at once), also under the memory and thread checkers.

**Stream Deck (plug-in 1.8.0)**
- **Three new dials:** **Time of day** (Fermata's clock), **Session time left** (the session timer of the Take Display: white, amber in the last 10 minutes, red OVER TIME when it has run out) and **Take number** (green "The next take is: 12", red "This take is: 13" while recording). They do nothing when turned or pressed, so they can go on any dial.
- The old Pan command of the control port is gone (no key has used it since plug-in 1.5).

**Found in the sweep: crashes**
- The Stream Deck closing the Edit window (or a mixer, or the Meterbridge) while one of its menus or pop-ups was open crashed Fermata. Now it is not closed while a menu or message is up (the notice says so).
- Loading a plug-in onto linked mixer strips crashed Fermata if the plug-in showed a window while loading (a licence or trial window) and the mixer redrew its strips meanwhile.
- The S1 controller crashed Fermata if a strip was touched after the mixer it showed had been deleted (or the project closed); and CONTROLLER Off did not stop the strip controls.
- A ReTouch / Noise mode window open while Windows shut Fermata down (restart, log off) could crash it on the way out, and delete the files of fixes the last save had just put in the project. Open tool windows are now closed first.
- Noise mode: the sharp picture of a long, zoomed view could crash Fermata when the computer ran out of memory; it is capped now and the error is caught. A memory error while measuring the spot-mic alignment ended Fermata; now the window says so.

**Found in the sweep: things that could lose work**
- **A take marked as the room tone was not saved** (unless something else in that take window changed too). It is saved, and the mark is an Undo step.
- **Undo or Redo in an Edit window put every automation row back to one** (the rows you add with the + boxes). The rows are kept now.
- **Noise mode and the ReTouch window ask before throwing fixes away.** Closing with fixes not yet written back (Finished, Cancel, the X, or Escape - easily pressed) used to throw them away without a word; now you are asked whether to keep them (Noise mode) or throw them away. In the two stream windows of an edit point, Escape no longer hides one of the two windows (it left it open but out of sight); it does nothing there.
- **Noise mode: a box shorter than 60 ms (about the size of a click) was not put into the edit** although the window said it was done, and on a longer box the outer 15 ms kept some of the old sound in the cross-fades. The piece that is put in now reaches a quarter of a second past the box on each side (the joins lie on sound the fix did not change).
- **Pressing Align in another window while the spot mics were being measured** saved the measurements into the other piece. Changing the piece now stops the measuring.
- A file that could not be opened (Open project) left the open project saving a second copy of its window files ("Piece 1 (2).fmtake"). And a window file of another project could be tidied away by this one's save.
- The autosave could save the preview files of a ReTouch fix being listened to into the project (a crash then would have reopened the take with the previews in it and no Undo fix). Nothing is saved automatically while a preview is in.

**Found in the sweep: things that did the wrong thing**
- **De-click on a short area did nothing at 96 and 192 kHz** (an area of 30 ms or less, round a click you marked: at 96 kHz anything over 15.6 ms was left as it was). It is mended at every rate now, and the De-click report after it is right.
- **De-click in Noise mode finds lost samples on all the tracks together** (they are one event on every track), as the ReTouch window does: before, each track looked for itself, a single odd sample on one track could be taken for one, and the tracks could then be mended differently. The time squeeze that puts them back stays inside the piece that is put in.
- **Noise mode: Denoise with a room-tone box (L) removed much less after the room tone itself had been denoised** (the profile was learned again from the denoised sound, about 12 dB too low). It is learned from the sound as it was when you pressed L. The ReTouch window's picture had the same fault (it learned from the fixed sound, the written file from the original, so what you heard was not what was written).
- **Noise mode: Denoise over a long box** (minutes of a piece) ran out of memory ("Something went wrong while processing"); it is done in pieces of 15 s now, with the same result (a box of up to 15 s is done exactly as before).
- **Denoise with the project's room tone said "done" but left a track as it was** when the room tone had nothing for that track (a track added later) or was learned at another sample rate. Now it says which track and what to do.
- **The low cut of a strip made after the audio device started** (a new track, a new cue mixer) was designed for 48 kHz: at 96 kHz an 80 Hz low cut cut at 160 Hz, until the device restarted.
- **Automation on a spot mic with time alignment came 5 - 30 ms early** (the alignment delay comes before the track's fader, pan, sends and plug-ins); it is read that much later now.
- A cue mixer following the processing mixer had a dead level meter on the Stream Deck.
- Mastering: changing the Level mode copied the number in the box into the other mode (a loudness target became -1.0 LUFS).
- The Pitch Pipe and Click windows stayed open across Open / New project and showed the old project's settings while the new ones sounded; they close now.
- After a long press or right-click on a mixer's LC key, the next click on it did nothing.
- A waveform whose file could not be read was saved flat and shown flat in every later session.
- A new project showed (and saved) the Display Organiser layouts of the project before it.
- The S1 controller's "(none)" port choice did not stick; its display is now sent one line at a time (less MIDI).
- The Trim window's slip boxes, the track names of the Edit window (Shift + click across buses), double-click on the take being recorded, and the mixer's refresh with two mixers open: small fixes.
- The talkback mic could drop out for a moment on the stage speakers while talkback was open.
- Many inputs (a RAVENNA driver can have 256) made naming the inputs slow enough to fill the program's time while a Stream Deck was connected; the device names are worked out once now.
- Opening a big project with one audio file missing checked every file of it again; the quick check now leaves out the takes found whole last time, as it should.
- Measuring the pitch from a box over digital silence said "Every channel is turned down in the visual mixer"; it now says the box may be silent.

**Tidying (nothing you will see)**
- The take-window denoiser of 2.77 - 2.80 (whole files, "Other tracks") had been left in only for the tests; it is gone, with its tests (the denoiser's own tests against the reference are kept, and new ones cover what Noise mode and ReTouch use). Leftovers of the old De-click window, unused settings and drawing code, and out-of-date comments removed throughout.

## 2.97.0
- **Stream Deck: open / close keys** for the Edit window, Take Display, Display Organiser, Media and Mastering (new `openwin` command; the desk message tells which are open or minimised). Needs plug-in 1.7.0.

## 2.96.0
- **Tab now goes on to the next input name after you type.** Naming the ASIO inputs one after another on the main window: typing a name and pressing Tab used to lose the focus (the rows were rebuilt when the name changed); now the next name box is selected, ready to type.
- **Stream Deck: Mark 1, Mark 2, Align Spots, Search for bar, Trim Window, Markers, Feedback Markers, Slip Left, Slip Right** work on the take or edit window used last (new `wact` command; the desk message tells which are lit). Needs plug-in 1.6.0.

## 2.95.0
- **Double-click a take in the Take window** and the box for the bars it starts and ends in, and its notes, opens straight away (on the waveforms; double-clicking the banner at the top still opens the take's settings as before).
- **Shorter input names: `36-BHAP-12`.** The channel names on the main window (and on the Stream Deck) are now the ASIO number, the device and the channel in that device, two digits each: `01-MT48-01`, `36-BHAP-12`. The devices can be in any order; the ASIO number is the input's place in the driver's list. An input with no device known shows its number and the driver's name.
- **Stream Deck: a strip layout** (plug-in 1.5.0): columns of Name, 48V, Low cut and Phase tiles per input, previous / next / Gain / Pan keys, and dials for the gain or pan of four columns and the processing mixer's main output. Needs no other change in Fermata than the new names.

## 2.94.0
- **Notes on a take.** Right-click a take in the Take window, choose **Bars it starts and ends in, and notes...**, and the box now has a **Notes** field under the two bar numbers (Ctrl + Enter closes it with OK). A take with a note shows a small note mark in its banner, and the note appears as a tooltip when you rest the pointer on the take. The notes are saved with the project, come back with Undo / Redo like the bar numbers do, and are in the take sheet: a **Notes** column in the CSV and a "Note: ..." line under the take in the PDF.
- **Fermata can be driven by a Stream Deck + XL (36 keys, 6 dials).** The control port on `127.0.0.1:7788` (the one the Stream Deck Neo plug-in already uses) has new commands and two new messages; the Stream Deck plug-in 1.4.0 uses them (see its README). The Neo keeps working as before. What the plug-in can now do:
  - **Windows:** open / close the Meterbridge, Pitch Pipe and Click windows; **minimise every window but the main one** and bring them back with the next press; open the Take window, minimise it, or bring it back (it is never closed); **Arm all / Arm none** (not while recording); **WaveColour** on / off; **Loop** on / off in the Take or Edit window used last.
  - **Inputs:** one tile per driver input (up to 64, in pages) shows its name, gain, level, monitor mode, 48V and TALK; pressing one selects it. The **preamp keys** (Mic / Line, 48V, Phase, Low cut, Pad) take the same steps as the keys in the main window, on the selected input; so do **Monitor** (E, S, S-L, T on the tracks fed by that input) and **Talk mic** (the input in or out of the talkback mic).
  - **Dials:** the main output fader and mute of the processing mixer (always dial 1) and cue mixers 1 - 5 with a left / right level meter; the Stage speaker panel's Playback level and the first two talkback mics; the preamp **gain** of the selected input; the **pan** of its track (a mono track: left to right; a stereo track: the left channel first, a push moves the right channel).
- **The Stage speaker panel follows the Stream Deck.** If it is open while a level is changed from outside (Stream Deck dial), its faders move with it instead of staying where they were.

## 2.93.2
- **The playhead no longer stutters when the waveforms are zoomed in.** Zoomed in far enough to see the real peaks (and the more so the further in), the window opened and read the audio file of every track again on almost every refresh of the playhead, up to 60 times a second for each track. Where that is slow (on Windows every open can wait for the virus scan) a refresh took 12 to over 100 ms instead of 3, and the playhead missed a beat. Now each file's audio is held in memory for about 5 seconds around the playhead and the next 5 seconds are read ahead by a thread of its own, so the playhead only ever draws from memory. Measured here: 2000 file reads over 300 refreshes zoomed in, now 20 (the first ones, when the play starts or the view jumps). The Take window gets the same.
- **The playhead line in `fermata-log.txt` also says how many times a waveform file was read** during the play ("waveform file reads: N"). It should be a handful per play now. If you still see a stutter, send me the line again.

## 2.93.1
- **The tab keys no longer stay lit.** In the spectral window (and the Pitch window's two tabs) the **ReTouch** tab stayed lit whichever tab you chose, so two tabs looked chosen at once. Only the tab that is showing is lit now, whatever order you click them in.
- **The button that does the work is in the same place on every tab.** **ReTouch [R]**, **Gain [G]**, **De-click [D]** and **Denoise [N]** are all in the bottom right corner of the tool panel (Gain and De-click used to sit up beside the tabs, ReTouch and Denoise at the right). Gain's one-line explanation and De-click's Click sensitivity stay at the top. Same in Noise mode.
- **The tabs show their keys too.** The four tabs read **ReTouch [R]**, **Gain [G]**, **De-click [D]** and **Denoise [N]** (the buttons that do the work already did): the key brings the tab up and does the job. The tabs are 20 pixels wider for it.

## 2.93.0
- **De-click no longer adds clicks of its own.** Run on a quiet, hiss-free 96 kHz recording with a room click in it (a thump of the room, not a digital click), at a high sensitivity, it left small new clicks where its repairs met the sound. Cause: a repair predicts the missing sound from the sound on both sides. A click that has a tail (a thump of a room dies away smoothly) reaches past the stretch that was found; the tail left outside is still the click's, the sound inside is now the music, and where they meet there is a small step - a click of its own. The next pass of the finder, at a high sensitivity, found that step, repaired it, and left another a little further out. Now the join of every repair is looked at (the sharpest feature at each end, against the normal grain of the sound round it). If it stands out, the repair is widened into the tail on that side and made again from the untouched sound (up to six tries, at most as far as the repair is long, 24 samples at the least, on each side). If that does not get there, what was taken out is let die away outside the repair over up to 160 samples, a slope instead of a step. And if even so the join is sharper than the click it replaces, the sound is left as it was. The same is done for the final clean-up of lines the picture check still finds, and for a short area you mark by hand. On the 15 tracks of the report the new click-like spikes after a de-click went from 5 (sensitivity 9) and 11 (sensitivity 10) to none, and on a made-up quiet piano with 30 room-click bursts from 45 to none; the clicks themselves are still found (7021 repairs before, 6883 after). It is not slower (at sensitivity 10 the busiest track takes 1.5 s instead of 3.6 s, as the chain of repairs stops). A low thump of the room has hardly any sharp edge for a de-clicker to find: it mends the edge it can find and leaves the rest - ReTouch is the tool for that.
- **Key 4 in a Take window overwrites; Shift + 4 inserts.** The marked part of the take (marks 1 and 2) is now put at the red playhead of the Edit window on top of what is there: the same length of the edit is replaced, nothing else moves, and the status line says where it went and how many seconds it replaced. The two joins get the usual default cross-fades, for you to adjust afterwards. **Shift + 4** (or Shift + click on the **To playhead** button) does what key 4 did before: cuts the piece under the playhead and pushes everything after it later by the length of the part. Overdub windows are as they were. Key 4 inside the Edit window works the same way (4 overwrites, Shift + 4 inserts).
- **Noise mode has the same tabs as the spectral window.** **ReTouch**, **Gain**, **De-click** and **Denoise** in a block on the left, the controls of the chosen one beside them (key **R**, **G**, **D**, **L** or **N** brings the tab up and does its job as before), the transport (Start, Back 5 s, Play / Stop, Forward 5 s, End, Loop, the clock) and **Undo / Write back to clip / Finished** in one row under it, and the picture gets the rest of the height. The tab is remembered. The Method and Direction boxes are shorter (**Method: Attenuate**, **Direction: Horizontal** ...; the tooltips explain), the sliders are 140 pixels with the number, and the room tone line in the Denoise tab is short (the full sentence is its tooltip).

## 2.92.0
- **The Trim window has its own waveform size.** The **.** and **,** keys in a Trim window make the waveforms there bigger / smaller and nothing else: the Take and Edit windows keep their size (and the keys there leave the Trim windows alone). The size is remembered between sessions: the next Trim window you open, today or next week, opens at the size you last left one at.
- **The tools at the bottom of the spectral window (ReTouch, De-click, Denoise ...) have a tab each, so the picture is as big as it can be.** Four tabs in a block on the left - **ReTouch**, **Gain**, **De-click**, **Denoise** - and only the controls of the tab you chose show beside them, with that tool's own button inside: **ReTouch** (first row: Method, Direction, Bands, Multi-resolution, Link stereo; second row: Strength, Surrounding length, Before <-> After and **ReTouch [R]**), **Gain** (**Gain [G]**), **De-click** (Click sensitivity and **De-click [D]**), **Denoise** (Amount, Residual, **This box is the room tone [L]**, the room-tone caption and **Denoise [N]**). The keys R, G, D, N and L work from any tab and bring their tab to the front. The tab you used last is remembered. Under the tabs, one row holds **Play / Stop / Loop / Listen to** (and the progress bar of a scan or a fix) and **Show fixed / Show before, Undo, Write back to file, Cancel**. All of it takes about 100 pixels of height (the old rows took about 160), so the picture grows by the difference. The sliders are short (140 pixels with the number, instead of stretching across the window). It uses the width first: the panel is two rows high on a normal window and grows only where the window is narrow (a stream window at half a screen gets an extra row for ReTouch's tick boxes and for Before <-> After, and the Write back row goes under the Play row). The controls a method does not use (Direction and Surrounding length for a stray consonant, Bands and the two ticks for Replace, Before <-> After for Vertical) leave no gap: the ones beside them move up. The Method and Direction boxes have shorter names (the long explanation was always in the tooltip); the room-tone caption is short (its tooltip has the whole sentence).
- **A playhead record in `fermata-log.txt`.** When a play in an Edit window ends, one line says how steadily the playhead moved: how many times the screen refreshes came late (and where on the timeline), how many times the playhead stood still or jumped, how many redraws took over 12 ms, how many whole-window redraws there were, and the playback underruns. It costs nothing while you work (a clock read per screen refresh). It is there to find out what makes the playhead stutter in some stretches of an edit and not in others.

## 2.91.0
- **Re-HarmoniSer: a piano note struck under the choir no longer makes the singing dip.** When a note is struck on the piano inside the box, its even overtones lie almost exactly on the singer's overtones, and for as long as the piano note stood out the pitch line of the boxed voice was taken by it: the line jumped onto the piano's steady pitch (a thing no singer does), the voice was corrected from that wrong line, and the dip was heard at the strike, with the line bending back up when the piano died down. Three changes in the measuring and the retune: (1) **a sound that is only there for a part of the note** (a piano note struck inside the box, one that dies away in it, another singer who joins) is now kept apart too, for the stretch where it stands clear of what is beside it, held flat on either side of that stretch - before, only a sound that was there for 70 % of the note or more was; (2) **when the boxed line is taken by a steady sound that has just arrived** (the line jumps 15 cents or more, then stays still, and the sound on it at least doubles at the jump), the voice is looked for again with that sound taken out, near where it was just before and after, and when it is there, standing clear, the line is the voice's again over the stretch; the steady sound is kept apart for as long as it sounds, so the retune leaves it alone; (3) the retune moves the voice and **keeps the sound that is beside it where it was, only while it sounds** (before the strike and after it dies away nothing is held back). On the example this was made for (soprano high, alto low, choir and piano, a piano note struck at 3.5 s): the soprano's line is continuous through the strike, and the piano's own overtones in the piano microphone are not moved (a few cents at most). The line also stays on the singer at two other places of that note where it had slipped off her before (about 1.5 - 2 s and 4.9 - 5.7 s; against the spectrogram the old line sat 20 - 40 cents under the singer's partials there), because the voice is now followed again over the whole note whenever a sound that comes and goes is found beside it; elsewhere the line moves by 1.5 cents (rms) at most. Where a singer's pitch and the piano's line are within about 10 cents of each other for the whole of the strike (inside the width of the vibrato) the two cannot be told apart and it still behaves as before.

## 2.90.1
- **The mixer's RMS meters fall to nothing when playback stops.** With the meters showing RMS (alone or with the peak), a strip's RMS bar stayed at the level it had when you paused, for ever. The RMS of a strip is only worked out while its mixer runs, and a mixer stops running once playback has ended and its tail (reverbs) has died away - the last value was left behind. When a mixer stops, the RMS of all its strips, buses and Ext Buses is now set back to nothing, and the meters fall to the bottom at their usual fall rate (the same goes for the RMS the control surface's meters read). A core test covers it.

## 2.90.0
- **The pitch pipe never bends a note when you let go.** In 2.89 a chord tuned pure major / minor jumped to the plain tuning's pitch for its fade-out (a pure third is 14 - 16 cents from the piano's), so the notes bent at the end. A note now keeps the pitch it started on from the first instant of its swell to the last of its fade-out, whatever is done with the keys (measured: the fade-out of a pure third stays within 0.1 cent).
- **A held note that is retuned glides** (changing the tuning, the key, the reference A, or lighting / unlighting a key while Play is held): in 50 ms, ending exactly on the new pitch, so you can listen from one tuning to another.
- **A softer pitch pipe.** The reed passes through a low-pass that follows each note's own pitch, the breath noise and the "chiff" at the start of a note are much quieter and darker, and the swell is a little slower (70 ms). A new **Tone** slider (**Soft** ... **Bright**, double-click for the usual setting) sets it; the note is as loud at every setting, and **Bright** is the reed nearly as it was in 2.89. Measured on A4: the energy above 3 kHz is 7 dB lower at the usual setting (18 dB lower on a low C).
- **The pitch pipe window**: two octaves (C to C, wider keys; **< Octave** / **Octave >** move them over the whole range), the same width and a taller window with more room between everything, **Plays to**, **Level** and **Tone** along the bottom.
- **Click: Soft has no note in it.** It was a pitched "bum" (a different note on the accent); it is now a pitchless "fum" - a soft thump whose body slides down in pitch, on dark noise, with the same slight swell - and the accent is the same sound, fuller, not higher.
- **Click: a Drum kit sound**: a kick on the first beat, a snare in the middle of the bar (beat 3 of 4, beat 4 of 6, beat 5 of 8), a hi-hat on the others (3/4: kick, hat, hat). Synthesised, no samples. The **Accent** box makes the kick firmer.
- **Click: a very quiet hi-hat on every quaver** (**Quavers** tick box, any sound; its own level slider, -40 to -6 dB below the beat): 8 to a bar of 4/4, between the beats as well as on them. A bar counted in eighths (6/8) ticks on every beat, in half notes four to a beat. Switching it on while the click runs never moves the beats.
- **Room tone and Noise mode are picture buttons** in the edit window: a house, and a point with its sound lines inside a circle with a line through it.
- **Noise mode, the bottom of the window.** Everything under the picture - buttons, settings, writing - is packed along the whole width into as few rows as it fits (three on a wide screen, instead of six), and the writing is smaller, so the picture gets the height.
- **Noise mode is a small program of its own.** A full transport row like the edit window's - **Start**, **Back 5 s**, **Play / Stop**, **Forward 5 s**, **End**, **Loop**, and a clock (double-click to type a time and jump there). Play carries on from the red playhead **to the end of the whole edit** instead of stopping at the edge of the page, and **the page turns by itself** as the playhead reaches its edge. **Loop** repeats the page you are looking at (the way it worked). Home / End keys; Space plays and stops; a fix made while it plays is heard at once and playing carries on.
- **The selection box in the spectrogram windows (ReTouch, De-click, Denoise, Noise mode, Room tone ...) keeps its other side when you resize it.** A box drawn the wrong shape (a flat line, a narrow strip) lost its height when you dragged its end to change the width, because the edges of a thin box lay inside each other's reach, so the end of the box was taken as a corner. Now a left or right edge changes the width and nothing else, a top or bottom edge changes the height and nothing else, and only a real corner (on a box big enough to have one) changes both; on a flat or narrow box the end is its short edge. The edge also stays under the pointer where you took hold of it instead of jumping to it, and cannot be pushed through the opposite edge. A core test covers the rules.
- **Mixer faders: a down arrow and an up arrow beside the level read-out** (the same height as it): each press moves the fader 1 dB in the direction it points; held down it repeats. On every audio track, bus and VCA strip; it goes through the same path as the mouse, so linked strips (Shift + Alt) follow.
- **The playhead no longer leaves a shadow behind it** (the Manuscript UI's gold line has a soft glow; the strip redrawn as the line moved was narrower than the glow, so a band of glow stayed behind the line from where playing began). Edit window and take window.
- **The Trim and Bounce Out buttons of the edit window are lit only while their window is open** (the Bounce Out window is open while it bounces). They were gold all the time.
- **A plug-in parameter that is a switch or a selector can only be automated to its own positions.** Automating a compressor's **Bypass** (or any on / off or stepped parameter) used to draw a straight line between the points, so the plug-in was sent every value between off and on. The lane now asks the plug-in how many positions the parameter has (a switch has 2, a selector 3 to 100; a smooth control, such as a threshold, reports none and stays smooth): points are placed on, and dragged between, the positions only (the readout names the position the plug-in gives it - "Off", "On", "Peak" ... - with "(2 of 2)"), the lane is drawn as a staircase with a guide line at each position, and during playback the value of the earlier point **holds until the next point is reached** and then jumps - no value in between is ever sent. A lane saved with in-between values (an older project) plays on the nearest position.
- **In the Manuscript UI the writing of a lit key is always the dark ink, as on the lit LC and 48V keys.** The mixer's **OUT** key (lit: green in the Fermata style UI, gold in the Manuscript UI) had gold writing on a gold key, so it could hardly be read. The writing of any lit key was taken from its on-colour's brightness; a lit key is gold whatever its on-colour, so now it never uses gold writing.
- **Playing from the middle of a plug-in lane starts with the lane's value.** The plug-in is now set to what its lane says at the play position before the first sound (and told again in the first few blocks of the play, in case it ignored the first), instead of keeping whatever the last play left in it until the next automation point is crossed. A compressor's **Bypass** that an earlier play left bypassed is un-bypassed at once when you start inside a stretch where its line says "not bypassed". A value is only counted as delivered when the plug-in really took it (a busy plug-in is tried again). **If it still happens:** every play now writes to `fermata-log.txt` a line for each plug-in lane, "Automation: play starts at 62.00 s, Pro-C 2 / Bypass set to 0.000 (2 positions)" - send me that line and the time you started from.
- **Several automation lanes on one track, Int Bus or Ext Bus.** With **Automation** on, every audio track, Int Bus and Ext Bus has a **+** box (the first row of it) that adds another row under it, and a **-** box that takes one away (on an extra row, that row; on the track's own row, the last extra one). Each row shows one lane - choose what with the label on the left of the row (Gain, Fader, Pan, a send, a plug-in parameter - and, for the first time, an Ext Bus has its fader and its plug-in parameters automated, too). A new row starts on the first of Fader, Pan and Gain that no row of that track shows yet. Up to 12 rows. A lane that already has points is marked "(automated)" in the label's menu.
- **The lanes play and are written whatever the rows show.** Which lane a row shows - or whether the row exists, or the Automation button is on at all - only decides what is drawn: the automation behind it keeps its points, is played and is part of Bounce Out. (Before, the automation was played only while the Automation button was lit.) Taking a row away that shows a lane with points says so: the lane is still there, and any row can show it again. The rows are saved with the project (`laneRows` in the edit's file) and are not part of Undo.
- **The buses and VCAs are no longer a separate view.** The **Buses / VCAs** button and the **Reference waveform** box are gone: with Automation on, the Int Buses, then the Ext Buses, then the VCAs are listed under all the audio tracks, in the same window, each with its lane rows (a VCA has the one: its fader). The track list can still be reordered by dragging a track's name - its lane rows go with it.
- Project files carry `laneRows` (in an edit's file), `pitchPipe.tone`, `click.quaverTicks` and `click.tickDb`; `click.sound` can be 4 (Drum kit) and `pitchPipe.lowestC` up to 84 (older versions ignore them).

## 2.89.0
- **Pitch pipe** (the new **Pitch pipe** button on the menu bar). A three-octave keyboard (**< Octave** / **Octave >** move it) that plays a soft reed note, like a real pitch pipe, on the outputs ticked under **Plays to** (**Choose...** lists every output of the interface): the stage speakers for the performers, or only your control-room speakers, so that you and the producer can check a note during a take without the room hearing it. Click a key and hold it: it sounds while you hold it (a quick click still gives a short note); slide along the keys for one note after another. **Chord**: tick it, click the keys of the chord (they light up; click a lit key to take it out, **Clear** for all), then **hold Play**: the chord sounds until you let go. **Reference A**: 415, 430, 432, 435, 440 (the default), 442, 443 or 466, or type any pitch from 380 to 500 Hz. **Tuning**: equal temperament, just intonation, Pythagorean, quarter-comma meantone, Werckmeister III, Vallotti or Kirnberger III, each built on the **Key** you choose, with A always exactly on the reference; the line under the keyboard gives every note's offset in cents, the read-out the note, its frequency and its cents from equal temperament. **Chord tuning** (with Chord ticked): **As the tuning**, **Pure major chord** (the major third 13.7 cents lower than a piano's, the fifth 2 cents wide) or **Pure minor chord** (the minor third 15.6 cents higher), tuned on the chord's root, which is found even in an inversion. A level control; everything is saved with the project. Nothing the pitch pipe plays is ever recorded or bounced.
- **Click** (the **Click** button on the menu bar, lit while it runs). The tempo (20 - 300 bpm: type it, drag it, or **Tap** it in), the bar (beats, and the note that gets the beat), **Accent the first beat of the bar**, and four sounds: **Click**, **Woodblock**, **Soft** (a rounded "fum - bum" with a slight swell into it, easier to play with than a hard tick) and **Low pulse**. Its own outputs (**Plays to**) and level. **Start** / **Stop** by hand: it is not tied to Play or Record, has no count-in and is never recorded; lights show the beat of the bar, and changes are heard at once, even while it runs.
- **Spot-mic time alignment** (**Align** in the take window and the edit window). Give every track its role - **Main** (the main pair, or two main pairs used together: an omni pair and an ORTF in line, say), **Spot**, **Distance** (room, hall, ambience) or **Not used** - or press **Guess the roles from the names**. Record the run-through for levels and press **Analyse**: Fermata measures, from the music itself, how much earlier each spot hears its instrument than the main pair - no distances are needed - and delays every spot by exactly that, in every mixer; the recorded files are never changed. For each spot it uses the moments its own instrument stands out, and it is not misled by what a spot hears of instruments nearer the main pair (the soloists in an organ spot, say), so nothing has to be marked per instrument (marks 1 and 2 limit it to part of the take). **Pan counts**: a spot panned left is lined up with the left main mic, one in the centre with the middle of the pair. Fermata suggests a pan for each spot from where its instrument sits in the main pair's image (**Use**, or **Use all suggested pans**) - for a stereo spot pair one for each channel, since a pair over a choir hears the sopranos on one side and the basses on the other - and **Delays for the present pans** brings the delays up to date after a pan is moved. **Distance** mics are measured and checked, never delayed. Anything drastic is shown in red: a distance mic that hears the music before the main pair, a distance pair whose two channels arrive far apart, a stereo pair with a dead channel (patching), a reversed polarity, a spot that hears the music after the main pair (it cannot be lined up by delaying it), two main pairs that are not in line. **Every piece keeps its own measurements and delays** (players, mics, distances and the temperature change through the day), and the mixers use those of the piece being recorded, played or worked on; **Copy from another piece...** when two pieces share a set-up. **In post**: Analyse in an edit window gives the edit its own (until then it plays with the piece most of its audio comes from). **Alignment ON / OFF** switches every delay at once, to hear the difference; each spot's delay can be switched off or typed in. A delayed spot's mixer strip shows its delay ("Δ 12.40 ms") on the latency line. Bounces, the Mastering window's renders and its playback of the disc use each piece's own delays (the disc switches them in the pause before each piece).
- **Take sheet** (**Take sheet** in the take window's top row, or Project menu > **Take sheet of every take window (PDF and CSV)...**). Every take with its date and time, length, bars, markers (with their time in the take), the dud and room-tone marks and anything that went wrong while it was recorded (audio lost, cut short, waiting for corrected audio); each piece with its tracks, number of takes and time recorded. As an A4 PDF to print or send and a CSV for Excel, Numbers or Google Sheets, both saved in the project's **Take Sheets** folder; the message that follows opens the PDF or the folder.
- **Recorded files carry BWF metadata and a time stamp.** Every new recording has a **bext** chunk - a description (piece / take / track), Fermata as the originator, the date and time, the **time reference** (the time of day of the file's first sample, so Pyramix, Pro Tools, SADiE, RX and the like can place it at its time on a timeline), a reference code and the coding history - and the RIFF INFO that Explorer and most players show (title, project, a comment, the date, the software). Files recorded before are not changed.
- Project files carry `pitchPipe`, `click`, `alignEnabled`, `alignActive`, `alignSets` and each track's `alignRole` (ignored by older versions).

## 2.88.0
- **The Display Organiser, rebuilt.** The window is now a picture of your screen (in its real proportions) divided into parts. Pick one of the eight **shapes** along the top; **click a part** to choose the window for it from a menu grouped into Main window / Take windows / Edit windows / Mixers / other open windows (a closed take window, edit or mixer is opened when arranged; a part can be left empty); **drag a part onto another** to swap them; **drag the lines** between the parts to change the split (the four-window grid's inner lines move together). Nothing moves until **Arrange** (or Enter). The window list keeps itself up to date (no Refresh button). Only the screen the main window is on is arranged: Take Displays on other screens are left alone.
- **Saved layouts.** On the right: **the program's own** (Recording: main window above a take window; Editing: edit window above a mixer; Take and edit; Take above edit; Edit beside mixer; Take, edit and mixer; Mixing), which name a *kind* of window and take the one you used last; and **saved with this project** (`Save as...`), which name the windows themselves (a window that is gone falls back to the kind's most recent). Double-click a layout to arrange it straight away. **Save how the windows are now** reads the screen into the picture (up to four windows; the shape and lines that fit them best), so an arrangement made by hand can be kept. Delete removes a project layout.
- Project files carry a `layouts` list (ignored by older versions).

## 2.87.0
- **Driver inputs named by device.** The line under each input's name now says which device and channel feeds it - **THAP-12**, **Anubis-2**, **MT48-4** - from the Preamps setup and ANEMAN's patching (the connected device itself when Fermata is talking to it, the setup's own patching otherwise). An input no device covers keeps the driver's name with the start that every name shares taken off ("MAD Input 12" becomes "Input 12"), the line uses the whole width of the display before it shrinks, and the tooltip gives the device and the driver's full name. The same label is used wherever an input is chosen (mixer strips, LTC input, Project Designer).
- **Loudness on the Virtual Master and Listening copy tabs.** The Level box has three ways: **the peak at** a figure (as before), **EBU R 128** (-23 LUFS integrated, true peak no higher than -1 dBTP) and **a loudness target** of your own with a true-peak ceiling (Presets: -14 Spotify / YouTube, -16 Apple, -18, -23, -24). Per album (one gain for all the files, the album measured as one programme, so the balance between movements is kept) or per track. Loudness is measured as the broadcasters do (ITU BS.1770 / EBU R 128: K-weighting, 400 ms blocks, the absolute and relative gates) and peaks are true peaks (4 x oversampled, the peaks a converter makes between the samples). **The check**: every piece is measured before anything is written; if one cannot reach the target without going over the ceiling, a window lists those pieces with exactly how many dB of limiting or compression each needs, and asks: **Retain peak** (they stop at the ceiling and miss the target by that amount; per album the whole album comes down by the worst one), **Ignore** (the full gain, the peaks clipped) or **Cancel** (nothing is written; the renders are kept, so the next export is quick). **Loudness report** after an export: every piece's loudness, true peak and gain. The Listening copy tab has its own Level box (e.g. -16 LUFS for reviewers on laptops while the masters keep their peaks). The DDP tab is unchanged.

## 2.86.0
- **The low cut is zero latency unless you ask for linear phase.** The LC key now runs a Butterworth high-pass of the chosen slope (6 dB per order, so 6 to 96 dB / octave as before; Brickwall is a 24th-order roll-off, 144 dB / octave): the classic console low cut, no delay at any slope, the usual phase shift of such a filter, a fraction of the CPU. The panel has a new **Linear phase** tick (per channel, saved with the mixer): ticked, the channel uses the symmetric FIR of 2.84 - exactly linear phase, nothing smeared - and is held back by half its length, which the mixer's delay compensation makes up everywhere else; for post, not for monitoring. **DELAY** in the panel now reads "none" for the zero-latency filter and samples = ms for linear phase (so 80 Hz at 48 dB / octave at 96 kHz reads "17408 = 181 ms", the figure that surprised you: half of a 32,768-tap filter plus the convolver's block - the price of linear phase, which comes in three steps of length, 6 - 12, 18 - 36 and 48 and above, so neighbouring slopes show the same delay). The key's small print adds "lin" for a linear-phase channel. Everything is off and zero latency until changed.

## 2.85.1
- **The S1's eight bottom keys work out of the box.** From the Anubis Bridge's settings (the same S1, the same EuControl Mackie mode) the eight keys along the bottom - Shift, Control, Opt/Win, Alt, User 1 - 4 - arrive as Shift, Control, Option, Alt and the four cursor keys, so those are now the defaults, left to right: zoom out, zoom in, tracks smaller, tracks bigger, waveforms smaller ( , ), waveforms bigger ( . ), meter bridge, mixer. Learn still changes any of them. (The Mackie F1 - F8 codes do the same eight jobs for a real Mackie surface; nothing to do with the computer keyboard, whose F1 / F2 are untouched.)
- **The S1's own dB read-out shows Fermata's level.** The faders now stand where EuControl's scale puts each level (0 dB at 85 % of the travel, -20 at 36 %, +6 at the top - the bridge's calibration of this S1), so the number on the S1's display is the level in Fermata; a level above +6 dB puts the fader at the top. "Fader scale" in the Mixer controller window switches back to the screen's curve (+12 at the top) if preferred.
- **Mixer controller window**: how to set up EuControl (MIDI Setup > Select Mackie Application for ports 1 - 4, pointing at Fermata.exe; close Pyramix and other EUCON programs, EuControl gives the S1 to the EUCON program clicked last), and a **Copy Fermata's path** button for it.

## 2.85.0
- **The mixer can be driven from an Avid S1 - or any Mackie Control surface.** Set EuControl's MIDI mode to Mackie Control (MCU) and Fermata takes its ports (any port whose name says EuMidi / EuCon / Mackie is picked up on its own; otherwise choose them in the new Project > **Mixer controller** window, also reached from the **S1** lamp in the main window's top row, which is green while the surface is connected). The **CONTROLLER** box next to it (top row, beside DISK FREE) says which mixer the surface drives: **Follow Fermata focus** (the mixer whose window is in front, or was in front last - the default) or **Pinned** to one mixer by name, or **Off**. The surface shows eight strips of that mixer at a time - the audio tracks, then the Int Buses, Ext Buses and the VCAs shown in that mixer, in the mixer's order - and the **Bank** / **Channel** keys move along by eight or by one (the two-digit display shows the number of the first strip shown; the bottom line of writing shows the mixer's name for a moment when the surface moves to another mixer). The faders are motorised both ways and sit on the same scale as the screen's; touching one stops the motor fighting your hand. The dials turn the **pan** (a stereo track's left and right placements move together; the ring round the dial shows it); after the **Inserts** key (Plug-in in MCU terms) they turn the **preamp gain** of the track's input instead (0.5 dB a step, both inputs of a stereo track; the display shows the gain, "no pre" on an input Fermata does not control), Pan brings the pans back, and **Flip** swaps the dials and the faders. Each strip's **Mute**, **Solo** and **Select** keys do what they say (Select selects the strip in the mixer window, as a click on its name plate), **Rec** is the strip's **LC** key (low cut on / off), and pressing a dial centres the pan (or puts the gain at 20 dB); every one of these can be given another of those jobs in the window. The names are written above the strips, the fader levels below (the value just turned, for a moment), and the S1's own meters follow the levels (can be switched off). Everything the surface does goes through the same model as the mouse, so the open mixer windows follow it, and it is all remembered on this computer (not in the project).
- **The S1's eight keys along the bottom**, and any other key the surface has, can be given a job: in the Mixer controller window press **Learn** beside the job and then the key. The jobs: zoom out / in (time) and the tracks smaller / bigger in the take or edit window you used last (what the arrow keys do there), the waveforms smaller / bigger (the , and . keys), the meter bridge open / close, the mixer open / close (the M key), dials = preamp gain (Inserts), dials = pan, Flip, Bank left / right, one strip left / right, Play / pause, Stop and Record. Until you learn them, F1 - F8 and the cursor arrows do the first eight (F1 / Left = zoom out, F2 / Right = zoom in, F3 / Up = tracks smaller, F4 / Down = tracks bigger, F5 = waveforms smaller, F6 = bigger, F7 = meter bridge, F8 = mixer), and the Plug-in, Pan, Flip, Bank, Channel and transport keys do what their names say. A **MIDI monitor** at the bottom of the window shows every message the surface sends (and what Fermata sends, if ticked), so a key that does nothing can be seen and learned.

## 2.84.0
- **A low cut on every audio track and Int Bus**: the **LC** key on the strip, between the inputs and the inserts (the filter sits before the inserts). Click: on / off. Hold the key down (or right-click it): its panel, with the frequency swept over the whole range (10 Hz to just under half the sample rate; click the value to type it), the slope - 6, 12, 18, 24, 36, 48, 60, 72, 84, 96 dB / octave and Brickwall - the delay it costs and the curve it makes. 80 Hz at 48 dB / octave until changed; the small print beside the key says what it is set to; saved with the mixer. Every slope is **linear phase** (a symmetric filter: nothing is smeared, only held back), so the channel comes out later by half the filter's length (about 180 ms for 80 Hz at 48 dB / octave, more for lower cuts and steeper slopes, up to about 1.4 s for a 10 Hz wall): the mixer's delay compensation holds every other path back by the same, the strip's "samples" line and the panel's DELAY show it, and the whole mix simply arrives that much later. Meant for post: with it on, live monitoring is late by that much. A note on the sound: a linear-phase cut rings a little *before* a sharp attack (the steeper and lower, the longer), so it is worth a listen on timpani or a thump with the wall at a low frequency.

## 2.83.0
- **Waveforms drawn the Pyramix way.** The outline of every file is now kept at 16-bit precision (one lowest and highest sample per 256), so quiet passages and reverb tails keep their shape at any vertical zoom - before, the zoomed-out waveform came from an 8-bit thumbnail and everything under about -42 dB flattened into steps. And the waveform is drawn as Pyramix draws it: each pixel column a bar from its lowest to its highest sample, the columns joined with vertical steps (no slanting between neighbours), the body filled and a crisp one-pixel line along the top and the bottom, all on whole pixels, so it stays sharp at every zoom. The shape itself was already the same (true peaks per pixel, checked against Pyramix on the same file). The Waveforms folder is rebuilt as files are shown (new .fwave2 files; the old .fwave ones can be deleted).
- **The mixer's meters look and move like Pyramix's**, in both UI styles: a dark well with a clip light at the top, a green bar (red above 0 dBFS) that climbs at the meter's rise time and falls at its fall rate (Medium = 25 dB/s, the default), a lighter cap above it for the sample peak that drops at 60 dB/s, and the peak-hold line held for the hold time (3 s by default). The scale is unchanged (it was already Pyramix's, +12 at the top, -20 at the middle), so the fader and the meter still line up. Rise / Fall / Peak hold in the meter column still apply: the Fall choices are now 90 / 25 / 12 / 6 dB a second.

## 2.82.0
- **The Manuscript UI**: a second look for the whole program, chosen in the main window's Project menu > **UI style** (Fermata style UI / Manuscript UI; remembered). Midnight blue panels with gilt rules, parchment writing in a Renaissance serif (TeX Gyre Pagella, bundled), dark navy keys with gilt writing that turn gilt when lit, gold in the displays and the clocks, take banners in gold with dark ink, faint staves behind the take and edit timelines, a gold playhead with a soft glow, and the page's dark margins in place of the wood. Take and edit numbers stay as numbers. Every window takes the new look at once - it is the same program underneath, nothing moves - and the sun / moon button still gives it a shade darker. The Fermata style UI is unchanged.

## 2.81.1
- The take window's whole-take **Denoise...** button (2.77) is gone: ReTouch's Denoise (draw a box, press N) covers it there too, with the project's room tone or a box of the picture. The engine behind it is unchanged.

## 2.81.0
- **Denoise is now part of ReTouch** (the Repair & DeClick window, in the edit window and the take window) **and of Noise mode**; the separate Spectral Denoise window of 2.79 is gone. Draw a box round the noise - its time span AND its pitch range - and press Denoise (N): the background noise inside the box comes out on every track with the room tone, Amount and Residual as before (-12 dB leaves a natural floor), above and below the box nothing is touched, and the denoising fades in and out at the box's edges. Same rules as ReTouch: nothing is written until Write back, Play to listen, Undo takes it off, and it chains with ReTouch, Gain and De-click in the same window.
- **The room tone, learned once and kept with the project.** The new **Room tone** button at the top of the edit window: "Use the take marked as the room tone" (in a take window, right-click the take recorded with nothing but the room in it: "This whole take is the room tone", or "Marks 1 - 2 of this take are the room tone" after setting marks 1 / 2 on the silent part - one take per take window, in any take window; it shows ROOM TONE on the take), "Use marks 1 - 2 of this edit", or "Not now - I'll go and select it". Fermata asks "You have selected 00:34 - 00:51 of take 8 of New World as the room tone. Is this correct?", learns every track's noise from it (per channel of its file, and for the picture) and saves it in the project; every ReTouch and Noise mode window then offers it. In a ReTouch window you can also draw a box over room tone in that picture and press L ("This box is the room tone"): that box is used instead, for that window. The room tone is always learned over the whole spectrum; the box you denoise decides the pitch range.
- **De-click looks at the picture.** A click that was "treated" but still showed as a thin vertical line in the spectrogram: the finder judged sample by sample and mended pieces of a burst, or took a cluster of spikes for a note's attack, and left the rest. Now the short, sharp vertical lines in the marked area (a burst that stands 10 dB above the sound around it over most of the spectrum from 2 kHz up, for 8 ms or less, and is not the start of a louder sound) are found in the picture first and mended whole, then the waveform finder runs as before, then the picture is checked again: a line still there is mended again, and one still there after that is taken down with a spectral attenuation across all pitches (a different approach, for a burst with no jump in it). The ReTouch window's message says what it did: "N vertical line(s) seen in the picture and mended whole, M click(s) found in the waveform, none left" - or how many are still there.
- **De-click mends are much cleaner under a bass line.** A mend is a linear prediction across the gap; it used a short model (24 - 72 poles for a 1 - 5 ms gap), which cannot carry a low note across, so with a bass line under the music a 5 ms mend came out 20 % wrong - and the level check that followed, judging over a few milliseconds, could take a gap in the trough of a bass note for "a hole" and double it. Now every mend uses a 160-pole model (0.1 % wrong on the same test) and the level checks judge the sample-to-sample change over at least 20 ms.
- Noise mode: Denoise works on the box you draw like the other three tools (no marks); the Tail, Other tracks and feather controls are gone from view (the tail is measured, the feathers are fixed at the box's edges).

## 2.80.0
- **Edit window: Noise mode** (the "Noise mode" button next to Denoise; no marks needed). The whole edit, every track, in one spectral window, built once at several zoom levels (an hour takes a minute or two and under 100 MB; zoomed in to under three minutes the sharp picture is drawn from the files as in ReTouch). Gain (G), ReTouch (R) and De-click (D) work on the box you draw, with the Repair window's controls; the denoiser learns the room tone from boxes (L; Shift + drag adds, Alt + drag takes out; the boxes' pitch range is the part of the spectrum it works on) and denoises the stretch between marks 1 and 2 (keys 1 / 2 put them at the playhead; no marks = the whole edit) with Amount, Residual, the feathers, Tail and Other tracks. Every fix goes into the edit the moment it is made, as new piece files (only the span of the change is made again, with 1 s handles; the originals are never touched), the next fix works on the result, and Play hears them at once (a running playback starts again from where it was). Undo takes the last fix off. Write back to clip keeps what has been done - one Undo fix step in the edit window brings the audio back to how it was when the window opened or when you last wrote back - and the window stays open; Finished de-noising closes it and throws away anything not written back.

## 2.79.0
- **Edit window: Spectral Denoise** (the new button next to Repair & DeClick; marks 1 and 2 first). The marked area of every track is shown as one spectrogram, like ReTouch. Draw a box over a part that holds nothing but the room: its time range is where the room tone is learned (on every track at once), its pitch range is the part of the spectrum that is denoised - above and below the box nothing is touched at all (a box from 150 Hz up leaves the bass exactly as it was, bit for bit). Shift + drag adds a box (more room tone, or another part of the spectrum), Alt + drag takes an area out of the selection (a cough in the middle of the room tone); the box drawn last can still be resized by its edges, double-click clears them all. "This is the room tone" (L) learns the profile and the room's decay and denoises the whole marked area straight away; the picture then shows the result. Amount and Residual as in the take window's denoiser, Tail and Other tracks too; change them and press Denoise (R) to see and hear the new result; Show original / Show denoised compares the pictures, Listen to Original / Denoised the sound (Play plays what is in view through the mixers); Undo takes the denoising off (the profile stays); "Update the profile" after moving the boxes. Nothing touches the edit until Write back to clip: then every piece between the marks is made again as a new file (the originals are never touched; Undo fix brings them back), the edit points and their fades exactly where they were.
- **Feathers.** Two sliders: Feather time (default 200 ms) fades the denoising in at mark 1 and out before mark 2, so there is no step where it starts and stops (at an edit point inside the area the piece's own crossfade does the joining); Feather pitch (default a quarter of an octave) lets the denoising rise from nothing at the edge of the box to its full amount that far inside it, so there is no hard edge in pitch either. Outside the box, in time or pitch, the sound is passed through exactly.
- The engine now adds its change to the input instead of rebuilding the whole sound from the transform, so an untouched bin, frame or stretch comes out bit for bit as it went in (the whole-take denoiser gets this too; its output is otherwise unchanged).

## 2.78.2
- **Import: SADiE sessions.** SADiE names its files "<piece>-<mic><take>.wav" - "Beata es Virgo Maria-Omni07", "...-VO107" (mic VO1, take 7), "...-2007" (a track SADiE was given no name for, number 20, take 7). Fermata read the mics as takes and the pieces as tracks (346 "takes"). Now these names are recognised first, and only when every file of a take is exactly the same length (SADiE records them together, so that is how it is confirmed): each piece's takes in order (Beata 1 - 19 ...), one track per mic (20, Harp, High, Inst, Omni, Organ, Rear, Theorb, Tiimecode, VO1 - VO3, Vox, Wide), and the "put each piece in its own take window" box as for Pyramix pieces. Pro Tools and Pyramix imports come out exactly as before (every earlier case is in the tests).
- **Import window: "Recorded with".** Automatic (as before; the summary now says how it read the names: SADiE, Pyramix, Pro Tools, file lengths or multichannel files), or the program that made the files - Pyramix, Pro Tools, SADiE, or "Other: by file length". Choosing one reads the files again that way at once, so when Automatic gets a session wrong you can tell it how the names are built and see the result straight away.

## 2.78.1
From the first run of the denoiser on your own recordings (Background Noise 1, Noise 2, Example 3, Reverb Tail 1 and 2).
- **Denoise: the room's decay is measured as it really is.** Fermata measured these takes' room at 7 - 9 s; their tails actually fall 30 - 60 dB a second at the end (1 - 4 s). It took the middle of all the decays it found in the take, and a diminuendo is a slow "decay" too; it now takes the fast end of them (the room is the fastest a sound can die away in it - a musician's diminuendo is slower, never faster). On your tails this lands within a few dB a second of the real final decays, still a little on the slow side (the safe side: a decay assumed too fast is what cuts tails off). The result: after the music stops, the room tone settles to the Residual sooner instead of lingering for a second or two.
- **Denoise, "Other tracks": a sound only one mic hears no longer counts as music for the others.** The spots pick up small local sounds in the "silence" (a rustle at one stand, 1 - 16 kHz), and each of them made every other track keep its own noise at that moment - about 1 dB less noise reduction on all tracks. Now a sound counts only when at least two other mics hear it (the two sides of a stereo pair count as one); music reaches several mics, a page turn at one stand does not. It now costs about 0.3 dB in pure room tone.
- Measured on your takes (all 12 tracks together, Amount 0, Residual -12): the music above 125 Hz is unchanged to within 0.01 dB in every band up to 16 kHz (0.1 - 0.2 dB above); "What was removed" holds nothing of the music (about 70 dB below it, and quieter than the room tone itself); clean room tone comes down 9 - 11 dB (the target is 12; real room tone is never perfectly steady); below 125 Hz, where your takes' rumble lives and the music has nothing, 3 - 12 dB comes out under the music too. Events in the room tone (the car, the rustle, the piano note, the noise at 2 s in Noise 2 on spots 5 and 6) are kept - they are sound, not room tone: Spectral Repair is the tool for those.

## 2.78.0
- **Import: a folder holding more than one series of Pyramix files now lands on one set of tracks.** The NYCGB folder has "0_1-C.wav" ... "106_Wides-R.wav" (no piece name) AND a test series "CT TEST_1-C.wav", "CT TEST 002_1-C.wav", "CT TEST 003_..." in the same place. 2.77.3 could not find one take number that fitted every file, fell back on its oldest method and gave 110 takes 1320 tracks. Now the Pyramix pattern "<piece> <take>_<track>-<L|R|C>" is read with or without a piece name and with any number of digits, every series in the folder is recognised, and all 110 takes go on the same 12 tracks (1 - 8, OMNI, ORTF, Room, Wides as stereo). Files numbered by track rather than by take ("01_Kick", "02_Snare") stay one take.
- **Take and edit windows: select several tracks and remove them in one go.** Click a track's name to select it (it turns blue), Shift + click another to select every track in between, Ctrl + click to add or take out one more; click the only selected name again to deselect. Right-click one of the selected names: "Remove the N selected tracks from this take window..." (one question for all of them; only this window is touched, the files stay) or, in an edit window, "... from this edit" (Undo brings them back). The edit window's right-click on a name now gives this menu (with Colour... in it) instead of opening the colour picker straight away; dragging a name up or down still moves the track.
- **Mixer: select strips, and link them while Shift + Alt are held.** Click a strip's name plate (the coloured plate at the bottom) to select it, Shift + click another for every strip in between, Ctrl + click for one more or one less; selected strips have a blue outline. While you hold Shift + Alt the outline turns orange and whatever you do to one selected strip happens to all of them: the fader, the send dials and the pans move by the same amount on each (a 6 dB move is 6 dB on every one, each keeps its own level; a stereo strip's left / right pans follow the same side, or both sides when a mono pan is moved), M and S go the same way, and in a send's panel MUTE, PRE / POST and Follow mute too. Inserting a plug-in with the keys held (as you choose it in the menu) puts its own copy on every selected strip (in the same slot, or the first free one - nothing is replaced); Remove and Bypass do the same to that plug-in on the others; dropping a copy of a plug-in (Alt-drag) onto a selected strip with Shift + Alt held copies it, with its settings, onto all of them. Let go of the keys and every strip is on its own again; the selection stays. (The coloured bar at the top still chooses the colour; holding Alt no longer switches a fader to JUCE's speed-sensitive dragging.)
- **Mixer: hide strips.** Right-click a name plate: "Hide this strip from this mixer" / "Hide the N selected strips from this mixer". A hidden track has no strip in that mixer and nothing of it reaches that mixer's buses or outputs (other mixers are not touched; its levels and plug-ins are kept). "+ Strip... > Show a hidden audio strip again" brings one or all of them back. Saved with the project; also "Select every audio strip" / "Select none" in the same menu.

## 2.77.3
- **Pyramix-style imports ("001_1-C.wav", "001_OMNI-L.wav", the first take "0_...") put every take on one set of tracks again, even when one file of a take is not the same length as the others.** Fermata first groups a take's files by length; one take whose Room pair (say) ran a second longer split in two, and that one odd take was enough for the take number not to be recognised at all - so every track name kept its take number ("001 1 C", "002 1 C" ...) and every take got tracks of its own. Now the take number in the names groups the files whatever their lengths, the "-C" that only says "mono" is treated like "-L" / "-R" (it no longer gets mistaken for part of the name, and comes off the track names: "1", "2" ... "8", OMNI, ORTF, Room, Wides as stereo tracks), and of the possible readings of a name the one where every take holds (nearly) all the tracks wins.

## 2.77.2
- **The Pro Tools import really is one set of tracks now.** The session's files are named "Ave Maria 8 ORTF.27_27.wav": the take number after the dot, and after the "_" Pro Tools' own clip number, which mostly matches the take but falls one behind from take 32 ("ORTF.32_31", "REVERB.44_43"). Fermata found the take number but left the clip number in every track name, so each take still got tracks of its own (and as the clip numbers only go to 43: 860 tracks). 2.77.1 did not catch this. Now a second number that goes with the take (the same in every file of a take, different from take to take) comes off the track names too, the take number may be anywhere in the name (start, middle or end), and the piece name every track starts with comes off for every kind of import (two words or more, never leaving a bare number). The result for this session: AB, MAIN PRINTS, ORTF, REVERB, ROOM 414, SAX SPOTS, SPOT PRINT, SPOT1 - SPOT12, WIDE ROOM, with takes 1 - 44 in order.

## 2.77.1
- **Importing a Pro Tools session: one set of tracks, every take on it.** Files named like "Ave Maria 8 AB 01.L.wav", "Ave Maria 8 SPOT1 01.wav", "Ave Maria 8 ROOM 414 01.R.wav" (piece, track, take number, and L / R for split stereo) used to give every take its own set of tracks (44 takes x 20 tracks = 860 tracks), because the import grouped the files of a take by their length and Pro Tools' files of one take are often not all the same length, and the take number was not the same word from the end in a stereo file (".L") and a mono one. Now the take number is found as the last whole number in the name (before an L / R), the files are grouped by it whatever their lengths, the takes share one set of tracks (AB, MAIN PRINTS, ORTF ... SPOT1 - SPOT12, WIDE ROOM; the L / R files become stereo tracks as before), the piece name every file starts with ("Ave Maria 8") comes off the track names, and the takes are laid out in take-number order. Names with Pro Tools' "-01" after the take number ("AB 01-01.L") work too. Every other kind of import is unchanged (this is used only when the usual grouping would leave each take with tracks of its own).

## 2.77.0
- **Denoise (take window): a background denoiser of Fermata's own.** Mark a part of one take that holds nothing but the room (mark 1 / mark 2 - at least half a second, better two or more) and press the new Denoise button: every track of the take learns its own room tone from that part (a close mic and a distant mic each in its own way) and is denoised whole, into new files beside the originals ("name (denoise).wav"; the originals are never touched, Undo fix brings them back; edits made from the take follow, unless you untick it). It is built for what the usual denoisers get wrong on classical recordings:
  - **reverberation tails are never cut off.** There is no threshold anywhere: in each band the denoiser measures how fast the room itself dies away (from the take, band by band - or set the time yourself, up to 10 s) and never lets a tail fall faster than that, so a chord dying away into a church is followed down smoothly through the noise;
  - **the top stays.** A long analysis window (85 ms) sees a sustained partial as one narrow line far above the per-bin noise, so weak upper harmonics are kept rather than taken for noise; a narrow peak that persists is protected outright; and a ceiling on how far the highs may be turned down can be set if ever needed;
  - **a little room tone is left in** (the Residual, -12 dB by default: total silence sounds unnatural), and where nothing but room tone is heard, exactly that much is taken out;
  - **the tracks help each other.** A stereo-file denoiser only ever hears the mix; this one has the whole multitrack. Every track works out, for each moment and frequency, how likely it is to hold music rather than noise, and each track is then given what the *other* tracks hear: where a spot mic clearly has a quiet partial or a soft entry, the distant mics keep that sound instead of taking it for noise. "Other tracks: help keep the music" is the default; "... and decide what is noise" also treats a sound no other track hears (a rumble, the audience) as noise - opt in, because a source only one mic hears (an organ without a spot mic) would go with it.
  - **Preview before anything is written:** a stretch (10 - 60 s, after the room tone or from the take window's playhead) is made ready and you switch, while it plays, between the original, the denoised sound and *what was removed* (it carries on from where it is) - if the music is in what was removed, it is taking too much. Amount (how much louder than measured the room tone is taken to be), Residual, Tail and the other-tracks setting are remembered. The room's decay is measured once, when the room tone is learned, so the preview and the whole take agree on the tails.
  The engine's reference implementation and its test bench are in `tools/denoise_reference/` (Python); the C++ engine is checked against it by the core tests.
- The 2.76.1 zip still said 2.76.0 in CMakeLists.txt (the program's version string); nothing else was wrong with it. 2.77.0 says 2.77.0.

## 2.76.1
- **Builds again on Windows.** 2.76.0 did not compile: the main window had a variable called `small`, and since 2.75.0 it includes the file-sync header, whose `windows.h` brings in a Windows type macro of that name ("'int' followed by 'char' is illegal"). The header now includes a lean `windows.h` and drops the macros (`small`, `near`, `far`, `hyper`, `min`, `max`) that are ordinary words elsewhere; the few variables with such names in Fermata are renamed; and the development check (`tools/check-windows-code.sh`) now flags any identifier that is a Windows macro name, so this cannot come back. No change in what the program does.

## 2.76.0
- **Missing audio files are found again.** When a project opens with audio files it cannot find, Fermata says which (takes, tracks, edits) and offers to look for them; "Find missing audio files..." (Takes and Edits menus) does the same at any time (it checks every file first and says so when nothing is missing). Point it at a folder: it searches that folder and every folder inside it, first by file name - a file of the same name whose length, sample rate or channels are not the project's is not taken (Fermata's file names repeat from project to project) - then, for a file that was **renamed**, by what the project knows about it: its length in samples, sample rate, number of channels and, for Fermata's own recordings, 24-bit depth. A renamed file is taken only when exactly one file in the folder fits; as the files of one take are all alike, the one meant is picked by the window, take and track names Fermata writes into its recordings' headers, by their recording time, or by the track name in the file name ("Violin 2" is never taken for "Violin"); a file with no header (exported by another program) is never ruled out by that silence, only a file whose header says it is another take or track is. A file the project already has is never taken for a missing one. When that still leaves several, nothing is guessed: the report names them and says to give the right one its old name. Every place that used a file (takes, edit pieces, overdubs) is pointed at the file found, the project is saved, and the result lists what was found, how, what fits several files and what is still missing (every file is in the log). Ctrl+Z does not undo a relink (the save before it is the project's .bak). A "please wait" window shows the search. A take window imported from another project is checked afresh at the next open, and the import says how many of its own files are missing.
- **The keys never go dead again.** After Enter in a name box (the take window's, the edit's, a VCA's or a mixer's), or after a pop-up closed, nothing in the window held the keyboard, and the keys then went to the window frame, which dropped them: Space to play, the arrows, 1 / 2 / 3 and the rest did nothing until something in the window was clicked - and clicking its title bar did not help, because the window was active already. R and Space-to-stop still worked (they are watched separately), which made it look like a record / play lockup. Now the window's contents take the keyboard back at once, the keys reach them even while nothing has it, and Enter in the take and edit windows' name boxes hands the keyboard straight back to the timeline. Every window's contents also take the keyboard themselves now, so activating a window (a click on its title bar) never gives the keys to its first text box instead - in the mixer that was the mixer's name box, and in the main window an input's name: R and Space were "typing" from then on. Tab pressed with no box in use no longer moves the keyboard into the window's first text box either. None of this touches a plug-in's own window or a driver's panel: while one of those has the keyboard, Fermata's windows leave it there.
- **Shift + Left / Right nudges the take window's playhead by 10 ms,** as it always said it would: the key never arrived (a key with Shift held was taken for a different key).
- **Mixer window width:** dragging its edge can make it as wide as all its strips (across two displays, say); it keeps that width until it is closed, and opens within one display next time. (2.75.0 limited it to the display altogether.)

## 2.75.0
From the list sent after testing 2.74.
- **Take window head:** the marks line ("EDIT 002 - Set A Seal: Mark 1 ... Mark 2 ... (176.42 s)", or the playhead) now sits on the same line as the "To edit goes into" box, under Next Take, REC and the readouts; the line it had to itself is timeline again. A recording problem shows in the same place while there is one.
- **TAKE LENGTH** is a readout of its own beside the time readout: the same fixed digit cells and smooth 30-times-a-second count as the main readout (it no longer jiggles), in a grey box with softer digits (a soft red while recording) and dashes while nothing records in that window.
- **Rulers and marks read MM:SS under an hour and HH:MM:SS from an hour on** (1 min 15 s = 01:15; 1 h 1 min 15 s = 01:01:15) in the take, edit and trim windows, the process windows and the volume dialog. They used to start again from 00:00 after an hour.
- **Space plays the take or edit window you were last in, from any window that has no player of its own:** the main window, a mixer, the Project Designer, a plug-in window, the Take Display... even a window that is down in the bar. If that window has been closed, the one before it. A take or edit window in front plays itself; the Mastering, Trim and process windows keep their own Space.
- **Main window header:** project name, rate and depth on the top row with the free disk space under them; the ASIO line on two rows (alerts and driver, then buffer, ins / outs, xruns and DSP); DRIVER INPUTS directly under the Fermata logo; a thin line between the logo and the project boxes, and between those and the ASIO line.
- **Take Display:** the project line is centred on the screen; when it would reach the logo it starts just right of the logo instead.
- **The edit window's Reference waveform box and the take window's "To edit goes into" box change only when clicked:** they no longer take the arrow keys, which stay with the window (zoom, track heights).
- **Mixer window:**
  - never opens wider than its display, nor so tall that its bottom edge (and scroll bar) is below the screen: strips that do not fit scroll, with the scroll bar there from the moment it opens. It used to grow to the full width of its strips by itself, off the edge of the screen.
  - remembers its size and place (it used to open at the size that shows every strip each time). A window that shows every strip keeps doing so as strips are added.
  - the mouse wheel scrolls the strips left and right (Shift + wheel: up and down, when the window is shorter than the strips; when every strip fits across, the plain wheel scrolls up and down). No fader, pan or send dial in a mixer moves with the wheel any more.
  - changing the strip width with - / + keeps the METERS strip where it is: the window keeps its right edge and the view no longer jumps back to channel 1.
- **Sends:**
  - a **MUTE** button in the send's panel (click a send dial): lit red when the send is muted (its level is kept), with a red outline when the channel's own MUTE is silencing it (Follow mute ticked). On the strip a muted send's dial goes grey and its read-out says MUTE; a send silenced by the channel's mute has a red outline round its read-out. A muted send keeps nothing open under a solo. Saved with the project (written so that an older Fermata opens the send silent, not at its level) and copied with a mix's sends.
  - a send taken before the fader is shown by a yellow square round its dial; the "(pre)" after its name is gone.
- **Alt + drag a plug-in onto another insert slot to drop an exact copy** with all its settings (Shift does the same); a plain drag still moves it.
- **Plug-ins window** (Audio settings > Plug-ins..., or the menu of any insert slot): every VST3 plug-in file Fermata has found, with the plug-ins in it, and a search box. **Ignore** one and it is never scanned, loaded or offered again (a project that uses it opens with that slot empty and its settings kept; a copy already loaded when you ignore it keeps working, bounces included, until the project is opened again); **Use again** brings it back (its file is scanned again). A file marked **CRASHED** - it crashed Fermata while it was being scanned, so it was left out (shown as soon as Fermata starts again) - can be **tried again** (the project is saved first; if it crashes again it is left out again). Ignoring works on files: a file that holds several plug-ins (a shell) is ignored with all of them. The list is kept on this computer (`plugins-ignored.txt` beside `plugins.xml`).
- **A project's .bak can be opened.** Open project also lists `Name.fermata.bak` (the project as saved the time before). Fermata asks first, keeps the project file that is there now beside it as "Name (replaced <date> <time>).fermata.bak" (nothing is deleted; opening that copy the same way goes back), puts the .bak back as the project file and opens it. The take windows, edits and mixers have files of their own, which are not changed: they open as they are now. A window file's own .bak (`.fmtake.bak`, `.fmedit.bak`) can be imported like the window file (Takes / Edits menu).
- **Lasso: Alt + drag** in the take window or the edit window draws a box, and every take (or piece, overdubs too) it touches is selected, whole. Alt + click selects what is under the mouse. **Marks 1 - 2 on chosen tracks only is now Ctrl + Alt + drag** (it was Alt + drag). Alt while dragging an automation point still gives fine steps, and with automation showing in the edit window, a drag works on the automation as before.
- **Modifier hints:** while Ctrl, Alt, Shift or a mix of them is held, the box in the top left corner of the take and edit windows (above the first track's name) says what they do there (in the edit window, what they do to the automation while it is showing).

## 2.74.1
- **A new project starts with one Ext Bus, "Main",** ticked as the processing mixer's main output and sent to the audio driver's outputs 1-2, so it is heard straight away (it used to start with no buses at all). Projects that already exist are not changed.

## 2.74.0
- **The Neumann MT48 gets its own preamp controls** (it was treated as an Anubis). Inputs 1-2: MIC / LINE, 48V, polarity, a **three-position PAD** and a **four-position low cut**; inputs 3-4: LINE / INSTR, polarity and the same low cut. Click **PAD** to step OFF -> -12 -> -24 -> OFF: as on the MT48's own page it moves the gain's scale (OFF 12 to 78 dB, -12 dB 0 to 66 dB, -24 dB -12 to 54 dB) and the gain knob stays where it is; the readout and a typed gain follow the scale. In Line mode the Pad is not shown. Click **LC** to step OFF -> 40 Hz -> 60 Hz -> 80 Hz -> OFF. No BOOST or Z HI key on the MT48 (its "lift" switch is part of the Pad). The low-cut frequency is kept in the project and the preamp memory. The Anubis and the Hapis are unchanged.
- `tools/watch_device.py` also saves the device's full settings and every change to files you can send back (`<address>-settings.json`, `<address>-changes.txt`).

## 2.73.0
- **Switching Loop off while it plays carries straight on past mark 2** (take window and edit window). Play never stops at mark 2: Loop sends the playback back to mark 1 each time round, and switching it off lets the sound run on through mark 2 and keep playing, as Play would - with no gap and no jump back, even in the last moment before mark 2. (It used to finish the pass and stop at mark 2.) The take window's loop now plays on the window's own timeline, like Play, so after the loop is let go of it carries on through the window. The process windows' auditions keep their Loop as it was (switched off, the pass finishes and the audition stops).

## 2.72.0
- **Automation lands on the music under it, also behind plug-ins that delay the sound.** A plug-in with look-ahead or linear phase holds the sound back (Fermata lines every path up again at the outputs), so a fader, pan, send or plug-in move drawn on a strip after it used to happen that much early: 50 ms of look-ahead, 50 ms early. Each lane is now read as late as the sound is at the point where that control acts - input gain before the strip's plug-ins, fader and pan after them, a plug-in's own parameter after the plug-ins before it, a send's level where it joins its bus - in playback, bounces and masters alike, following loops. A VCA lane is read for each channel it controls at that channel's own lateness, so it lands on time on all of them even when only some sit behind a delaying plug-in; adding a channel to a VCA or taking it out is taken into account at once.
- **A send faded up from off by its automation is now heard.** A send was only connected when it was on at the moment the mixer was last set up, so a send-level lane that brought a send in from off did nothing. Sends driven by the edit's automation are now kept connected while it plays (silent while their level is off; they keep nothing open under a solo).
- Documentation brought up to date (the light look is the starting look; known limits; the R key; the name of "Create copy of entire project...").

## 2.71.0
From a review of the plug-in hosting and of playback, bounce and mastering. Nothing changes in how the program is used.
- **A bypassed plug-in keeps hearing the music.** It is run on a copy of the sound and the copy thrown away, so its reverb tail, its look-ahead and its meters stay in step, and switching Bypass off again is clean. Until now a bypassed plug-in was left out altogether, so the first moment after Bypass was switched off played whatever had been sitting in it (a burst of old reverb).
- **A plug-in that gets stuck cannot hang the program.** Loading, removing or moving a plug-in waits for the audio to let go of its slot; if a plug-in is stuck inside its process call that wait used to be for ever (the program froze with the audio). Now it gives up after two seconds, leaves the slot as it was and writes a line to the log. The audio itself never waits for a slot.
- **Plug-ins and mixers that are no longer used are freed.** A deleted cue mixer, the mixer of a deleted edit, and all the mixers of a project that was closed used to stay in memory with every plug-in they held until the program was closed (a long session opening project after project kept every one of their plug-ins alive). They are now freed, with their windows closed first, once the audio thread has certainly moved on from them and nothing is playing. A stall of the audio thread (the callback not coming round for half a second while something is taken away from it) keeps everything from then on in memory, as before - safe over tidy.
- **A plug-in that crashes the scan is left out next time.** The scan keeps a note of the plug-in it is looking at; one that takes the program down is found there at the next scan and skipped, with a line in the log (delete `plugins.xml` to try it again). The scan also logs the plug-ins it could not load. Plug-in windows are closed before a project is switched, and a plug-in window whose close button is pressed just as the program closes it for its own reasons (a project being switched, its mixer deleted) can no longer touch a window that is already gone.
- **Playback and bounces open each audio file as they reach it and close it behind them.** Pressing Play on an edit used to open every file of every piece first, each with a read buffer (an edit of thousands of pieces: thousands of open files before the first sound). A missing file is still reported before anything plays; a file at the wrong sample rate is refused from what the project knows about it, without opening it, and one the project got wrong is found out when it is reached (that piece is silent and the log says so; a bounce stops and names it).
- **A bounce or master of a whole edit covers its first fade-in and last fade-out even where they reach outside the first and last piece.** When the first piece's fade-in had been dragged to before the piece (or the last one's fade-out to after it) the rendered file began at the piece, cutting the start of the fade off; the mastering length, the CD track offsets and the listening copies' time scale now match what playing the edit plays.

## 2.70.0
The screen and opening, kept quick on a big project (measured on a test project of 50 pieces x 60 takes x 20 stereo tracks, 3000 takes, 50 edits of 40 pieces). Nothing changes in how the program is used.
- **The take window and the edit window draw only what is on the screen.** Takes and pieces to the left or right of the view, and rows above or below it, are skipped. Before, every take of the window was worked through for every repaint - and the input meters in the name column repaint 30 times a second, so a window with 60 takes of 20 tracks kept a whole processor core busy doing nothing visible (each of those repaints took 30-45 ms; now 2 ms). A full redraw of the window went from ~64 ms to ~18 ms.
- **While recording, only the growing take's columns are redrawn,** not the whole window, 30 times a second.
- **A change to the project no longer lays out and repaints the whole main window.** Every click that changed anything cost ~12 ms of layout plus a full repaint of the 40 input strips; now the main window is laid out again only when the stage speaker panel changed. The change handlers of the open windows went from ~14 ms per change to under 1 ms.
- **Input and mixer meters that show the same picture are not repainted** (an idle input used to be repainted 30 times a second; forty of them on a big rig).
- **The waveform outline is left off bands under 10 px tall** (it was the whole picture there, and two thirds of the drawing work of a window full of small rows).
- **Opening a big project:** the undo snapshots at open are copies of the windows (18 ms) instead of their text (600 ms); a take whose files were found whole is marked **verified** and saved so, and the next open does not ask the disk about it (3000 takes of 20 files were 60,000 questions, half a second on a quick drive and more on Windows) - unless the project has been moved or copied since, when every take is looked at again; the take and piece data is read with ready-made keys (a third off the "set up" time). The "Opened ... in N ms" log line says where the time went: files read, recordings checked, audio and undo ready.
- Developer: `FERMATA_PAINT_PROFILE=1` in the environment makes the take / edit / main windows write a breakdown of their paint and change-handler times to the log (`src/ui/PaintProfile.h`); the render harness has a `bench.sh` that opens a window on a project and times its paints.

## 2.69.0
Undo and saving made to stay quick on a big project (many pieces, thousands of takes). Nothing changes in how they are used.
- **Undo keeps a snapshot per window, not of the whole project.** Half a second after a change, only the take window, edit or mastering list that changed is written out again (a cheap hash of each window says which); it used to be the entire project as one text after every change, which on 3000 takes took about a third of a second each time and kept 30 copies of it in memory. Ctrl+Z / Ctrl+Y behave exactly as before: one step back across the whole project, changes made together undone together.
- **The automatic save only serialises the windows that changed.** The same hashes decide which window files need writing; an unchanged window costs nothing. On the 3000-take test project a save went from about 300 ms to about 25 ms. Opening a project no longer makes the first save rewrite every window file either.
- (2.68.1's `.bak` copies apply to these files as before.)

## 2.68.1
Saving and opening, made to survive a stop at the wrong moment (the program crashing or the computer losing power while a project is being written). Nothing changes in how the program is used.
- **Every save keeps the one before it:** the project file and each take-window, edit and mixer file are written beside a `.bak` of the version they replace (`Session.fermata.bak`, `Take Windows/Piece 1.fmtake.bak` ...). The bytes are pushed to the drive before the new file takes the old one's place, so a power cut right after a save cannot leave an empty or half-written file.
- **A damaged or missing file is mended from its `.bak` when the project opens:** the save before is used, the unreadable file is kept beside it as `.damaged`, and a note says what happened and what may be missing (anything changed after that save). This applies to the project file and to every window file; a window whose file and `.bak` are both gone is still listed as missing, as before.
- **A save that is interrupted leaves a folder that still opens:** the old window files are tidied away (renamed ones deleted, removed ones moved to `_removed`) only after the project file that stops listing them has been written. Until 2.68.0 they went first, so a stop in between made the project say a window was "missing its file".
- **A new project no longer inherits the missing-files list of the project that was open before it** (it could show a "Files missing" message about files that were never its own).
- **"Create copy of entire project..." and "Save as..." leave the `.bak` and `.damaged` files behind** (the copy is written afresh).
- The "Files missing" message is now "Project files" and explains the `.bak` case too.

## 2.68.0
- **Space stops the recording and R starts one from any Fermata window,** whatever has the keyboard: a mixer, a plug-in window, the main window, a dialog, even with a button just clicked. Not while you are typing in a text box, with Shift / Ctrl / Alt held, or when another program is in front. R records into the take window that is in front, or the take window that was in front last. In the edit window, the process windows and plug-in windows R keeps its own job (butt / audition / do the fix / the plug-in's); Space still stops a recording there.
- **VCA ghost line on the faders:** a strip controlled by a VCA shows, beside its fader, a line in the VCA's colour from the fader cap to where the level really is, with a faint ghost cap there (VCA down 6 dB: the line runs 6 dB down the scale). A muted VCA draws it to the bottom. Int Buses controlled by a VCA show it too.
- **Enter confirms a VCA's name and leaves the box** (it used to need a click outside). The same for the mixer's name, the gap boxes and the take display's timer, so Space and R work again straight away. Esc in the VCA name puts the old name back.
- **The VCA strip lines up with the other strips:** M / S, the fader, its meter and the level number are at the same height as on the track and bus strips.
- **Changing the strip width keeps the meter strip (with - / +) where it is:** the mixer window grows or shrinks to the left, and a scrolled mixer keeps the same distance from its right end, so - / + can be pressed again without scrolling. The window is never made wider than the screen.
- **The strips' rounded bottoms are no longer hidden under the mixer's scroll bar:** when a scroll bar is needed the strips stop above it.
- **The take window's Play marked button is gone.** Play never stops at mark 2; Loop (L) plays the marked area round and round.
- **The take window's name column moved up a row:** "Piece / Take Window Name:" starts right at the top of the window, so the name box sits level with the Next Take box and the whole head is a little shorter (more room for the tracks).
- **Switching Pre-Rec on no longer holds the program up.** The memory that keeps the last seconds of every input (about 120 MB for 40 inputs at 96 kHz) is now made on a background thread and put in place a moment later; it used to be made on the screen's thread, which stalled the program the first time Pre-Rec was switched on (and whenever a track was patched to a new input while it was on).
- From the first rig test of 2.67.1 (20 stereo tracks at 96 kHz, 4 takes): no overruns, the longest single disk write 3.4 ms, the recording buffer never more than 5.3% full, files finished 15-17 ms after Stop.

## 2.67.1
Fixes from the first test on the real rig (40 mono tracks at 24-bit / 96 kHz on the internal NVMe): a disk overrun about 40 s into the first take, and the program hanging for about 10 s after Stop.

- **Recordings are written to the disk in big pieces.** Each file is now written in pieces of about half a second of audio (at most 65536 frames), not every few milliseconds. The amount written is tiny for any modern drive (40 tracks at 96 kHz is 11.5 MB/s); the number of writes was the problem: about 2500 small writes a second, each making a file longer, more than one disk thread could keep up with on Windows. Now it is about 80 a second. (2.66 had made it worse by turning off a small buffer that used to join some of them.)
- **Stop is instant.** The files of a stopped take are finished (what is left in their buffers written, then their headers) on a background thread, so the program answers at once and the next take can be recorded straight away. While its files are being finished the take keeps its live waveform; then the real waveform is drawn. Play on a take that is still being finished waits only until it is done. The copies on the second recording drive are finished once the main files are closed.
- **Redrawing a window no longer opens audio files** unless it is zoomed in far enough to need the samples themselves (opening a file that has only just been recorded can wait on Windows' virus scan).
- **A line per take in `fermata-log.txt`:** length, number of files, MB/s, the folder and the kind of drive, free space, the longest single disk write, how full the recording buffer got (about 6% is normal: half a second of 8), any overruns and when the first one happened, the second drive, and how long after Stop the files were finished.
- Tests: the writer waits for a big piece, Stop returns before the files are finished and the take's live waveform is still there until they are.

## 2.67.0
The speed and stability items left from the 2.66 review, and a load meter so they can be measured on the real PC.

- **Load meter.** The main window's status line shows how hard the audio thread works: **DSP 23% (peak 61%)** = the share of each block's time it needed over the last second (100% = the PC only just keeps up). Blocks that took longer than they last are shown as **LATE BLOCKS: n** (a dropout is then likely).
- **Timing log.** Every minute while the audio runs, and at the end of every take, `fermata-log.txt` gets one line: average and peak load, late blocks, buffer size and sample rate, the driver's xrun count, the number of mixer helpers, how full the recording buffers got, playback underruns and the reserved processors. Send these lines after a test session.
- **Playback reads in big pieces.** Every file played (takes, edits, the trim window) is read through a buffer of up to 1 MB, instead of small reads every few thousand samples: far fewer calls into Windows and much kinder to a hard drive. An edit with thousands of pieces shares 96 MB between them (never less than 32 KB each).
- **The disk writer and the playback reader no longer run on the reserved CPU cores.** Those cores are now kept for the work with a deadline every block (the audio callback and the mixer helpers); the disk threads work seconds ahead, so they run on the other cores at high priority, out of the way.
- **Automatic saves no longer ask every plug-in for its whole state each time.** A plug-in hands over the state it gave last time unless it has reported a change since, its window is open, or a minute has passed. Saving from the menu, closing and Save and quit still ask every plug-in afresh. (A big convolution reverb can take a noticeable moment to answer; the automatic save asked every few seconds.) Recording start and stop use the quick save too, so pressing Record never waits on the plug-ins.
- Tests: the read-buffer budget, the load meter, quick versus full saves.

## 2.66.0
The audio-thread and recording review of 2.65 (every finding checked against the code, the engine run under the thread, address and undefined-behaviour sanitizers, plus a new stress test), and its fixes. Nothing new to learn: the program records and plays as before, it just tells you when something is wrong and loses nothing it can keep.

- **A full or failing recording drive is no longer silent.** The engine's own recording writer (`TakeWriter`) replaces the JUCE one, which threw away the result of every disk write: when the drive filled up or dropped out, the file simply stopped growing while "RECORDING" stayed on. Now the main window's status line and the take window say **RECORDING HAS STOPPED REACHING THE DISK**, flashing, with a notice; the file keeps a good header for what did reach the disk, and the take is marked **CUT SHORT** in red.
- **How long the drive will last.** While recording, the DISK FREE box shows the time left at the current rate ("812 GB  4 h 12 min left"), red under 15 minutes, and the status line says **DISK NEARLY FULL** under 5 minutes.
- **A disk overrun no longer moves the take in time.** When the disk falls more than the buffer behind, the lost block is written later as **silence, in its place**, so the file keeps its length and stays in time with the other tracks and the timeline (it used to be left out, shifting everything after it earlier, on some tracks and not others). The status line says how much was lost; the take carries **LOST 0.3 s** in orange afterwards, and the count is saved with the project.
- **The recording buffers hold 8 seconds whatever the sample rate** (they were a fixed number of samples: 5.5 s at 48 kHz but only 1.4 s at 192 kHz), so the disk may stall that long before anything is lost.
- **Recordings are bit-exact.** JUCE's float-to-24-bit step wrote positive samples above -6 dBFS one step low (a quarter of all possible words); the words now go to the file exactly as the converter made them. (Inaudible at -138 dBFS, but a null test against the source passes now.)
- **The header is refreshed every 10 seconds while recording**, so a file cut short by a crash or a power cut is readable at once; opening the project still mends it to its full length.
- **Crash repair of files over 4 GB** (two hours of stereo at 96 kHz, 41 minutes of a six-channel track) wrote a wrapped-round size, so the take read back as if cut to a fraction of its length. It is now given an RF64 header (64-bit sizes) in the space the writer keeps free for it, and reads back whole.
- **Mixer helper threads are safer.** They now join Windows' "Pro Audio" scheduling class whether or not CPU cores are reserved (outside it, any busy program could pre-empt a helper in the middle of a block while the audio thread waited for it), and with cores reserved no more helpers take part than the reserved processors can run beside the audio thread.
- **The mixer window no longer locks a plug-in slot to read its name.** It did so three times a second for every slot; each time the audio thread met that lock, the plug-in was skipped for one block and the sound went past it dry.
- Small: the latency hash used a signed multiply that overflowed (undefined behaviour in principle); Stop while the audio callback has hung no longer frees the recording under it; a block far bigger than the device announced is counted as an overrun instead of vanishing; the playback ring no longer shares a juce::AudioBuffer flag between its two threads; the helper-thread count can no longer be changed while the device runs.
- **Tests:** the new writer (every 24-bit word round-trips, a dropped block becomes silence in its place, a failing drive is reported and the header stays good, the header refresh), the RF64 repair (with a real 4.4 GB sparse file), the helper limit, and a concurrency stress test (`tests/stress_test.cpp`, a pretend audio thread against a pretend user) that `tools/sandbox-check.sh` now runs.

## 2.65.0
- **Mixer: "Main out" is now a tick box on every Ext Bus, and several can be ticked at once.** A strip whose output is set to **Main** goes to every Ext Bus ticked as Main out, so the main mix can feed several outputs. A ticked Ext Bus also plays whatever is sent to it (a send, or a strip's output set to that bus): for example a performer's feed that is the main mix plus more of themselves, without making a cue mix for them.
  - **Nothing ticked means Main goes nowhere.** Until now an unticked mixer still sent Main to the first Ext Bus, which was confusing. (Part of that was a display fault: the Main out box on an Ext Bus strip was never updated, so it always looked unticked even where Main was going.)
  - **A new mixer starts with its first Ext Bus ticked**, and so does a mixer that gets its first Ext Bus. An Ext Bus added later starts unticked.
  - **Projects made before 2.65** open with the bus that was their main output ticked (or their first Ext Bus, which is where Main went).
  - The strip's output box tooltip names the buses "Main" goes to.
- **Cue mixers: "Follow Processing Mixer".** A tick box at the top of every cue mixer. Ticked, every Ext Bus output of that mixer plays exactly what the processing mixer sends to its main output (plug-ins, automation and all; while an edit plays through its own mixer, that mixer's main output). The cue mixer's own mix is not changed: it rests, kept as it was, under a cover saying it is following, and comes back the moment you untick the box. Saved with the project. (If you audition a following cue mixer, you hear the main mix on your own outputs too.)

## 2.64.4
- **Take window, the column at the top left moved up and closed up:** "Piece / Take Window Name:" now starts at the very top (level with the top of the Next Take box), with the name box right under it, then the line, "To edit goes into:" and its box, all as close together as they can be.
- **The take's length (--:--:--.---) is only as wide as its digits and sits right against the time readout**, so the readout and the buttons beside it move left and the buttons get more room on the top line.

## 2.64.3
- **Fixed: the mixer strip width (- / + under STRIP WIDTH) now changes the strips at once**, in every open mixer, and the mixer window takes the new width straight away. The strips were rebuilt, but each kept the width of the strip it replaced, so the change only showed after closing and reopening the mixer.
- **Take window top bar, rearranged:** on the left, one column: "Piece / Take Window Name:", the name box, a thin line, "To edit goes into:" and its box (exactly as wide as the name box). Then Next Take, REC, the take's length and the time readout. **All the picture buttons sit to the right of the time readout**, and when they don't fit on one line the rest goes on a second line under them (the two lines are as tall as the readout), never under the name or the readout.
- **Edit window top bar, the same way:** the name, the time readout, and the buttons to the right of the readout on as many lines as they need.
- The buttons of both windows stop short of the pin and sun / moon buttons in the top-right corner.

## 2.64.2
- **Take and edit windows, the name of the window:** the caption now reads **Piece / Take Window Name:** (in the edit window **Piece / Edit Window Name:**) and sits above the name box, so the two together are as tall as the Next Take box (and the edit window's top bar gained the room the old "Edit:" caption took).
- **The record button is the same size and shape as the Next Take box** beside it: "REC [R]" across the top and a big red dot under it (a square while recording, with "STOP [Space]").

## 2.64.1
- **The time readout moved from the middle of the top bar to the left:** in the take window it sits just after the take's length (the "--:--:--.---" beside the record button), in the edit window just after the edit's name. All the room to its right is for the buttons again, so on a wide screen they fit on one line (or two in the take window). When the bar does spill onto another line, a group of buttons (the transport, say) now moves down together instead of being split.

## 2.64.0
- **A big time readout in the middle of the top bar of the take and edit windows**, as in other DAWs. It shows where that window's playhead is, and moves with the music while the window plays (in the take window, while it records too). **White** when stopped, **light blue** while anything is playing, **red** while anything is recording.
  - **How the time is written:** click the small label above the digits to go through the choices, or right-click for the menu: hours : minutes : seconds . ms, minutes : seconds . ms (handy for the length of a piece), **timecode** (25, 24, 29.97 drop-frame, 29.97, 30 or 23.976 fps, with the timecode at the start of the timeline, e.g. 01:00:00:00, set in the same menu) or **samples**. Every readout follows the same choice, and it is remembered on this computer.
  - **Double-click it to go to a time:** type 1:30, 1:02:03.5, 2m10s or 90 (in Timecode also 01:02:03:04, in Samples a sample number) and press Enter; the playhead goes there (and carries on playing from there if it was playing). Something it can't read makes the outline flash red. The right-click menu can also copy the time.
  - The digits stay still as they change (each has its own space), and hours and minutes that haven't started yet are faint.
  - (2.64.1: moved to the left of the bar, see above.)
  - (The small "--:--:--.---" next to the record button is unchanged: it is how long the take being recorded in that window is so far, and shows dashes when nothing is recording there.)
- **Fixed: a plug-in loaded with a project did nothing** (audio went past it: no reverb, nothing on the plug-in's meters, while the strip itself passed the sound). When a project was opened (or reloaded) while the audio interface was already running, its plug-ins were prepared for 48 kHz and blocks of 512 samples whatever the interface really ran at, and since 2.62 a plug-in handed a bigger block than it was prepared for was skipped. Plug-ins are now prepared for what the interface really runs at, and a bigger block than expected goes through the plug-in in pieces instead of past it. (At a sample rate other than 48 kHz this also puts right a plug-in that was running at the wrong rate after opening a project, such as a reverb sounding shorter or longer than it should.)
- **Sends: Follow mute.** Click a send dial: under PRE / POST there is now a **Follow mute** tick box. Ticked (as every send has been until now, and still is by default): muting the channel mutes this send too, pre or post fader. Not ticked: the send carries on when the channel is muted (a post-fader one still follows the fader; a solo on another channel still silences it). A send that does not follow mute has a * after its name on the strip. Saved with the project.
- **Space works while a plug-in's window is in front.** It plays / stops the take or edit window you last used, so you no longer have to click back into that window (and lose the plug-in behind it). Held down it acts once. (A plug-in that has its own text box, a preset name say, will still see the space too.)
- **Take window: In flags are drawn over Out flags**, so the start of a piece is never hidden under the end of the one before. **The crossfade-only flags are small and grey**: "I fx" / "O fx" in a grey tag just big enough for the text.
- **Mixer strips have rounded corners at the bottom too** (the coloured name plate at the bottom used to cover them).
- **Main window: naming an input or an output** - Enter, or a click anywhere outside the box, now finishes the typing (it used to keep the box in editing). Escape puts the old name back.
- **Re-HarmoniSer: "One voice only".** A tick box in Note ReShape (beside Advanced). Tick it when only one singer or instrument is on the note (a solo): nothing is then looked for beside the note, so it can never be taken for two voices with half of it left where it was, and the whole note, all its overtones and the room's ring-out move together. It stays ticked for the next note until you untick it; ticking or unticking it with a note boxed measures the note again. Leave it off for a choir or ensemble.
- **Re-HarmoniSer: a note on its own no longer leaves its upper overtones behind** (the main cause of the "two singers a little apart" sound). Only the first ten overtones were moved, so everything above them (for an Eb above middle C: above about 3.1 kHz, which is where a voice's ring is) stayed at the old pitch and sounded like a second singer close to the first. With "One voice only", every overtone up to 8 kHz now moves (on a test voice, what is left of overtones 12-22 at the old pitch went from all of it to 45 dB down). A note found to be alone without the tick box has its overtones moved up to where their bands would start to fill the space between overtones (so another voice's or a piano's upper overtones sounding there are not moved with it); the bands of the overtones never overlap.

## 2.63.1
- **Re-HarmoniSer: no glitch at the end of a legato note.** After the box the correction used to hold for 0.25 s and then fade over 0.35 s, so when the singer went straight on to the next note (legato) the glide between the notes passed through the band and part of it was moved: a glitch where the notes join (worse in 2.63.0 than before, because its bands are wider). The engine now notices the voice leaving the note's pitch while it goes on singing, and fades the correction out as the voice leaves (within about 50-80 ms). When the note is followed by a rest the room's ring-out is still followed as in 2.63.0.

## 2.63.0
- **Re-HarmoniSer: a voice on its own is retuned cleanly.** Tuned on your solo vocal clip (the sharp Eb, the flat F, the wavering Eb before 9 s) on all three mics. When no other voice is found beside the boxed note, the band taken round each overtone is now flat and as wide as the note's own wobble (plus a margin), scaled with the overtone, instead of a narrow bell that let a third of the sound through: the room's ring-out, which is spread round the OLD pitch (it rings what the singer sang a moment ago), now moves with the note instead of being left behind as a ghost under it. On your clip what was left at the old pitch fell from 8-30 dB down (worst on the room mics) to 35-60 dB down. **The ring-out after the note is corrected too:** the correction now follows the room's decay after the box (up to 1.5 s, stopping early when it has died away or something new starts on that pitch), so the tail no longer rings at the old pitch. A note that is NOT alone (other voices found beside it) is handled exactly as in 2.56. A backstop: before the wide band is used, the sound round the note is looked at; where something else sits close by that the finder did not take for a voice, the band stays close to the note. The note info now says "On its own" or "n voices beside it".
- **Re-HarmoniSer: "Keep wobble" no longer puts the note out of tune.** The wobble was measured from a plain smoothing of the sung pitch, which lagged at the ends of the note and was pulled down by the scoop a note often starts with; the wobble that was left had an offset in it, and keeping part of it kept part of the offset (on your sharp Eb, Snap 100 % with Keep wobble 40 % came out +15 cents). The pitch is now a trend fitted through the note (the scoop hardly counts), so the kept wobble is only the wobble: the same setting now lands within 3 cents.
- **Re-HarmoniSer: the box has handles again.** With a note measured, drag a side of the box to make the selection longer or shorter (or the top / bottom for its pitch range, a corner for both): it re-measures. The mouse pointer shows which edge it is on.
- **Re-HarmoniSer, Section ReFinement: the voices are moved with the joint fit** (the one the note correction uses when voices are found beside the note): all the found voices are followed and fitted together, window by window, and only the ticked ones are moved. A narrow band per voice (as before) could not hold a voice's vibrato without catching the voice beside it. On the bench the old pitch left behind a moved voice fell by 2-5 dB and the voice beside it is touched less. Known limit (unchanged): Find voices still sees a voice with a BIG vibrato as two or three voices (one at each end of its swing).

## 2.62.0
- **Plug-ins are told what the transport is doing.** Every plug-in in every mixer now knows whether Fermata is playing or recording, where on the timeline it is, and the sample rate (as in other hosts). Plug-ins that listen while the host plays and work when it stops, such as **Auto-Align 2** (the plain VST3 version), can now capture and analyse: press Align, play the passage (30 seconds or more), press Stop. A bounce or mastering render counts as playing too, so a fast offline pass captures the whole piece. When nothing plays (live input only) the plug-ins are told the transport is stopped. It costs next to nothing (a few numbers per block).
- **Plug-ins are set up as stereo the proper VST3 way** (instead of being told the channel count informally). A plug-in with a side-chain input gets a silent side-chain; a plug-in that only works in mono has its output put on both sides.
- **Mixer faders and pans, quicker to reset and to type:**
  - double-click a fader cap: back to 0 dB;
  - double-click the level under a fader (e.g. "-3.0"): type a level;
  - double-click a pan slider: back to C (on a stereo track its two pans go back to hard left / hard right);
  - click the pan read-out beside it (e.g. "L30"): type a position.
  - (Ctrl + click still resets, as before.)
- **Reverb tails ring on after Stop**, like outboard gear fed from a tape machine. When playback stops, the mixer that was playing (an edit's own mixer too) carries on running with silence going in, so its reverbs and delays die away naturally instead of being cut dead. It stops by itself once its outputs have been below -90 dB for half a second (at most 30 seconds). The delay-compensation lines are no longer emptied at Stop, only when playback starts again.
- **Mixer strips:**
  - **Six strip widths:** - and + under STRIP WIDTH in the METERS strip (below + Strip...) make every strip narrower or wider, from a little thinner than before to a little wider. All the mixers follow; the choice is remembered on this computer.
  - **Rounded corners** on every strip.
  - **The send dials' rings are easier to see:** the unlit part of the ring is as dark in the light look as in the dark look, and the coloured part is a little thicker.
  - **The output box at the bottom of a strip shows the bus's name first** ("Strings (Int)", "Main L-R (Ext)"), so a narrow box shows the name instead of a row of "Int".
- **A maximised window stops just below the main window's menu bar**, so the menu bar can always be seen.
- **A reference waveform behind the bus / VCA automation:** in the edit window's Buses / VCAs view, "Reference waveform" (at the right, above the timeline) picks one of the edit's audio tracks (the first one to start with); its waveform is drawn faintly behind every bus and VCA row while you write their automation. "No reference" switches it off.
- **The talkback boxes get all the room they can:** DRIVER INPUTS now sits just after the driver line (device, buffer, ins / outs), and the stage speaker boxes use all the space to its right, so several talkback mics fit before a scroll bar is needed.

## 2.61.1
- **The top row of the main window no longer moves** when a talkback mic or a talkback output is chosen (or taken away). The place for the stage speaker boxes at the top right is always kept, at the same height and width, whether they are shown or not (room for a talkback mic, Playback and Output; with more talkback mics the boxes scroll sideways inside that place).

## 2.61.0
- **Fermata opens maximised every time** (filling the screen, with the title bar and the taskbar still showing). "Restore" on the title bar goes back to the usual size.
- **Listening copies: all the pieces in one file.** The Listening copy tab in Mastering has a new choice, Files: "One file for each piece" (as before) or "All the pieces in one file". The single file is named after the album title on the Virtual Master tab (or the project when there is none), for example "Brahms Requiem - listening copy.html". The listener sees a list of the pieces with their lengths (and how many comments they have made on each), clicks one to listen, and it plays straight on into the next piece like a CD; the previous / next buttons sit either side of the play controls. Their comments are listed piece by piece, and when you import them each piece's comments go onto that piece's own edit. The tab shows roughly how big the file will be.
- **The listening page no longer warns "Changes you made may not be saved"** when the listener closes it. Their comments are kept in their browser as they go, so they can close the page and carry on later: the comments come back when they open the same file again on that computer.
- **Save and Export are now two different buttons on the listening page:**
  - **Save my comments** keeps them in the browser on that computer (this also happens on every change; the button confirms it, and warns if the browser will not keep them, as in a private window);
  - **Export comments for sending back to the sender** makes the file they send back to you.
  - **Open exported comments...** (a small link under them) loads an exported file back into the page, so a listener can carry on from it on another computer.
- **The returned file is called after the listening copy, with "listening notes" in place of "listening copy", and ends in .fmnotes** (for example "01 - Kyrie - listening notes.fmnotes"). Import it as before: Feedback button in the edit window, Import comments from a file. Older .json files still import.

## 2.60.0
- **Record to a second drive at the same time.** Project > Second recording drive... chooses a folder, normally on another drive. Every take is then copied there while it records, a moment behind the main drive, into a folder named after the project (with the same folders inside it as the project). The main drive always comes first:
  - the audio and the main recording know nothing about the copy (no extra buffer, no extra work in the audio callback, no waiting at Stop or Record);
  - the copy runs at Windows' background priority (for the processor and the disk);
  - if the second drive falls more than 20 seconds behind, or cannot be written (full, removed, unplugged), that take's copy is thrown away, a notice says so ("The main recording is not affected"), and the next take tries again;
  - after Stop, the last moment and the finished header of each file are copied in the background, so you can record again straight away.
  Project > Stop recording to the second drive switches it off. The setting belongs to the computer, not to the project.
- **No gap in the sound when recording starts or stops.** Starting or stopping a recording rebuilds the audio paths, and until now that emptied the delay lines (delay compensation, plug-in latency), so the processing and cue mixers had a tiny hole in them at Record and at Stop. The delay lines now carry their contents across, so what is coming out of the mixers carries on without a break.
- **The mixers run side by side.** On a computer with more than two physical cores, the processing mixer, the cue mixers and a playing edit's mixer are worked out at the same time on helper threads (on the reserved cores when CPU cores are reserved) instead of one after another. The result is exactly the same as before, sample for sample. A mixer with no outputs going anywhere is no longer worked out at all.
- **Little lights in the menu bar for the Take, Edit and Mixer windows:** green = one is open and in use (in front), orange = open but not in front, red = open but minimised, no light = none open.
- **The header of the main window:** a line now separates the Fermata name and the project from the driver inputs, and there are boxes for the project name, the sample rate, the bit depth and the disk space free on the recording drive (red under 10 GB).
- **The LTC boxes are smaller:** just the light and LTC IN / LTC OUT. Point at one (or click it) for the details.
- **Media and Mastering are the last two entries of the menu**, straight after Display Organiser, with the spare space after them.
- **Listening copies have their own tab in the Mastering window.** "Make listening copies" makes one .html page per piece (with the audio inside it) and nothing else: no audio files have to be exported with them. Choose the audio inside (WAV, FLAC or MP3), its sample rate (the edits' own, 44.1 or 48 kHz) and bit depth, and the folder (normally Bounced Media / Mastered Audio / Listening copies). The pieces, their order and their levels are the ones on the Virtual Master tab. The Virtual Master export no longer makes listening copies.
- **The sun / moon button now switches between the desk colours (light) and the same desk colours a shade darker (dark).** The wood, the colour theme and the lighter keys stay in both. (The old light-grey look is gone.) Fermata starts in the light look.

## 2.59.1
- **The main window fits a 16:9 screen.** It now opens exactly as tall as the full layout needs (752 pixels), leaving room for the window's title bar, so on a 1920 x 1080 screen at 125 % everything shows at full size with no scroll bar.
- **On a shorter screen the input strips shrink to fit** (for example 1920 x 1080 at 150 %): the gain knob, the keys, the meters and the gaps get smaller evenly, and the wooden rail gets thinner, just enough for the strips to fit the height. On a taller screen nothing changes. (The strips still scroll sideways when there are more than fit across.)

## 2.59.0
- **The desk look in every window.** The Take, Edit, Trim and Mixer windows (and the other windows: Project Designer, Mastering, Media, Audio settings ...) now have the same blue desk as the main window: blue-grey panels, dark waveform lanes and displays, and keys lighter than the panel with dark writing and pictures, so they stand out. Every window has wooden side panels and a wooden strip along the bottom. The mixers have blue strips with light keys. The sun / moon button still switches to the light look (without the wood).
- **The colour you choose follows everywhere.** Project > Colour theme now changes every window at once (and is used from the start the next time Fermata opens), not only the main window.
- **The main window fits a laptop screen without scrolling** (1080 lines at 125 %: the window opens 1440 x 790):
  - **One line along the top:** the Fermata mark and name, the project name, the driver and recording state, and DRIVER INPUTS, with thin lines between them. The "E / S / S-L / T = monitoring" note is gone.
  - **The stage speaker boxes (top right) are small squares with knobs** instead of faders: a level knob (and a pan knob for each talkback mic) ringed with lit segments. Drag up / down, double-click to type a value, Ctrl + click for 0 dB / centre.
  - **The talkback key at the bottom of each input strip is smaller and plain:** a red outline round a light key with TALK in black; when the input is a talkback mic it goes all red with TALK in white.
  - **The preamp keys show their names under the pictures** (MIC / LINE, 48V, LC, PAD, BOOST; Ø and Z HI stay as words).
  - **The output strips are shorter:** which mixer feeds an output is now written inside its black display, under its name, and the meter sits straight under the driver name and the TB key.
  - **The audition buttons** (with the headphones) sit on the DRIVER OUTPUTS line.
- **The menu bar always stays on one line.** The entries sit closer together with thin lines between them; on a narrow screen the writing gets smaller instead of the bar wrapping onto a second line.
- **The wooden rail along the bottom of the main window is thinner** (44 pixels), square along the top and rounded at the bottom corners, with "fermata" and the mark pressed into its right-hand end.

## 2.58.0
- **A new look for the main window: the blue desk.** The Driver Inputs are now a row of vertical strips along the top and the Driver Outputs a row of strips below (each row scrolls sideways when there are more than fit). A strip has a coloured bar top and bottom, a black display with your own second name and the driver's name, the gain as a knob ringed with 21 lit segments (drag up or down; double-click for 20 dB; double-click the number under it to type a gain; the mouse wheel still never changes it), the preamp keys, a live meter with its dB scale, the E / S / S-L / T monitor keys and the talkback mic key. The panel is light blue-grey with wooden side panels and a thick wooden rail along the bottom (the minimised windows sit on it as cream tabs). Everything else about the controls works as before.
- **Little pictures on the preamp keys:** a microphone (MIC) or a jack plug (LINE), a lightning bolt (48V), a ramp (LC), a pillow (PAD) and a rocket (BOOST), each over a small caption; phase and Z HI stay as words. The TB key has a megaphone, the audition buttons a pair of headphones, and the talkback mic key is a large-diaphragm studio microphone with a red TALK under it. The keys have 10 pixel rounded corners and are lighter than the panel so they stand out; a lit key goes dark with a coloured line along its bottom (red for 48V, amber for the rest, green / orange for monitoring, purple for talkback).
- **Six colours, chosen once in the Project menu** (Project > Colour theme): blue (the default), red, orange, yellow, green and purple. The choice is remembered. Only the panel changes colour; meters and channel colours do not.
- **The menu bar squares are renamed:** C-R is now **Talkback** and P-B is **Playback**. They are clickable (as before) as well as being switched by the + and - keys, and on the Stream Deck.
- The main window opens taller (940 pixels) to fit the strips; on a smaller screen the inputs scroll up and down.
- Not changed yet: the Take, Edit, Trim and Mixer windows keep their present look.

## 2.57.1
- **The menu bar stays visible on a small screen.** An edit or take window (or any other) that opened maximised, or at a place remembered from a bigger screen, could cover the menu bar along the top of the main window, for example on a laptop. Windows are now checked as soon as they open and whenever they come to the front: one that would cover the bar is moved down below it (a maximised one is fitted to the screen under the bar instead), made shorter if its bottom would go off the screen, and the bar is brought back in front.

## 2.57.0
- **A "please wait" window while a project opens.** It appears straight away over the main window and says what is being read: the project file, each take window, edit and mixer (with a bar showing how far it has got), each plug-in as it starts (a plug-in can take a few seconds), and the check of the recordings. A big project no longer looks as if the program has frozen.
- **The same while files are imported.** After you choose the files (or a folder) for Import takes, every file is opened to read its length, sample rate and channels. That now happens in the background, with the window saying "File 212 of 480" and a Cancel button; the import window follows when it is done. When the copying has finished, the window shows again while the takes are put into the take window or edit.
- **Projects open faster, above all big ones (thousands of recordings):**
  - The check for recordings cut off by a crash or a power cut used to open every recording in the project, one by one. Now only takes that can have been cut off are opened: one saved while it was still recording, or one whose file is shorter than the take. The rest are passed by their file size alone, which is far quicker, especially on a hard disk or with a virus checker running.
  - When the project is still in the folder it was saved in, the audio files are no longer each looked up on the disk while the project is read.
- **Saving is quicker.** The automatic save (a few seconds after any change) used to write out every take window and edit as text just to see whether it had changed. It now works that out from the data itself, and only writes a window's file when that window really changed. On a test project with 250 takes of 32 tracks a save went from about 0.23 s to 0.06 s.
- **The moving playhead is smooth.** In the Edit and Take windows it now moves with every refresh of the screen, and only the thin strip it leaves and the one it moves to are redrawn. Before, every waveform in the window was redrawn 30 times a second, which is what made it stutter with many tracks. Between audio blocks it now glides with the clock instead of jumping a block at a time. The audio itself is not affected.
- **Fewer hitches while playing:**
  - The automatic save waits while the music plays (for up to a minute) and is done as soon as you stop.
  - The Media window looks for new files every 3 seconds instead of every second, not while playing or recording, and takes the file sizes from the folder listing instead of asking each file twice.
  - Waveforms being read (after an import, or the first time a window shows them) are redrawn at most about 6 times a second. The take window also no longer asks the disk about every file it has shown each time one of those waveforms moves on, which could keep the program busy for a long while after a big import.
- The start-up picture is drawn at once, instead of when the program has finished starting.
- New tests: a cut-off finished take is still mended while a healthy one is left alone, a window's file is only rewritten when that window changed, and the playhead clock never runs more than one audio block ahead.

## 2.56.0
- **Re-HarmoniSer: better with a voice that is out of tune among others.** Tuned on your three examples (the flat sop D and the flat repeated F, the sops' C that is not together, the alto Eb / Db / C), and on a bench of eight made-up cases built from your own recordings (a known note plus known neighbours mixed into the real choir). The aim: move the boxed voice, and nothing else.
  - **The TimeCode track is ignored.** A TimeCode (LTC) channel is recognised (a loud, very steady buzz that music never is). It is hidden from the picture and from measuring (its Mute box is ticked, and you can untick it), so it can no longer confuse the pitch search, and it comes out of a correction exactly as it went in.
  - **It follows the boxed voice, vibrato and all.** The pitch search now starts wide and narrows step by step, so a singer with a big vibrato (+-20 cents) is followed to about 1 cent (on the bench the line was typically 14 cents off before, up to 37, so the correction landed beside the real note). A louder voice nearby no longer takes the line over: the voice nearest the middle of your box is the one that is kept.
  - **The voices beside it are found and kept apart.** Up to two other voices within about 110 cents are found (each one has to stand clear of its surroundings all through the note, so ordinary background is not taken for a voice). With neighbours found, the correction fits the note and the neighbours together, a short window at a time, and moves only the note's own sound. On the bench what was done to the neighbours fell from as loud as the neighbour itself (+0.2 to +6 dB) to well below it (-1.5 to -15 dB), and the corrected note still lands within about 1 to 2 dB of where it should, with the old pitch gone. With no neighbour found the correction works exactly as it did.
  - **Measuring takes longer: about 5 to 15 seconds for a two second note** (it used to be a second or two). Nothing changes in how the corrections sound beyond the above.
  - **Honest limit:** three voices all within about 45 cents of each other, every one with a strong vibrato, can still be mixed up for a moment, and then the boxed line is 12 to 16 cents off for part of the note (two of the eight bench cases: 15.7 and 12.5 cents; the other six are 0.7 to 2.6 cents). A narrower box round the note is the way round it.
- A new check, `tests/reharmoniser_voices_test.cpp` (run by `tools/reharmoniser-check.sh`), covers the TimeCode detector, and a boxed note with a louder neighbour: its line, the neighbour's line, where the note lands, that the old pitch is left, and that the neighbour is not moved.

## 2.55.1
- **Waveforms open as plain waveforms.** WaveColour (the rainbow button) is now off when Fermata starts. The colours are only worked out once you switch it on, so take and edit windows open faster.

## 2.55.0
- **Take window: picture buttons.** Mark 1 (a blue M1), Mark 2 (an orange M2), To edit (an arrow into a stave), To playhead (an arrow and a play sign), Overdub (a blue band with a narrower one inside), Markers (a flag), Edit window (a stave with a treble clef), Arm all (a red flexed arm), Arm none (a skinny green arm), Import takes (a shipping container and a clipboard), Export for Processing (the Edit window's multitrack import picture) and Search for bar (a magnifying glass). Hover over any of them for its name and key. Overdub and Markers light up when on. The bar search result now shows in the status line and in the magnifying glass's tooltip.
- **Project > Close.** Closes the project without closing Fermata. It asks "Save and close", "Close without saving" or "Cancel"; then every project window closes and the start panel (New project / Open / Open the last project) comes back.
- **Repair / ReTouch / De-click window: Gain.** Draw a box round a resonance, a ring or anything in one spot, press **G** (or the Gain button) and choose from silence (-inf) to +18 dB. Only the sound inside the box changes, fading in and out smoothly at its edges. It is a fix like any other: Play to listen, Undo to take it off, Write back to keep it. The last value used is remembered.

## 2.54.1
- **Attenuate a stray consonant: the edges now ease out instead of cutting off.** Before, the sound stopped dead where the box started (most clearly after a long main consonant, e.g. the late s in "Multiple s"), and could step back up where it ended. Now:
  - From the start of the box, whatever was sounding just before it (the main consonant, its echo in the room) **dies away** to the background in a straight line in dB, like a natural decay. This takes 40 % of the box (12 to 80 ms).
  - Towards the end of the box the level **rises to meet** the sound that actually follows it, over 25 % of the box (10 to 40 ms), so there is no step back up.
  - Only the shape at the two ends changed: the middle of the box is matched to the clean side as before. A stray copy sitting very close to the main consonant may keep a little of its start; the rest still comes off.
- Tip: if the stray consonant (or its echo in the room mics) carries on past where you end the box, the box now rises to meet it rather than leaving a step. So draw the box over all of the stray copy and a little past it on the clean side: that side is left alone anyway.

## 2.54.0
- **ReTouch: Attenuate a stray consonant.** A new method in the ReTouch window for tidying doubled or messy consonants (an early "sh", a late "s", a second "d", a breathy "t") to one. Draw the box round the early or late copy only, from about 2 kHz (1.5 kHz for sh) to the top, and press ReTouch.
  - Plain Attenuate takes the sound next to the box as "normal". Next to a stray consonant that is the main consonant, so only about half of the stray copy came off. The new method matches every track to the side AWAY from the main consonant: the vowel before an early copy, the sound after a late one.
  - Which side holds the main consonant is worked out once on all the tracks together (shown in the status line). Move Before / After off the middle to choose the side yourself.
  - The background on that side is taken from its quieter frames (up to 150 ms), so a consonant there does not count. Only what stands above it is turned down, by a smooth gain: vowels that carry on through the box keep their level, a box with nothing in it is left alone, and the box fades into the main consonant over 8 to 30 ms.
  - Tuned on five choir recordings (early sh, messy t, multiple s, two double-d examples). Across their 15 tracks it left less than half as much of the stray consonant as plain Attenuate, and pulled far less below the surrounding level.
- Plain Attenuate and Replace are unchanged.

## 2.53.0
- **The I and O flags are gone.** The Edit window no longer has the green IN / red OUT flags or the I and O keys. Everything they did (Bounce Out "between the flags", volume change between the marks) now uses marks 1 and 2 only, as the take window already did. Old projects' I / O points are simply not loaded.
- **P puts marks 1 and 2 round a selection, sample-exact:** in the take window round the selected take, in the Edit window round the selected piece(s) (before, P set the I / O flags). Key 5 takes marks 1 and 2 away.
- The take window calls its flags "Mark 1" and "Mark 2" (buttons, flags, status line, messages) instead of "Edit IN / OUT".

## 2.52.0
- **Bounce Out: "before fader".** Every audio track and Int bus in the list now has a "before fader" tick box next to it. A ticked one makes an extra stereo file of that signal taken after its plug-ins and pan but ahead of its fader, and not affected by mute or solo. The file name ends with "(before fader)". A track can be ticked both ways. New quick button "Tracks before fader"; Clear unticks everything.
- **Export for Processing: Out stream / In stream choice.** The question for an edit point inside the marks showed no buttons (JUCE message boxes only take three). It is now a proper window with Out stream, In stream, Both and Cancel.

## 2.51.0
- De-click and ReTouch now mend **digital dropouts where samples went missing** (a dropped recorder or network buffer, not filled with silence). This is what the clicks in "0115" (1.334 s) and "Click01" (1.927 s) are: 128 samples missing at the same sample on every track, so the music after the jump simply carries on from 1.3 ms later. The jump is found on all the tracks together; the number of missing samples is measured from all of them (prediction of the sound across the gap); the samples are rebuilt from both sides, with the fine texture (air, hiss) of the recording kept; and the second around the click is squeezed back to its original length (about 2 cents for half a second each side: inaudible). Files keep their length, every track is mended in exactly the same way, and nothing outside that second changes.
- The old "step with a fading tail" mend is gone: it took off a tail that was not there and so ADDED a low thump. That is why the low half of these clicks stayed.
- A ReTouch box round such a click puts the missing samples back and then leaves the box alone (it is clean). In the Edit window the time squeeze stays inside the piece that is put in.
- The status line of the repair window says what was found ("Digital dropout at 1.334 s: 130 samples were missing on every track; put back").
- Acoustic clicks (a noise in the room, with its reverb) are not affected: De-click still takes the click itself, ReTouch / Attenuate over the tail takes the reverb down.

## 2.50.0
- The Edit window's top row now uses pictures for the last nine word buttons: Export for Processing (container, arrow, clipboard), Multitrack import (lines, arrow, container), Markers (yellow highlighter), Feedback markers (highlighter and the shouting head), Slip left / Slip right (arrow and an upturned banana skin), Shuffle (two playing cards), Insert flag (arrow on a flag) and Next goes at end (arrow to a double bar line). Hover any of them for its name and explanation; the on/off ones light up when on.

## 2.49.0
- **De-click and ReTouch now take off the click in Click01 (Alto 1, 1.927 s), and clicks like it.** It is the same kind of click as before (a one-sample jump with a fading low thump behind it), but three things hid it from the finder: it jumps DOWN (only upward jumps were ever fixed), in some microphones the thump is faint and short, and in others it is long and hidden under the bass. Jumps in either direction are now found, and a faint or short thump is accepted when what is left is no more than the music itself would leave. Stricter checks keep ordinary sound from being touched (no false hits on the click-free takes, at any sensitivity). In both click files (Click01 and the earlier click!) every microphone that has the click now gets exactly one repair, at the click; Solo, which has none, is left alone.
- **The whole thump comes off even when the marked part or box ends before it does.** The fading tail of a step is followed for up to 25 ms after the jump, past the end of the area or box (the Take window writes that stretch too).
- **ReTouch round a click takes the jump and the thump off first, in both methods.** A box of 250 ms or less that reaches below 1 kHz now finds a step-type click inside it and removes it before the box is turned down (Attenuate, the default) or rebuilt (Replace). Before, Attenuate took the jump down by less than half and left the thump behind. Click sensitivity now sets how readily it is found in ReTouch as well, and a short De-click area also mends what a step leaves behind (a spike on top of it) the usual way.
- **Cautious when the length of the thump is uncertain.** Loud bass can hide how long a thump lasts, so the tail taken off is an average over all the lengths the sound allows, leaning towards the short ones. Where the sound shows the answer it is as good as before; where it does not, it leaves a little thump rather than putting in one of its own. On about 1,800 artificial clicks laid into the real recordings, about three times fewer repairs came out worse than leaving the click.
- The two edges of a dropout (a run of digital silence) are never taken for a level step.

## 2.48.0
- **Picture buttons in the Edit and Take windows.** The row of grey rectangles is replaced by small symbols: the classic transport set (return to start, rewind, play / stop, forward, go to end, record), Trim Window (a T with scissors and a needle and thread), Bounce Out (a bouncing ball), Pitch (a straight line with a wavy red one through it), Repair & DeClick (a plaster), ReHarmoniSer (three lines converging to one), Tracks (a plus), Feedback (a shouting head), Edit Mixer (faders), Move earlier / Move later (an alarm clock with a left / right arrow), Delete piece (a red "no" sign), Undo fix (a backwards arrow), Automation (a yellow line with dots) and Buses / VCAs (a bus). Resting the mouse on any of them for about a second shows its name (and the longer explanation under it). All tooltips now wait about a second.
- **One Pitch button.** It opens one window with two tabs: Pitch curve first, then Pitch process (semitones / cents). (When the marked part contains an edit point, so the two streams are open, the Pitch process tab says it is not offered there; the curve works in each stream as before.)
- **Spectral Repair and De-click are one button, "Repair & DeClick".** It opens the same combined window as before.
- **Edit window keys:** with marks 1 and 2 set, Enter opens Repair & DeClick and H opens the ReHarmoniSer for that part.
- **Main window: preamp controls only where they work.** The gain slider and the MIC / 48V / polarity / low cut / pad / Z HI / BOOST buttons appear only on inputs fed by a Merging Hapi, MT48 or Anubis that Fermata is connected to (through the MADPanel driver). Inputs on any other ASIO driver or preamp show just the driver name, second name, meter, monitor and CR.

## 2.47.0
- **De-click now removes the low-frequency part of a step-type click.** Some clicks are a sudden level jump followed by a fading offset (a thump of a few hundred hertz lasting a millisecond or two, which is what a high-pass in the chain makes of a step). De-click used to repair the jump and the bright part but left that thump, which is where the click lived below 2 kHz. It now finds the jump, fits the fading tail against a model of the music just before it, and takes the whole thing off. It only acts when the result is clearly smoother and the tail matches the size of the jump, so normal material is left alone.
- Take-window automation lanes were dropped (Edit window only).

## 2.46.1
- **ReHarmoniSer Out / In windows: an untouched stream can be written back.** Pressing Write back to clip on a stream where nothing was changed now simply means "leave this stream as it is": its window closes and the other stream goes into the edit. (It used to say "Nothing has been changed yet. Press Cancel to close.", and there was no way to finish without changing both streams.)

## 2.46.0
- **De-click now repairs dropouts.** A run of digital silence in the middle of sound (like the 128-sample hole, 1.3 ms, at 4.05 s in the close mics of the test files) used to stay: only the jump at each end of it was smoothed. The hole is now rebuilt from the sound before and after it (and brought up to the level around it). Real silence and very quiet passages are left alone. On clean piano with holes cut into it the error drops by 12 dB at 128 samples and the filled level is within 1 dB of the original.
- **Bus / VCA view in the Edit window.** A new **Buses / VCAs** button swaps the rows from audio tracks to the Int Buses and VCAs, each with its own automation lane (labels, M / S, colour and lane choice work as on a track; no audio is shown). Int Buses can automate Gain, Fader, Pan, sends and plug-in parameters like an audio track; VCAs automate their Fader. Automation plays, is part of Bounce Out and the Mastering render.
- **Int Buses have a Pan and an input Gain.** Pan is a balance of the bus's stereo pair (the opposite side is turned down); the new slider is on the Int Bus strip where the track strips have their pans. Input gain (before the inserts and the fader) is automatable. Both are saved and copied with the mix.

## 2.45.0
- **VCA faders.** A new kind of mixer strip that carries no audio: its fader moves the level of the audio tracks and Int Buses assigned to it by the same amount (a -4 dB move lowers each by 4 dB), while every strip keeps its own fader position. A strip can be under several VCAs (the gains add). The VCA strip has M and S (mute / solo everything it controls), an **Assign...** button that opens a list of tracks and Int Buses to tick, a name box (shown as `4 - Strings`) and a **Remove strip** button. Up to 16 VCAs, numbered 1 to 16; the number stays when others are removed. Every controlled strip gets a glowing number for each of its VCAs on its coloured bar. Ext Buses cannot be controlled (they are where sound leaves).
- **Project designer: new "5. VCAs" tab** to add, name and delete VCAs; they appear in the processing mixer (and the Edit mixers). Mixers is now tab 6.
- **+ Strip... button** under the Phase scope / Mono buttons of every mixer: add an Int Bus, an Ext Bus or a VCA (a new one, or one that exists in the project but is not in this mixer yet).
- The VCA levels, mutes, solos, assignments and which mixers show them are saved with the project and the mixer files, and are copied with the mix. Bounces and the Mastering window hear the VCAs like the live mixer. A VCA's fader is the only thing that can be automated (the playback side is in; the lane row in the Edit window comes next).

## 2.44.0
- **ReTouch and De-click in one window.** The Spectral Repair and De-Click windows are now the same window with two buttons, **ReTouch** (key R) and **De-click** (key D), sharing the picture, the box, Undo and the list of fixes. De-click uses only the time span of the box (or the whole picture if there is no box) and ignores its pitch range; the Click sensitivity slider sits next to the buttons.
- **ReTouch (Attenuate) keeps the harmonics' decay.** It now measures the level of each pitch just before and just after the box and slides smoothly between the two, so a harmonic that is fading out keeps fading at the same rate through the fix, with no bump. (Measured against RX: harmonic ridge change -0.73 dB, was -2.76 dB.)
- **Better de-clicker.** Clicks are found against a model learned from a de-spiked copy, so loud clicks no longer hide each other, clicks that were left alone are now found, and note onsets and dense crackle are no longer mistaken for clicks. Mending is guarded against making a hole (a mend that is too quiet is replaced by a prediction from both sides).
- **Bug fix:** dragging on the spectrogram made a note selection but moved the whole window (caused by the window-raise fix of 2.42.1).
- **Bug fix:** resizing the selection box by an edge or corner could make it perfectly narrow or flat; a move that would collapse it is now ignored.

## 2.43.0
- **Take window meters show playback.** While a take plays back, the small horizontal meters of each track show the level of the mixer strip (a stereo track shows left over right), as in the edit window. While recording they show the input as before.
- **M and S buttons at the top left of each track, above the name** (take window and edit window), side by side, so it is clear which track they belong to. The take window now has them too (the same mute / solo flags as the mixer strip). The name sits below them; in low rows it sits to their right.
- **The track-name column of the take window can be resized** by dragging its right edge (like the edit window). The width is shared by all take windows and the buttons, meters and ARM switch follow it.

## 2.42.1
- **OUT / IN stream windows no longer disappear when Stop (or Play) is clicked.** They are now owned by the main window (so Windows keeps them above it) and are put back on top after every click inside them.

## 2.42.0
- **Dragging the first fade-in earlier / the last fade-out later now grows the piece.** In the Trim window at the very start or end of the edit, moving the outer end of the fade outward makes the piece (the blue region box, its waveform and the edit point) grow to cover the whole fade, using more of the take. (Before, only the orange overlay moved.)
- **Edit point flags at the start and end of the edit stand in the middle of their fade,** like the flags of joins, wherever the fade has been moved to.
- **Imported comments are saved in a `comments` folder** in the project folder (one sub-folder per edit: the imported files and `comments.json`). They reload with the project. Importing a new set of comments for an edit replaces the old set and its saved copy (a "done" tick on a comment that is still in the new set is kept; several files imported together are added to each other).

## 2.41.2
- **Trim window feels snappier.** Quick successions of changes (dragging the level sliders, clicking the Slide A / Slide B / Move the join buttons repeatedly) now bring the edit up to date at once but redraw the other windows at most about every 100 ms, with one last redraw after the final change (`Project::changedLive`). Accept, Revert, fade drags and shape changes still redraw immediately.

## 2.41.1
- **Crossfades into externally processed / corrected audio no longer fade in from silence.** The corrected file often starts exactly where the piece starts, but the join's crossfade was centred on the join, so its first half faded in nothing (a dip in level). A fix join's crossfade now slides inside the corrected audio (same length), with the matching fade of the neighbouring piece. Applies to re-linking audio from Export for Processing and to offline fixes (Spectral Repair, De-Click, ReHarmoniSer, Pitch curve).

## 2.41.0
- **Export for Processing over an edit point asks which take to send.** If the 1/2 marks contain an edit point you can send the **Out stream**, the **In stream**, or **Both** (two separate sets of files, named "<name> - Out Stream" and "<name> - In Stream"). Each is sent at full volume with no fade applied. Out stream: from mark 1 to mark 2 or to where it has faded out completely, whichever comes first. In stream: from where its fade-in begins (or mark 1) to mark 2. The edit point and its crossfade stay in place; re-linking the corrected files puts each take back under its own piece.

## 2.40.2
- **OUT STREAM / IN STREAM windows: clearer and independent.** Each window now has a big coloured banner at the top (orange "OUT STREAM", blue "IN STREAM") saying which take it is. Each can be processed, played, stopped and auditioned on its own, in any order, with the mouse. The keyboard (Space, R, arrows ...) starts with the OUT stream. When you press Write back (Accept in Pitch curve) on a stream, that window goes away and the keyboard moves to the other one; when both have been written back they go into the edit together (one undo step). The X on the remaining window cancels everything, including a stream already written back.
- **Key 5 in the edit window now clears the I / O points as well as the 1 / 2 flags.**

## 2.40.1
- **Trimming the start or end of the edit now removes the audio it leaves out.** In the Trim window, when you move the fade-in at the very start of the edit later (say from 0:00 to 0:04), the piece now begins where the fade begins and the unwanted audio before it is cut off, instead of staying there as silence. With Slip right on, everything after it moves up to close the space (the first piece stays at the start of the edit); with it off, the rest stays where it is. The same at the end of the edit: moving the fade-out earlier shortens the last piece. The fade keeps its shape and the sound from the fade on does not change. (The audio you cut stays in the take: you can slide it back later.)

## 2.40.0
- **Edit points inside an offline correction: OUT STREAM and IN STREAM.** When marks 1 and 2 contain an edit point and you open Spectral Repair, De-Click, Pitch curve or ReHarmoniSer, two windows open side by side over the same marked part. The OUT STREAM (orange) is the take that plays up to the edit, shown on its own and carried on past the edit through its handle; the IN STREAM (blue) is the take that plays from the edit, shown on its own and started before it. No more mixed picture with a false click line at the join. Correct each stream in its own window.
- **Write back** in each window only gets that stream ready (press it on an untouched stream to leave that stream as it is). When both are ready they go into the edit together, as ONE undo step, and the edit point and its fades stay exactly where they are: no rendered piece over the join. The X or Cancel on either window closes both and changes nothing.
- The crossfade at the edit now uses corrected audio on both sides (each take's handle is corrected too).
- One edit point at a time: if the marks contain more than one, Fermata asks you to mark a shorter part. With no edit point between the marks everything works as before.

## 2.39.0
- **The edit point is now where the pieces really change.** When you move an edit point in the Trim window, the boundary between the two pieces now moves to the middle of the crossfade (where the numbered edit flag is). The fades stay at exactly the same times, so the sound is sample-for-sample unchanged. The result: the old blue line is gone, the piece name banner starts at the edit, the spectrogram and the offline fixes use the take you actually hear, and the false click line at the old position disappears. Edit points you moved in older projects are tidied the same way when the project opens.
- **The join line in the Trim window is a free reference.** Drag its grip (the little triangle in the ruler) anywhere; it changes nothing in the edit. When you let go, the view re-centres on it, so zooming stays on the new line, and the millisecond readings count from it. "Centre" puts it back on the join.
- Export for Processing: if the marked part runs past the next edit point, only the part up to it is sent (a processing piece is always one take), and the message now says so.

## 2.38.1
- **Fixed: dragging the pitch scale in Spectral Repair and De-Click zoomed instead of moving.** Click-dragging the frequency scale at the left of the picture now slides the visible part up and down, following the mouse, and never changes how much is shown. It works the same on every pitch scale (Mel, even Hz, octaves) and stops at the lowest and highest pitch. (Both windows use the same picture, so both are fixed.)

## 2.38.0
- **The top band stays put when you scroll down.** In the edit window and the take window, when there are more tracks than fit and you scroll down, the markers, the flags, the ruler (timeline), the piece / take names and the edit points now stay fixed at the top, like the buttons, and the track names stay at the left. You can click, drag and right-click in the band wherever you have scrolled to.
- **Markers and Feedback markers each have their own line and their own tick box.** The edit window's top band now has a line for your markers (amber flags, as before) and, under it, a line for the listeners' comments (teal flags with a thin stripe of the colour the website gave them). The new **Markers** and **Feedback markers** tick boxes in the toolbar show or hide each one (remembered with the project); the left of each line says which it is. The take window has the **Markers** tick box too.

## 2.37.0
- **Feedback from listeners, flagged on your timeline.** New **Feedback...** button in the edit window: *Import comments from a file...* reads a comments file and puts each comment on the timeline as a flag along the top (next to the markers). Click a flag to read the thread (who wrote it, the bar they typed, the text); tick a comment **Done** (the flag goes grey), delete it, or **Go here**. Several comments at one moment are one flag ("+2" = two replies). Importing the same file again adds nothing twice. The comments are saved with the project and are not part of undo. Menu: show / hide the flags, mark all done, take away the done ones, take away all.
- **Imports your colleague's website export.** The tab-separated marker list (UTF-8; columns Name, Type, Marker Name, Comment, Start, Duration, Color) is read directly: the comment is in *Marker Name*, the person in *Comment*, the time is timecode (hours:minutes:seconds:FRAMES; Fermata asks the frame rate once and remembers it), and the marker colour colours the flag. The times are taken as time in the exported file, so they are placed from the start of the edit's first audio. Other layouts (CSV, JSON, times as 83.5 / 1:23 / 00:01:23:12) are understood too, with columns found by name.
- **Make your own: Include Feedback Form (Virtual Master tab).** Tick it and every exported track also gets ONE `.html` file ("name - listening copy.html") with the full-quality recording inside. The listener double-clicks it; it opens in their browser (Windows, Mac, iPhone / iPad, Android) with nothing to install. It shows the waveform (zoom with + / - or Ctrl + wheel), has play / pause / stop / back 10 s / forward 10 s / volume, and an **Add a comment here** button that takes the time the moment it is pressed (the box pauses the music while they type, and carries on afterwards): the time can be adjusted, the bar is free text ("Bar 14", "Bar 19 -24"), then the comment. Each comment becomes a flag on the waveform and an entry in the list on the right; flags can be dragged, comments edited or deleted. **Save my comments** makes a small `.json` file to send back. Comments are kept in the browser too, so closing the page does not lose them. The audio inside can be WAV (the export's rate and bit depth, e.g. 24 / 96), FLAC (lossless, about half the size) or MP3. The file is about a third bigger than the audio inside it; Fermata shows the size per minute. Very large files (over about 150 MB) may be too much for a phone; FLAC halves it with no loss.
- Imported listener files carry the edit they were made from and where the file's time 0 sat on the timeline, so the flags land on the right place even if you have since edited more at the end.

## 2.36.0
- **The offline windows remember their size and place.** Spectral Repair, De-Click, ReHarmoniSer, the pitch curve and Import AAF open the way you left them (the size and the screen position; if the screens have changed they are kept on a screen).
- **And the way they look and their settings.** Spectral Repair / De-Click remember the method, Bands, Multi-resolution, Link stereo, direction, strength, surrounding length, before / after weighting, click sensitivity, the pitch scale (Mel...), the bass detail and the colour roll, as well as the Spectrogram settings (colours, levels, detail, reassignment) that were already remembered. ReHarmoniSer remembers the View block (spectrogram opacity, colour contrast, colour wheel, lines, gain, detail), the Isolate lead-in / tail and the Key level.

## 2.35.1
- **Fixed: processing across an edit point (a join made by an earlier fix) could leave the sound after the join silent.** The corrected files of the pieces on either side of the join were given the SAME name, so the second one was written on to the end of the first and the piece read the wrong audio (it stopped after a second or two). Every new file now gets a name of its own, and a new WAV always replaces an old file of the same name instead of being added to it. This affects Re-HarmoniSer, Spectral Repair, De-Click, Pitch correction and the pitch curve in an edit window.
- All of those now put the corrected pieces into the edit in one shared way, and give every real edit point its own fades and curves back exactly (before, only Re-HarmoniSer did, and it could turn the equal-power crossfade after the marked area into a linear one). Marks that only just touch a piece (less than 60 ms of it) no longer cut a sliver out of it: the 30 ms crossfades of a join cannot fit in a piece that short, and the sound dipped there. A test crosses the marks over the joins in many ways and checks that the edit sounds exactly the same and the fades are as they were.

## 2.35.0
- **Spectral Repair: Link stereo (on by default, Attenuate).** A stereo file is now turned down by the same amount on both sides (the amount found for the louder side) with each side's own phase kept, so the time differences between the microphones and the level difference between them, which make the stereo image, are not changed. Untick it to treat each channel on its own. It applies to stereo files (pairs joined at import); two separate mono files are still processed one by one.
- The Pattern and Partials + Noise tabs of RX will not be built.

## 2.34.1
- **Attenuate tuned against real examples** (a double consonant and a click in a held chord, each with the iZotope RX result): the patch now settles to the same level as RX's within about 1 dB, and sound outside the noise is moved by less than half a dB. Draw the box tight round the noise for the best match.

## 2.34.0
- **Spectral Repair: new Attenuate method (now the default), set up like iZotope RX.** Draw a box round the noise (a pencil drop, a stray consonant, a click over a held chord) and Attenuate turns down only what sticks out above the sound around the box, keeping the music underneath, so the patch matches its surroundings. Controls: Bands (128 - 4096, default 1024), Multi-resolution (long window for the bass, short for the top), Surrounding length (default 100 %), Strength (default 80 %), Before / After weighting, and the direction Horizontal / Vertical / 2D. The old rebuild-from-the-surroundings method stays as **Replace**.
- **A sharper spectrogram.** The picture of what is in view is now drawn with a Gaussian window and reassignment (the energy is moved to where the sound really is), so a held note is a thin line and a click a thin column. It is made again after you zoom or move (a moment after you stop), on every track at once. New default pitch scale **Mel**, and the **cyan-to-orange** colours with the RX levels (-134.3 to -5.3 dB). **Spectrogram settings...** changes the colours, levels, detail and reassignment, and is remembered.
- Pattern and Partials + Noise (the other tabs of RX) are not built yet.

## 2.33.0
- **Import takes: one take window per piece.** When the file names name several pieces ("LV01 - Gravity", "LV02 - I Wake" ...), a tick (on by default) puts each piece in its own take window, named after the piece, with its takes numbered from 1. A window of that name that already exists is used. All the pieces share the same tracks, so the tracks are made once and your stereo / mono choices apply to every window. The tracks are no longer given the piece name as a prefix.
- **Import takes: choose the track order.** The new **Track order...** button lists the tracks (alphabetical to begin with); Move up / Move down puts them in the order you want, and the new tracks are made in that order. Fermata remembers the order for the next import (any track not in the list goes after the others).

## 2.32.0
- **Import takes: choose stereo or mono for each left / right pair.** The single "join pairs" tick box is now a list with one tick per pair (Omni, ORTF, Room, Solo ...). Tick = one stereo track, untick = keep the two as mono tracks. Keep the piano's three mics mono by unticking "Pn". Fermata remembers what you left mono for the next import.
- **Import takes: slightly different spellings of a piece name are one piece.** "LV1 - Gravity" and "LV01 - Gravity" no longer create a second set of tracks, and the first take of a Pyramix session (whose file names have no number, "LV1 - Gravity_Omni-L") now joins the others as take 0 instead of being handled separately.
- **Import AAF:** works with stereo tracks joined at import (the left and right names both find the one stereo file), and uses each take file's own track.

## 2.31.0
- **Project > Import AAF as edit windows...** Reads an AAF written by Pyramix (or another editor), splits its one long timeline into separate pieces wherever nothing plays on any track for more than 10 seconds (you can change the 10), and makes one edit window per piece: the takes laid out where they sat, the track names kept, and the **cross-fades kept** (their length and position). Nothing is copied: the edits use the audio you already imported into take windows (matched by the files' original names, which Fermata now remembers when it imports), or files found in an extra folder you choose (used where they are). Anything not found is listed.
- Takes imported before this version do not remember their original names; for those, choose the Pyramix audio folder in the AAF dialog.

## 2.30.2
- **Mastering previews that stayed orange after Render previews:** some part of a piece's description (most likely a plug-in's saved state) keeps changing by itself, so its render never matched. After a render, if the description still differs a moment later, Fermata now looks at it several times over a fraction of a second, finds the parts that change by themselves, leaves just those out of the up-to-date check from then on, and writes them to `fermata-log.txt` ("keeps changing by itself at ..."). Everything you actually change still makes the preview orange.
- The previews are all re-checked once after this update (they were described a different way before), so press Render previews once.

## 2.30.1
- **Mastering previews stay "up to date" after Render previews:** after a render the project can describe a piece slightly differently from when the render started, so two of the four pieces still showed orange. The new render now takes the project's description as it stands when it finishes. (If it still happens, `fermata-log.txt` says which piece's description changed while it rendered.)

## 2.30.0
- **Mastering: nothing renders by itself any more.** The DDP builder only *looks* at the preview renders (it never starts one). A light shows how they stand: **red** "Preview not rendered", **orange** "Preview renders are out of date" (after an edit or mixer change; it names which pieces), **green** "Preview renders up to date". The new **Render previews** button makes the missing / out-of-date ones, once. This ends the endless re-rendering and waveform redrawing.
- Play in the DDP builder no longer renders: if the previews are not up to date it tells you to press Render previews first. Export still makes any renders it needs.

## 2.29.1
- **Virtual Master settings:** "File format" and its drop-down are now on one line, like Sample rate, Bit depth and Dither.
- **Tab key:** it now goes down the left column (format ... folder) and then down the right column (Album, Album artist, Artist ... the selected file's tags), instead of jumping back to the left.

## 2.29.0
- **Mixer copy button, new take:** it opens a panel with tick boxes for Faders (levels, mutes, solos, output buttons), Sends, Pan and Inserts. Press "Copy" to keep it and then press the new **Paste** button that appears in any other mixer, or send it straight to any one mixer (or all the others) from the same panel. "Undo last copy / paste" is still there.
- **Pin and sun / moon buttons:** the Display Organiser, Audio settings, Take Display and Meter bridge windows now have a clear strip along the top for them, so they no longer cover other controls.

## 2.28.0
- **Edits made from a take window are now named "take name - EDIT"** (capital EDIT).
- **Re-draw waveform:** right-click the audio in an edit window (new menu item) or a take window (the right-click on the audio now opens a small menu; the bars option is still there, and right-clicking the banner still opens it directly) to throw away the saved waveform shape and colours of that file and work them out again from the audio.
- **Project menu > Re-draw all waveforms in current window** does the same for every file in the edit or take window you were last working in.

## 2.27.2
- **Trim window:** the Level of A / Level of B faders now hold through the whole fade. Before, the level only began where the piece starts, so the fade rose to 0 dB and then dropped to the new level (a swell at the end of the fade); now the fade only reaches the level you set.

## 2.27.1
- **Mastering window:** "Render from", the source and the Tail moved down into the row under the tabs, so the pin and moon buttons no longer cover the Tail box.
- **Waveforms:** the colour-by-frequency waveforms (WaveColour) are back exactly as they were; the Pyramix-style pale look made them lose their colours, so it is switched off.

## 2.27.0
- **Mastering window:** the pieces are now only rendered while the **DDP builder** tab is open (the Virtual master tab does not need them, so its render line is hidden and leaving the DDP tab cancels any rendering). The edits are no longer rendered over and over: the renders are now only looked at when the window opens, when you change which pieces are ticked or the render settings, and when something that a ticked piece's sound depends on has really changed (an edit, an audio file, its mixer) while the Mastering window is open. Bringing the window to the front, or a render finishing, no longer starts another look.

## 2.26.0
- **Waveforms folder:** the waveform outlines and the multicoloured waveform colours are now saved in a `Waveforms` folder next to the project file, so opening a project no longer reads every audio file through again to redraw them. The first time a file is seen it is worked out as before; after that it is loaded from the folder. A saved waveform is used only while the audio file keeps the same name, size and modified date, so edited or replaced audio is simply redone. The folder can be deleted at any time and is rebuilt as needed.

## 2.25.0
- **Mixer inserts:** clicking the name of an insert slot now opens the plug-in straight away (an empty slot opens the plug-in list). A little dot on the right of the slot opens the menu (load, bypass, remove, replace). Right-click also opens the menu.
- **Mixer inserts:** drag a plug-in by its name onto another insert slot, in the same mixer or another one, to move it there with all its settings (if the slot is occupied the two swap places). Hold **Shift** while dropping to put a copy there instead, with the current values of all its parameters. The slot you are dropping on lights up (yellow = move, green = copy).

## 2.24.0
- **Edit window:** a new **Insert flag** tick box shows or hides the INSERT flag (the strip, the dotted line and the "next take goes here" note). Hidden, it also cannot be dragged by accident. Remembered between runs.
- **Trim window:** "Play original A" and "Play original B" now show a playhead moving through that take's own stream, across the edit point, while they play.

## 2.23.2
- **Edit window:** Slip Left and Slip Right are the same setting as in the trim window: on by default, remembered between runs, and a change in one window shows in the other.

## 2.23.1
- **Trim window:** Slip Left and Slip Right are now on by default, and they stay as you last set them, in every trim window and between runs.

## 2.23.0
- **Trim window:** A / Z (copy the fade across) now copy the fade to the same place IN TIME. Before, they copied its distance from the piece's own edge, which landed somewhere else whenever A's end and B's start were not at the same spot (after pieces had been moved in the edit window).
- **Trim window:** a line beside the copy buttons says how much silence (or overlap) there is between where A ends and where B starts, and a new **Close gap** button moves B (and everything after it) so it starts exactly where A ends, with the normal crossfade. This is the fix for A and B sitting out of line.
- **Edit window:** a new **Shuffle** tick box beside Slip Left / Slip Right. Ticked, dragging a piece by its banner past a neighbour swaps them like cards; unticked (the default), the piece simply goes where you drop it.
- **Edit window:** key **R** moves the selected piece so it butts up against the piece before it (the pieces after it move with it), with the normal crossfade, ready to be trimmed.

## 2.21.0
- **Mixer:** double-clicking a send knob now sets it to 0 dB (Ctrl + double-click types a level instead).
- **Mixer:** Int Buses now have a Solo button. Soloing a bus keeps open everything that feeds it (tracks and other buses, through their faders or sends) and silences the rest; soloing a track still keeps the buses it goes to open. The solo is saved with the project.
- **Look button:** the dark-look symbol is now a proper crescent moon (it had a stray blob beside it).

## 2.20.0
- **Edit window:** a piece can now be dragged by its top banner to wherever you like and it stays there, leaving a stretch of silence if you want one (the last piece too). Dragging past a neighbour's middle still swaps them like cards. With Slip Left / Slip Right on, the pieces on that side move with it. Where silence is left, the pieces get short edge fades instead of a crossfade into the gap.

## 2.19.1
- **Trim window:** the bottom row of buttons was squeezed out of sight by the new level faders; the control area is taller again (and the window opens a little taller).
- **Trim window:** the slide buttons (Slide A, Slide B, Move the join) now also have -100 ms and +100 ms, for sliding a take by a third of a second or more in a few clicks.
- **Trim window:** when a slide (a button or dragging the waveform) cannot go any further because the take runs out of audio, or the piece would become too short, a notice now says so and how far it can go, instead of nothing happening.

## 2.19.0
- **T, E and M squares in the menu bar**, just to the right of Take Window, Edit Window and Mixer. A click on a square does not open the drop-down: it brings the take / edit / mixer window you used last to the front (restoring it if it was minimised, opening it if it was closed). A square lights up while the window you are working in is of that kind.
- **Faster meters in the edit and take windows.** The edit window's track meters showed a 300 ms average, so they trailed the mixer's; they now show the peak (read 30 times a second, falling away smoothly) just like the mixer's meters. The take window's meters are also read 30 times a second now.

## 2.18.1
- **The 1 / 2 marks in the take window stay after "To edit" (key 3).** They used to be cleared when the take was sent, so after undoing an insertion you had to mark the part again. They now stay until you make new 1 / 2 marks (or press 5 to take them away).

## 2.18.0
- **Edit window: shuffle.** Drag a piece by the banner at its top (the strip with its take name) and it trades places with its neighbours like cards in a deck as soon as its middle passes theirs. The pieces after them stay where they were, the joins around the swapped pieces get the default crossfade, and the whole shuffle is one undo step. No key is needed: the banner is only for shuffling (Ctrl + click is still how you slide a piece, Alt + drag how you mark one track).
- **Edit window: the insert flag has its own strip.** A new strip under the markers holds an orange INSERT flag for "next take goes here". Drag it along; it sticks to the start or end of a piece when it gets close and settles on the nearest one when you let go. Clicking the time ruler still places it too.

## 2.17.0
- **Trim window: level faders for the two takes.** "Level of A (out)" and "Level of B (in)" raise or lower the take going out of the edit or the take coming into it (up to 12 dB either way, double-click for 0) so both sides match. Each fader sets the level of that whole take, which is the same volume change that "Change volume between fades" shows and edits, so you see and change it in both places.
- **Trim window: "Normalise volume over next take".** With it ticked, a change made to the level of B at the edit glides back to 0 dB in a straight line from the end of this crossfade to the start of the next crossfade (for example +4 dB falling to 0 dB over 15 s). The glide follows the crossfades whenever either of them is moved.
- **Right-click on a piece in the edit window:** the volume choices are now "Change volume from here to next edit", "Change volume between the 1/2 marks" (all tracks, or just those chosen with Alt + drag) and "Change volume between fades (this take only)".

## 2.16.3
- **Delay compensation in the mixer.** Plug-ins that hold the sound back (look-ahead, linear-phase filters, some reverbs and de-essers) used to leave their channel late against the others. Fermata now asks every plug-in how late it is and holds all the shorter paths back by the difference, so every track, bus and send arrives together: sends into a channel, buses into buses, and all the Ext Buses of a mixer come out of the driver outputs at the same moment. It follows loading, replacing, removing and bypassing a plug-in by itself, and plug-ins that change their own delay while working.
- **Strip display:** at the bottom of every audio track and bus strip, above the name, a number shows how many samples the plug-ins on that channel delay the engine by (0 when there is none or they are bypassed). Hover the strip for the milliseconds and the longest path in the mixer.
- **Bounce Out is compensated too:** the first samples (the lead-in of the longest delay) are thrown away and the same amount is rendered at the end, so bounced files line up with the timeline and with each other.
- With any compensation in use, everything the mixer plays is that many samples late against the transport (that is how compensation works); the delay is the longest plug-in path, shown in the strip tooltip.
- **Meter bridge and big take clock:** both stay in front of everything on the desktop; the topmost state is re-asserted every second so Windows cannot quietly drop it.

## 2.16.2
- **Trim window: click the time ruler to move the centre line.** Click (or drag) along the ruler above the two waveforms and the view re-centres on that spot; zooming in and out then keeps that spot in the middle, as in the take and edit windows.

## 2.16.1
- **Sending a selection to the edit window no longer brings it up.** "To edit" from the take window now leaves the edit window exactly as it is: if it is closed it stays closed, if it is minimised it stays minimised, if it is behind it stays behind. The material is added to the edit and appears when you open the edit window yourself.

## 2.16.0
- **Mixer: double-click any value and type it.** Faders (channel and bus), pan sliders and send dials open a small box next to the control: type a level in dB (or -inf / off), a pan position (L30, C, R45, or -30 / 30) and press Enter; Escape or a click elsewhere leaves it alone. The stage (talkback) mixer's faders and pans work the same way. Ctrl + click puts a control back to its default (0 dB / centre); the click on a send dial that opens its panel now waits a moment so a double-click is not mistaken for it.
- **Mixer fader:** after the mixer was made taller or shorter, the cap no longer followed the mouse (it moved as if the fader were still its old size). The mouse now moves the cap exactly as far as the cap travels, at any window size.
- **Pin button:** a pinned window now stays in front of the other Fermata windows only, not of other programs on the desktop (the same as the menu bar strip).

## 2.15.1
- Mixer: the "copy mix to another mixer" button moved left so the pin button no longer covers it.

## 2.15.0
- **Import: all takes on the same tracks.** File names like "0105 L tk.03_03.wav" (a track number first, the take number written twice at the end) used to leave the second take number in the track name, so every take got its own set of tracks. Every take-number word is now removed, a leading track number and a trailing "tk" are tidied away ("0100 Live2TChoir tk.01_01" becomes the track "Live2TChoir"), and 27 takes of 14 mics give 14 tracks.
- Import: the L / R option now also recognises "Piano4099L" / "Piano4099R" and bare "L" / "R" names (a bare pair becomes the stereo track "L-R"); a second tick-box also joins names ending in 1 and 2 (off unless ticked). Untick the L / R box to keep every file a mono track.
- Import: one choice for the whole import - copy the audio into the project's folder (default) or use the files where they are (nothing copied). Stereo joins and multichannel files still have to be written as new files.
- Edit window: the little track meters now fall smoothly back to zero when playback stops or pauses, instead of staying at the last level.
- ReHarmoniSer: a colour wheel in the View block changes the colour of the spectrogram smoothly (any hue; double-click for the original amber).

## 2.14.0
- **Quick markers** in both the take window and the edit window. A thin strip along the very top (above the time ruler): right-click it for "Add Marker" or "Clear All Markers". A new marker asks for a name (Enter keeps what you type; click away and it keeps its sequential number 1, 2, 3 ...). Drag a marker to move it; right-click it to rename or delete it (double-click also renames). Markers are saved with the window and are not undo steps.

## 2.13.0
- **LTC (timecode as audio).** Two labelled lamps in the always-visible top bar: "LTC in" is red when no timecode is detected and green with the frame rate (24, 25, 29.97, 29.97 DF, 30...) when it is. The source is any audio input - including the Hapi TC input routed in Aneman, which is just another driver channel. "LTC out" sends generated timecode through an output channel of your choice (routed in Aneman to a Hapi output) with its own lamp. Click either lamp to choose the channel / format / start.
- Recorded LTC is an ordinary mono recorded track marked LTC, linked to each take like any other audio. A "LTC" triangle in the take window and the edit window shows or hides its waveform.
- On playback and bounce the LTC of each edit piece starts hard at the first sample of that piece's fade-in, has no fades and no crossfades, and stops one sample before the next piece's LTC starts, so LTC pieces never overlap.

## 2.12.1
- Take window: the "In n" / "Out n" flags that show where a take is used in the edit now carry exactly the same numbers as the edit points in the edit window (so "In 2" can no longer appear before "Out 2" by mistake). Joins made by an offline fix (pitch, repair, de-click, export for processing) show "fx", as in the edit window, and are not counted.

## 2.12.0
- Import: new tick-box "Join the -L / -R files into stereo tracks". A pair such as "piano-L" and "piano-R" in the same take becomes ONE stereo track (one stereo mixer strip, one stereo take track, one stereo edit track). The two mono files are written as a single new 24-bit stereo WAV in the project folder; your originals are not touched. It is on by default when pairs are found; untick it to keep them as separate mono tracks.

## 2.11.0
- ReHarmoniSer: a separate movable playhead (click the picture or ruler to place it; playback starts there), a progress bar while it reads, corrects and writes back, ONE Audition button beside the transport, drawn symbols on the transport buttons, each piano key plays its own note, and the explanation box is tall enough for its text.
- Edit window: track names wrap onto two lines, the right edge of the name column can be dragged wider, and each track has a small level meter plus Mute and Solo buttons that are the same switches as on the edit's mixer.
- Import: file names like "A Winter Ride 015_piano-L.wav" (piece, take number, instrument / mic) are now read, so every take of a piece goes on the same tracks as separate takes instead of new tracks for each take.
- Mixer: the strips fit the window height (taller window = more empty insert slots and a taller fader; shorter = a shorter fader), and the window can be maximised.
- Pin button (next to the sun / moon) on every window: a pinned window stays in front; only one window is pinned at a time.
- Top row: the Pre-Rec, C-R and P-B squares are now buttons; the separate Pre-Rec button between Take Window and Edit Window is gone.

## 2.10.0
- ReHarmoniSer and crossfades. The marked section is now loaded the way it sounds, with the crossfades between the takes applied, so the picture and the pitch measurements see an edit point as you hear it.
- On Write back to clip, each piece of the edit is corrected from its OWN audio (every track of that piece, with up to 1 s of the take either side that its crossfades use), so the two takes on either side of an edit point each get the pitch change for their own sound, including the tail that hangs over the join. Edit points keep their numbers, fade lengths, fade positions and fade curves exactly as they were, so you can still change a crossfade later (the audio under it is corrected as far as the extra second either side).
- The joins made at the start and end of the marked area (not edit points) are linear fades; the existing crossfades are never changed to linear any more. For this a region can now have a different curve for its fade-in and its fade-out (shown correctly in the Trim window and saved in the project).
- A piece of the edit that the corrections cannot reach is left exactly as it is (no new files, no new joins). Outside the marks, the audio next to a new join is the original, sample for sample.
- The sample-accurate length checks of 2.9.1 still apply.

## 2.9.1
- ReHarmoniSer: the corrected audio is now checked to be exactly the same length as the original, to the sample. If the audio handed back is not the same length, or putting it into the edit would change the edit's length or move any clip, it is refused with a message and the edit is left untouched.

## 2.9.0
- ReHarmoniSer: **Write back to clip now works** when a recording file ends a few samples before the region it belongs to (the error "a corrected file covers ... but ... is needed"). The corrected piece simply ends where the shortest file ends.
- ReHarmoniSer: the window is redesigned to match the original: sage-green right panel with bold titles and thin lines, Note Selection with the note box, down / up arrows, "meant to be" and from / to / Set, collapsible section headers (all closed when the window opens), the View block at the bottom (Loop markers, Zoom time / pitch, Note lines, Spectrogram opacity, Colour gain, Colour contrast, Detail), amber LCD readouts, rounded light buttons, dark slider tracks with a light grip, transport row with |<, Play, Stop, >|, Loop, Original and Isolate, and a dark status bar.
- ReHarmoniSer: new **Isolate** (plays just the picked note with a lead-in and tail), **Colour contrast**, **Spectrogram** opacity and **Detail** (Pitch / Balanced / Time) controls.

## 2.8.1
- ReHarmoniSer: when the corrected audio cannot be put into the edit, the message now says exactly why (and it is written to fermata-log.txt).

## 2.8.0
- ReHarmoniSer: Section ReFinement no longer leaves a note selected after Apply correction, and Write back to clip uses the corrected audio that is already prepared, so the edit stays untouched until Write back is pressed.
- ReHarmoniSer: new look closer to the original: sage-green panels, dark picture, amber LCD readouts, light buttons, dark slider tracks.

## 2.7.1
- Fixed the Windows build error in 2.7.0 (the Pitch over time chart's Close button). No other change.

## 2.7.0
- ReHarmoniSer: **Pitch over time...** button in Ensemble ReCentre. It measures the whole recording and shows a chart of how far the choir's pitch sits from A=440 (green line, 0 c = A=440), with the reference A4 now in the box as an amber dashed line and the whole-recording A4 underneath. Esc or Close goes back.

## 2.6.0
- ReHarmoniSer: new **Section ReFinement** (several singers on one note, some out of tune). Draw a box round the note, open Section ReFinement and press Find voices: each separate voice is drawn on the picture as a coloured line labelled with how many cents it is from the written note, and listed with a tick (voices already within about 6 cents start unticked) and a bar for how strong it is. Choose "Move them to the written note" or "to the strongest voice", press Preview move (then Space to listen) and Apply correction. Only the ticked voices are moved, in every channel the same way. Each move appears in Corrected Notes (switch off, Edit, X) and is written back with the rest.
- It is now listed in the same order as the Python tool: Ensemble ReCentre, Note ReShape, Section ReFinement, Erase ReBrush, See mixer, Corrected Notes.

## 2.5.1
- The window files now live in three folders named `Take Windows`, `Edit Windows` and `Mixer Windows`. Projects saved with 2.3.0 - 2.5.0 move their files into the new folders on the next save (the old files are removed once the new ones are written).
- A new edit, take window or mixer gets its file straight away, not on the next automatic save.
- ReHarmoniSer: Apply correction / Erase (apply) no longer changes the edit. The corrected audio is put into the edit only while you play it inside ReHarmoniSer (so it goes through the edit's mixer) and taken out again when playback stops. It stays in the edit only when you press Write back to clip. Cancel or closing leaves the edit exactly as it was.

## 2.5.0
- Every mixer (the processing mixer and the cue mixers) is now saved in its own file too: `Mixers/<name>.fmmix` in the project folder. With the edit and take window files, the whole project except the recordings is now in separate files. The Edit mixers stay inside their edit's `.fmedit` file. If the processing mixer's file is missing when a project opens, you are told and a new empty one is made (the missing file is not deleted).
- Mixers menu: "Import a mixer file (.fmmix) as a new mixer..." (strips are matched with this project's tracks and buses by name).
- ReHarmoniSer: new **Erase ReBrush** section. Hold the mouse down and drag along a sound on the picture (a cough, a squeak, a stray voice): a red stroke with its reach shows. Set Time radius, Pitch radius and Amount, Audition, then Erase (apply). Erasures appear in Corrected Notes (switch off, Edit, X) and are written back with the notes, the same on every channel.

## 2.4.0
- ReHarmoniSer: new **See mixer** section in the right-hand panel. One row per audio channel (named after its track): M hides the channel from the picture, S shows only the soloed channels, and the slider makes that channel brighter or darker in the picture. It only changes what you SEE (and which channels are used to measure a note); what you hear still goes through the edit's own mixer. The picture updates a moment after you stop moving a slider.
- ReHarmoniSer: clicking a piano key on the left of the picture now plays that note. New **Key level** slider in the View block sets how loud the key notes are. The tone goes to the same outputs as the edit's mixer.
- Not in this version yet: Section ReFinement (nudging single voices), Erase ReBrush, the pitch chart, the standalone program.

## 2.3.0
- Every edit is now saved in its own file (`Edits/<name>.fmedit`) and every take window in its own file (`Take Windows/<name>.fmtake`), inside the project folder. The project file only lists them. The files are updated every time the project is saved, and they are what Fermata reads when it opens the project.
- Old projects convert on their first save. The old project file is kept once as `<project>.fermata.before-window-files`.
- New in the Edits and Takes menus: "Import an edit file..." / "Import a take window file...", so an edit or take window can be copied into another project (tracks are matched by name; if the audio is not found, "Find the audio files..." looks for it by file name in a folder you choose), and "Delete an edit" / "Delete a take window". Delete asks first ("Yes, I do want to delete it"), removes the window and moves its file to the recycle bin. Audio recordings are never deleted.
- If a window's file is missing when a project opens, you are told, the window is left out, and it stays in the project's list so the file can be put back.

## 2.2.0
- New ReHarmoniSer button in the edit window (next to De-Click). Mark the stretch with keys 1 and 2, press ReHarmoniSer: all tracks between the marks open in one window with a spectrogram. Drag a box round a note, the note is measured, set Move / Snap, Audition (it gets ready; Space plays), Apply correction, then Write back to clip. Every track is changed in exactly the same way. Corrected notes can be switched off, edited or removed; Original plays without the changes. Undo fix brings the original audio back.
- Not in this version yet: Section ReFinement (nudging single voices), Erase ReBrush, the choir-pitch chart, the project file.

## 2.1.0
- Re-HarmoniSer groundwork: the pitch-correction engine (a plain C++ port of the Python tool, no screens yet) is added to the build. Nothing visible changes in Fermata. It was checked against the Python results on a test choir signal (27 checks, all matching).

## 2.0.6
- Anubis jack inputs: the Line / Instrument switch now works (Line = inputMode 1, Instrument = inputMode 2, as read from the device), and the gain shown and changed is the Instrument gain while in Instrument mode.

## 2.0.5
- Fixed: pressing LINE / INSTR on an Anubis jack input wrote a true / false into the device's instrument GAIN, which made the Anubis restart. Nothing is sent for that button now (it stays at LINE) until the real Line / Instrument setting has been read from the device.

## 2.0.4
- Fixed: the start-up picture and the log file always said "1.0"; they now show the real version number.

## 2.0.3
- Preamps: for the Anubis jack inputs the Line / Instrument switch is now the first button of the row, where MIC / LINE is on the other inputs: LINE (plain) or INSTR (blue).

## 2.0.2
- Preamps: fixed line inputs with their own gain (the Anubis jack inputs 3 / 4) are now found and controlled: gain 0-66 dB, polarity, low cut and the Line / Instrument switch (shown as INSTR). No MIC, 48V, PAD or BOOST buttons for them.
- The preamp modules are ordered by the numbers in their names (Combo 1/2, Jack 3/4) so the channels line up with ANEMAN's.
- fermata-log.txt now also lists each module's capabilities and first channel (lines with MODULE), to check the device's field names.

## 2.0.1
- Fixed: in the Preamps window the found devices covered the column titles (Name, IP address, First input, Status).
- Preamps: when ANEMAN sends more inputs of a device to ASIO than the device itself offers preamp controls for (for example the Anubis's jack inputs 3 / 4), the window now says so, and fermata-log.txt lists every module the device reports (lines with MODULE) and whether it is controlled, so it can be seen exactly why.

## 2.0.0
- New: **CPU cores** window (Audio settings > CPU cores...). Keeps chosen CPU cores for the audio engine only, with a measurement that finds the quietest cores, and an option to keep other programs off them. Off until switched on.
- Fixed: the audio callback could mix two different mixer plans during a routing change; a stalled audio thread could have old audio data freed under it; normalised bounces could clip; automation moved the wrong mixer when everything was rendered through one chosen mixer; the take window's Alt-drag track choice was not saved.
- Tidied: old take-window I / O mark fields and a number of unused functions and variables removed.

## 1.0.0 (the stable base)
Everything up to and including: M / the Stream Deck mixer tile open the mixer of the Edit you are working in; Auto PQ "Keep positions" snaps the PQ flags to the tracks; the ISRC tool; overlapping tracks in the PQ editor; take-window Edit IN / OUT flags, P sets them round a whole take; spectral-window playhead and zoom; the Stage Speaker mixer; Loop and rainbow buttons.
