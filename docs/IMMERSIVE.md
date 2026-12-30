# The immersive mix: fermata's own Dolby Atmos mixing (from 4.3.0)

fermata only. fermata:Live shares the project code, so it keeps an immersive mix through a save, and never plays one.

This file is the plan, what is built, and what is still to do - written so that a fresh session can pick the work up. It follows
`docs/SURROUND.md` (3.39.0: surround buses, mixing through the Dolby Atmos Composer) and `docs/ATMOS-EXPORT.md` (3.40.0: fermata's own
ADM BWF files, beds and fixed objects, without Dolby's own metadata chunk).

## What was asked for (29 December 2026)

> "At the moment I get to the point where I have edited everything through a stereo bus (or mixer) and it will be this point, when the
> edit is finalised and the stereo mix is basically approved, that I then approach the Atmos mix ... a button ... 'Generate Immersive
> Mixer'. Perhaps the best place for that is in the Edit Window's mixer, so that I can do it on a track by track basis as I'm ready to do
> it. This button basically creates a 'New' mixer for that Edit window. It's fed by the same tracks as the stereo version but the main out
> becomes not a stereo bus, but surround bus (in my case it would usually be a 7.1.4 bus ... up to 9.1.6) ... I'd love it to run natively
> ... I'd like the mono, stereo or multichannel tracks I already have to get 3D panners, all automatable like their stereo/mono
> counterparts. I'd like this panner to look really top rate and I'd also like there to be a sort of master visualiser on the master bus
> ... that shows where each of the tracks is sat ... We should also be able to switch between speaker sets, including headphones,
> binaural, stereo etc ... can we export directly as an .ADM file for sending directly to Apple music etc?"

The answers to the three design questions (the same day):

1. **Object or bed, per strip**: "each strip or channel should be an object or a bed, not both."
2. **What is in the Dolby file**: "only strips that go to the BUS with the encoder plugin on it (the ext bus usually) are part of the
   dolby file. So ... if an audio track's strip is feeding an int bus via its main fader, the strip doesn't go directly to the encoder,
   just the int bus does ... If an audio track's strip DOES go to the main ext bus ... it DOES show up in the encoder visualiser ... if we
   have 12 mono sources going to a 7.1.4 bus which then goes to the ext bus/encoder, it only looks like a 7.1.4 input ... Initially,
   stereo busses will STAY as stereo busses when the surround mixer is built/generated, but the user will be able to click a button on
   each bus and say 'Convert to surround bus' at which point fermata will try to copy the settings of the plugin and replace the plugin
   for the surround version and apply the same settings to the new surround plugin."
3. **The file**: "please try to do what you can. Ultimately, I want this to match AS CLOSELY the real thing, but I understand I will
   always need to import into the Fiedler Mastering Console to check and, probably, level match ... in the 'Atmos' mastering TAB ...
   a 2.0 (stereo) preview [of each track] and timing and positioning changes affect both the virtual master timings AND the Atmos
   exports [the Atmos file MUST be the EXACT same sample length as the stereo version]. CD is totally separate ... Volume levels of the
   atmos and stereo virtual masters don't need to be the same either so peak limiting and loudness don't need to be linked."

## The three builds

1. **4.3.0: the mix.** Generate Immersive Mixer; the Stereo / Immersive switch; the encoder bus (the mixer's main output as a
   surround bus) with its monitor switch (speaker layouts and stereo); object / bed per source; the 3D panner, with its position as
   automation lanes; the room view; "Convert to surround bus".
2. **4.4.0: headphones and Dolby's settings.** fermata's own binaural for the monitor switch; the binaural mode (Off / Near / Mid / Far) of
   every bed and object; the trims and downmix settings.
3. **4.5.0: the file and the Atmos tab.** Real objects in the ADM file (each source's own audio and its moving position), Dolby's own metadata
   chunk (dbmd) written as Dolby's tools write it, loudness on a 5.1 re-render, and the Atmos tab's own per-track level, true-peak
   limiting and stereo preview, with the starts and ends shared with the Virtual Master.

## The design (4.3.0)

**One mixer, two mixes.** An edit keeps ONE `MixerState`. It holds the mix that is loaded - the stereo one or the immersive one
(`MixerState::immersive`) - and the other waits beside it as data (`MixerState::restingMix`: its strips, its buses with their outputs
and formats, its VCAs, every plug-in with its settings). `Project::setImmersive` swaps the two; `Project::generateImmersiveMix` makes the
immersive one from the stereo one. A second `MixerState` with the same `editId` was considered and not done: some sixty places ask for
"the mixer of this edit" (playing, the windows, the files, the versions, the renders), and every one would have had to choose.
The swap restarts the mixer's plug-ins (each is started again from its saved settings), so it takes as long as opening the mixer does.

**The stereo mix can never be changed from the immersive side.** Everything that differs is swapped: the mix, and the edit's automation
(`EditDef::lanes` are the loaded mix's; `EditDef::restingLanes` the other's; `EditDef::lanesImmersive` says which `lanes` are).
`Project::matchLanesToMixes` puts an edit whose lanes are the wrong set right - an Undo or a frozen version can bring back an edit
as it was under the other mix - and is called wherever the mixers are synced.

**In the files** the stereo mix is always the one written where a mixer always was (the mixer's `strips`, `busStates`, `vcaStates`;
the edit's `autoLanes`), whichever is loaded; the immersive one is beside it (`immersiveMix`, `immersiveLanes`), and `immersiveOn`
says it is the one loaded. So an older fermata (and any render that wants the stereo mix) reads the stereo mix as it always did - and
an older fermata that SAVES the project drops the immersive mix (rule 3 of COMPATIBILITY.md: it cannot keep what it does not know).

**A bus's format is the mixer's own** in an immersive mix: `BusState::fmt` (0 = the project's, as every bus was), read through
`Project::busFormat (const MixerState&, id)`. The stereo mixes of the same project keep their stereo buses.

**The encoder bus** is the immersive mix's main Ext Bus, in a surround format - the ROOM's (7.1.4 for the user): one driver output per
speaker from `outFirst`, as any surround Ext Bus. What feeds it directly is what the Dolby file will hold:
- a mono or stereo track, or a stereo Int Bus: through its output's panner (`SendState::panX ...`), as an **object** (two for a stereo
  source) or into the **bed** (`SendState::bed`);
- a surround Int Bus: as it is (a bed plus fixed objects, as 3.40.0 writes it).
A source that goes through an Int Bus is part of that bus and nothing else.

**The monitor switch** (`BusState::monitor`, 0 = the room's own format): the layout the encoder bus is HEARD in. An object is panned
for that layout directly (as a renderer does, not folded down from the room's feeds); a bed source is panned into a 7.1.2 bed and that
folded to the layout; a surround bus is folded to it. The layout's channels are then put on the room's speakers
(`immersive::placeMatrix`: a 5.1 mix's Ls / Rs play on the room's side surrounds). Changing it rebuilds the engine's plan.

**The panner's position can be automated**: lanes `posx`, `posy`, `posz`, `possize` of a track or an Int Bus drive its output's
`panX / panY / panZ / panSpread` (Playback.cpp: `automationPlanFor`).

## Built in 4.3.0

- `src/core/Immersive.h` (new, pure): `roomFormats`, `roomPlays`, `monitorChoices`, `monitorFormat`, `placeMatrix`, `panPath`, `busPath`.
- `src/core/Mixer.h`: `SendState::bed`, `BusState::fmt` / `monitor`, `MixerState::immersive` / `restingMix`.
  `src/core/Edit.h`: `restingLanes`, `lanesImmersive`, `restingAutoBefore`. `src/core/Automation.h`: `posx` / `posy` / `posz` / `possize`.
- `src/core/Project.*`: `busFormat (mixer, id)`, `setMixBusFormat`, `encoderBus`, `encoderSources`, `wholeMix`, `applyWholeMix`,
  `hasImmersiveMix`, `isImmersive`, `generateImmersiveMix`, `setImmersive`, `removeImmersiveMix`, `matchLanesToMixes`,
  `stereoMixSnapshot`, `MixChoice` + `cloneForRender`; the saved form; the undo rule; the slot layouts per mixer.
- `src/core/AudioEngine.*`: a surround main output in an immersive mix (`Node::encoder`, `monitorFormat`), `SendPlan::post`, the stereo
  fold for the talkback tap and the follow feed. `src/core/Playback.cpp`: the position lanes. `Bounce.*`, `MasterRender.cpp`,
  `MasterExport.cpp`, `VideoExport.cpp`: which mix a render goes through.
- `src/ui/ImmersiveUi.h` (new): `ImmersivePanner`, `RoomView`. `src/ui/MixerWindow.*`: the keys, the encoder bus's "heard as" box and
  Room key, the bus strip's menu, formats per mixer throughout. `src/ui/AppContext.*`: `generateImmersiveMix`, `setImmersive`,
  `removeImmersiveMix`, `setMixBusFormat`. `src/ui/EditWindow.cpp`: the 3D position lanes; a version is frozen with the stereo mix.
  `src/ui/SurroundUi.h`: the old panner is out. `src/ui/MeterBridge.h`, `MixChangesPanel.h`.
- Tests: `tests/core_test.cpp`, "4.3.0 the immersive mix (part 1)" and "(part 2)". Off-screen: the four `immersive-...` scenes.

What the user decides and where: the ROOM when the mix is made (and later from the encoder bus's name plate); OBJECT or BED in each
source's panner; HEARD AS on the encoder bus's strip or in the room view; CONVERT TO SURROUND BUS on an Int Bus's name plate.

## Built in 4.4.0 (build 2: headphones and Dolby's settings)

- `src/core/Binaural.h` (new, pure, no JUCE): `binaural::Mode` (Off / Near / Mid / Far, saved by key), `binaural::Renderer` -
  fermata's own headphone render of a room's speakers through a small head model, three distances with a room each. No latency.
- `src/core/Immersive.h`: `kMonitorBinaural` (+ `monitorCodes`, `monitorCode`, `monitorName`), `DolbySettings` (`Trim`, `Downmix51`,
  `Downmix20`, the bed's modes), `activeTrim`, `trimDb` / `trimGain` / `speakerTrimGain`, `downmixMatrix`, `panPath` / `busPath` under
  the settings, `roomBalanceY`, `binauralSpeakers`, `bedRoomModes`.
- `src/core/Mixer.h`: `SendState::binMode`, `MixerState::dolby`. `src/core/Project.cpp`: `dolbyToVar` / `dolbyFromVar`; `binaural` in a
  send's panner; `monitor: "binaural"`.
- `src/core/AudioEngine.*`: `Headphones`, `Node::phones`; `SendPlan::trimSurroundDb / trimHeightDb / roomBalance / binObject`.
- `src/ui/ImmersiveUi.h`: the panner's "On headphones" row; `DolbySettingsPanel`; `RoomView`'s pages and list click.
  `src/ui/MixerWindow.cpp`: the monitor box as saved values; the room view's two callbacks.
- Tests: `tests/core_test.cpp`, two sections "4.4.0 the immersive mix, build 2". Off-screen: `immersive-dolby`, `immersive-phones`.

**What the monitor does with Dolby's settings, and what it leaves for the file:**

| Setting | Heard in fermata | In the file (build 3) |
|---|---|---|
| An object's binaural mode | yes, heard as Headphones | yes |
| The bed's binaural modes | yes, heard as Headphones (also for surround buses) | yes |
| 5.1 downmix (Lo/Ro, PLIIx, Direct, room balance) | yes, heard as 5.1, 5.1.4, stereo | yes |
| Stereo downmix (Lo/Ro, Lt/Rt) | yes, heard as stereo | yes |
| ... with phase 90 | as the plain Lt/Rt | yes |
| Surround / Height trim, Manual | yes, heard as 5.1, 5.1.4, 7.1, stereo | yes |
| Trims, Automatic | none applied (Dolby's values are not published) | yes ("automatic") |
| Front / back balances | not applied (law not published) | yes |
| Trims of 2.0 Direct and 5.1.2 | fermata has no such monitor layout | yes |

## Built in 4.5.0 (build 3: the Dolby Atmos file)

- `src/core/DolbyMetadata.h` (new, pure): `dbmd::Settings`, `dbmd::build` (Dolby's metadata chunk: the Dolby Digital Plus segment, the
  Dolby Atmos segment, the supplemental one with the trims and the binaural modes), `dbmd::parse` (for the tests; checks the checksums).
- `src/core/AdmWriter.*`: `adm::Object` / `ObjectBlock` (an object with a sound of its own and its moves), `Description::objects`,
  `Description::dbmd`; the `dbmd` chunk after `chna`.
- `src/core/Project.*`: `AtmosLayout` / `AtmosFeed` / `AtmosObject`, `Project::atmosLayout` - which channel of the file is what.
- `src/core/AudioEngine.*`: `setOfflineFeeds`, `offlineFeedChannels`; `SendPlan::cap...` - the capture of what feeds the encoder bus.
- `src/core/Bounce.*`: `BounceSettings::encoderFeeds`, `BounceFeeds` (the feeds file, the objects' moves, the mix's Dolby settings, notes).
  `src/core/MasterRender.*`: the batch with feeds (`feedsFor`).
- `src/core/MasterDef.*`: `MasterItem::padBeforeSeconds / padAfterSeconds / atmosGainDb`, `padSamples`; `AtmosExportSettings::source /
  writeDolby / limit / ceilingDbTp / stereoPreview`.
- `src/core/MasterExport.*`: `AtmosExportJob::executeFromMix`, `atmoslimit`, `atmosObjectGains51`; the Virtual Master's padded copies.
- `src/ui/MasteringWindow.*`: the Atmos tab's new controls and its box at the end.
- Tests: `tests/core_test.cpp`, two sections "4.5.0 the immersive mix, build 3".

**What is in the file and what is not:**

| In the mix | In the Dolby file |
|---|---|
| An object (mono / stereo source into the encoder bus) | its own channel(s) after its fader, with its moves and its size |
| A source "in the bed" | panned into the 7.1.2 bed |
| A surround Int Bus into the encoder bus | its bed speakers in the bed; the others fixed objects |
| The encoder bus's fader and mute | yes |
| The encoder bus's plug-ins | 4.9.0: YES - as copies on every bed channel and object, the whole mix on their side-chain inputs (see "Built in 4.9.0"); one that does not work on every channel of the bus: NO - the export and the pre-flight list say which |
| A plug-in on an output / send into the encoder bus | NO - the export says so |
| An object's Centre setting | NO (Dolby's objects have none) - the export says so |
| Dolby's settings and binaural modes | yes (the dbmd chunk), unless unticked |
| The trims, the balances | as settings only: Dolby's player applies them, the file's sound is untouched |

## Built in 4.9.0 (the encoder bus's plug-ins in the file; the LFE's low-pass heard; the pre-flight list)

Asked for on 30 December 2026: a plug-in "(such as an EQ, or similar) ... applied to all speakers? Or one attached to all objects and
busses somehow"; "a tick box and a user changeable low pass filter on the LFE channel".

**The print.** A plug-in on the encoder bus works on the room's speaker channels; the file holds the bed and the objects, which never
pass through it. In a render that takes the encoder bus's feeds (the Atmos export), `AudioEngine` now makes COPIES of every loaded,
not-bypassed plug-in of the encoder bus (`Project::insertFactory`, from the plug-in's own description and settings) and runs the feeds
through them, slot by slot, at the moment the bus itself goes through the real one (`MixerPlan::PrintSlot`, `AudioEngine::printSlot`):

- Every copy runs in the bus's own layout. The feeds ride on the bus's channels as carriers - every channel but the LFE; the bed's own
  LFE rides on the LFE of the first copy (`MixerPlan::printMap`). 10 bed channels and 32 objects on a 7.1.4 bus: 4 copies of each plug-in.
- **The key.** Each copy is given the bus's own sound, as the real plug-in is about to get it, on its side-chain input
  (`InsertProcessor::processKeyed`). The real plug-ins of an encoder bus have their side-chain input switched on too and fed their own
  input (`InsertSlot::setKeyed`, set by `Project::applySlotLayouts`; `Vst3Insert` in `src/ui/PluginHost.cpp`), so a compressor or
  limiter set to "side chain: external" does on the bus exactly what "internal" would - and its copies, keyed by the same sound, give
  every bed channel and object the gain the bus got. What is heard is what the file holds.
- **Exact:** anything linear and the same on every channel (an equaliser with ordinary bands); a fully linked compressor or limiter on
  its external side chain. **Not exact:** bands or channel groups set differently per speaker (a carrier is not that speaker); dynamic
  EQ bands; a level-reacting plug-in with no side-chain input, or left on "internal" (each part is then treated alone). A reverb or
  anything else that makes sound of its own does not belong on the encoder bus: its sound would be in the file once per carrier.
- **Delay.** The copies are as late as the plug-ins they copy; the feeds' captures and each copy's key are held back to match
  (`tapLongest`, `capDelay`, `PrintSlot::keyDelay`), so a look-ahead limiter leaves the file as long and as aligned as before.
- A plug-in that does not work on every channel of the bus (`InsertProcessor::processesChannel`: a stereo-only one on a 7.1.4 bus) or
  whose copy cannot be made is NOT in the file; the export's box says which (`AudioEngine::offlinePrintNotes` -> `BounceFeeds::notes`).
- Still not in the file: a plug-in on an output or send INTO the encoder bus, and an object's Centre setting.

**The LFE's low-pass, heard.** The Atmos tab's tick box and frequency (`AtmosExportSettings::lfeLowPass / lfeHz`, 120 Hz in every new
project, now 40 to 250 Hz) were on the file only. The engine now puts the same fourth-order filter (`immersive::LowPass4`) on the LFE
speaker of every immersive mix's encoder bus when it makes its plan - in playback and in every render - so the file's LFE is the one
that was heard. One setting for the project (it is the export's); the tab rebuilds the plan when it changes, never while recording.

**The pre-flight list** (`atmosPreflight`, `atmosPreflightText` in `MasterExport.*`; the "Pre-flight list..." key on the Atmos tab):
what can be said before anything is rendered - objects and channels against the file's limits, a streaming service's 12 to 16 groups,
an object's size, the plug-ins that are and are not in the file, the LFE, the trims, the lengths, Dolby's settings, the limiter. Its
Check lines are the notes on the tab (`atmosExportNotes`).

## Still to do after 4.5.0

- **On the user's side first**: open a file in the Fiedler Mastering Console (and Dolby's Renderer if at hand): are the objects where
  they are in fermata, do they move, are the settings and binaural modes read, what loudness does it show against fermata's figure?
  If the dbmd chunk is refused: see `docs/DEVELOPMENT-NOTES.md`, 4.5.0, "Dolby's chunk".
- After the user has LISTENED to the headphone render: tune `binaural::detail::distance` (how loud the room is at each distance) and the
  two ear filters. Nothing of it has been heard by anyone yet.
- The swap could keep a plug-in that both mixes have in the same slot with the same settings running, instead of starting it again.
- The frozen versions belong to the STEREO mix (4.3.0): a version frozen while the immersive mix is loaded keeps the stereo mix and its
  automation, and "+ Mixer" / the mixer-changes panel work on the stereo mix only. Versions of the immersive mix would be a feature of
  their own.
- A "Measure" key in the Atmos tab (the loudness without writing the files), and a Play key for the stereo preview.
